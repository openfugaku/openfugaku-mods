/* Existing highlight-session wire ABI. Names and layouts are retained for
 * session.c and tools/x70_highlight_*.py; no policy is selected by these names.
 * detail[] carries the accepting policy's diagnostics (GR: eight float fields).
 */
#ifndef X70_METERING_RECORD_H
#define X70_METERING_RECORD_H
#include "x70_metering.h"

/* First 24 bytes remain readable by the existing bounded path probe. */
struct highlight_meter_observation {
    unsigned int active,captured;
    volatile unsigned int applied; /* published after the policy result is complete */
    int result,stock,delta;
    float detail[METERING_POLICY_DETAIL_COUNT];
};
extern struct highlight_meter_observation highlight_meter_observation;
/* Optional session recorder, disabled at boot. Version 2 records a completed
 * 3d01 calculation (primary at report+0x18). Odd sequence means replacement. */
struct highlight_session_record {
    unsigned int version;
    volatile unsigned int sequence;
    unsigned int mode,captured;
    int baseline,origin;
    short luma[256];
    unsigned char report[0x2a8];
};
extern volatile unsigned int highlight_session_enabled;
extern struct highlight_session_record highlight_session_record;
/* Begin/end sequence brackets are inside one uncached bulk read. The source
 * exposure banks can lag the scene job; tuple coherence is still mandatory. */
struct highlight_fast_snapshot {
    volatile unsigned int begin;
    unsigned int publishes;
    struct highlight_session_record meter;
    struct highlight_meter_observation observation;
    unsigned char summary[0x30],request[0x2c];
    int iso;
    unsigned int codes[8],crec,directory,file,s1_count,ui_mode,system_mode;
    volatile unsigned int end;
};
extern volatile unsigned int highlight_fast_snapshot_enabled;
extern struct highlight_fast_snapshot highlight_fast_snapshot;
unsigned int highlight_session_trace(unsigned int enable);
unsigned int highlight_record_flag(const void *record);
int highlight_snapshot_photometry(int value,void *record);
#endif
