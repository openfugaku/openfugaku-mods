/* Acoustic recipe modem: a 16-FSK receiver for the recipe-by-sound link.
 *
 * Four profiles run in parallel on 48 kHz interleaved stereo (or mono in L=R):
 * robust, fast, ultra and ultra-robust, in that order (profile index 0..3).
 * The receiver needs no clock-rate search: the camera's audio clock is the
 * reference rate. It holds no firmware address, allocates nothing, calls no
 * libc function other than memset/memcpy and uses only scalar float (VFP).
 *
 * Typical use:
 *     static union { struct am_receiver_align a; unsigned char b[AM_RECEIVER_BYTES]; } store;
 *  or simply malloc-free storage of am_receiver_size() bytes, 8-byte aligned:
 *     am_init(store);
 *     am_feed(store, samples, frames);      as audio blocks arrive
 *     am_status(store, &status);
 *     if (status.state == AM_DONE) am_payload(store, buf, sizeof buf);
 *     use status.hint, status.frame_ms and status.weak_from/to for the page
 *
 * The receiver never blocks and never allocates; am_feed's cost is linear in
 * the number of frames. */
#ifndef ACOUSTIC_MODEM_H
#define ACOUSTIC_MODEM_H

#include <stdint.h>

/* Largest payload the frame format carries (SPEC 2.1). */
#define AM_MAX_PAYLOAD 180

/* Decoded frame profiles, in the wire order the receiver reports them. */
#define AM_PROFILE_ROBUST 0
#define AM_PROFILE_FAST 1
#define AM_PROFILE_ULTRA 2
#define AM_PROFILE_ULTRA_ROBUST 3
#define AM_PROFILE_COUNT 4
#define AM_PROFILES_ULTRASONIC ((1u << AM_PROFILE_ULTRA) | (1u << AM_PROFILE_ULTRA_ROBUST))

struct am_receiver; /* opaque; the caller provides storage */

/* Bytes of storage a receiver needs; call it before allocating. */
unsigned am_receiver_size(void);

/* Prepare a receiver: all four profiles, 48 kHz, no clock search. */
void am_init(struct am_receiver *r);

/* Change the enabled profile bits and restart listening. Restarts keep the mask. */
void am_set_profiles(struct am_receiver *r, unsigned mask);

/* Latest detected symbol of the selected decoder, or -1 before detection.
 * Confidence is the relative energy margin over the runner-up, 0..255. */
int am_last_tone(const struct am_receiver *r, uint8_t *confidence);

/* Drain one interval of graph data. Returns the most frequently detected
 * confident tone, or -1 when unlocked or no reliable symbol was detected.
 * band_height is a low-range peak meter of the ultrasonic bins, 0..51. */
int am_take_graph(struct am_receiver *r, uint8_t *band_height);

/* Feed interleaved stereo 16-bit samples. Mono is L == R. Chunk sizes are
 * arbitrary; the receiver keeps its own state across calls. */
void am_feed(struct am_receiver *r, const int16_t *stereo, unsigned frames);

enum am_state {
    AM_LISTENING, /* no preamble found yet */
    AM_SYNC,      /* a preamble locked, frame not yet identified */
    AM_RECEIVING, /* header read; a frame body is coming in */
    AM_DONE,      /* payload ready */
    AM_FAILED,    /* the locked frame did not decode: transient, the receiver
                     returns to AM_LISTENING by itself in the same block and
                     keeps the hint that says why */
};

/* What a listening attempt learned, for the live page (DESIGN-RECEIVE-UI):
 * why a frame did not arrive, or what the next attempt needs. A hint never
 * blocks listening: after a failed attempt the receiver returns to
 * AM_LISTENING by itself, and the hint stays readable for a couple of
 * seconds. */
enum am_hint {
    AM_HINT_NONE,
    AM_HINT_TOO_QUIET,  /* a preamble scored above ~0.30 but under the lock
                           threshold, or the locked frame's symbols are weak */
    AM_HINT_TOO_LOUD,   /* the input clips (at +-32767/-32768) while a signal
                           is present */
    AM_HINT_INCOMPLETE, /* Reed-Solomon or CRC failed after a lock */
    AM_HINT_NOT_RECIPE, /* the header verified but is not format version 1, or
                           the payload is not a TLV recipe (a version 3 share
                           payload arrives without it, unchanged) */
};

struct am_status {
    enum am_state state;
    int level_db;  /* input level, dBFS, -96..0 */
    int progress;  /* 0..1000 while RECEIVING, else 0 or 1000 */
    int profile;   /* AM_PROFILE_*, or -1 before a preamble locked */
    int corrected; /* byte errors the winner's Reed-Solomon decode repaired */
    enum am_hint hint;    /* last hint; AM_HINT_NONE when there is none or it
                             has expired (see hint_age_ms) */
    unsigned hint_age_ms; /* ms since that hint was raised; 0 with no hint */
    int frame_ms;  /* expected frame length once the header is decoded, else
                      0; kept after an attempt so its progress can be drawn */
    int weak_from, weak_to; /* permille of the frame with low symbol
                               confidence, -1 none; kept after a failed
                               attempt, cleared by the next lock */
};

void am_status(const struct am_receiver *r, struct am_status *s);

/* Copy the received payload out (TLV, see am_payload_fields): its length when
 * the state is AM_DONE, else -1. A payload that does not fit `cap` also
 * returns -1. */
int am_payload(const struct am_receiver *r, uint8_t *buf, unsigned cap);

/* Back to AM_LISTENING with a clean slate: drop a received frame, or the
 * hint of the last attempt. A failed attempt has already restarted itself;
 * this is not needed after one. */
void am_restart(struct am_receiver *r);

/* Decoded payload field (SPEC section 4). `str` points into the payload and is
 * not NUL-terminated: use `len`. For the "half" fields (highlight, shadow)
 * `value` is the wire value, twice the setting, so an odd value is a half
 * step. */
struct am_field {
    uint8_t id;
    uint8_t type;  /* 0 int8, 1 int16, 2 string */
    int32_t value; /* int types, or the film/enum index, or a half's wire value */
    const char *str; /* string types, `len` bytes */
    uint8_t len;
};

/* Parse a payload into its known fields: the field count, or -1 when the
 * payload is malformed (unknown payload version, reserved field type, a field
 * past the end, a film or enum index outside its table). Fields with an
 * unassigned id or a different wire type than the table names are skipped. */
int am_payload_fields(const uint8_t *p, unsigned n, struct am_field *out, unsigned cap);

/* Payload versions: the first payload byte. A frame may carry a compact
 * payload (README "Compact payload"); the receiver hands it on expanded, so
 * `am_payload` returns a TLV payload for versions 1 and 2. Version 3
 * (`AM_PAYLOAD_SHARE`) is a share payload: byte 0 = 3, then a recipe share
 * URL's heatshrink stream as-is. The receiver hands it on unchanged and
 * never applies `am_payload_fields` to it (that parses TLV only); the
 * caller expands the stream itself. */
#define AM_PAYLOAD_TLV 0x01
#define AM_PAYLOAD_COMPACT 0x02
#define AM_PAYLOAD_SHARE 0x03

/* A compact payload (version 2) as the TLV payload (version 1) with the same
 * fields: its length, or -1 when it is malformed or does not fit `cap`. */
int am_compact_expand(const uint8_t *in, unsigned len, uint8_t *out, unsigned cap);

/* The compact core (SONG.md "Bits", without padding and CRC): `count` bits
 * of `bytes`, MSB first. Appends its TLV fields at out[*n] and advances *n.
 * Returns the bits read, or -1 when a value is out of range, the bits end
 * early or `out` is full. */
int am_compact_core(const uint8_t *bytes, unsigned count, uint8_t *out, unsigned cap,
                    unsigned *n);

/* Peak level per bar for the live page's waveform, 0..255 over -60..0 dBFS,
 * logged. `stereo` holds `frames` interleaved L/R samples; `bar_count` bars
 * split them evenly, oldest first, and the peak of either channel is used
 * (the camera's microphones are out of phase, never sum them). Fewer bars
 * are written when there are fewer frames than bars. Returns the number of
 * bars written. No state: the caller keeps the history. */
unsigned am_envelope(const int16_t *stereo, unsigned frames, uint8_t *bars, unsigned bar_count);

#endif /* ACOUSTIC_MODEM_H */
