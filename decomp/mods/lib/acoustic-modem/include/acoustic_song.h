/* Song mode of the recipe-by-sound link: a recipe carried by the lead melody
 * of an audible tune (SONG.md). The receiver tracks the lead's pitch on a
 * 12 kHz decimation of the 48 kHz capture, recognises one of four styles by
 * its opening motif, then reads one note per slot of the style's rhythm:
 * each note is one of four candidates, two bits.
 *
 * Like the modem it allocates nothing, holds no firmware address, uses only
 * memset/memcpy from libc and scalar float. The caller provides
 * as_receiver_size() bytes of 8-byte aligned storage. */
#ifndef ACOUSTIC_SONG_H
#define ACOUSTIC_SONG_H

#include <stdint.h>

#define AS_STYLE_CHROME 0
#define AS_STYLE_NEGATIVE 1
#define AS_STYLE_MONO 2
#define AS_STYLE_SLIDE 3
#define AS_STYLE_COUNT 4

/* Motif (7) + data notes (at most 104) + cadence (2). */
#define AS_MAX_NOTES 116
#define AS_MAX_PAYLOAD 96

struct as_receiver;

unsigned as_receiver_size(void);
void as_init(struct as_receiver *r);
/* Interleaved stereo 16-bit at 48 kHz, any chunk size. */
void as_feed(struct as_receiver *r, const int16_t *stereo, unsigned frames);
/* Back to listening; drops a received or failed song. */
void as_restart(struct as_receiver *r);

enum as_state {
    AS_LISTENING, /* no motif yet */
    AS_SONG,      /* a motif locked; notes are coming in */
    AS_DONE,      /* the cadence has played out and the payload is ready */
    AS_FAILED,    /* the song did not decode; as_restart to listen again */
};

enum as_failure {
    AS_FAIL_NONE,
    AS_FAIL_LOST,       /* the melody stopped before the data ended */
    AS_FAIL_CHECK,      /* the CRC did not match */
    AS_FAIL_NOT_RECIPE, /* the CRC matched but a field is out of range */
};

struct as_status {
    enum as_state state;
    enum as_failure failure;
    int style;           /* AS_STYLE_*, -1 while listening */
    unsigned notes;      /* notes heard so far (as_note 0..notes-1) */
    unsigned data_notes; /* data notes of this song, 0 until known */
    unsigned data_heard; /* data notes read so far */
    unsigned ready;      /* the payload checked out (the cadence may still play) */
    unsigned song_ms;    /* ms since the motif's first note, while locked */
    unsigned level;      /* the lead's level, 0..255 over -60..0 dBFS */
};
void as_status(const struct as_receiver *r, struct as_status *out);

/* One heard note, for the staff. `pos` is the staff step above E4 (the bottom
 * line is 0, the top line 8), already shifted down an octave when the style
 * reads at 8va. `e` is its onset in eighths from the motif's first note,
 * `dur` its length in eighths (1, 2 or 6). `role` 0 motif, 1 data, 2 cadence. */
struct as_note {
    int8_t pos;
    uint8_t dur;
    uint8_t role;
    uint16_t e;
};
int as_note(const struct as_receiver *r, unsigned index, struct as_note *out);

/* A style's notation and timing, for the page. */
struct as_style_info {
    const char *name;     /* "CHROME" ... */
    unsigned eighth_ms;   /* straight eighth */
    unsigned swing_permille; /* delay of the off-beat eighth, of an eighth */
    unsigned ottava;      /* 1: drawn an octave lower under "8va" */
    int flats;            /* key signature: >0 sharps, <0 flats (count) */
    int8_t key_pos[2];    /* staff steps of the signature's accidentals */
};
const struct as_style_info *as_style(int style);
/* Onset of eighth `e` in ms from the motif's first note (with swing). */
unsigned as_eighth_ms(int style, unsigned e);

/* The received recipe as a recipe-by-sound TLV payload (SPEC 4), its length,
 * or -1 before the song checked out or when it does not fit. */
int as_payload(const struct as_receiver *r, uint8_t *out, unsigned capacity);

/* ---- shared with the encoder's tests (SONG.md) ---- */
/* Candidates for the next note: four scale degrees, ascending. */
void as_candidates(int style, int prev, unsigned slot, unsigned bar, uint8_t out[4]);
/* Total data bits once the head is known: 0 while `count` bits do not tell. */
unsigned as_total_bits(const uint8_t *bits, unsigned count);

#endif
