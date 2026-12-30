#ifndef FM_REC_PRIORITY_H
#define FM_REC_PRIORITY_H

/* Ordered like the USB settings and the per-task readbacks. */
enum FM_RecTask {
    FM_REC_WORKER, FM_REC_DRIVER, FM_REC_RECEIVE, FM_REC_TIMER,
    FM_REC_NETWORK, FM_REC_SOCKET, FM_REC_IMAGE, FM_REC_EVENT,
    FM_REC_SD_CARD_COMMAND, FM_REC_SD_CARD_MEDIA, FM_REC_TASKS
};

struct FM_RecPriorities { unsigned value[FM_REC_TASKS]; };
struct FM_RecPriorityScope {
    volatile unsigned *report;
    unsigned active, changed, driver_policy, media_request;
    unsigned char task[FM_REC_TASKS], before[FM_REC_TASKS], requested[FM_REC_TASKS];
};

int FM_RecPriority_begin(struct FM_RecPriorityScope *scope, const volatile struct FM_RecPriorities *priorities, volatile unsigned *report);
int FM_RecPriority_end(struct FM_RecPriorityScope *scope);
#endif
