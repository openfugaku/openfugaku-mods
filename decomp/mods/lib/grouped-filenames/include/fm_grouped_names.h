/* Strict DCF-compliant 10-aligned grouped still filename math and path formatting (pure).
 *
 * Prefix (4 chars, strict DCF, skips 'F' so normal DSCF / _DSF never collide):
 *   LETTERS = "ABCDEGHIJKLMNOPQRSTUVWXYZ" (25 letters)
 *   letter  = LETTERS[(folder_num - 100) % 25]
 *   sRGB      -> "DSC<letter>" (e.g. 100_FUJI -> DSCA, 107_1222 -> DSCI)
 *   Adobe RGB -> "_DS<letter>" (e.g. 100_FUJI -> _DSA, 107_1222 -> _DSI)
 *
 * 10-aligned DCF block supporting slots 0..9 (up to 10 frames per stack):
 *   Frame 1 (.RAF + .JPG): <PREFIX><base_num>      (base_num % 10 == 0, >= 0010, <= 9990)
 *   Frame 2..N (.JPG):     <PREFIX><base_num + k>  (k = 1..9, up to 9999)
 *
 * End-of-folder safety:
 *   Never rolls over to folder + 1 manually (which could collide with an existing folder
 *   after SELECT FOLDER). When a 10-number block does not fit in the current folder (last 9
 *   numbers of the folder), allocation returns 0 and leaves stock filenames untouched so
 *   stock opens the next folder safely; grouping resumes automatically in the new folder.
 *
 * DATE FOLDERS compatible:
 *   - Preserves the 5-character DCF folder suffix verbatim (e.g. "_MMDD", "_FUJI", or any
 *     SELECT FOLDER name) and never overwrites stock's SELECT FOLDER setting RAM.
 *   - Tracks (drive, folder, suffix5) in the monotonic cursor so day changes or card/folder
 *     switches reset the guard cleanly.
 *   - Non-standard paths or folder numbers outside 100..999 return 0 and leave `path`
 *     completely untouched (clean pass-through). */
#ifndef FM_GROUPED_NAMES_H
#define FM_GROUPED_NAMES_H

#include <stdbool.h>
#include <stdint.h>

enum {
    FM_GROUPED_NAME_PATH_MAX = 48,
    FM_GROUPED_NAME_MAX_SLOTS = 10, /* slots 0..9 (base + up to 9 extra frames) */
};

struct FM_GroupedNameBlock {
    uint16_t folder;
    uint16_t base_file;
    uint16_t end_file;
    uint8_t is_adobe;
    uint8_t drive;
    char suffix5[5];
    char dir[24]; /* e.g. "A:\DCIM\107_1222\" (17 chars + NUL) */
};

struct FM_GroupedNameCursor {
    uint16_t last_folder;
    uint16_t last_end_file;
    uint8_t last_drive;
    char last_suffix5[5];
};

static inline int FM_GroupedName_parseDec(const char *s, unsigned int count, uint32_t *out)
{
    uint32_t v = 0u;
    for (unsigned int i = 0u; i < count; ++i) {
        char c = s[i];
        if (c < '0' || c > '9')
            return 0;
        v = v * 10u + (uint32_t)(c - '0');
    }
    *out = v;
    return 1;
}

static inline void FM_GroupedName_writeDec(char *dst, unsigned int count, uint32_t v)
{
    for (unsigned int i = count; i > 0u; --i) {
        dst[i - 1u] = (char)('0' + (v % 10u));
        v /= 10u;
    }
}

static inline char FM_GroupedName_prefixLetter(uint32_t folder_num)
{
    static const char letters[] = "ABCDEGHIJKLMNOPQRSTUVWXYZ";
    if (folder_num < 100u || folder_num > 999u)
        return 'A';
    return letters[(folder_num - 100u) % 25u];
}

static inline int FM_GroupedName_validSuffix5(const char *s)
{
    int all_digits = 1;
    for (unsigned int i = 0u; i < 5u; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x21u || c > 0x7eu || c == '\\' || c == '/' || c == ':')
            return 0;
        if (c < '0' || c > '9')
            all_digits = 0;
    }
    /* Reject 8-digit non-DCF directory names such as YYYYMMDD (e.g. 20261222). */
    return !all_digits;
}

/* Align `file` to a 10-aligned DCF base strictly within `folder` (no manual folder + 1
 * rollover). Returns 0 when the aligned block would exceed the folder's upper 10-aligned
 * bound (x990 for Fujifilm's thousand-banded folders, or 9990 for unbanded folders),
 * letting stock keep its own filenames and safely advance the folder itself.
 *
 * Empty-folder `##0#` rule: Fujifilm starts banded folders 101..109 (folder%10 != 0) at X001.
 * When stock's allocator returns X001, no file >= X001 exists on disk, so X000 is valid DCF
 * (>= 0001) and guaranteed free; if X001 exists, stock returns X002+ which rounds up to X010.
 * Folder 100/110/... (folder%10 == 0) cannot use 0000 in DCF and starts at 0010. */
static inline int FM_GroupedName_alignInFolder(uint32_t folder, uint32_t file,
                                               int banded, uint32_t *base_out)
{
    if (folder < 100u || folder > 999u || !base_out)
        return 0;

    uint32_t band_base = (folder % 10u) * 1000u;
    uint32_t base;
    if (banded && band_base >= 1000u && file == band_base + 1u) {
        base = band_base;
    } else if (file == 0u) {
        base = 10u;
    } else {
        base = ((file + 9u) / 10u) * 10u;
    }
    uint32_t max_base = banded ? (band_base + 990u) : 9990u;

    if (base == 0u)
        base = 10u;
    if (base > max_base || base > 9990u)
        return 0;

    *base_out = base;
    return 1;
}

/* Formats strict 8.3 DCF path "<drive>:\DCIM\<NNN><suffix5>\<PREFIX><NNNN>" for slot k (0..9). */
static inline int FM_GroupedName_formatSlot(char *dst, uint32_t dst_cap,
                                            const struct FM_GroupedNameBlock *blk,
                                            int32_t drive, unsigned int slot_k)
{
    if (!dst || !blk || slot_k >= FM_GROUPED_NAME_MAX_SLOTS)
        return 0;
    if (blk->folder < 100u || blk->folder > 999u)
        return 0;
    uint32_t file_num = (uint32_t)blk->base_file + slot_k;
    if (file_num < 1u || file_num > 9999u)
        return 0;

    unsigned int dir_len = 0u;
    while (dir_len < sizeof(blk->dir) - 1u && blk->dir[dir_len] != '\0')
        ++dir_len;
    if (dir_len != 17u || dir_len + 8u + 1u > dst_cap)
        return 0;

    for (unsigned int i = 0u; i < dir_len; ++i)
        dst[i] = blk->dir[i];
    if (drive == 'A' || drive == 'B')
        dst[0] = (char)drive;
    FM_GroupedName_writeDec(dst + 8u, 3u, blk->folder);
    for (unsigned int i = 0u; i < 5u; ++i)
        dst[11u + i] = blk->suffix5[i];

    char letter = FM_GroupedName_prefixLetter(blk->folder);
    if (blk->is_adobe) {
        dst[dir_len + 0u] = '_';
        dst[dir_len + 1u] = 'D';
        dst[dir_len + 2u] = 'S';
        dst[dir_len + 3u] = letter;
    } else {
        dst[dir_len + 0u] = 'D';
        dst[dir_len + 1u] = 'S';
        dst[dir_len + 2u] = 'C';
        dst[dir_len + 3u] = letter;
    }
    FM_GroupedName_writeDec(dst + dir_len + 4u, 4u, file_num);
    dst[dir_len + 8u] = '\0';
    return 1;
}

/* Allocates a 10-aligned DCF block strictly inside the current folder from Frame 1's stock
 * DCF path ("A:\DCIM\NNNYYYYY\PPPPNNNN") and rewrites `path` in place to slot 0.
 * Returns 0 (leaving `path` and `cursor` completely untouched) on any non-DCF path, folder
 * outside 100..999, or end-of-folder block that would require rolling to folder + 1. */
static inline int FM_GroupedName_allocBlock(char *path, uint32_t path_cap,
                                            uint32_t total_frames,
                                            struct FM_GroupedNameCursor *cursor,
                                            struct FM_GroupedNameBlock *out)
{
    if (!path || !out || path_cap < 26u)
        return 0;
    if (total_frames < 1u)
        total_frames = 1u;
    if (total_frames > FM_GROUPED_NAME_MAX_SLOTS)
        total_frames = FM_GROUPED_NAME_MAX_SLOTS;

    unsigned int len = 0u;
    int last_slash = -1;
    while (len < path_cap - 1u && path[len] != '\0') {
        if (path[len] == '\\')
            last_slash = (int)len;
        ++len;
    }
    /* Strict DCF path: "<drive>:\DCIM\<NNN><5-char suffix>\<4-char prefix><4-digit num>" (25 chars). */
    if (last_slash != 16 || len != 25u)
        return 0;
    if (path[1] != ':' || path[2] != '\\' ||
        path[3] != 'D' || path[4] != 'C' || path[5] != 'I' || path[6] != 'M' || path[7] != '\\')
        return 0;
    if (!FM_GroupedName_validSuffix5(path + 11u))
        return 0;

    unsigned int dir_len = 17u;
    uint32_t folder = 0u, orig_file = 0u;
    if (!FM_GroupedName_parseDec(path + 8u, 3u, &folder) ||
        !FM_GroupedName_parseDec(path + dir_len + 4u, 4u, &orig_file))
        return 0;
    if (folder < 100u || folder > 999u || orig_file > 9999u)
        return 0;

    int banded = ((orig_file / 1000u) == (folder % 10u));
    uint32_t base = 0u;
    if (!FM_GroupedName_alignInFolder(folder, orig_file, banded, &base))
        return 0;

    /* Monotonic guard: prevents collisions on back-to-back shots in the same (drive, folder, suffix5),
     * while resetting cleanly when DATE FOLDERS changes day suffix (e.g. _1221 -> _1222) or card/folder changes. */
    if (cursor) {
        int same_suffix = 1;
        for (unsigned int i = 0u; i < 5u; ++i) {
            if (cursor->last_suffix5[i] != path[11u + i]) {
                same_suffix = 0;
                break;
            }
        }
        if (cursor->last_folder >= 100u &&
            cursor->last_drive == (uint8_t)path[0] &&
            same_suffix &&
            folder == cursor->last_folder &&
            base <= cursor->last_end_file) {
            if (!FM_GroupedName_alignInFolder(folder, (uint32_t)cursor->last_end_file + 1u, banded, &base))
                return 0;
        }
        cursor->last_folder = (uint16_t)folder;
        cursor->last_end_file = (uint16_t)(base + (total_frames - 1u));
        cursor->last_drive = (uint8_t)path[0];
        for (unsigned int i = 0u; i < 5u; ++i)
            cursor->last_suffix5[i] = path[11u + i];
    }

    out->folder = (uint16_t)folder;
    out->base_file = (uint16_t)base;
    out->end_file = (uint16_t)(base + (total_frames - 1u));
    out->is_adobe = (uint8_t)(path[dir_len] == '_');
    out->drive = (uint8_t)path[0];
    for (unsigned int i = 0u; i < 5u; ++i)
        out->suffix5[i] = path[11u + i];
    for (unsigned int i = 0u; i < dir_len; ++i)
        out->dir[i] = path[i];
    out->dir[dir_len] = '\0';

    return FM_GroupedName_formatSlot(path, path_cap, out, (int32_t)out->drive, 0u);
}

#endif
