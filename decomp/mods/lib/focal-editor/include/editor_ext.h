/* The editor's page, model and session, as the resident X-T20 host reaches them: they load with the
 * focal-playback extension (one trusted image at a time), so the host calls through this table. */
#ifndef FM_EDITOR_EXT_H
#define FM_EDITOR_EXT_H

#include "editor_page.h"

struct FM_EditorExt {
    void (*open)(struct FM_EditorPage *page, const struct FM_EditorHost *host, const char *frame_name);
    void (*reopen)(struct FM_EditorPage *page, const char *frame_name, unsigned int turn);
    void (*key)(struct FM_EditorPage *page, enum FM_EditorKey key, int pressed, int repeated);
    void (*root)(struct FM_EditorPage *page, int height);
    unsigned int (*step)(struct FM_EditorPage *page, struct FM_RawDevelop *rd);
    void (*view)(const struct FM_EditorPage *page, struct FM_EditorView *out);
    /* The card refused a save the page had announced. */
    void (*recipeRefused)(struct FM_EditorPage *page);
    /* The editor over live view (editor_live.h). */
    int (*liveStart)(struct FM_EditorModel *m);
    int (*liveEnd)(struct FM_EditorModel *m, int keep);
    void (*leave)(struct FM_EditorPage *page, int shoot);
    /* FM_EditorHost's, for the host to pass on to open. */
    int (*wbKelvin)(unsigned int wb_key, uint8_t *kelvin, int8_t *shift_r, int8_t *shift_b);
    enum FM_EditorPick (*pickWb)(const uint8_t rgb[3], const struct FM_RawDevelopParams *now,
                                 uint8_t *kelvin, int8_t *shift_r, int8_t *shift_b);
    int (*sample)(unsigned int x, unsigned int y, uint8_t rgb[3]);
    /* The drawers' theme; the page draws nothing before it has one. */
    int (*setTheme)(const struct Focal_Theme *theme);
    /* Over live view: the strip of recent photos. `card` is shared storage, `memory` as for FM_EditorPage_photos. */
    int (*photos)(struct FM_EditorPage *page, const struct FM_EditorPhotosMemory *memory);
    int (*photosIdle)(struct FM_EditorPhotos *photos);
    void (*look)(struct FM_EditorPage *page, struct FM_EditorRecipe *out);
};

extern const struct FM_EditorExt FM_EditorExt_table;

int FM_EditorWb_kelvin(unsigned int wb_key, uint8_t *kelvin, int8_t *shift_r, int8_t *shift_b);
enum FM_EditorPick FM_EditorWb_pick(const uint8_t rgb[3], const struct FM_RawDevelopParams *now,
                                    uint8_t *kelvin, int8_t *shift_r, int8_t *shift_b);

#endif
