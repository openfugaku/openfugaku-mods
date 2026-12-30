/* When to load from the SD card at power-on. A loader registers here; the pump
 * that steps the loaders is a feature-lib above cardio (cardio/pace). In an
 * image without it each loader goes on by its own timer. */
#ifndef FM_CARDIO_PACE_H
#define FM_CARDIO_PACE_H

#include "fm_event.h"

/* A loader registers its tick and a query that stays nonzero during its boot
 * load. The pump steps loaders in order, one request at a time, only in idle
 * REC with the queue free and stock's storage quiet. It stops when all are
 * done, at power-off, teardown or an observed removal, after 30 s in idle REC
 * or 60 s in all; loaders then go on by their own timers. A loader that
 * registers after a finished pump starts it again. Returns 0 or a scheduling error. */
struct FM_CardioPacer {
    int (*loading)(void);
    void (*tick)(void);
    int order;                          /* lower runs first */
    struct FM_CardioPacer *next;        /* 0 before registration */
};
int FM_CardioPace_register(struct FM_CardioPacer *pacer);

/* The pump takes the loader and answers for it. */
struct FM_CardioPacerAdded { struct FM_CardioPacer *pacer; int *status; };
FM_EVENT(FM_CardioPacerAdded, FM_EVENT_TASK, "none", 0, 0);

enum { FM_CARDIO_PACE_IDLE, FM_CARDIO_PACE_RUNNING, FM_CARDIO_PACE_STOPPED };
enum { FM_CARDIO_PACE_DONE = 1, FM_CARDIO_PACE_POWER_OFF, FM_CARDIO_PACE_TEARDOWN,
       FM_CARDIO_PACE_REMOVED, FM_CARDIO_PACE_LIMIT, FM_CARDIO_PACE_START_FAILED };
struct FM_CardioPaceStatus {
    int state, reason, start_error;
    unsigned int periods, active_periods, steps;
    unsigned int waits_mode, waits_busy, waits_stock;
    struct FM_CardioPacer *last;
    unsigned int last_jobs;
    unsigned int waits_menu, held_keys, replayed_keys, key_presses;
};
extern struct FM_CardioPaceStatus FM_cardioPaceStatus;

#endif
