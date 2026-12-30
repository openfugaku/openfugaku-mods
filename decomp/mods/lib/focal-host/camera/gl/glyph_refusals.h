/* Letters the font refused. A frame draws such a letter as nothing instead of waiting for it, and the glyph job asks
 * for it again: a few times in a row, then once whenever the screen is laid out again, FM_FOCAL_GLYPH_REFUSED_AGAIN_MS
 * apart at least. Asking in vain draws nothing, so a letter the font never gives costs a font call and no frame. */
#ifndef FM_FOCAL_GLYPH_REFUSALS_H
#define FM_FOCAL_GLYPH_REFUSALS_H

#include "x70_glyphs.h"

#define FM_FOCAL_GLYPH_REFUSED_TRIES 3u
#define FM_FOCAL_GLYPH_REFUSED_AGAIN_MS 500u
/* Letters a run of the job asks for. */
#define FM_FOCAL_GLYPH_REFUSED_BATCH 8u

struct FM_FocalGlyphRefusals {
    volatile unsigned int left;     /* refused letters in the atlas */
    volatile unsigned int tries;    /* asked in vain since one came, or a new one was refused */
    volatile unsigned int asked_ms;
    volatile unsigned int again;    /* a layout wants one more try */
    volatile unsigned int came;     /* letters came: lay out and draw the whole screen */
    unsigned int from;              /* where in the atlas's list the next try starts */
};

/* The job: the font refused `count` letters it was not asked for before. */
void FM_FocalGlyphRefusals_add(struct FM_FocalGlyphRefusals *r, unsigned int count);
/* The job has tries left without a layout's word: run it again. */
int FM_FocalGlyphRefusals_pending(const struct FM_FocalGlyphRefusals *r);
/* The job, on the font's task: ask for one batch if it is time. 1 when letters came. `*busy` is set when a frame
 * read the atlas: the job runs again after it. */
int FM_FocalGlyphRefusals_ask(struct FM_FocalGlyphRefusals *r, struct x70_glyphs *glyphs, unsigned int now,
                            volatile unsigned int *busy);
/* The layout's task, after a layout: 1 to queue the job. */
int FM_FocalGlyphRefusals_laidOut(struct FM_FocalGlyphRefusals *r, unsigned int now);

#endif
