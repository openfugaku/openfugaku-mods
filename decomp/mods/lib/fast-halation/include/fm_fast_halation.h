/* HALATION drawn by the DSP: what others may ask. The rest happens in the light pass, which gets a drawer while the camera
 * starts. */
#ifndef FM_FAST_HALATION_H
#define FM_FAST_HALATION_H

/* Since power-on, and of the last lit shot. For the first camera runs and the tests. Times in microseconds. */
struct FM_HaloDspState {
    unsigned int drawn;                 /* lit shots drawn by the DSP from the first tile row to the last, checked ones included */
    unsigned int cores;                 /* lit shots the four cores drew, whole or from some tile row on */
    unsigned int why;                   /* the last shot: HD_* (xp4/dsp/hd_draw.h), 0 = the DSP drew it all */
    unsigned int off;                   /* the HD_* that closed this way until the camera is switched off */
    unsigned int checked;               /* shots that compared equal with the four cores' bytes: the first 3, and the first of `ahead` */
    unsigned int bad;                   /* bytes that differed */
    unsigned int outside;               /* tile rows changed where nothing was asked for */
    unsigned int late, undone;          /* jobs stopped by us; stages put back */
    unsigned int from;                  /* the last shot: first tile row left to the cores, 150 = none */
    unsigned int rooms, windows, stages;                    /* the last shot */
    unsigned int ticks;                 /* its jobs together, 10 ms each */
    unsigned int tables_us, copy_us;    /* windows and tables; records, the windows out of the caches, a compared shot's copies; those beside a job too */
    unsigned int start_us, job_us;      /* the DSP taken and its slot written; from there until it stands again */
    unsigned int dsp_us;                /* open to close: with the lines dropped behind the jobs, and the check of the first shots */
    unsigned int total_us;              /* the whole drawing, the cores' part and the chain's rests included */
    unsigned int note;                  /* a job that ended short: 0x2E0001 a header the DSP refused, 0x2E0002 no window; else whatever lay there */
    unsigned int ahead;                 /* 1: a shot whose stages were prepared beside the jobs has compared equal too */
    unsigned int wait_us, after_us, close_us;   /* the last shot: of job_us, waited with nothing else to do, and the end; the lines dropped behind the jobs; the rooms cleaned and given back */
    unsigned int torn;                  /* shots a late or short job left with a window drawn in part, or with a rest nobody could draw */
    unsigned int column;                /* the last shot: first tile of row `from` left to the cores */
};
extern struct FM_HaloDspState FM_halation_dsp;

#endif
