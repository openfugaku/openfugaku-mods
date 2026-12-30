#ifndef X70_SESSION_UI_H
#define X70_SESSION_UI_H
#define SESSION_EXEC_TYPE 0x7ff0
unsigned int task_exec_post(unsigned int channel,int (*fn)(unsigned int),unsigned int arg);
enum session_ui_op { SESSION_UI_SET=1, SESSION_UI_PUBLISH=2, SESSION_UI_BATCH=3,
                     SESSION_IMAGE_APPLY=4 };
enum session_ui_phase { SESSION_UI_IDLE,SESSION_UI_QUEUED,SESSION_UI_RUNNING,
                        SESSION_UI_WAIT_ACK,SESSION_UI_DONE };
struct session_ui_request {
    unsigned int op,setting,code;
    volatile unsigned int requested,completed;
    volatile int status;
    volatile unsigned int phase,task,dispatches;
    volatile unsigned int enqueue_status,enqueue_sequence;
};
extern struct session_ui_request session_ui_mailbox;
/* Synchronous USB query ABI: always zero. Read enqueue_status and the
 * sequenced completion in session_ui_mailbox for acceptance and outcome. */
unsigned int session_ui_submit(unsigned int op,unsigned int setting,unsigned int code);
/* A compiled per-mod callback; invoked exclusively from the UI hook. */
unsigned int session_ui_post_batch(int (*handler)(unsigned int,unsigned int),
                                  unsigned int setting,unsigned int code);
/* From the UI task: post handler(0, 0), or coalesce with its outstanding
 * run (runs again after the acknowledgment if it already ran). */
unsigned int session_ui_post_batch_coalesced(int (*handler)(unsigned int,unsigned int));
#endif
