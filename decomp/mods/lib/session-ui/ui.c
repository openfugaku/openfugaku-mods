#include "api.h"
#include "x70mod.h"
#include "fm_tasks.h"
#include "fm_event.h"
#include "session_ui.h"
#include "session_ui_native.generated.h"
#include "settings/configuration_snapshot.h"
#include "platform/osal/dispatch_channel_messages.h"
#include "platform/osal/dispatch_request_helpers.h"
#include "ui/record/frame_policy.h"

void ui_apply_setting(unsigned int,unsigned int);
int ui_apply_record_params_after_avout(void);
X70_SHARED struct session_ui_request session_ui_mailbox;
X70_SHARED static int (*batch_handler)(unsigned int,unsigned int);
X70_SHARED static unsigned int ui_receive_warmed;
X70_SHARED static unsigned int execution_deferred;
X70_SHARED static int (*deferred_execute)(unsigned int);
/* A coalesced batch posted again after its run: run once more on the
 * acknowledgment instead of completing. */
X70_SHARED static unsigned int batch_again;
/* Stock's UI hold, at the selected body's own offset in frame_policy. */
static int ui_held(void) { return ((volatile unsigned char *)&frame_policy)[SESSION_UI_HOLD_OFFSET]; }
struct task_exec_payload { int (*fn)(unsigned int); unsigned int arg; };

static void complete(void)
{
    session_ui_mailbox.phase=SESSION_UI_DONE;
    __asm__ volatile("dmb" ::: "memory");
    session_ui_mailbox.completed=session_ui_mailbox.requested;
}
/* Completion follows the receiver's next normal loop, never a recursive wait. */
static void finish_ui_ack(unsigned int channel)
{
    if(channel==1 && session_ui_mailbox.phase==SESSION_UI_WAIT_ACK &&
       !ui_held() &&
       (unsigned int)dispatch_current_task()==session_ui_mailbox.task) {
        if(!batch_again) {complete();return;}
        /* The receiver runs it next, with the hold clear, on this task. */
        batch_again=0;
        session_ui_mailbox.phase=SESSION_UI_QUEUED;
        execution_deferred=1;
    }
}

int session_ui_execute(unsigned int unused)
{
    (void)unused;
    session_ui_mailbox.task=dispatch_current_task();
    if(ui_held()) {
        execution_deferred=1;
        return 0; /* Let the stock UI loop consume its outstanding acknowledgment. */
    }
    execution_deferred=0;
    ++session_ui_mailbox.dispatches;
    session_ui_mailbox.phase=SESSION_UI_RUNNING;
    switch(session_ui_mailbox.op) {
    case SESSION_UI_SET:
        ui_apply_setting(session_ui_mailbox.setting,session_ui_mailbox.code);
        session_ui_mailbox.status=0;break;
    case SESSION_UI_PUBLISH:
        session_ui_mailbox.status=ui_apply_record_params_after_avout();break;
    case SESSION_UI_BATCH:
        session_ui_mailbox.status=batch_handler?batch_handler(session_ui_mailbox.setting,session_ui_mailbox.code):-38;break;
    default:session_ui_mailbox.status=-38;break;
    }
    if(ui_held()) session_ui_mailbox.phase=SESSION_UI_WAIT_ACK;
    else complete();
    return session_ui_mailbox.status;
}

static void session_ui_boot(void) { deferred_execute = session_ui_execute; }
FM_ON(FM_BootScreenOn, session_ui_boot);

/* OSAL owns a copy of these eight payload bytes after send returns. */
unsigned int task_exec_post(unsigned int channel,int (*fn)(unsigned int),unsigned int arg)
{
    struct task_exec_payload payload={fn,arg};
    struct configuration_message message;
    message.type=SESSION_EXEC_TYPE;
    message.task=dispatch_current_task();message.category=channel;
    message.length=sizeof(payload);message.data=&payload;
    return dispatch_send_message(channel,&message);
}

__attribute__((section(".text.x70mod_runtime")))
unsigned int session_ui_submit(unsigned int op,unsigned int setting,unsigned int code)
{
    unsigned int sequence;int status;
    if (!*(int (* volatile *)(unsigned int))&deferred_execute) {
        session_ui_mailbox.enqueue_sequence=session_ui_mailbox.requested;
        session_ui_mailbox.enqueue_status=-11;
        return 0;
    }
    if(session_ui_mailbox.requested!=session_ui_mailbox.completed) {
        session_ui_mailbox.enqueue_sequence=session_ui_mailbox.requested;
        session_ui_mailbox.enqueue_status=1;return 0;
    }
    sequence=session_ui_mailbox.requested+1;if(!sequence) sequence=1;
    session_ui_mailbox.op=op;session_ui_mailbox.setting=setting;session_ui_mailbox.code=code;
    session_ui_mailbox.status=0;session_ui_mailbox.phase=SESSION_UI_QUEUED;
    session_ui_mailbox.enqueue_sequence=sequence;session_ui_mailbox.enqueue_status=0;
    __asm__ volatile("dmb" ::: "memory");session_ui_mailbox.requested=sequence;
    /* A task already blocked inside the old stock receive must finish that
     * call before entry overrides take effect. Wake it with the stock zero
     * event, then queue EXEC behind it. No guest state/hold is patched. */
    status=0;
    if(!ui_receive_warmed) {
        static const unsigned char noop[SESSION_UI_EVENT_BYTES]={0};
        struct configuration_message message={0,0,1,sizeof(noop),noop};
        status=dispatch_send_message(1,&message);
        if(!status) ui_receive_warmed=1;
    }
    if(!status) status=task_exec_post(1,session_ui_execute,0);
    if(status) {session_ui_mailbox.enqueue_status=status;session_ui_mailbox.status=status;complete();}
    /* USB query callbacks must return zero, including refusals. One selects
     * stock asynchronous USB mode and requires a separate USB completion. */
    return 0;
}
/* Ordered continuation proof: EXEC followed immediately by a stock event. */
__attribute__((section(".text.x70mod_runtime")))
unsigned int session_ui_publish_then_event(unsigned int event)
{
    unsigned int packet[21]={0};
    session_ui_submit(SESSION_UI_PUBLISH,0,0);
    if(session_ui_mailbox.enqueue_status) return 0;
    packet[0]=event;
    dispatch_device_notification((void *)packet);
    return 0;
}
unsigned int session_ui_post_batch(int (*handler)(unsigned int,unsigned int),unsigned int setting,unsigned int code)
{
    if(session_ui_mailbox.requested==session_ui_mailbox.completed) batch_handler=handler;
    return session_ui_submit(SESSION_UI_BATCH,setting,code);
}
/* UI-task callers only. While the same handler is outstanding, accept
 * without a second request: a run still queued reads the caller's latest
 * state, and one that already ran runs once more after its acknowledgment
 * clears the stock hold. Another outstanding request is refused as busy. */
unsigned int session_ui_post_batch_coalesced(int (*handler)(unsigned int,unsigned int))
{
    if(session_ui_mailbox.requested!=session_ui_mailbox.completed &&
       session_ui_mailbox.op==SESSION_UI_BATCH && batch_handler==handler) {
        if(session_ui_mailbox.phase!=SESSION_UI_QUEUED) batch_again=1;
        session_ui_mailbox.enqueue_sequence=session_ui_mailbox.requested;
        session_ui_mailbox.enqueue_status=0;
        return 0;
    }
    return session_ui_post_batch(handler,0,0);
}

static int return_ui_event(unsigned int channel,struct configuration_message *output,int poll)
{
    if(channel==1 && !poll) {
        static const unsigned char noop[SESSION_UI_EVENT_BYTES]={0};
        output->type=0;output->task=0;output->category=1;output->length=sizeof(noop);
        app_copy_bytes((void *)output->data,noop,sizeof(noop));
        return 0;
    }
    return -50;
}

/* The UI task's deferred work, which the receive override also reaches on
 * core 1's tasks: it runs only on CPU0's UI task, and the guard makes that a
 * fact the core-1 check can rely on (FM_CPU0_ONLY). */
static __attribute__((noinline)) void ui_task_call(int (*fn)(unsigned int),unsigned int arg)
{
    FM_CPU0_ONLY_GUARD();
    if(fn) fn(arg);
}
FM_CPU0_ONLY(ui_task_call);

/* Before a receive: the acknowledgment the UI task was waiting for, and the
 * request that waited with it. Returns 1 when one ran. */
static int run_deferred(unsigned int channel)
{
    int (*execute)(unsigned int) = *(int (* volatile *)(unsigned int))&deferred_execute;

    finish_ui_ack(channel);
    if(channel!=1 || !execution_deferred || !execute || ui_held() ||
       (unsigned int)dispatch_current_task()!=session_ui_mailbox.task) return 0;
    ui_task_call(execute,0);
    return 1;
}

/* After one: a posted function runs here and is never seen by the caller,
 * which returns at once. There is no second receive: the UI must observe and
 * service the hold acquired by publication. */
static int run_posted(unsigned int channel,struct configuration_message *output,int poll)
{
    struct task_exec_payload payload={0,0};

    if(output->type!=SESSION_EXEC_TYPE) return 0;
    if(output->length==sizeof(payload)) app_copy_bytes(&payload,output->data,sizeof(payload));
    ui_task_call(payload.fn,payload.arg);
    return return_ui_event(channel,output,poll);
}

static int receive_message(unsigned int channel,struct configuration_message *output,unsigned int timeout)
{
    int status;

    if(run_deferred(channel)) return return_ui_event(channel,output,0);
    status=FM_STOCK(dispatch_receive_message)(channel,output,timeout);
    return status?status:run_posted(channel,output,0);
}
FM_HOOK_ENTRY(dispatch_receive_message,receive_message);

static int poll_message(unsigned int channel,struct configuration_message *output)
{
    int status;

    if(run_deferred(channel)) return return_ui_event(channel,output,1);
    status=FM_STOCK(dispatch_poll_message)(channel,output);
    return status?status:run_posted(channel,output,1);
}
FM_HOOK_ENTRY(dispatch_poll_message,poll_message);

FM_CORE1_CODE(receive_message);  /* core 1's tasks receive their messages here too */
FM_CORE1_CODE(poll_message);
