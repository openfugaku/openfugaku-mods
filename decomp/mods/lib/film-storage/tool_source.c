/* Stable source identity codes for film editor tools. */
#include <string.h>
#include "fm_film_document.h"

/* These IDs are persisted in film_user and allocated once by canonical slug.
 * Append new identities; never reorder or reuse an ID. They are distinct
 * from both target-native film values and film_sources[] positions. */
struct FM_FilmDocument_toolIdentity { const char *slug; unsigned short id; };
static const struct FM_FilmDocument_toolIdentity tool_source_identities[] = {
    {"provia", 1}, {"velvia", 2}, {"astia", 3}, {"classic-chrome", 4},
    {"pro-neg-hi", 5}, {"pro-neg-std", 6}, {"monochrome", 7}, {"mono-ye", 8},
    {"mono-r", 9}, {"mono-g", 10}, {"sepia", 11}, {"eterna", 12},
    {"classic-neg", 13}, {"bleach-bypass", 14}, {"nostalgic-neg", 15},
    {"reala-ace", 16}, {"neutral", 17}, {"acros", 18}, {"acros-ye", 19},
    {"acros-r", 20}, {"acros-g", 21}, {"leica-x", 22}
};

unsigned short FM_FilmDocument_toolId(const char *identity)
{
    unsigned int i;
    if (!identity || !identity[0]) return 0;
    if (!strcmp(identity, "edited")) return FM_FILM_TOOL_EDITED;
    if (!strncmp(identity, "film_", 5)) {
        unsigned int id = 0, j;
        if (identity[5] < '0' || identity[5] > '9') return 0;
        for (j = 5; identity[j] >= '0' && identity[j] <= '9'; ++j) {
            id = id * 10 + (unsigned int)(identity[j] - '0');
            if (id > FILM_USER_LAST) return 0;
        }
        if (identity[j] || id < FILM_USER_FIRST) return 0;
        return (unsigned short)(FM_FILM_TOOL_SD_CARD | id);
    }
    for (i = 0; i < sizeof tool_source_identities / sizeof tool_source_identities[0]; ++i)
        if (!strcmp(identity, tool_source_identities[i].slug))
            return tool_source_identities[i].id;
    return 0;
}

int FM_FilmDocument_toolName(unsigned short id, char *out, unsigned int capacity)
{
    unsigned int i;
    if (!out || !capacity) return 0;
    if (id == FM_FILM_TOOL_EDITED) {
        if (capacity < sizeof "edited") return 0;
        strcpy(out, "edited");
        return 1;
    }
    if (id & FM_FILM_TOOL_SD_CARD) {
        unsigned int value = id & 0x7fffu;
        if (value < FILM_USER_FIRST || value > FILM_USER_LAST || capacity < 9) return 0;
        out[0] = 'f'; out[1] = 'i'; out[2] = 'l'; out[3] = 'm'; out[4] = '_';
        out[5] = (char)('0' + value / 100);
        out[6] = (char)('0' + (value / 10) % 10);
        out[7] = (char)('0' + value % 10); out[8] = 0;
        return 1;
    }
    for (i = 0; i < sizeof tool_source_identities / sizeof tool_source_identities[0]; ++i) {
        if (id == tool_source_identities[i].id) {
            unsigned int length = (unsigned int)strlen(tool_source_identities[i].slug);
            if (capacity <= length) return 0;
            strcpy(out, tool_source_identities[i].slug);
            return 1;
        }
    }
    return 0;
}
