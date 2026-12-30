/* Fast Clarity: what others may ask. Everything else happens in the hooks. */
#ifndef FM_FAST_CLARITY_H
#define FM_FAST_CLARITY_H

/* Which program Clarity's DSP job runs until the camera is switched off. */
enum FM_FastClarityState {
    FM_FAST_CLARITY_OURS = 0,       /* ours; single photos may still have taken stock's way */
    FM_FAST_CLARITY_STOCK = 1,      /* a check failed: stock's program is back */
    FM_FAST_CLARITY_NO_JOB = 2,     /* neither copy of the program is right: photos get no Clarity job */
};
enum FM_FastClarityState FM_FastClarity_state(void);

/* The look at our words at start-up (install.c). `missing` not 0: stock's program makes every photo. */
struct FM_FastClarityInstalled {
    unsigned int looked, missing, first;        /* words looked at; not ours; the first of those */
    unsigned int bursts;                        /* 1: Clarity in CL and CH, too */
};
extern struct FM_FastClarityInstalled FM_FastClarity_installed;

/* IMAGE DISP. 0.5 and 1.5 SEC: 1 = the review shows the camera's quick picture, without Clarity, and the camera is ready as
 * early as with IMAGE DISP. OFF; 0 (at start) = it waits for the finished photo, as stock's. From the next photo on that begins
 * while no other is in work. */
void FM_FastClarity_quickReview(int quick);

/* 1: IMAGE DISP. is CONTINUOUS, so the display waits for the finished photo whatever quickReview says. */
int FM_FastClarity_displayWaits(void);

#endif
