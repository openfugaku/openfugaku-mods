/* One foreign job in fast Clarity's DSP slot 12. Clarity owns the DSP's slots 7 and 12; whoever wants to run a program of
 * its own beside Clarity asks here.
 *
 * Clarity's map job looks at slot 12 without the DSP lock and stops for good when the program there is not the one it left.
 * So the slot never shows another program to it: start keeps what lies there and finish puts it back, both while the lock
 * is ours, and Clarity's look and a start keep each other out (the call of Clarity's pass goes through this file).
 *
 * One caller at a time, on a task that may sleep. */
#ifndef FM_FAST_CLARITY_SLOT_H
#define FM_FAST_CLARITY_SLOT_H

/* A program: DSP program 7 of the camera's backup copy, fillers behind it, and these words over both. */
struct FM_FastClaritySlotProgram {
    const unsigned short (*runs)[2];    /* first word, words */
    unsigned int run_count;
    const unsigned int *words;          /* of all runs, one behind the other */
    unsigned int sum;                   /* of the whole slot */
};

/* What a complete job leaves in the DSP's memory. */
struct FM_FastClaritySlotExpect {
    unsigned int messages;              /* number of the last message of the DMA queue */
    unsigned int cell, address;         /* a cell of the queue's ring, and the address in it */
    unsigned int milliseconds;          /* how long the job may take */
    unsigned int note;                  /* a word of the data memory the job may leave its trouble in: kept as `note` when it is SHORT */
};

enum FM_FastClaritySlotResult {
    FM_FAST_CLARITY_SLOT_OK = 0,
    FM_FAST_CLARITY_SLOT_BUSY,          /* start: somebody else has the DSP, or Clarity has given it up; nothing was touched */
    FM_FAST_CLARITY_SLOT_BROKEN,        /* start: no program, or it could not be loaded; nothing ran. No start any more */
    FM_FAST_CLARITY_SLOT_LATE,          /* finish: stopped by us. No start any more until the camera is switched off */
    FM_FAST_CLARITY_SLOT_SHORT,         /* finish: it ended, but not everything was done. As LATE */
};

/* Waits at most about wait_milliseconds for the DSP. 0: the job runs, and finish is due on the same task. */
enum FM_FastClaritySlotResult FM_FastClaritySlot_start(const struct FM_FastClaritySlotProgram *, const unsigned int mailbox[5],
    unsigned int wait_milliseconds);
/* Returns when the DSP stands, its transfers are through and the slot is Clarity's again. */
enum FM_FastClaritySlotResult FM_FastClaritySlot_finish(const struct FM_FastClaritySlotExpect *);
/* Microseconds since the start of the kernel, modulo 2^32. */
unsigned int FM_FastClaritySlot_microseconds(void);

/* For a debugger or a test. */
struct FM_FastClaritySlotState {
    unsigned int starts, done;
    unsigned int off;                   /* the result that ended it for good */
    unsigned int busy;                  /* starts that did not get the DSP */
    unsigned int waited;                /* times Clarity's pass waited for a start */
    unsigned int ticks;                 /* the last job, 10 ms each */
    unsigned int messages, address;     /* read behind the last job */
    unsigned int stop_control, stop_state, stop_cleared;        /* a late job: before the stop; it stopped in time */
    unsigned int note;                  /* of a SHORT job */
    unsigned int left_out;              /* passes that waited in vain and went without their map job */
    unsigned int counted;               /* behind a LATE or SHORT job: `messages`, if the DSP stood when it was read and the
                                         * number is surely this job's. Else 0xFFFFFFFF */
};
extern struct FM_FastClaritySlotState FM_FastClaritySlot_state;

#endif
