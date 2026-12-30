#ifndef FM_FLIGHT_SNAPSHOT_H
#define FM_FLIGHT_SNAPSHOT_H
#include <stdint.h>

/* Boot-flight snapshot interface: the per-record fields only a platform
 * provider can fill from live camera state. The shared recorder owns the
 * record format, queue and writer; a provider fills this snapshot body
 * (everything before the checksum word) and the recorder copies it into
 * the record. Header word 25 carries the layout discriminator. */
#define FM_FLIGHT_LAYOUT_WORD 25u
enum {
    FM_FLIGHT_LAYOUT_EXR2 = 0,
    FM_FLIGHT_LAYOUT_XP4 = 1,
};

struct FM_FlightTaskSample {
    uint8_t state, priority, task, cpu;
    uint32_t wait, object;
};

struct FM_FlightSnapshot {
    uint32_t header[32];
    uint16_t ui[165], rec[98], sys[12], reserved;
    struct FM_FlightTaskSample tasks[240];
    unsigned char padding[532];
};

/* Fill header words 10-24 (except the recorder-owned 17/22/23/24), the
 * layout word, and any state arrays/tasks this platform has. The recorder
 * zeroes the record before calling, so fields a platform does not have
 * stay zero. */
void FM_FlightSnapshot_sample(struct FM_FlightSnapshot *out);

/* Implemented by the boot-flight-recorder feature that links this
 * interface: record one checkpoint sample. Platform boot hooks in a
 * provider call it (the exr2 provider's storage/record/configuration/
 * subsystem checkpoints). */
void FM_FlightRecorder_checkpoint(unsigned int stage, unsigned int subject,
                                  unsigned int result);

/* Implemented by the recorder feature: start its heartbeat timer once.
 * The exr2 provider calls it after the subsystems checkpoint, as the
 * boot screen-on event also does. */
void FM_FlightRecorder_start(void);

#endif
