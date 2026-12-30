/* HALATION's drawing on the DSP: the ARM's half.  The job's program: hd_image.generated.c.  The owner: ../dsp_pass.h.
 *
 *   HdDraw_open    looks at the picture, the light map and the memory it was given; 0 = it can't be done, the four-core pass draws everything
 *   HdDraw_step    one stage: prepare, start, wait, confirm.  1 = there is more, 0 = finished.  Then the four-core pass draws the tile rows from d->from on (150: none are left),
 *                  the first of them only from its tile d->from_tile on
 *
 * d->lost, whatever d->why says: a lane did not finish at some point (a copy, the undo, the comparison, the sums) and may still
 * wake up. It reads the rooms and *d, and in the undo it writes old bytes into the picture. So keep the rooms for good, open
 * nothing more with this HdDraw, and end the crew before anybody draws. Nothing clears it; open refuses such an HdDraw.
 * An HdDraw is all 0 before its first open.
 *
 * Photos that are compared: a stage's windows are copied before the DSP starts, and the copy goes back when the job is late or short.
 * The others have no copy.  Nothing is ever drawn twice: behind a late or short job at most one window (448 x 28 pixels) may keep rows
 * without their light, or, when the DSP's count of messages can't be right, everything that was not drawn yet; `torn` counts both. */
#ifndef HD_DRAW_H
#define HD_DRAW_H
#include "fm_row_crew.h"

#define HD_WIDTH 6240u
#define HD_HEIGHT 4160u
#define HD_PITCH 0x3400u
#define HD_COLUMNS 223u                 /* the light map */
#define HD_ROWS 149u
#define HD_TILE_ROWS 150u
#define HD_LANES 4u                     /* lanes a crew may have */
#define HD_ROOMS 4u
#define HD_ROOM_BYTES 0x600000u         /* the first room's least size */
#define HD_CHECKED_PHOTOS 3u
/* Windows a job may have in a photo that is not compared; one with more is drawn in two jobs. It bounds how long the DSP is
 * taken in one piece: Clarity's map job of the next photo waits 90 ms for it and then leaves its photo to stock's slow way. The
 * camera needed at most 0.07 ms a window, so this is up to 75 ms. (Half of all 2,100 windows and a tile row.) */
#ifndef HD_JOB_WINDOWS
#define HD_JOB_WINDOWS 1064u
#endif

/* What lib/halation's composite_tile_row hands its pixel loop, one lit tile (FM_HaloLanes_tiles). */
struct HdDraw_tile {
    int v[4][4], b, sb, c, sr, db, dsb, dc, dsr;
    unsigned int x, rows, skip, carry, xh, yh, none[2];
};

struct HdDraw_room { void *at; unsigned int bus, bytes; };      /* `bus` = the address the DSP uses: the same number on the camera */

struct HdDraw_picture {
    void *at;
    unsigned int bus, width, height, pitch;
    const unsigned short *light;        /* HD_ROWS x HD_COLUMNS: strength in the low byte */
    const unsigned short *linear;       /* lib/halation's table of 512 */
    const void *source;                 /* handed on to HdDraw_tiles and HdDraw_arm */
};

/* Since power-on: one object, cleared by nothing else. */
struct HdDraw_life {
    unsigned int off;                   /* the reason (HD_*) why the DSP way is closed until power-off */
    unsigned int checked;               /* lit photos that compared equal */
    unsigned int photos, stages, undone;
    unsigned int differ;                /* bytes that differed from the four-core drawing */
    unsigned int outside;               /* tile rows in which something changed that nobody had asked for */
    unsigned int ahead;                         /* 1: a compared photo had two sets of records and copies, one made beside each job */
    unsigned int torn;                          /* photos with a window that is, or may be, drawn in part, or with a rest nobody could draw */
};

enum { HD_FINE, HD_OFF, HD_SHAPE, HD_PLACE, HD_ROOM, HD_LIGHT, HD_CREW, HD_START, HD_LATE, HD_SHORT, HD_DIFFERENT, HD_OUTSIDE, HD_NO_CHECK,
    HD_BUSY,                            /* from HdDraw_start: the DSP is somebody else's now; nothing is closed */
    HD_LEASE = 15,                      /* the owner's: no slot of the image pool */
    HD_RECORD,                          /* a record of a stage did not come out right; no job was started with it */
    HD_REASONS };

/* What the guard compares behind the job, before it takes the clock away. */
struct HdDraw_expect { unsigned int messages, cell, address, milliseconds; };

struct HdDraw_stage { unsigned int first, end, window, windows, set; };

struct HdDraw {
    unsigned int lost;
    struct HdDraw_life *life;
    const struct FM_RowCrew *crew;
    struct HdDraw_picture picture;
    struct HdDraw_room room[HD_ROOMS];
    unsigned int rooms, sets, most, places[HD_ROOMS], records[2], copies, windows;
    unsigned int from, from_tile, why, checking, ready;
    unsigned int unproven;                      /* a job ended early and nobody knows where: what is left stays undrawn, `from` is 150 */
    struct HdDraw_stage now, next;
    unsigned short row[HD_TILE_ROWS + 1];       /* first window of each tile row */
    unsigned char *window, *lanes;              /* 2 bytes each: tile row, first group of 8 tiles */
    unsigned int *sums;
    unsigned int tables_us, copy_us;            /* this photo: windows, tables and sums; records, the windows out of the caches, copies if there are any (beside a job too) */
    unsigned int after_us, changed;             /* the lines dropped behind the jobs; rows found changed in front of their own job */
};

int HdDraw_open(struct HdDraw *d, struct HdDraw_life *life, const struct FM_RowCrew *crew, const struct HdDraw_picture *picture,
    const struct HdDraw_room *room, unsigned int rooms);
int HdDraw_step(struct HdDraw *d);
unsigned int HdDraw_used(const struct HdDraw *d, unsigned int room);     /* bytes of a room that may have been written, from its start */
void HdDraw_abandon(struct HdDraw *d);          /* nothing runs between steps: only forgets the plan */

/* ---- What the owner supplies.  The first two are called by the crew's lanes, core 1's among them: no floating point, no calls through pointers. ---- */

/* The lit tiles of a tile row, left to right, at most HD_COLUMNS + 1; their number. */
unsigned int HdDraw_tiles(const void *source, unsigned int lane, unsigned int tile_row, struct HdDraw_tile *out);
/* Clean and invalidate every cache line these bytes touch, out to memory, for all cores. */
void HdDraw_cache(const void *at, unsigned int bytes);
/* The four-core pass draws tile rows first .. end - 1.  1 = done. */
int HdDraw_arm(const void *source, unsigned int first, unsigned int end);
/* Microseconds, for the record. */
unsigned int HdDraw_clock(void);
/* Checks slot 12's program and starts it with these five words.  0 = it runs; else nothing was started: HD_BUSY or HD_START. */
int HdDraw_start(const unsigned int mailbox[5]);
/* Waits, compares, tears down.  Returns only when the DSP stands and its transfers are through.  HD_FINE, HD_LATE or HD_SHORT. */
int HdDraw_finish(const struct HdDraw_expect *expect);
/* Behind a finish that said HD_LATE or HD_SHORT: the last message this job's DMA queue has told, read while the DSP stood.
 * 0xFFFFFFFF: not known (it did not stop, or the number may be an older job's). */
unsigned int HdDraw_messages(void);
#endif
