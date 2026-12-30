#ifndef FM_DEVELOPMENT_H
#define FM_DEVELOPMENT_H

#include <stdbool.h>
#include <stdint.h>

enum FM_AwbPriority {
    FM_AWB_AUTO,
    FM_AWB_WHITE,
    FM_AWB_AMBIENCE,
    FM_AWB_COUNT,
};

/* Requested Auto WB behavior. The camera samples it for each new request.
 * Other white balance modes and flash-specific profiles remain stock. */
int FM_Development_requestedAwbPriority(void);

/* The camera's colour lookup stage: 16 x 16 x 16 nodes, four u16 a node (R, G, B, 0; 12 bits) at index
 * R + 16 G + 256 B, node k of a channel at input k * 273, on gamma-encoded Adobe RGB (lib/cube-lut builds such a
 * table from a .cube file). */
#define FM_DEVELOPMENT_LOOKUP_BYTES 32768u
/* From the next development on, stills and live view use `table` in the lookup stage in place of the camera's own,
 * for every film outside the camera's toning path (ACROS, MONOCHROME, SEPIA stay stock); 0 gives the camera's own
 * back. Live view changes at once once it is running. The table stays the caller's and must stay valid while it is
 * requested. 0 done; -95 when this body has no lookup stage. */
int FM_Development_requestLookupTable(const unsigned short *table);

/* FILM SIMULATION BKT shots developed with whole custom settings. With `on`, frame 1 of
 * each shot develops with the shot's own settings instead of its first bracket film, and
 * frames 2..(count + 1) with the custom settings `later[0..count-1]` (0..N-1: C1..CN) or,
 * for FM_BRACKET_SHOT_SETTINGS, with frame 1's (or omitted on bodies with dynamic frame
 * count). A shot follows the settings current at capture admission (handle allocation /
 * frame 1). Off until set: the stock bracket films. */
enum {
    FM_BRACKET_SHOT_SETTINGS = -1,
    FM_BRACKET_MAX_LATER = 5,
};
struct FM_BracketSettings {
    bool on;
    uint8_t count;
    int8_t later[FM_BRACKET_MAX_LATER];
};
void FM_Development_setBracketSettings(struct FM_BracketSettings settings);

/* Read-only per-shot query for companion services (such as lib/grouped-filenames):
 * returns the total frame count (1..1+FM_BRACKET_MAX_LATER) when `rnum` belongs to an
 * active Custom Settings BKT shot, or 0 otherwise. When non-null, `*shot_id` receives a
 * monotonic per-shot identifier that distinguishes consecutive shots even when stock
 * resets `rnum` back to 1 after queue drain. */
unsigned int FM_Development_bracketShotInfo(uint32_t rnum, uint32_t *shot_id);

#endif
