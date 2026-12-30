/* SD card events of lib/cardio (../../event/README.md). A handler schedules
 * work and never starts a job. */
#ifndef FM_CARDIO_EVENTS_H
#define FM_CARDIO_EVENTS_H

#include "fm_event.h"
#include "fm_cardio.h"

/* A job took the queue: one FM_CardJobCompleted follows for it. */
struct FM_CardJobStarted {
    struct FM_CardioJob *job;
};
FM_EVENT(FM_CardJobStarted, FM_EVENT_TASK, "storage callback context", 0, 0);

/* A job ended, or what held the queue without a job ended (job == 0): an
 * abandoned job's request, or stock's own use of the SD card (X-Processor 5).
 * The queue can be reused before delivery: match the job and its generation. */
struct FM_CardJobCompleted {
    struct FM_CardioJob *job;
    int state;                      /* FM_CARDIO_DONE or FM_CARDIO_FAILED; 0 when job == 0 */
    int status;
    unsigned int generation;        /* 0 when job == 0 */
};
FM_EVENT(FM_CardJobCompleted, FM_EVENT_TASK, "storage callback context", 0, 0);

typedef struct FM_CardState {
    int present;                    /* an SD card is in the slot */
    int mounted;                    /* present, and stock storage uses it */
    unsigned int revision;          /* advances when present or mounted changes */
} FM_CardState;

/* Emitted after present or mounted changes, by the task that observed it. A body
 * with FM_CARDIO_REPORTS_CHANGES (cardio/exr2/medium) tells it from the camera's
 * own steps: on the key scanner's device timer task for an insertion or removal,
 * when the medium check has settled a mount or stock closes storage, and on the
 * stock task that starts the scanner, at power-on and on every wake. Elsewhere
 * it is whoever looks at the slot. */
FM_STATE_EVENT(FM_CardChanged, FM_EVENT_TASK, "storage and initial sampling contexts", FM_EVENT_MAY_SCHEDULE, 0, FM_cardState);
FM_CardState FM_cardState(void);

#endif
