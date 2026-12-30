/* A set of hidden items identified by stable keys, persisted as
 * {"hidden":[key,...]}. Keys never change meaning, whatever the order in
 * which items appear in a picker or are installed. Up to 128 keys. */
#ifndef X70_VISIBILITY_H
#define X70_VISIBILITY_H
#include "fm_json.h"

#define X70_VISIBILITY_MAX_KEYS 128u
#define X70_VISIBILITY_WORDS (X70_VISIBILITY_MAX_KEYS / 32u)
#define X70_VISIBILITY_MAX_KEPT 64u

/* What the stored object says besides the bits. Zero: no stored array. */
struct x70_visibility_stored {
    /* The array was stored, or an item was hidden or shown since. Until then
     * the defaults apply and none is written: another build's may differ. */
    unsigned short listed;
    /* Stored keys this build has no item for, written back as they were. */
    unsigned short kept_count, kept[X70_VISIBILITY_MAX_KEPT];
};

struct x70_visibility {
    /* Every key the set can hold, strictly ascending. Bit n is keys[n].
     * Encoded arrays list keys in this order. */
    const unsigned int *keys;
    unsigned int count;
    /* count bits, rounded up to words; caller-owned storage. */
    unsigned int *hidden;
    struct x70_visibility_stored *stored; /* caller-owned */
    /* Keys hidden when the stored object has no "hidden" array. */
    const unsigned int *defaults;
    unsigned int default_count;
    /* Token workspace for decoding; needs count + X70_VISIBILITY_MAX_KEPT + 3
     * entries at least: object, key, array and every element (known hidden
     * keys plus kept unknowns). */
    jsmntok_t *tokens;
    unsigned int token_count;
    /* Optional: does this build have the key's item? (default: every key) */
    int (*valid)(unsigned int key);
    /* Does the item exist now? Hiding or showing needs it. */
    int (*installed)(unsigned int key);
    /* Last-item guard for decode: a key not hidden that counts as
     * reachable (installed now, or expected to be loaded later). Null:
     * every item may be hidden. */
    int (*reachable)(unsigned int key);
    /* Last-item guard for hiding: number of items currently shown. Null:
     * no guard. */
    unsigned int (*shown)(void);
    /* Rebuild every consumer from the new hidden bits. */
    void (*publish)(void);
};

/* Bit index of a key, or -1. */
int x70_visibility_bit(const struct x70_visibility *, unsigned int key);
/* 1 if hidden; 0 for shown and for keys outside the set. */
int x70_visibility_hidden(const struct x70_visibility *, unsigned int key);
/* Hide or show an installed item and publish. -22 for an unknown or
 * absent key, and for hiding the only item still shown. */
int x70_visibility_set_hidden(const struct x70_visibility *, unsigned int key, int hidden);
/* Parse a settings object, publish, return 1. -22 (nothing changed) for
 * malformed input, repeated keys, more unknown keys than stored keeps, or
 * when every item would be hidden. */
int FM_VisibilityDecode(const struct x70_visibility *, const char *text, int length,
                        FM_JsonReport report);
/* Write {"hidden":[...]}, unknown keys last, or {} while the defaults
 * apply; returns the writer's error. */
int x70_visibility_encode(const struct x70_visibility *, struct x70_json_writer *);
#endif
