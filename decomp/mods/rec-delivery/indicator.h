#ifndef FM_REC_INDICATOR_H
#define FM_REC_INDICATOR_H

enum FM_RecIndicatorPhase {
    FM_REC_IDLE,
    FM_REC_CONTACTING,
    FM_REC_SENDING,
    FM_REC_RETRY,
    FM_REC_NO_WIFI,
    FM_REC_PAIR_AGAIN
};

/* Task context. queued includes the current photo. sent and total are
 * bytes for that photo, with total zero until its size is known.
 * Publish IDLE or an empty queue to withdraw the indicator. */
void FM_RecIndicator_update(enum FM_RecIndicatorPhase phase, unsigned queued,
                            unsigned sent, unsigned total);

#endif
