#ifndef FOCALIZED_TELEMETRY_H
#define FOCALIZED_TELEMETRY_H
#include "frame_telemetry.h"
#include "fm_gl_display.h"
/* Shipped SD images keep a ring sized for the longest native run between the
 * passive observer's reads (about 1.3 s of output boundaries); other debug
 * builds keep a 512-record history. */
#ifdef X70MOD_MODE_IMAGE
#define FOCALIZED_FRAME_RECORDS 128u
#else
#define FOCALIZED_FRAME_RECORDS 512u
#endif
extern struct frame_telemetry Focalized_frameTelemetry;
extern struct frame_record Focalized_frameRecords[FOCALIZED_FRAME_RECORDS];
extern struct frame_input_ring Focalized_inputTelemetry;
extern volatile unsigned int Focalized_perfTag;
/* Focal's GL allocator instances, sampled after each presented frame. */
struct Focalized_ContextMemory {
    unsigned int graphics_bytes, graphics_used, graphics_live, graphics_failures;
    unsigned int native_bytes, native_used, native_live, native_failures;
};
extern struct Focalized_ContextMemory Focalized_contextMemory;
extern int Focalized_telemetryClockError;
unsigned int Focalized_telemetryClock(void);
unsigned int Focalized_telemetryReadClock(struct frame_clock_sample *out);
void Focalized_telemetryReset(void);
void Focalized_telemetryResetRenderer(void);
void Focalized_telemetryInput(unsigned int kind, unsigned int code, unsigned int phase,
    unsigned int source_ms, unsigned int x, unsigned int y);
void Focalized_telemetryTouchSample(unsigned int source_ms, unsigned int x,
    unsigned int y, unsigned int phase);
void Focalized_telemetryBeginSession(unsigned int key, unsigned int phase);
void Focalized_telemetryModel(void);
/* Take pending input and model stamps; nonzero when the frame answers input
 * that arrived after the session opened. */
int Focalized_telemetryLayoutBegin(void);
unsigned int Focalized_telemetryCommit(const struct frame_record *draft);
void Focalized_telemetryStamp(unsigned int sequence, enum frame_phase phase);
void Focalized_telemetryPrepare(void);
/* End the layout phase: `retained` when no screen layout ran, with the row
 * cells laid out and the rows the window held. */
void Focalized_telemetryLayoutEnd(int retained, unsigned int cells,
                                unsigned int window_rows);
void Focalized_telemetryTransition(void);
void Focalized_telemetryVectorRasterized(void);
void Focalized_telemetryDrawBegin(void);
void Focalized_telemetryDrawEnd(void);
void Focalized_telemetryBuildStart(void);
void Focalized_telemetryBuildEnd(void);
void Focalized_telemetryWorkload(void);
void Focalized_telemetryPresented(void);
void Focalized_telemetryBuilt(void);
void Focalized_telemetryCommandWords(unsigned int words);
void Focalized_telemetryGLEvent(void *context, enum FM_GLFrameEvent event);
#endif
