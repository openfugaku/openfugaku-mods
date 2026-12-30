/* Between the pieces of this provider. */
#ifndef FAST_CLARITY_H
#define FAST_CLARITY_H

/* A row of the shot scheduler's list. burst.c: the list with bursts. */
struct FM_FastClarityRow { unsigned int act; const unsigned int *when, *after; };
extern const struct FM_FastClarityRow FM_FastClarityBurstList[];

/* view.S: [0] this row of photos has the quick review, view.S writes it; [1] the setting. */
extern volatile unsigned char FM_FastClarityReview[2];

#endif
