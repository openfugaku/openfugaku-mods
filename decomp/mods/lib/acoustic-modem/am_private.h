/* Receiver internals shared by the acoustic-modem sources. Not installed for
 * consumers: include/acoustic_modem.h is the public interface. */
#ifndef AM_PRIVATE_H
#define AM_PRIVATE_H

#include <stdint.h>

#include "acoustic_modem.h"

/* Physical layer (SPEC 1.1, 1.2). */
#define AM_BLOCK 128
#define AM_TONES 16
#define AM_SETS 3
#define AM_MAX_W 10

/* Tone sets: robust (bins 10..25), fast (8, 10..38) and ultra (94..109);
 * ultra and ultra-robust share the third set. */
#define AM_SET_ROBUST 0
#define AM_SET_FAST 1
#define AM_SET_ULTRA 2

/* Frame parts (SPEC 2.1). */
#define AM_PREAMBLE_SYMBOLS 16
#define AM_HEADER_SYMBOLS 12
#define AM_HEADER_NSYM 4
#define AM_MAX_CODEWORD 255 /* L + 2 + body_nsym(L + 2), L <= AM_MAX_PAYLOAD: robust at 180 is 228 */
#define AM_MAX_SYMBOLS (2 * AM_MAX_CODEWORD)

/* Window-energy history: one preamble spans 15 symbol lengths, 210 blocks at
 * most, plus the sync decision lag and the timing loop's reach. A power of two
 * lets the ring wrap with a mask. */
#define AM_RING 256
#define AM_SHORT_RING 128
#define AM_ENERGY_HISTORY (2 * AM_RING + 2 * AM_SHORT_RING)

/* Completed sync scores kept for the "first maximum" decision. */
#define AM_SCORE_RING 64
#define AM_SCORE_MASK (AM_SCORE_RING - 1)

/* Partial sync scores: one slot per block of the longest preamble (210) with
 * room to spare. Each profile uses a mask over this array. */
#define AM_PEND 256
#define AM_PEND_MASK 255

/* Decoder stages. */
enum am_stage {
    AM_STAGE_OFF = 0,
    AM_STAGE_TRAIN,
    AM_STAGE_HEADER,
    AM_STAGE_BODY,
    AM_STAGE_FAILED,
    AM_STAGE_DONE,
};

/* Hints (DESIGN-RECEIVE-UI); the enum and the status fields are public. */
#define AM_RATE 48000
#define AM_HINT_HOLD_MS 2000u /* how long a hint stays readable */
#define AM_FRAMES_PER_MS 48u  /* AM_RATE / 1000, exact: no 64-bit divide */

/* Sync score too low to lock but high enough to mean "a preamble is there,
 * just not enough of it" (SPEC 5.3 locks at 0.45). */
#define AM_SCORE_QUIET 0.30f

/* Per-symbol energy margin: the best tone's energy over the second best in
 * the equalised decision window. A symbol under AM_WEAK_MARGIN lands in the
 * weak range the live page paints red; a frame whose harmonic mean margin is
 * under AM_QUIET_MARGIN failed for lack of level rather than for damage
 * (harmonic, so a few weak symbols count, and a clean symbol's margin of
 * thousands cannot hide them). Both numbers come from tests/hints_check.c's
 * measured distributions; see report.md. */
#define AM_WEAK_MARGIN 2.0f
#define AM_QUIET_MARGIN 4.5f

/* TOO_LOUD: clipped samples in a 50 ms window. 19 blocks of 128 frames is
 * 2432 frames (50.7 ms); 1/200 of its stereo samples is 25. */
#define AM_CLIP_BLOCKS 19
#define AM_CLIP_RING 32
#define AM_CLIP_RING_MASK (AM_CLIP_RING - 1)
#define AM_LOUD_FRACTION 200u  /* 0.5 % */
#define AM_LOUD_LEVEL 1e-4f    /* mean square, about -40 dBFS: a signal is present */

/* GF(256) tables for Reed-Solomon, one set per receiver. */
struct am_gf {
    uint8_t exp[255];
    uint8_t log[256];
};

struct am_profile {
    uint8_t s;    /* symbol blocks */
    uint8_t w;    /* window blocks */
    uint8_t g;    /* guard blocks */
    uint8_t set;  /* tone set */
    uint8_t divisor;
    uint8_t minimum;
};

struct am_decoder {
    uint8_t stage;    /* enum am_stage */
    uint8_t profile;
    uint8_t sym;      /* symbol index within the stage */
    uint8_t nsym_body;
    int8_t last_tone;
    uint8_t tone_confidence;
    uint16_t tone_votes[AM_TONES];
    uint16_t body_bytes;
    uint16_t nsym_read;
    int32_t origin;   /* locked preamble start block (j*) */
    float pos;        /* window start of the next symbol, blocks */
    float rate;       /* blocks per symbol */
    float gain[AM_TONES];
    int corrected;
    /* Symbol confidence for the hints: the frame symbol index counts from the
     * first preamble symbol; weak_first/weak_last are the first and last of
     * the frame's low-margin symbols (0xffff when there is none). */
    uint16_t frame_sym;
    uint16_t weak_first;
    uint16_t weak_last;
    uint16_t margin_count;
    float margin_inv_sum; /* sum of 1/margin: harmonic mean over the frame */
    uint8_t code[AM_MAX_CODEWORD];
    uint8_t syms[AM_MAX_SYMBOLS];
};

struct am_sync {
    uint8_t open;     /* a score event is running */
    uint8_t below;    /* completed scores under threshold since it last rose */
    uint8_t locked;
    int start;
    int end;
    int best;
    float best_score;
    /* Sub-threshold event: a preamble heard too weakly to lock. */
    uint8_t quiet_open;
    uint8_t quiet_below;
    float quiet_best;
};

struct am_receiver {
    /* Front end. */
    unsigned profile_mask, set_mask;
    float graph_band_peak[2];
    float tw_re[256];
    float tw_im[256];
    float cir_re[AM_MAX_W][AM_SETS][2][AM_TONES];
    float cir_im[AM_MAX_W][AM_SETS][2][AM_TONES];
    float win_re[AM_PROFILE_COUNT][2][AM_TONES];
    float win_im[AM_PROFILE_COUNT][2][AM_TONES];
    float block_l[AM_BLOCK]; /* one block of scaled samples, correlated at */
    float block_r[AM_BLOCK]; /* the block boundary                       */
    uint16_t phase[AM_SETS][AM_TONES]; /* twiddle index per tone */
    uint16_t sample;  /* samples into the current block */
    uint32_t blocks;  /* completed blocks */

    /* Window energies. */
    float energy[AM_ENERGY_HISTORY][AM_TONES];

    /* Sync search. */
    float score[AM_PROFILE_COUNT][AM_SCORE_RING];
    float pending[AM_PROFILE_COUNT][AM_PEND];
    struct am_sync sync[AM_PROFILE_COUNT];

    /* Frame decoders. */
    struct am_decoder dec[AM_PROFILE_COUNT];

    /* Reed-Solomon. */
    struct am_gf gf;

    /* Output. */
    enum am_state state;
    int profile;
    int progress;
    int corrected;
    float level;      /* smoothed block mean square, full scale 1.0 */
    float power;      /* running sum of squares in the current block */
    uint8_t payload[AM_MAX_PAYLOAD];
    uint16_t payload_len;

    /* Hints (DESIGN-RECEIVE-UI). The frame's length and weak range stay
     * readable after the attempt that produced them, so the page can finish
     * drawing it; the next lock clears them. */
    enum am_hint hint;
    uint32_t hint_frames;  /* total_frames when the hint was raised */
    uint32_t total_frames; /* monotonic sample counter for hint_age_ms */
    uint16_t clip[AM_CLIP_RING]; /* clipped samples per completed block */
    uint16_t clip_block;         /* clipped samples in the current block */
    int frame_ms;
    int weak_from;
    int weak_to;
};

/* Reed-Solomon (am_rs.c). */
void am_gf_init(struct am_gf *gf);
int am_rs_decode(struct am_gf *gf, uint8_t *cw, int n, int nsym, int *corrected);

/* CRC-16/CCITT-FALSE (am_crc.c). */
uint16_t am_crc16(const uint8_t *p, unsigned n);

/* Payload validation without storing fields (am_tlv.c): 0 when the payload
 * parses under SPEC 4.7, -1 otherwise. */
int am_tlv_valid(const uint8_t *p, unsigned n);

/* Block arithmetic shared by the receiver. */
uint8_t am_body_nsym(const struct am_profile *p, unsigned body_bytes);

extern const struct am_profile am_profiles[AM_PROFILE_COUNT];
extern const uint8_t am_preamble[AM_PREAMBLE_SYMBOLS];

#endif /* AM_PRIVATE_H */
