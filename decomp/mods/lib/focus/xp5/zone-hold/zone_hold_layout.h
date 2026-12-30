/* Stock's autofocus records as the zone hold reads them, X-H2 5.33. Fields without a use here are padding.
 * Distances are lens steps, larger = nearer. */
#ifndef FM_ZONE_HOLD_LAYOUT_H
#define FM_ZONE_HOLD_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#define FM_AF_RECORD_AREAS 118u         /* 117 squares, then the whole area */
#define FM_AF_RECORD_RING 300u
#define FM_AF_SAMPLES 48u
#define FM_AF_SAMPLE_NONE (-0x8000)

/* What a square measured in one record. */
struct FM_AfRecordArea {
    uint8_t type;                       /* 0 or 1: a distance */
    uint8_t pad_01[3];
    int16_t target;
    uint16_t code;                      /* target as af_target_to_distance_code gives it */
    uint8_t pad_08[12];
};
_Static_assert(sizeof(struct FM_AfRecordArea) == 0x14u, "record area layout");

struct FM_AfRecord {
    uint8_t pad_000[4];
    uint8_t source_kind;                /* 1: between half-presses; 7 and more: not a measurement */
    uint8_t pad_005[4];
    uint8_t mode;                       /* 4: an ordinary AF-C record */
    uint8_t pad_00a;
    uint8_t cols, rows;
    uint8_t subject_kind;               /* 2 and more: a detected subject */
    uint16_t sequence;                  /* in this half-press */
    uint8_t pad_010[0x3c - 0x10];
    uint16_t step_scale;
    uint8_t pad_03e[0x44 - 0x3e];
    uint32_t time;                      /* ms */
    int16_t lens;
    uint8_t pad_04a[0xf4 - 0x4a];
    struct FM_AfRecordArea area[FM_AF_RECORD_AREAS];
    uint8_t pad_a2c[0xa52 - 0xa2c];
    uint8_t count;                      /* of the squares */
    uint8_t target_source;              /* 1 to 3: measured, with a guess of the movement; 4: no guess */
    uint8_t pad_a54[0xa58 - 0xa54];
    int16_t movement;                   /* the guess in target */
    uint8_t pad_a5a[2];
    uint32_t movement_state;
    uint8_t pad_a60[0xaaa - 0xa60];
    int16_t target;                     /* what the lens is told */
    uint8_t pad_aac[3];
    uint8_t candidate_rejected;         /* 0 or 1: candidate is good */
    int16_t candidate;                  /* the distance made of the chosen square */
    uint8_t pad_ab2[0xad4 - 0xab2];
};
_Static_assert(offsetof(struct FM_AfRecord, mode) == 0x9u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, cols) == 0xbu, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, sequence) == 0xeu, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, step_scale) == 0x3cu, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, time) == 0x44u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, lens) == 0x48u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, area) == 0xf4u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, count) == 0xa52u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, target_source) == 0xa53u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, movement) == 0xa58u, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, movement_state) == 0xa5cu, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, target) == 0xaaau, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, candidate_rejected) == 0xaafu, "record layout");
_Static_assert(offsetof(struct FM_AfRecord, candidate) == 0xab0u, "record layout");
_Static_assert(sizeof(struct FM_AfRecord) == 0xad4u, "record layout");

/* af_result_ring: record id is at record[(id - 1) % FM_AF_RECORD_RING]. */
struct FM_AfRecordRing {
    uint8_t pad_00[6];
    uint16_t newest_id;                 /* 0: none yet */
    uint8_t pad_08[4];
    uint8_t tracking_sensitivity;       /* stock reads it after the candidate is made */
    uint8_t pad_0d[7];
    struct FM_AfRecord record[FM_AF_RECORD_RING];
};
_Static_assert(offsetof(struct FM_AfRecordRing, newest_id) == 0x6u, "ring layout");
_Static_assert(offsetof(struct FM_AfRecordRing, tracking_sensitivity) == 0xcu, "ring layout");
_Static_assert(offsetof(struct FM_AfRecordRing, record) == 0x14u, "ring layout");

/* One entry of af_area_list: the squares in stock's order. */
struct FM_AfAreaListEntry {
    uint8_t kind, area;
};
#define FM_AF_AREA_FLAGS_MEASURED 7u    /* in a word of af_area_flags */

/* One of a square's 48 readings. */
struct FM_AfSample {
    uint8_t group;
    uint8_t strip;                      /* 0 at the top to 7 */
    int16_t target;                     /* or FM_AF_SAMPLE_NONE */
    uint8_t pad_04[8];
};
_Static_assert(sizeof(struct FM_AfSample) == 12u, "sample layout");

/* What the phase detection made of a square in this frame. */
struct FM_AfPhaseArea {
    uint8_t pad_000[0x10];
    int16_t target;
    uint8_t pad_012[0x48 - 0x12];
    struct FM_AfSample sample[FM_AF_SAMPLES];
    uint8_t cluster_size[FM_AF_SAMPLES]; /* readings that agree, by group of them */
    uint8_t pad_2b8[3];
    uint8_t best_cluster;
    uint8_t pad_2bc[0x2cc - 0x2bc];
};
_Static_assert(offsetof(struct FM_AfPhaseArea, sample) == 0x48u, "phase area layout");
_Static_assert(offsetof(struct FM_AfPhaseArea, cluster_size) == 0x288u, "phase area layout");
_Static_assert(offsetof(struct FM_AfPhaseArea, best_cluster) == 0x2bbu, "phase area layout");
_Static_assert(sizeof(struct FM_AfPhaseArea) == 0x2ccu, "phase area layout");

/* af_phase_frame: this frame's measurement. */
struct FM_AfPhaseFrame {
    uint32_t kind;                      /* 0 or 1: it has a target */
    int16_t target;
    uint8_t pad_06[0x1c - 0x6];
    struct FM_AfPhaseArea area[FM_AF_RECORD_AREAS];
};
_Static_assert(offsetof(struct FM_AfPhaseFrame, target) == 0x4u, "phase frame layout");
_Static_assert(offsetof(struct FM_AfPhaseFrame, area) == 0x1cu, "phase frame layout");

/* The squares to light, on the 13 x 9 grid. */
struct FM_AfLitSquares {
    uint32_t at[2];                     /* the chosen one: column, row */
    uint8_t count;
    uint8_t pad_09[3];
    uint32_t square[][2];
};
_Static_assert(offsetof(struct FM_AfLitSquares, square) == 0xcu, "lit squares layout");

#endif
