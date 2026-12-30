/* lib/still-passes/exr2/timing: one line per shot in FUJIMOD/TIMING.TXT with the
 * still passes' times (README.md). Selected by the X30's wiring
 * only. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_cardio.h"
#include "x70_lifetime.h"
#include "x70_still_timing_log.h"
#include "../include/x70_still_passes.h"
#include "fm_look_order.h"

#define FOLDER "FUJIMOD"
#define NAME "TIMING.TXT"
#define MAX_PASSES 10                   /* X70_STILL_PASSES_MAX */
#define QUEUE 8
/* The widest line is 243 bytes: 10 passes at 16 bytes each (a 9-character name,
 * a 5-digit ms), a 5-digit total, and 10-digit shot, film and c1color. */
#define LINE_BYTES 256
/* About 64 KB: a line that would pass this starts the file over. */
#define FILE_LIMIT 65536u
#define PERIOD_MS 100
/* The run ends before stock begins the encode, and the X30 has no located
 * stock gate for an open file (the X70's completion-token slots,
 * lib/cardio/exr2/stock-busy): the line waits until no run has started for 3 s, so the
 * shot's JPEG is written before this file's request reaches the storage task. */
#define QUIET_PERIODS 30
#define COUNTS_PER_MS 3000u             /* kernel timer, 3 MHz (x70_still_passes.h) */
#define MAX_ATTEMPTS 3

struct shot {
    unsigned int number, total, film, passes;
    unsigned int core1_color;
    unsigned short order[MAX_PASSES], ms[MAX_PASSES];
};

X70_SHARED struct x70_still_timing_log x70_still_timing_log;
static X70_SHARED struct shot queue[QUEUE];
static X70_SHARED volatile unsigned int produced, consumed, quiet;
static X70_SHARED struct FM_CardioJob job;
static FM_CardioMedium medium;          /* sized on this SD card */
static X70_SHARED struct FM_CardioEntry entry[1];
static X70_SHARED char line[LINE_BYTES];
static X70_SHARED unsigned int in_flight, sized, size, attempts, pending_size;
static struct x70_timer timer;

enum { IDLE, LISTING, WRITING };

static unsigned int ms_of(unsigned int counts)
{
    unsigned int ms = counts / COUNTS_PER_MS;
    return ms < 0xffffu ? ms : 0xffffu;
}

static void run_finished(const struct FM_StillRunFinished *run)
{
    struct shot *s;
    unsigned int i;
    /* RAW+JPEG's JPEG encode passes the plane through; its capture's line is
     * the preview's run, which did the work. */
    if (run->encoded_again)
        return;
    if (produced - consumed == QUEUE) {
        ++x70_still_timing_log.dropped;
        return;
    }
    s = &queue[produced % QUEUE];
    s->number = ++x70_still_timing_log.shots;
    s->total = ms_of(x70_still_timing.chain);
    s->passes = X70_STILL_TIMING_PASSES(x70_still_timing.shape);
    if (s->passes > MAX_PASSES)
        s->passes = MAX_PASSES;
    for (i = 0; i < s->passes; ++i) {
        s->order[i] = x70_still_timing.order[i];
        s->ms[i] = (unsigned short)ms_of(x70_still_timing.counts[i]);
    }
    /* The film curves correct only in their still pass, whose time is in the counts as its `film=` entry. */
    s->film = 0;
    struct x70_still_fused color;
    s->core1_color = FM_StillExr2Traversal(FM_LOOK_COLOR, &color) ? color.core1_rows : 0;
    __asm__ volatile("dmb" ::: "memory");
    ++produced;
    quiet = 0;
}
FM_ON(FM_StillRunFinished, run_finished);

static char *put(char *p, const char *text)
{
    while (*text)
        *p++ = *text++;
    return p;
}

static char *number(char *p, unsigned int value)
{
    char digits[10];
    int n = 0;
    do digits[n++] = (char)('0' + value % 10); while (value /= 10);
    while (n)
        *p++ = digits[--n];
    return p;
}

static const char *name_of(unsigned int order)
{
    switch (order) {
    case 50: return "film";
    case 100: return "color";
    case 200: return "grain";
    case 220: return "clarity";         /* FM_LOOK_LOCAL_CONTRAST (220 on main; 150 before) */
    case 300: return "halation";
    case 400: return "leaks";
    case 500: return "borders";
    case 900: return "stamp";
    case 950: return "roll";
    default: return 0;
    }
}

/* "shot=N total=MS film=MS <pass>=MS ... c1color=ROWS\n": total is
 * the run (the first cache maintenance and every pass) from the still begin to the last pass's end; c1color is the rows
 * core 1 did of Color Chrome. */
static int format(const struct shot *s)
{
    char *p = line;
    unsigned int i;
    p = number(put(p, "shot="), s->number);
    p = number(put(p, " total="), s->total);
    p = number(put(p, " film="), s->film);
    for (i = 0; i < s->passes; ++i) {
        const char *name = name_of(s->order[i]);
        *p++ = ' ';
        p = name ? put(p, name) : number(put(p, "pass"), s->order[i]);
        p = number(put(p, "="), s->ms[i]);
    }
    p = number(put(p, " c1color="), s->core1_color);
    *p++ = '\n';
    return (int)(p - line);
}

static void fail(void)
{
    ++x70_still_timing_log.failures;
    x70_still_timing_log.last_error = job.status ? job.status : -1;
    sized = 0;
    quiet = 0;
    if (++attempts >= MAX_ATTEMPTS) {
        attempts = 0;
        ++x70_still_timing_log.dropped;
        ++consumed;
    }
}

static void tick(void)
{
    int length;
    if (in_flight) {
        if (job.state == FM_CARDIO_BUSY)
            return;
        if (job.state != FM_CARDIO_DONE)
            fail();
        else if (in_flight == LISTING) {
            size = job.count ? entry[0].bytes : 0;
            sized = 1;
        } else {
            size = pending_size;
            x70_still_timing_log.file_bytes = size;
            ++x70_still_timing_log.written;
            attempts = 0;
            ++consumed;
        }
        in_flight = IDLE;
    }
    if (produced == consumed)
        return;
    if (quiet < QUIET_PERIODS) {
        ++quiet;
        return;
    }
    if (!FM_Cardio_ready() || FM_Cardio_busy())
        return;
    if (sized && FM_CardioCheckMedium(medium) == FM_CARDIO_STALE_MEDIUM)
        sized = 0;
    if (!sized) {
        medium = FM_CardioCurrentMedium();
        entry[0].bytes = 0;
        if (!FM_Cardio_list(&job, FOLDER, NAME, entry, 1))
            in_flight = LISTING;
        return;
    }
    __asm__ volatile("dmb" ::: "memory");
    length = format(&queue[consumed % QUEUE]);
    if (size + (unsigned int)length > FILE_LIMIT) {
        pending_size = (unsigned int)length;
        if (!FM_Cardio_write(&job, medium, FOLDER, NAME, line, length))
            in_flight = WRITING;
    } else {
        pending_size = size + (unsigned int)length;
        if (!FM_Cardio_writeAt(&job, medium, FOLDER, NAME, line, length, size))
            in_flight = WRITING;
    }
}

static void start(void)
{
    (void)x70_timer_start(&timer, X70_TIMER_PERIODIC, PERIOD_MS, tick);
}
FM_ON(FM_BootScreenOn, start);
