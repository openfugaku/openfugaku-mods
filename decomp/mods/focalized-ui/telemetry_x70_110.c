#include "fm_event.h"
#include "telemetry.h"
#include "api.h"
#include "x70mod.h"
#include "x70_timer_clock.h"

X70_SHARED struct frame_telemetry Focalized_frameTelemetry;
X70_SHARED struct frame_record Focalized_frameRecords[FOCALIZED_FRAME_RECORDS];
X70_SHARED struct frame_input_ring Focalized_inputTelemetry;
X70_SHARED volatile unsigned int Focalized_perfTag;
X70_SHARED int Focalized_telemetryClockError;
static X70_SHARED unsigned int input_stamp, model_stamp, input_pending, model_pending;
/* Raw clocks of the input and model stamps, by phase. */
static X70_SHARED struct frame_clock_sample pending_clocks[FRAME_MODEL + 1];
static unsigned int input_sequence, pending_input_sequence;
/* Input and model stamps a layout took when it started; its frame records
 * them at commit. Stamps taken after a layout starts wait for the next one. */
static X70_SHARED unsigned int taken_input_stamp, taken_model_stamp, taken_input, taken_model;
static X70_SHARED struct frame_clock_sample taken_clocks[FRAME_MODEL + 1];
static unsigned int taken_input_sequence;
/* The key that opened the session; the opening frames answer it. */
static unsigned int opening_input_sequence;

unsigned int Focalized_telemetryReadClock(struct frame_clock_sample *out)
{
    struct timer_clock_sample sample;
    int status = x70_timer_clock_read(&sample);
    *out = (struct frame_clock_sample){sample.raw.tick, sample.raw.count,
        sample.raw.reload, sample.raw.control, sample.direction, status};
    if (status) __sync_bool_compare_and_swap(&Focalized_telemetryClockError, 0, status);
    return sample.timestamp;
}
unsigned int Focalized_telemetryClock(void)
{
    struct frame_clock_sample raw;
    return Focalized_telemetryReadClock(&raw);
}
void Focalized_telemetryInput(unsigned int kind, unsigned int code, unsigned int phase,
    unsigned int source_ms, unsigned int x, unsigned int y)
{
    unsigned int received, sequence;
    struct frame_clock_sample clock;
    if (Focalized_frameTelemetry.frozen) return;
    received = Focalized_telemetryReadClock(&clock);
    sequence = frame_input_record(&Focalized_inputTelemetry, received, source_ms, kind, code, phase, x, y, &clock);
    if (!input_pending) {
        input_stamp = received;
        pending_clocks[FRAME_INPUT] = clock;
        pending_input_sequence = sequence;
        input_pending = 1;
    }
}
void Focalized_telemetryTouchSample(unsigned int source_ms, unsigned int x,
    unsigned int y, unsigned int phase)
{
    Focalized_telemetryInput(FRAME_INPUT_TOUCH, 0, phase, source_ms, x, y);
}
void Focalized_telemetryBeginSession(unsigned int key, unsigned int phase)
{
    input_pending = model_pending = taken_input = taken_model = 0;
    input_sequence = pending_input_sequence = input_stamp = 0;
    Focalized_telemetryInput(FRAME_INPUT_KEY, key, phase, 0, 0, 0);
    opening_input_sequence = pending_input_sequence;
}
void Focalized_telemetryModel(void)
{
    if (Focalized_frameTelemetry.frozen) return;
    model_stamp = Focalized_telemetryReadClock(&pending_clocks[FRAME_MODEL]);
    model_pending = 1;
}
/* A starting layout takes the model change it lays out, and the input that
 * caused it. A layout superseded before its draw passes them to the next. */
static int answers_input(void)
{
    return taken_input && taken_input_sequence != opening_input_sequence;
}
int Focalized_telemetryLayoutBegin(void)
{
    if (Focalized_frameTelemetry.frozen || !model_pending) return answers_input();
    taken_model = 1;
    taken_model_stamp = model_stamp;
    taken_clocks[FRAME_MODEL] = pending_clocks[FRAME_MODEL];
    model_pending = 0;
    if (input_pending && model_stamp - input_stamp < 0x80000000u) {
        taken_input = 1;
        taken_input_stamp = input_stamp;
        taken_input_sequence = pending_input_sequence;
        taken_clocks[FRAME_INPUT] = pending_clocks[FRAME_INPUT];
        input_pending = 0;
    }
    return answers_input();
}
/* A frame owns a ring record from its commit: the draft holds every stamp
 * taken before its submit, and the input and model stamps its layout took. */
unsigned int Focalized_telemetryCommit(const struct frame_record *draft)
{
    unsigned int sequence = frame_telemetry_begin(&Focalized_frameTelemetry, draft->tag);
    unsigned int phase, boundary_start;
    struct frame_record *record;
    if (!sequence) return 0;
    record = frame_telemetry_record(&Focalized_frameTelemetry, sequence);
    boundary_start = record->boundary_start;
    *record = *draft;
    record->sequence = sequence;
    record->boundary_start = boundary_start;
    if (taken_input) input_sequence = taken_input_sequence;
    record->input_sequence = input_sequence;
    for (phase = FRAME_INPUT; phase <= FRAME_MODEL; ++phase) {
        record->clocks[phase] = taken_clocks[phase];
        if (record->clocks[phase].status) record->flags |= FRAME_CLOCK_ERROR;
    }
    if (taken_input) frame_telemetry_stamp(&Focalized_frameTelemetry, sequence, FRAME_INPUT, taken_input_stamp);
    if (taken_model) frame_telemetry_stamp(&Focalized_frameTelemetry, sequence, FRAME_MODEL, taken_model_stamp);
    taken_input = taken_model = 0;
    return sequence;
}
void Focalized_telemetryStamp(unsigned int sequence, enum frame_phase phase)
{
    struct frame_record *record;
    unsigned int timestamp;
    if (!sequence || Focalized_frameTelemetry.frozen) return;
    record = frame_telemetry_record(&Focalized_frameTelemetry, sequence);
    if (record->sequence != sequence) return;
    timestamp = Focalized_telemetryReadClock(&record->clocks[phase]);
    if (record->clocks[phase].status) record->flags |= FRAME_CLOCK_ERROR;
    frame_telemetry_stamp(&Focalized_frameTelemetry, sequence, phase, timestamp);
}
void Focalized_telemetryReset(void)
{
    input_pending = model_pending = 0;
    input_sequence = pending_input_sequence = input_stamp = 0;
    Focalized_telemetryClockError = 0;
    pending_clocks[FRAME_INPUT] = pending_clocks[FRAME_MODEL] = (struct frame_clock_sample){0};
    (void)Focalized_telemetryClock(); /* Prime before callbacks can enter the clock. */
    Focalized_telemetryResetRenderer();
    frame_telemetry_init(&Focalized_frameTelemetry, Focalized_frameRecords, FOCALIZED_FRAME_RECORDS,
                         X70_TIMER_CLOCK_HZ);
}
FM_ON(FM_BootSettings, Focalized_telemetryReset);
