/* Who is inside stock's font engine, from the marks around its calls (font_calls.c). */
#ifndef FM_FOCAL_HOST_FONT_USE_H
#define FM_FOCAL_HOST_FONT_USE_H

/* The marks, on the task that calls the engine: `task` is its ThreadX record. `loads`: this call can load a font file
 * and sleeps meanwhile. Only one task makes such calls, one at a time. */
#define FM_FOCAL_THREADX_STATE_WORD 12u            /* zero: it runs, or would run if nothing before it did */
void FM_FocalHostXp4_fontEnters(const volatile unsigned int *task, int loads);
void FM_FocalHostXp4_fontLeaves(int loads);
/* The calls under way, for tests and tools. The glyph job's own calls are marked too; they begin and end while stock's
 * task cannot run. */
extern int FM_FocalHostXp4_fontCalls;

#endif
