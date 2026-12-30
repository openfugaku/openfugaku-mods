/* Key-to-frame times on the body (xp5_timing.h). */
#include "xp5_timing.h"
#include "fm_action_declare.h"
#include "fm_stock_menu_status.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "x70_timer_clock.h"
#include "x70mod.h"

X70_SHARED struct Focalized_Xp5Timing Focalized_xp5Timing;

/* The processor's counter; its frequency is read with it. */
static uint64_t counter(void)
{
    struct timer_clock_sample sample;
    (void)x70_timer_clock_read(&sample);
    if (sample.raw.reload) Focalized_xp5Timing.hz = sample.raw.reload;
    return ((uint64_t)sample.raw.tick << 32) | sample.raw.count;
}

static uint32_t statuses(void)
{
    return &FM_StockMenu_statusCounts ? FM_StockMenu_statusCounts.asked : 0;
}

static uint32_t micros(uint64_t at, uint64_t key, uint32_t hz)
{
    uint64_t ticks;
    if (!at || at < key || !hz) return 0;
    ticks = at - key;
    /* Over an hour: not a key's frame. */
    if (ticks / hz > 3600u) return 0;
    ticks = ticks * 1000000u / hz;
    return ticks ? (uint32_t)ticks : 1u;
}

void Focalized_xp5TimingFill(struct Focalized_Xp5TimingRecord *record, uint64_t key, uint32_t hz,
                             const struct Focal_RuntimePicturesTimes *times,
                             const struct FM_GpuSessionStats *session)
{
    record->begin = micros(times->begin, key, hz);
    record->laid = micros(times->laid, key, hz);
    record->built = micros(times->built, key, hz);
    record->asked = micros(times->asked, key, hz);
    record->layouts = times->layouts;
    record->builds = times->builds;
    record->asks = times->asks;
    record->waits = times->waits;
    record->unit_frames = times->unit_frames;
    record->painting = record->unit_begin = record->unit_end = record->last_end = 0;
    if (session && times->unit_frame && session->frames >= times->unit_frame &&
        session->frames - times->unit_frame < FM_GPU_SESSION_TICKS - 1u) {
        const uint32_t first = (times->unit_frame - 1u) % FM_GPU_SESSION_TICKS;
        const uint32_t last = (session->frames - 1u) % FM_GPU_SESSION_TICKS;
        record->painting = micros(session->painting[first], key, hz);
        record->unit_begin = micros(session->begin[first], key, hz);
        record->unit_end = micros(session->end[first], key, hz);
        record->last_end = micros(session->end[last], key, hz);
    }
}

static struct Focalized_Xp5TimingRecord *newest(void)
{
    struct Focalized_Xp5Timing *timing = &Focalized_xp5Timing;
    return timing->keys ? &timing->records[(timing->keys - 1u) % FOCALIZED_XP5_TIMING_RECORDS] : 0;
}

void Focalized_xp5TimingRefresh(void)
{
    struct Focalized_Xp5TimingRecord *record = newest();
    if (record && Focal_RuntimePictures_times.counter) {
        Focalized_xp5TimingFill(record, Focalized_xp5Timing.key_count, Focalized_xp5Timing.hz,
                                &Focal_RuntimePictures_times, FM_GpuSession_stats());
        record->statuses = statuses() - Focalized_xp5Timing.key_statuses;
    }
}

void Focalized_xp5TimingKey(unsigned int code, int opened)
{
    struct Focalized_Xp5Timing *timing = &Focalized_xp5Timing;
    struct Focalized_Xp5TimingRecord *record;
    Focalized_xp5TimingRefresh();
    record = &timing->records[timing->keys % FOCALIZED_XP5_TIMING_RECORDS];
    *record = (struct Focalized_Xp5TimingRecord){.sequence = ++timing->keys, .code = code,
                                                 .opened = opened != 0,
                                                 .key_ms = FM_FocalHost_timestampMs()};
    Focal_RuntimePictures_timesMark(counter);
    timing->key_count = Focal_RuntimePictures_times.mark;
    timing->key_statuses = statuses();
}

const struct Focalized_Xp5TimingRecord *Focalized_xp5TimingNewest(int opened)
{
    const struct Focalized_Xp5Timing *timing = &Focalized_xp5Timing;
    unsigned int back;
    for (back = 0; back < FOCALIZED_XP5_TIMING_RECORDS && back < timing->keys; ++back) {
        const struct Focalized_Xp5TimingRecord *record =
            &timing->records[(timing->keys - 1u - back) % FOCALIZED_XP5_TIMING_RECORDS];
        if (record->sequence && record->asked && (record->opened != 0) == (opened != 0)) return record;
    }
    return 0;
}

/* ---- Text ---------------------------------------------------------------- */

static struct Focalized_Xp5Text row(struct FM_Text *out)
{
    out->resource = 0;
    return Focalized_xp5TextInto(out->utf8, sizeof out->utf8);
}

/* Whole milliseconds, rounded. */
static void put_ms(struct Focalized_Xp5Text *text, uint32_t microseconds)
{
    Focalized_xp5TextNumber(text, (microseconds + 500u) / 1000u);
}

/* KEY > LAYOUT BEGINS > LAID > BUILT > UNIT'S FRAME ENDS, in ms from the key. */
static void put_record(struct Focalized_Xp5Text *text, const struct Focalized_Xp5TimingRecord *record)
{
    if (!record) {
        Focalized_xp5TextPut(text, "NONE");
        return;
    }
    put_ms(text, record->begin);
    Focalized_xp5TextPut(text, " ");
    put_ms(text, record->laid);
    Focalized_xp5TextPut(text, " ");
    put_ms(text, record->built);
    Focalized_xp5TextPut(text, " ");
    put_ms(text, record->unit_end ? record->unit_end : record->asked);
    Focalized_xp5TextPut(text, " / ");
    Focalized_xp5TextNumber(text, record->layouts);
}

void Focalized_xp5TimingOpenText(struct FM_Text *out)
{
    struct Focalized_Xp5Text text = row(out);
    Focalized_xp5TimingRefresh();
    put_record(&text, Focalized_xp5TimingNewest(1));
}

void Focalized_xp5TimingStepText(struct FM_Text *out)
{
    struct Focalized_Xp5Text text = row(out);
    Focalized_xp5TimingRefresh();
    put_record(&text, Focalized_xp5TimingNewest(0));
}

/* The unit's part of the newest key inside the app: ASKED > STOCK PAINTS >
 * UNIT BEGINS > UNIT ENDS. */
void Focalized_xp5TimingUnitText(struct FM_Text *out)
{
    struct Focalized_Xp5Text text = row(out);
    const struct Focalized_Xp5TimingRecord *record;
    Focalized_xp5TimingRefresh();
    record = Focalized_xp5TimingNewest(0);
    if (!record || !record->unit_end) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    put_ms(&text, record->asked);
    Focalized_xp5TextPut(&text, " ");
    put_ms(&text, record->painting);
    Focalized_xp5TextPut(&text, " ");
    put_ms(&text, record->unit_begin);
    Focalized_xp5TextPut(&text, " ");
    put_ms(&text, record->unit_end);
}

/* Over the keys inside the app the ring holds: the mean and the longest
 * time to the frame's end, and how many keys. */
void Focalized_xp5TimingMeanText(struct FM_Text *out)
{
    const struct Focalized_Xp5Timing *timing = &Focalized_xp5Timing;
    struct Focalized_Xp5Text text = row(out);
    uint32_t count = 0, longest = 0;
    uint64_t sum = 0;
    unsigned int index;
    Focalized_xp5TimingRefresh();
    for (index = 0; index < FOCALIZED_XP5_TIMING_RECORDS; ++index) {
        const struct Focalized_Xp5TimingRecord *record = &timing->records[index];
        const uint32_t end = record->unit_end ? record->unit_end : record->asked;
        if (!record->sequence || record->opened || !end) continue;
        sum += end;
        if (end > longest) longest = end;
        ++count;
    }
    if (!count) {
        Focalized_xp5TextPut(&text, "NONE");
        return;
    }
    put_ms(&text, (uint32_t)(sum / count));
    Focalized_xp5TextPut(&text, " / ");
    put_ms(&text, longest);
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextNumber(&text, count);
}

/* Keys timed so far and the counter's frequency in kHz. */
void Focalized_xp5TimingCountsText(struct FM_Text *out)
{
    struct Focalized_Xp5Text text = row(out);
    Focalized_xp5TextNumber(&text, Focalized_xp5Timing.keys);
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextNumber(&text, Focalized_xp5Timing.hz / 1000u);
    Focalized_xp5TextPut(&text, " / ");
    Focalized_xp5TextNumber(&text, statuses());
}

void Focalized_xp5TimingLog(struct Focalized_Xp5Text *out)
{
    const struct Focalized_Xp5Timing *timing = &Focalized_xp5Timing;
    unsigned int back;
    Focalized_xp5TimingRefresh();
    Focalized_xp5TextPut(out, "\r\nTIMES US FROM KEY: SEQ CODE OPENED KEYMS BEGIN LAID BUILT ASKED PAINTING "
                              "UNITBEGIN UNITEND LASTEND LAYOUTS BUILDS ASKS WAITS UNITFRAMES STATUSES HZ ");
    Focalized_xp5TextNumber(out, timing->hz);
    for (back = FOCALIZED_XP5_TIMING_RECORDS; back-- > 0;) {
        const struct Focalized_Xp5TimingRecord *record;
        const uint32_t *word;
        unsigned int field;
        if (back >= timing->keys) continue;
        record = &timing->records[(timing->keys - 1u - back) % FOCALIZED_XP5_TIMING_RECORDS];
        if (!record->sequence) continue;
        Focalized_xp5TextPut(out, "\r\nT");
        word = &record->sequence;
        for (field = 0; field < sizeof *record / sizeof *word; ++field) {
            Focalized_xp5TextPut(out, " ");
            if (field == 1) Focalized_xp5TextHex(out, word[field]);
            else Focalized_xp5TextNumber(out, word[field]);
        }
    }
}
