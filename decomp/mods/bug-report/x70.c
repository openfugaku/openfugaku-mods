/* X70 1.10: scanner observation and stock background/storage task adapters. */
#include "x70mod.h"
#include "fm_features.h"
#include "x70mod.h"
#include "fm_event.h"
#include <string.h>
#include "api.h"
#include "report.h"
#include "snapshot.h"
#include "fm_cardio.h"
#include "fm_lifetime_drain.h"
#include "x70_menu.h"
#include "x70_session_files.h"
#include "x70_lifetime.h"
X70_SHARED_READ unsigned char x70_file_buf[16384];
const unsigned int x70_file_capacity=sizeof x70_file_buf;
#include "fm_log.h"
#include "drivers/input/key_event_state.h"
#include "drivers/usb/usb_completion_state.h"
#include "native_state_target.h"
#include "report_input_target.h"
#include "platform/osal/dispatch_task_lifecycle.h"
#include "fm_tasks.h"
#include "fm_input.h"
#include "dram_target.generated.h"
#include "x70_timer_clock.h"
#include "fm_stack_budget.h"
enum { REPORT_IO_POLL_MS=10,REPORT_IO_TIMEOUT_MS=5000 };
extern int kernel_sleep_task(void),kernel_timed_sleep_task(int);
/* Persistent packets use the stock request layouts, avoiding asynchronous
 * references to a returning wrapper's stack. See the storage service request sources. */
extern int storage_acquire_completion_token(void);
extern void storage_request_flush(unsigned int);
struct report_command { unsigned short code;unsigned char category,length;unsigned int size;void *data; };
/* Recovered stock service payloads. Their lifetimes extend through callback
 * completion. The service may update fields such as path.original/count. */
struct report_name_request { void (*callback)(int);char path[32];unsigned char option,padding[3]; };
struct report_path_request {
    void (*callback)(int,int);char path[48];
    unsigned int original,mode,token,wait;void *result,*signal;unsigned int flags;
};
struct report_transfer_request {
    void (*callback)(int,int);unsigned int handle,count;const void *data;
    unsigned int wait;void *status,*completed;
};
struct report_entry_request {
    void (*callback)(int);unsigned int handle,option;char text[20];unsigned int wait;void *result;
};
struct report_finish_request { void (*callback)(int);unsigned int handle,wait;void *result; };
union report_packet {
    struct report_name_request name;struct report_path_request path;
    struct report_transfer_request transfer;struct report_entry_request entry;
    struct report_finish_request finish;
};
typedef char report_request_sizes[sizeof(struct report_name_request)==40&&
    sizeof(struct report_path_request)==80&&sizeof(struct report_transfer_request)==28&&
    sizeof(struct report_entry_request)==40&&sizeof(struct report_finish_request)==16?1:-1];
X70_SHARED static union report_packet packet;
X70_SHARED static int io_fault;
/* The FM_REPORT task serves reports, the Dev Tools file API, USB report
 * requests and snapshots for the whole session, so its stack stays resident.
 * Deepest direct path (-fstack-usage, X70 1.10): report_run 1,760 bytes
 * (report_screen_prepare, x70_yuv_overlay_rgb565); file service 600, USB 504,
 * snapshot 200. A whole X-E2S report reached 1,872 (memory soak
 * report_stack). Stock storage calls only queue request packets; the rest is
 * margin for stock frames and indirect calls the analysis does not see. */
X70_SHARED static unsigned char worker_stack[8192] __attribute__((aligned(8)));
X70_SHARED static volatile int io_pending,io_status,io_value;
X70_SHARED static int file_handle;
X70_SHARED static char directory[32];
X70_SHARED static volatile unsigned int dismiss;
static FM_TaskId worker_task;

/* calendar_read_selected uses the stock HOME/LOCAL selector and copies the
 * calendar service's current fields under the stock calendar guard. No request,
 * alarm delivery or storage wait is needed on the scanner task. */
#include "drivers/rtc/calendar_context.h"
void report_capture_time(char *out)
{
    struct calendar_fields fields;unsigned int i;
    out[0]=0;
    if(!calendar_get_state()||calendar_read_selected(&fields))return;
    if(fields.year>99||!fields.month||fields.month>12||!fields.day||fields.day>31||
       fields.hour>23||fields.minute>59||fields.second>59)return;
    strcpy(out,"2000-00-00T00:00:00");
    for(i=0;i<6;i++){
        unsigned int value=((unsigned char *)&fields)[i],offset=i?i*3+2:2;
        out[offset]=(char)('0'+value/10);out[offset+1]=(char)('0'+value%10);
    }
}
#define DRAM_BYTES 0x20000000u   /* 512 MiB, as in the compositor */
int report_ram(const void *pointer,unsigned int size)
{
    unsigned int address=(unsigned int)pointer;
    if(address&0xa0000000u)return 0;
    address&=~DRAM_UNCACHED_ALIAS;
    return address>=0x40000u&&address<DRAM_BYTES&&size<=DRAM_BYTES-address;
}
/* The stock storage callback of every send (x70_lifetime.h). */
static void completion(int status,int value)
{
    io_status=status;io_value=value;FM_Critical_publish();io_pending=0;
    report_wake();
    x70_callback_returned();
}
static void completion_one(int status){completion(status,0);}
static void prepare(void)
{
    memset(&packet,0,sizeof packet);io_status=0;io_value=0;io_pending=1;FM_Critical_publish();
}
static FM_CardioMount report_mount;     /* the report's file handle ends with it */
static int send(unsigned int code,unsigned int size)
{
    struct report_command command;
    int status;
    /* Every mutating request, including close/flush, checks the storage
     * session before any stock call. An old open handle is left to stock's
     * media-change handling. */
    if ((code != 0x2c17 || packet.path.mode != 0) && FM_CardioCurrentMount() != report_mount)
        return FM_CARDIO_WRITES_REFUSED;
    command=(struct report_command){code,dispatch_current_task(),0x69,size,&packet};
    x70_callback_issued();
    status=storage_send_request_packet((struct StorageCommand *)&command);
    if(status)x70_callback_returned();
    return status;
}
static int wait_for(int submitted)
{
    unsigned int remaining=REPORT_IO_TIMEOUT_MS,waited=0;
    if(submitted){io_pending=0;return submitted;}
    /* A timed-out request retains all static buffers. Refuse subsequent I/O
     * until its late callback arrives; never confuse it with a newer request. */
    while(io_pending){unsigned int interval=remaining<REPORT_IO_POLL_MS?remaining:REPORT_IO_POLL_MS;int slept=kernel_timed_sleep_task((int)interval);
        if(slept==-50){waited+=interval;remaining-=interval;}
        if(!io_pending){FM_LOG(BugReport_IO_Sleep,0,waited,slept);break;}
        if(slept<0&&slept!=-50){FM_LOG(BugReport_IO_Sleep,0,waited,slept);io_fault=1;return -110;}
        if(!remaining){FM_LOG(BugReport_IO_Sleep,0,waited,slept);io_fault=1;return -110;}}
    FM_Critical_publish();return io_status;
}
int report_storage_close(int failed)
{
    if(io_pending||io_fault)return -110;
    if(FM_CardioCurrentMount()!=report_mount)return FM_CARDIO_WRITES_REFUSED;
    if(failed)storage_request_flush(file_handle);
    prepare();
    if(failed){packet.finish.callback=completion_one;packet.finish.handle=file_handle;}
    else{packet.entry.callback=completion_one;packet.entry.handle=file_handle;}
    return wait_for(send(failed?0x2c1d:0x2c1a,failed?sizeof packet.finish:sizeof packet.entry));
}
static int mkdir_request(void)
{
    prepare();packet.name.callback=completion_one;strcpy(packet.name.path,directory);
    return wait_for(send(0x2c1e,sizeof packet.name));
}
static int open_request(unsigned int mode,const char *path)
{
    int token=storage_acquire_completion_token(),submitted;
    if(token<=0)return -24;
    prepare();packet.path.callback=completion;strcpy(packet.path.path,path);
    packet.path.mode=mode;packet.path.token=token;packet.path.flags=1;
    submitted=send(0x2c17,sizeof packet.path);
    if(submitted)storage_release_completion_token(token);
    return wait_for(submitted);
}
int report_storage_open(void)
{
    unsigned int candidate,i;int status;
    report_open_probes=0;
    if(io_pending||io_fault)return -16;
    report_mount=FM_CardioCurrentMount();
    if(!report_mount)return -19;
    strcpy(directory,"C:\\FUJIMOD");directory[0]=(char)storage_current_drive_wrapper();
    status=mkdir_request();if(status)return status;
    strcpy(directory+strlen(directory),"\\REPORTS");status=mkdir_request();if(status)return status;
    candidate=(report_ticks^report_fine^++report_serial)&0x0fffffffu;
    for(i=0;i<64;i++,candidate=(candidate+1)&0x0fffffffu){
        report_open_probes=i+1;
        char digits[9];report_hex(digits,candidate);
        strcpy(report_path,directory);strcpy(report_path+strlen(report_path),"\\R");strcpy(report_path+strlen(report_path),digits+1);strcpy(report_path+strlen(report_path),".TAR");
        status=open_request(0,report_path);
        if(!status){file_handle=io_value;status=report_storage_close(1);if(status)return status;continue;}
        /* Stock maps filesystem missing-entry 7/8 to public status6. */
        if(status!=6)return status;
        status=open_request(1,report_path);if(!status)file_handle=io_value;return status;
    }return -17;
}

int report_storage_write(const void *data,unsigned int size)
{
    int status;if(io_pending||io_fault)return -16;
    prepare();packet.transfer.callback=completion;packet.transfer.handle=file_handle;
    packet.transfer.count=size;packet.transfer.data=data;
    status=wait_for(send(0x2c19,sizeof packet.transfer));return status?status:(io_value==(int)size?0:-5);
}
void report_ui_close(void){dismiss=1;FM_Critical_publish();report_wake();}
extern void report_ui_hide(void);
/* Stock's USB debug connection byte, at the selected body's own offset. */
static unsigned int usb_debug_connected(void)
{ return ((volatile unsigned char *)&usbcont_event_buffers)[FUJIMOD_REPORT_USB_CONNECTED_OFFSET]; }
X70_SHARED static volatile unsigned int usb_lease,usb_previous,usb_connected;
void report_usb_enable(void)
{
    if(FUJIMOD_NATIVE_MODE()==12)return;
    if(!usb_lease){usb_previous=read_cfgdata_byte(0xf7);usb_lease=1;}
    if(!read_cfgdata_byte(0xf7))write_cfgdata_byte_ram(0xf7,1);
}
int report_usb_disables_on_exit(void)
{
    return usb_lease&&!usb_previous&&read_cfgdata_byte(0xf7)==1&&!usb_debug_connected();
}
void report_usb_service(void)
{
    unsigned int connected=usb_debug_connected();
    if(usb_connected!=connected){usb_connected=connected;if(report_visible)x70_menu_redraw();}
    /* Keep diagnostics available for the live Dev Tools handoff. Restore only
     * after dismissal and physical disconnect, preserving stock disconnect handling. */
    if(usb_lease&&!report_visible&&!usb_debug_connected()){
        if(read_cfgdata_byte(0xf7)==1)write_cfgdata_byte_ram(0xf7,usb_previous);
        usb_lease=0;
    }
}
FM_STACK_TASK(worker, 8192);
static void worker(void *unused)
{
    (void)unused;
    for(;;){
        if(dismiss){dismiss=0;report_ui_hide();}
        if(report_phase==REPORT_REQUESTED)report_run();
        if(x70_file_request&&x70_file_state!=X70_FILE_BUSY&&FUJIMOD_NATIVE_MODE()==12){
            x70_file_ops++;x70_file_enqueue_status=0;x70_file_status=-1;
            FM_Critical_publish();x70_file_state=X70_FILE_FAILED;FM_Critical_publish();x70_file_request=0;
        }else x70_file_service();
        report_usb_service();
        report_snapshot_service();
        if (!FM_Tasks_park(worker_task, 0)) return;   /* the safe point teardown deletes it at */
    }
}
/* Published only after the detector has consumed this scan's contacts:
 * bit 0 delete/Fn8, bit 1 DISP/BACK. */
X70_SHARED volatile unsigned int report_scan_contacts;
/* Present only when the image carries the native Fn assignment library. */
extern int x70_qfn_native_button(unsigned int) __attribute__((weak));
extern const void *x70_qfn_assigned(unsigned int) __attribute__((weak));
enum { OWNED_TIMED=1,OWNED_DROPPED=2 };
/* Rows and keys come from the selected body's generated scanner contract
 * (input_contract.py): X70 1.10 delete/Fn8 row48 key557, DISP/BACK row57 key9. */
enum { KEY_DELETE=FUJIMOD_REPORT_PRIMARY_KEY,KEY_BACK=FUJIMOD_REPORT_BACK_KEY,KEY_REPEAT=FUJIMOD_REPORT_PRIMARY_REPEAT_KEY-FUJIMOD_REPORT_PRIMARY_KEY,
       KEY_RELEASE=FUJIMOD_REPORT_PRIMARY_RELEASE_KEY-FUJIMOD_REPORT_PRIMARY_KEY,ROW_DELETE=FUJIMOD_REPORT_PRIMARY_ROW,ROW_BACK=FUJIMOD_REPORT_BACK_ROW,UI_MODE_PLAYBACK=4 };
/* A FujiMod action assigned to Fn8 keeps its own press, hold and release. */
static int delete_bound(void)
{
    int button;
    if(!x70_qfn_native_button||!x70_qfn_assigned)return 0;
    button=x70_qfn_native_button(KEY_DELETE);
    return button>=0&&x70_qfn_assigned((unsigned int)button)!=0;
}
/* Whether a delete press starting now is the shortcut's to time. Playback
 * deletes on press, so its delete button stays stock. */
static int shortcut_owns(void)
{
    return report_enabled&&FUJIMOD_NATIVE_MODE()!=UI_MODE_PLAYBACK&&!delete_bound();
}
/* Delete presses with no scanner contact that delete_filter took: USB debug
 * keys, which reach stock's key packets directly. A USB client reads it back
 * to know its press never reached stock. */
X70_SHARED volatile unsigned int report_usb_holds;
/* Tap presses observe_scan replays to stock; delete_filter lets that many
 * contactless presses through. */
X70_SHARED static volatile unsigned int tap_replays;
static unsigned int key_base(unsigned int event,unsigned int key)
{
    return event==key||event==key+KEY_REPEAT||event==key+KEY_RELEASE;
}
static void observe_scan(void)
{
    static unsigned int owned,press_mode,interrupted,dismissing,old_held,old_back;
    unsigned int held,back,i,kept=0,tap=0,hold=REPORT_HOLD_UP;
    if(x70_file_request||report_snapshot_pending())report_wake();
    if(usb_lease&&((!report_visible&&!usb_debug_connected())||usb_connected!=usb_debug_connected()))report_wake();
    /* Generated selected-body rows; keep a cheap identity guard on each scan. */
    if(key_table.records[ROW_DELETE].key!=KEY_DELETE||key_table.records[ROW_BACK].key!=KEY_BACK){key_consume_pending();return;}
    held=key_table.records[ROW_DELETE].stable!=0;back=key_table.records[ROW_BACK].stable!=0;
    /* Ownership is decided at the press and kept until that release.
     * On the report screen the press is dropped, as is a gesture whose UI mode
     * changes before release (e.g. playback pressed while delete is held):
     * neither replays a tap nor requests a report. */
    if(held&&!old_held){
        press_mode=FUJIMOD_NATIVE_MODE();interrupted=0;
        owned=report_visible?OWNED_DROPPED:shortcut_owns()?OWNED_TIMED:0;
    }
    if(owned==OWNED_TIMED&&(unsigned int)FUJIMOD_NATIVE_MODE()!=press_mode){
        (void)report_hold(0,FM_TimerClock_rawMilliseconds());owned=OWNED_DROPPED;
    }
    if(owned==OWNED_TIMED){
        hold=report_hold(held,FM_TimerClock_rawMilliseconds());
        if(hold==REPORT_HOLD_FIRE)report_request();
        else if(hold==REPORT_HOLD_TAP)tap=1;
    }
    /* Only a fresh DISP/BACK press on the report screen is taken, to dismiss it. */
    if(back&&!old_back&&report_visible){dismissing=1;report_ui_close();}
    /* Debounce has finished for ALL rows, but none of this scan's pending
     * events have reached stock consumers. A timed delete press stays
     * private until it is released or becomes the shortcut. DISP/BACK
     * otherwise passes through on press. Never rewrite stable/sample. */
    for(i=0;i<key_event_queues.pending_count;i++){
        unsigned int event=key_pending_events[i];
        if((owned&&key_base(event,KEY_DELETE))||(dismissing&&key_base(event,KEY_BACK)))continue;
        /* Another key's event during the timed press, including one in the
         * release scan (e.g. playback), would run before a replayed tap. */
        if(owned==OWNED_TIMED)interrupted=1;
        key_pending_events[kept++]=event;
    }
    if(interrupted)tap=0;
    key_event_queues.pending_count=kept;
    key_consume_pending();
    /* A tap retains its stock press/release pair, in that order. Outside
     * playback stock acts on a function button's release, so the tap adds
     * no delay. The row has no native auto-repeat configured. */
    if(tap){tap_replays++;key_release_event(KEY_DELETE);key_release_event(KEY_DELETE+KEY_RELEASE);}
    if(!held)owned=0;
    if(!back)dismissing=0;
    old_held=held;old_back=back;
    report_scan_contacts=held|(back<<1);
}
/* A DISP/BACK with no scanner contact (a USB debug key reaches stock's key
 * packets directly) dismisses the visible report here; observe_scan already
 * took a physical press's events, so stock never shows those to filters. */
static int back_filter(unsigned int code,unsigned int operation,unsigned int phase)
{
    static unsigned int taken;
    (void)operation;
    if(code!=KEY_BACK)return 0;
    if(phase==FM_INPUT_KEY_PRESS){taken=report_visible!=0;if(taken)report_ui_close();}
    return (int)taken;
}
/* A contactless delete press the shortcut would own (outside playback, or on
 * the report screen) never reaches stock. A USB key drives no scanner
 * contact for observe_scan to time, so this filter times it itself: released
 * after REPORT_HOLD_MS in the UI mode it started in, it requests the report;
 * a shorter one is dropped. Any other press stays stock's, as do a physical
 * press observe_scan let through (the contact as it last published it) and
 * the taps it replays. */
static int delete_filter(unsigned int code,unsigned int operation,unsigned int phase)
{
    static unsigned int taken,timed,started,mode;
    (void)operation;
    if(code!=KEY_DELETE)return 0;
    if(phase==FM_INPUT_KEY_PRESS){
        if(tap_replays){tap_replays--;taken=0;return 0;}
        taken=!(report_scan_contacts&1)&&(report_visible||shortcut_owns());
        timed=taken&&!report_visible;
        if(timed){started=FM_TimerClock_rawMilliseconds();mode=FUJIMOD_NATIVE_MODE();report_usb_holds++;FM_Critical_publish();}
    }else if(phase==FM_INPUT_KEY_RELEASE){
        unsigned int took=taken;
        taken=0;
        if(timed){
            timed=0;
            if((unsigned int)FUJIMOD_NATIVE_MODE()==mode&&!report_visible&&FM_TimerClock_rawMilliseconds()-started>=REPORT_HOLD_MS)
                report_request();
        }
        return (int)took;
    }
    return (int)taken;
}
/* Scans start before overlay-dependent report UI is available. Preserve the
 * stock consumer until the report handler can safely use that UI. */
X70_SHARED static void (*scan_handler)(void);
static void dispatch_scan(void)
{
    void (*handler)(void) = READ(scan_handler);
    /* A hidden BUG REPORT leaves the scan to stock. */
    if (handler && !FM_FEATURE_HIDDEN()) handler();
    else key_consume_pending();
}
FM_HOOK_CALL(key_scan_prepare,key_consume_pending,1,dispatch_scan);
static void enable_scan(void) { scan_handler = observe_scan; }
FM_ON(FM_BootBackground, enable_scan);
void report_init_platform(void)
{
    const struct FM_TaskConfig config={.channel=0,.priority=12,.stack_bytes=sizeof worker_stack,
        .entry=worker,.context=0,.stack=worker_stack,.name="FM_REPORT",.cores=1};
    report_worker=FM_Tasks_start(&config,&worker_task)?(int)worker_task:0;
    {unsigned int tag=0,i;for(i=0;i<8;i++){unsigned int c=report_commit[i];tag=(tag<<4)|(c>='a'?c-'a'+10:c-'0');}x70_file_api.build_tag=tag;}
    report_settings_boot();
    (void)FM_Input_keyFilterRegister(back_filter);
    (void)FM_Input_keyFilterRegister(delete_filter);
}
FM_ON(FM_BootScreenOn, report_init_platform);
