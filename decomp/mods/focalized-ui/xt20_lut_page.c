/* The user-opened LUT picker, INFO/EDIT pages, and I.Q. notice. */
#include "xt20_lut_ui.h"

#include "Confirmation.h"
#include "Checkmark.h"
#include "KeyActionRow.h"
#include "TitleBar.h"
#include "VectorIcon.h"
#include "focal_components.h"
#include "focal_control.h"
#include "focal_layer_gl.h"
#include "fm_focal_host.h"
#include "focal_ui.h"
#include "lut_catalog.h"
#include "fm_lut_engine.h"
#include "fm_lut_convert.h"
#include "x70_glyphs.h"
#include "xpp/iq_provider.h"
#include "xpp/live_picker.h"
#include "xpp/tap_navigation.h"
#include "input_profile.h"
#include "xpp_focal_menu.h"
#include "xpp_menu_entries.h"
#include "fm_hook.h"

#include <string.h>

extern void Focalized_MenuStack_requestBack(void);
extern void FM_XppFocal_menuInvalidate(void);
extern void xpp_focal_input_sound(void);

enum {
    LUT_LEVEL_TOP = 65,
    LUT_LEVEL_ROWS = 7,
    LUT_ROW_HEIGHT = 50,
    LUT_COLUMN_LEFT = 607,
    LUT_COLUMN_WIDTH = 101,
    LUT_TRACK_LEFT = 595,
    LUT_TRACK_WIDTH = 12,
    LUT_CARD_LEFT = 213,
    LUT_CARD_TOP = 214,
    LUT_CARD_WIDTH = LUT_TRACK_LEFT - LUT_CARD_LEFT,
    LUT_CARD_HEADER = 44,
    LUT_ROWS_TOP = 70,
    LUT_ROW_PITCH = 52,
    LUT_INFO_INPUT = 2,
    LUT_INFO_OPACITY = 4,
    LUT_INFO_PREVIEW = 5,
    LUT_INFO_STILL_PRECISION = 6,
    LUT_INFO_ROWS = 7,
    LUT_INPUT_ROWS = 4,
    LUT_PANEL_LEFT = 100,
    LUT_OPACITY_STEP = 5,
    LUT_DIAL_ICON = 26,
    LUT_DIAL_GAP = 8,
};

enum lut_screen_mode {
    LUT_MODE_LEVEL, LUT_MODE_INFO, LUT_MODE_INPUT, LUT_MODE_CONFIRM, LUT_MODE_CONVERT, LUT_MODE_ERROR,
    LUT_MODE_OPACITY,
};

struct lut_state {
    unsigned char watching_conversion;
};

/* What tests read: the open screen, its mode and focus, and the notice. */
struct Focalized_xt20LutProbe {
    unsigned int open, mode, focus, count, held, info_row, input_row, awaiting;
    unsigned int serial, notice, base;
    char name[LUT_NAME_BYTES], short_name[LUT_SHORT_BYTES];
    char description[LUT_DESCRIPTION_BYTES];
};
struct Focalized_xt20LutProbe Focalized_xt20LutProbe = {.held = 0xffffffffu};

static unsigned char screen_mode;
static int level_focus, info_row, input_row;
static unsigned int focus_serial = 1;
static unsigned char preview_awaiting, preview_waiting;
static unsigned int notice_serial = 1;
static unsigned char input_for_conversion, editing_row;
static unsigned char opacity_before = 100, opacity_draft = 100;
static unsigned int conversion_percent, conversion_generation;
static char conversion_path[LUT_PATH_BYTES];
static const char *conversion_error;


static const char *const profile_names[] = {"UNDECLARED", "F-LOG", "LOG C3", "REC.709"};
static const char *const profile_tags[] = {"?", "F-LOG", "LOG C3", "REC.709"};

static void append_uint(char *out, unsigned int capacity, unsigned int value);
__attribute__((target("general-regs-only"))) static void publish_probe(void);

static const char *group_label(const char *group)
{
    return group && group[0] ? group : "MY LUTS";
}

static unsigned int lut_count(void)
{
    return lut_catalog_count();
}

static const struct lut_entry *entry_at(int index)
{
    if (index < 0 || (unsigned int)index >= lut_count()) return 0;
    return lut_catalog_entry((unsigned int)index);
}

static int held_index(void)
{
    return lut_catalog_find(lut_engine_held());
}

static int usable(int index)
{
    const struct lut_entry *entry = entry_at(index);
    return entry && entry->status == LUT_READY;
}

static int entry_profile(const struct lut_entry *entry)
{
    return entry ? (int)entry->input : 0;
}

/* ---- Model ------------------------------------------------------------- */

static int entry_is_new_group(int index)
{
    const struct lut_entry *entry = entry_at(index);
    const struct lut_entry *previous = entry_at(index - 1);
    return entry && (!previous || strcmp(entry->group, previous->group));
}

static int preview_result(void)
{
    const struct lut_entry *entry = entry_at(level_focus);
    int result = entry && entry->status == LUT_READY ?
        lut_engine_preview(entry->path) : -1;
    if (result < 0) lut_engine_preview_end();
    return result;
}

static void preview_focus(void)
{
    preview_awaiting = preview_result() == 0;
}

static void focus_to(int index)
{
    const int count = (int)lut_count();
    if (!count) return;
    if (index < 0) index = 0;
    if (index >= count) index = count - 1;
    if (index == level_focus) return;
    level_focus = index;
    ++focus_serial;
    preview_focus();
}

__attribute__((unused)) static void focus_group(int delta)
{
    const int count = (int)lut_count();
    int index = level_focus;
    if (!count) return;
    if (delta < 0) {
        while (index > 0) {
            --index;
            if (entry_is_new_group(index)) break;
        }
    } else {
        index = level_focus + 1;
        while (index < count && !entry_is_new_group(index)) ++index;
        if (index >= count) return;
    }
    focus_to(index);
}

static void leave_preview_for_held(void)
{
    const int held = held_index();
    lut_engine_preview_end();
    preview_awaiting = 0;
    if (held >= 0 && usable(held)) {
        const struct lut_entry *entry = entry_at(held);
        if (entry && lut_engine_preview(entry->path) == 0) preview_awaiting = 1;
    }
}

__attribute__((target("general-regs-only")))
static void dismiss_screen(int return_to_strip)
{
    if (!Focalized_xt20LutLevelVisible) return;
    Focalized_xt20LutLevelVisible = 0;
    preview_waiting = 0;
    if (screen_mode == LUT_MODE_CONVERT)
        FM_LutConvert_cancel();
    if (return_to_strip)
        leave_preview_for_held();
    else {
        preview_awaiting = 0;
        lut_engine_preview_end();
    }
    publish_probe();
    /* A half-press leaves the picker. Only a return to the strip needs
     * focus reveal, which can run the floating-point scroll code. */
    if (return_to_strip) Focal_focus(0, 0);
    Focal_invalidateCurrent();
}

static void close_screen(void) { dismiss_screen(1); }

__attribute__((used, target("general-regs-only")))
static void cancel_screen(void)
{
    if (Focalized_xt20LutLevelVisible) dismiss_screen(0);
    else lut_engine_preview_end();
    FM_LutEngine_previewStock(0);
}

FM_ALIGNED_CALLBACK(Focalized_xt20LutCancelEntry, cancel_screen);

/* The shutter's half-press keeps the focused LUT, as OK does, and then leaves
 * by the caller's own exit. An opacity being edited is kept with it. A LUT
 * that still needs a conversion or an input profile is not set. */
__attribute__((used, target("general-regs-only")))
static void keep_focus(void)
{
    const struct lut_entry *entry = Focalized_xt20LutLevelVisible ? entry_at(level_focus) : 0;
    if (!entry || entry->status != LUT_READY) return;
    if (screen_mode == LUT_MODE_OPACITY)
        (void)FM_LutEngine_setOpacity(entry->path, opacity_draft);
    (void)lut_engine_apply(entry->path);
}

FM_ALIGNED_CALLBACK(Focalized_xt20LutKeepEntry, keep_focus);

static void preview_choice(void)
{
    if (Focalized_xt20LutLevelVisible) return;
    const struct lut_entry *entry = entry_at(held_index());
    if (entry && entry->status == LUT_READY)
        (void)lut_engine_preview(entry->path);
    else
        lut_engine_preview_end();
}

static void apply_focus(void)
{
    const struct lut_entry *entry = entry_at(level_focus);
    if (!entry) return;
    if (entry->status == LUT_INPUT_NEEDED) {
        input_for_conversion = 1;
        editing_row = LUT_INFO_INPUT;
        input_row = LUT_INPUT_FLOG;
        screen_mode = LUT_MODE_INPUT;
        ++focus_serial;
        return;
    }
    if (entry->status == LUT_NOT_PREPARED) {
        screen_mode = LUT_MODE_CONFIRM;
        ++focus_serial;
        return;
    }
    if (entry->status != LUT_READY) return;
    if (lut_engine_apply(entry->path) != 0) return;
    Focalized_xt20LutLevelVisible = 0;
    preview_awaiting = 0;
    preview_waiting = 0;
    publish_probe();
    lut_engine_preview_end();
    Focal_focus(0, 0);
    (void)Focalized_xt20ImageQualityRestorePreview();
    FM_XppFocal_menuInvalidate();
    if (Focalized_xt20NativeFn()) FM_XppFocal_closeFnPicker();
    else Focalized_MenuStack_requestBack();
}

/* DISP/BACK on the list keeps the focused LUT and returns to the live view,
 * as it keeps the focused film on the film strip. A LUT that still needs a
 * conversion or an input profile is not set: the list just closes. */
static void back_to_live(void)
{
    const struct lut_entry *entry = entry_at(level_focus);
    if (entry && entry->status == LUT_READY) {
        apply_focus();
        if (!Focalized_xt20LutLevelVisible) return;
    }
    close_screen();
    if (Focalized_xt20NativeFn()) FM_XppFocal_closeFnPicker();
    else Focalized_MenuStack_requestBack();
}

static void open_screen(void)
{
    const int held = held_index();
    Focalized_xt20LutLevelVisible = 1;
    screen_mode = LUT_MODE_LEVEL;
    level_focus = held >= 0 ? held : 0;
    if (level_focus >= (int)lut_count()) level_focus = 0;
    info_row = LUT_INFO_INPUT;
    input_for_conversion = 0;
    ++focus_serial;
    Focal_focus(0, 0);
    preview_focus();
    FM_FocalHost_redraw();
}

/* ---- Texts ------------------------------------------------------------- */

/* ---- Drawing helpers --------------------------------------------------- */

static void fill(Clay_ElementId id, float x, float y, float width, float height,
                 Clay_Color color)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .backgroundColor = color,
    }) {}
}

static void text_at(Clay_ElementId id, const char *text, unsigned int size,
                    uint16_t font, Clay_Color color, unsigned int tracking,
                    int wrap, float x, float y, float width, float height)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
    }) {
        CLAY_TEXT(Focal_text(text, (unsigned int)strlen(text)), CLAY_TEXT_CONFIG({
            .fontId = font, .fontSize = size, .textColor = color,
            .letterSpacing = tracking,
            .wrapMode = wrap ? CLAY_TEXT_WRAP_WORDS : CLAY_TEXT_WRAP_NONE,
        }));
    }
}

static void append_uint(char *out, unsigned int capacity, unsigned int value)
{
    char digits[8];
    unsigned int used = 0;
    do { digits[used++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (used) {
        const unsigned int length = (unsigned int)strlen(out);
        if (length + 1u >= capacity) return;
        out[length] = digits[--used];
        out[length + 1u] = 0;
    }
}

static void level_title(void)
{
    const unsigned int count = lut_count();
    FOCAL_TITLE_BAR(.title = {.utf8 = "FILM SIMULATION"},
        .page = (unsigned char)(count && level_focus > 0 ? level_focus : 0),
        .pages = (unsigned char)(count > 255 ? 255 : count),
        .appearance = FOCAL_TITLE_APPEARANCE_LIVE);
}

static void preparing_pill(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_ID("preparing"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                   .padding = {8, 8, 4, 4}},
        .backgroundColor = theme->picker.strip_background,
        .cornerRadius = CLAY_CORNER_RADIUS(10),
    }) {
        CLAY_TEXT(CLAY_STRING("PREPARING"), CLAY_TEXT_CONFIG({
            .fontSize = 14, .textColor = theme->text, .letterSpacing = 1,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
}

/* The rear command dial changes the focused LUT's opacity: the bar sits
 * between the two dial directions, and a direction at its limit fades. */
static void dial_icon(Clay_ElementId id, unsigned int icon, int enabled, Clay_Color ink)
{
    if (!enabled) ink.a = 70;
    CLAY(id, {.layout = {.sizing = {CLAY_SIZING_FIXED(LUT_DIAL_ICON), CLAY_SIZING_FIXED(LUT_DIAL_ICON)}}}) {
        FOCAL_VECTOR_ICON(.id = icon, .width = LUT_DIAL_ICON, .height = LUT_DIAL_ICON, .color = ink);
    }
}

static void card_opacity(unsigned int opacity, Clay_Color ink)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_PickerStyle *picker = &theme->picker;
    const float bar = (float)(LUT_CARD_WIDTH - 24 - 2 * (LUT_DIAL_ICON + LUT_DIAL_GAP));
    char percent[8];
    percent[0] = 0;
    append_uint(percent, sizeof percent, opacity);
    Focalized_xt20LutAppendText(percent, sizeof percent, "%");
    CLAY(FOCAL_ID("card-opacity"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        CLAY_TEXT(CLAY_STRING("OPACITY"), CLAY_TEXT_CONFIG({.fontSize = 18, .textColor = ink,
            .letterSpacing = 1, .wrapMode = CLAY_TEXT_WRAP_NONE}));
        CLAY(FOCAL_ID("card-opacity-space"),
             {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
        CLAY_TEXT(Focal_text(percent, (unsigned int)strlen(percent)), CLAY_TEXT_CONFIG({
            .fontId = picker->name_font, .fontSize = 24, .textColor = ink,
            .wrapMode = CLAY_TEXT_WRAP_NONE}));
    }
    CLAY(FOCAL_ID("card-opacity-dial"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .childGap = LUT_DIAL_GAP, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        dial_icon(FOCAL_ID("card-dial-less"), X70_ICON_DIAL_LEFT, opacity > FM_LUT_OPACITY_MIN, ink);
        CLAY(FOCAL_ID("card-opacity-track"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(bar), CLAY_SIZING_FIXED(8)}},
            .backgroundColor = picker->track_background,
        }) {
            CLAY(FOCAL_ID("card-opacity-fill"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(bar * (float)opacity / 100.0f),
                                      CLAY_SIZING_FIXED(8)}},
                .backgroundColor = theme->accent_red,
            }) {}
        }
        dial_icon(FOCAL_ID("card-dial-more"), X70_ICON_DIAL_RIGHT, opacity < 100, ink);
    }
}

static void level_card(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_PickerStyle *picker = &theme->picker;
    const struct lut_entry *entry = entry_at(level_focus);
    const int count = (int)lut_count();
    const Clay_Color ink = {20, 20, 20, 255};
    const int loading = lut_catalog_state() == LUT_CATALOG_LOADING;
    CLAY(FOCAL_ID("card"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(LUT_CARD_WIDTH), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {LUT_CARD_LEFT, LUT_CARD_TOP}},
    }) {
        CLAY(FOCAL_ID("card-header"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(LUT_CARD_HEADER)},
                       .padding = {.left = picker->name_padding_x, .right = 3},
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = picker->name_background,
        }) {
            CLAY_TEXT(CLAY_STRING("LUT"), CLAY_TEXT_CONFIG({
                .fontId = picker->name_font, .fontSize = picker->name_size,
                .textColor = picker->name_text, .wrapMode = CLAY_TEXT_WRAP_NONE}));
            CLAY(FOCAL_ID("header-space"),
                 {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
            CLAY(FOCAL_ID("badge"),
                 {.layout = {.sizing = {CLAY_SIZING_FIXED(42), CLAY_SIZING_FIXED(42)}}}) {
                FOCAL_VECTOR_ICON(.id = XT20_LUT_BADGE_ID, .width = 42, .height = 42,
                                  .color = picker->name_text);
            }
            CLAY(FOCAL_ID("card-back"),
                 {.layout = {.sizing = {CLAY_SIZING_FIXED(18), CLAY_SIZING_GROW(0)},
                             .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                .y = CLAY_ALIGN_Y_CENTER}}}) {
                FOCAL_VECTOR_ICON(.id = X70_ICON_CARET_LEFT, .width = 12, .height = 17,
                                  .color = picker->name_text);
            }
        }
        CLAY(FOCAL_ID("card-body"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {12, 12, 8, 8}, .layoutDirection = CLAY_TOP_TO_BOTTOM,
                       .childGap = 7},
            .backgroundColor = {255, 255, 255, 185},
        }) {
            if (entry && !loading) {
                const char *line;
                char meta[64];
                CLAY_TEXT(Focal_text(entry->name, (unsigned int)strlen(entry->name)),
                    CLAY_TEXT_CONFIG({.fontId = picker->name_font, .fontSize = 25,
                        .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_WORDS}));
                line = entry->status == LUT_READY ? entry->description :
                    entry->status == LUT_NOT_PREPARED ? "Conversion required." :
                    entry->status == LUT_INPUT_NEEDED ? "Choose the input profile." :
                    entry->status == LUT_BROKEN_1D ? "1D LUT - not supported" :
                    entry->status == LUT_BROKEN_SIZE ? "3D LUT too large" :
                    "Unreadable LUT";
                CLAY_TEXT(Focal_text(line, (unsigned int)strlen(line)),
                    CLAY_TEXT_CONFIG({.fontSize = 21, .textColor = ink,
                        .letterSpacing = 1, .wrapMode = CLAY_TEXT_WRAP_WORDS}));
                meta[0] = 0;
                Focalized_xt20LutAppendText(meta, sizeof meta, group_label(entry->group));
                Focalized_xt20LutAppendText(meta, sizeof meta, " \302\267 IN ");
                Focalized_xt20LutAppendText(meta, sizeof meta, profile_tags[entry_profile(entry)]);
                Focalized_xt20LutAppendText(meta, sizeof meta, " \302\267 DR");
                Focalized_xt20LutAppendText(meta, sizeof meta, FM_LutEngine_entryBase(entry) == 400 ? "400" : "100");
                CLAY_TEXT(Focal_text(meta, (unsigned int)strlen(meta)),
                    CLAY_TEXT_CONFIG({.fontSize = 16, .textColor = ink,
                        .letterSpacing = 1, .wrapMode = CLAY_TEXT_WRAP_NONE}));
                if (entry->status == LUT_READY)
                    card_opacity(FM_LutEngine_opacityForPath(entry->path), ink);
                if (preview_awaiting) preparing_pill();
            } else {
                const char *line = loading ? Focalized_xt20LutLoadingText :
                    !count ? Focalized_xt20LutCopyHint : Focalized_xt20LutChooseHint;
                CLAY_TEXT(Focal_text(line, (unsigned int)strlen(line)),
                    CLAY_TEXT_CONFIG({.fontSize = 21, .textColor = ink,
                        .letterSpacing = 1, .wrapMode = CLAY_TEXT_WRAP_WORDS}));
            }
        }
    }
}

static void level_column(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_PickerStyle *picker = &theme->picker;
    const int count = (int)lut_count();
    const int half = LUT_LEVEL_ROWS / 2;
    const int first = level_focus > half ? level_focus - half : 0;
    const int end = level_focus + half + 1 < count ? level_focus + half + 1 : count;
    const int held = held_index();
    const int center = LUT_LEVEL_TOP + half * LUT_ROW_HEIGHT;
    if (!count) return;
    fill(FOCAL_ID("track"), LUT_TRACK_LEFT, LUT_LEVEL_TOP, LUT_TRACK_WIDTH,
         LUT_LEVEL_ROWS * LUT_ROW_HEIGHT, picker->track_background);
    /* The names sit on the film strip's translucent well, as ACROS and the
     * other films do, so they stay readable over a bright live image. */
    fill(FOCAL_ID("well"), LUT_COLUMN_LEFT,
         (float)(center + (first - level_focus) * LUT_ROW_HEIGHT),
         LUT_COLUMN_WIDTH, (end - first) * LUT_ROW_HEIGHT, picker->strip_background);
    fill(FOCAL_ID("mark"), LUT_TRACK_LEFT,
         center + (LUT_ROW_HEIGHT - picker->mark_height) / 2,
         LUT_TRACK_WIDTH, picker->mark_height, theme->accent_red);
    for (int i = first; i < end; ++i) {
        const struct lut_entry *entry = entry_at(i);
        const float y = (float)(center + (i - level_focus) * LUT_ROW_HEIGHT);
        const int focused = i == level_focus;
        const int locked = entry && entry->status != LUT_READY;
        FOCAL_KEYED(i) {
            char short_text[LUT_SHORT_BYTES];
            if (!focused)
                fill(FOCAL_ID("tick"), LUT_TRACK_LEFT + picker->tick_inset,
                     y + (LUT_ROW_HEIGHT - picker->tick_height) / 2,
                     picker->tick_width, picker->tick_height, picker->track_tick);
            const char *label = entry->short_name[0] ? entry->short_name : entry->name;
            size_t used = 0;
            if (i > first && entry_is_new_group(i))
                fill(FOCAL_ID("group-line"), LUT_COLUMN_LEFT, y, LUT_COLUMN_WIDTH, 1,
                     picker->track_tick);
            if (focused)
                fill(FOCAL_ID("focus"), LUT_COLUMN_LEFT, y, LUT_COLUMN_WIDTH,
                     LUT_ROW_HEIGHT, theme->picker_focus);
            for (int c = 0; c < 6 && label[used]; ++c) {
                ++used;
                while (((unsigned char)label[used] & 0xc0u) == 0x80u) ++used;
            }
            if (used >= sizeof short_text) used = sizeof short_text - 1u;
            memcpy(short_text, label, used);
            short_text[used] = 0;
            CLAY(FOCAL_ID("row"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(LUT_COLUMN_WIDTH),
                                      CLAY_SIZING_FIXED(LUT_ROW_HEIGHT)},
                           .childGap = 5, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .offset = {LUT_COLUMN_LEFT, y}},
            }) {
                CLAY(FOCAL_ID("current"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(24), CLAY_SIZING_GROW(0)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                  .y = CLAY_ALIGN_Y_CENTER}}}) {
                    if (i == held)
                        FOCAL_CHECKMARK(.text_size = picker->name_size,
                                        .accent = FOCAL_ACCENT_RED,
                                        .tone = FOCAL_CHECKMARK_CONTRAST);
                }
                CLAY(FOCAL_ID("label"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .padding = {.right = 3},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                  .y = CLAY_ALIGN_Y_CENTER}}}) {
                    CLAY_TEXT(Focal_text(short_text, (unsigned int)used),
                        CLAY_TEXT_CONFIG({
                            .fontId = X70_FONT_CONDENSED(FOCAL_LAYER_GL_FONT_HEAVY,
                                X70_FONT_CONDENSE_PERCENT(60)),
                            .fontSize = 28,
                            .textColor = locked ? theme->text_disabled : theme->text,
                            .wrapMode = CLAY_TEXT_WRAP_NONE}));
                }
            }
        }
    }
}

/* ---- Footer hints ------------------------------------------------------ */

enum { LUT_HINT_ACCEPT, LUT_HINT_BACK, LUT_HINT_INFO };

static void hint_selected(void *context, unsigned int index);
static void info_hints(void);

static const struct Focal_KeyActionRowDelegate lut_hint_delegate = {
    .selected = hint_selected,
};

static void level_hints(void)
{
    if (!lut_count()) {
        info_hints();
        return;
    }
    const struct lut_entry *entry = entry_at(level_focus);
    const char *action = entry && entry->status == LUT_NOT_PREPARED ? "CONVERT" :
        entry && entry->status == LUT_INPUT_NEEDED ? "INPUT" : "SET";
    const struct Focal_FooterHint hints[3] = {
        {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = action},
        {.glyph_role = FOCAL_FOOTER_GLYPH_LEFT, .text = "EXIT"},
        {.glyph_role = FOCAL_FOOTER_GLYPH_INLINE, .text = "\xef\x80\x86 INFO/EDIT"},
    };
    FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 3,
        .placement = FOCAL_KEY_ACTION_PICKER, .anchor = FOCAL_ID("screen").id,
        .delegate = &lut_hint_delegate, .context = 0);
}

static void info_hints(void)
{
    const struct Focal_FooterHint hint = {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "EXIT"};
    FOCAL_KEY_ACTION_ROW(.hints = &hint, .count = 1,
        .placement = FOCAL_KEY_ACTION_BAR, .anchor = FOCAL_ID("screen").id,
        .delegate = &lut_hint_delegate, .context = 0);
}

static void input_hints(void)
{
    const struct Focal_FooterHint hints[2] = {
        {.glyph_role = FOCAL_FOOTER_GLYPH_CONFIRM, .text = "SET"},
        {.glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL"},
    };
    FOCAL_KEY_ACTION_ROW(.hints = hints, .count = 2,
        .placement = FOCAL_KEY_ACTION_PICKER, .anchor = FOCAL_ID("screen").id,
        .delegate = &lut_hint_delegate, .context = 0);
}

static void info_title(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    fill(FOCAL_ID("info-title-band"), 0, 0, 720, theme->title_height,
         theme->title_background);
    text_at(FOCAL_ID("info-title"), "LUT INFO", theme->title_text_size,
            FOCAL_LAYER_GL_FONT_REGULAR, theme->title_text, theme->title_tracking,
            0, 25, 10, 300, 32);
}

static void info_row_text(struct Focal_Text *out, unsigned int index)
{
    const struct lut_entry *entry = entry_at(level_focus);
    char text[96];
    text[0] = 0;
    if (!entry) {
        Focal_textSet(out, "");
        return;
    }
    switch (index) {
    case 0:
        Focal_textSet(out, entry->name);
        return;
    case 1:
        Focalized_xt20LutAppendText(text, sizeof text, "LUTS/");
        for (const char *p = entry->path; *p; ++p) {
            const char part[2] = {*p == '\\' ? '/' : *p, 0};
            Focalized_xt20LutAppendText(text, sizeof text, part);
        }
        Focalized_xt20LutAppendText(text, sizeof text, ".CUB");
        Focal_textSet(out, text);
        return;
    case 2:
        Focal_textSet(out, entry->input == LUT_INPUT_UNKNOWN ? "?" :
                          profile_names[entry->input]);
        return;
    case 3:
        if (entry->edge) {
            append_uint(text, sizeof text, entry->edge);
            Focalized_xt20LutAppendText(text, sizeof text, "\302\263");
        } else Focalized_xt20LutAppendText(text, sizeof text, "\342\200\224");
        Focalized_xt20LutAppendText(text, sizeof text, " \302\267 DR");
        Focalized_xt20LutAppendText(text, sizeof text, FM_LutEngine_entryBase(entry) == 400 ? "400" : "100");
        Focal_textSet(out, text);
        return;
    case LUT_INFO_OPACITY:
        append_uint(text, sizeof text, FM_LutEngine_opacityForPath(entry->path));
        Focalized_xt20LutAppendText(text, sizeof text, "%");
        Focal_textSet(out, text);
        return;
    case LUT_INFO_PREVIEW:
        Focal_textSet(out, !FM_LutEngine_previewFull() ? "STANDARD" :
            FM_LutEngine_previewHasData(entry) ? "FULL" : "FULL \302\267 NO DATA");
        return;
    case LUT_INFO_STILL_PRECISION:
        Focal_textSet(out, FM_LutEngine_stillMax() ? "MAX" : "AUTO");
        return;
    default:
        Focal_textSet(out, "");
        return;
    }
}

static const char *const info_labels[LUT_INFO_ROWS] = {
    "NAME", "FILE", "INPUT", "FORMAT", "OPACITY", "PREVIEW", "STILL PRECISION",
};

static int editable_info_row(unsigned int row)
{
    if (row == LUT_INFO_INPUT) {
        /* Prepared tables keep the input they were converted with: a new
         * choice would change the label and not the picture. */
        const struct lut_entry *entry = entry_at(level_focus);
        return entry && (entry->status == LUT_NOT_PREPARED || entry->status == LUT_INPUT_NEEDED);
    }
    if (row == LUT_INFO_OPACITY) {
        const struct lut_entry *entry = entry_at(level_focus);
        return entry && entry->status == LUT_READY;
    }
    return row == LUT_INFO_PREVIEW || row == LUT_INFO_STILL_PRECISION;
}

static void info_page(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct lut_entry *entry = entry_at(level_focus);
    fill(FOCAL_ID("info-background"), 0, 0, 720, 480, theme->background);
    info_title();
    for (unsigned int i = 0; i < LUT_INFO_ROWS; ++i) {
        struct Focal_Text value;
        const float y = (float)(LUT_ROWS_TOP + i * LUT_ROW_PITCH);
        const int focused = (int)i == info_row;
        info_row_text(&value, i);
        FOCAL_KEYED(i) {
            if (focused) {
                fill(FOCAL_ID("info-focus"), 0, y - 4, 720, LUT_ROW_PITCH,
                     theme->row_selected_unfocused);
                fill(FOCAL_ID("info-bar"), 0, y - 4, 6, LUT_ROW_PITCH, theme->accent_red);
            }
            text_at(FOCAL_ID("info-label"), info_labels[i], 29,
                    FOCAL_LAYER_GL_FONT_REGULAR, theme->text, 0, 0,
                    25, y + 6, 300, 40);
            CLAY(FOCAL_ID("info-value"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(520), CLAY_SIZING_FIXED(40)},
                           .childAlignment = {.x = CLAY_ALIGN_X_RIGHT,
                                              .y = CLAY_ALIGN_Y_CENTER}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                             .offset = {150, y + 6}},
            }) {
                CLAY_TEXT(Focal_text(value.utf8, (unsigned int)strlen(value.utf8)),
                    CLAY_TEXT_CONFIG({.fontSize = 29, .textColor = theme->text,
                        .wrapMode = CLAY_TEXT_WRAP_NONE}));
            }
            if (editable_info_row(i) && entry) {
                CLAY(FOCAL_ID("info-chevron"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(18), CLAY_SIZING_FIXED(24)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                  .y = CLAY_ALIGN_Y_CENTER}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .offset = {678, y + 14}},
                }) {
                    FOCAL_VECTOR_ICON(.id = X70_ICON_DISCLOSURE, .width = 12,
                                      .height = 20, .color = theme->disclosure);
                }
            }
        }
    }
    info_hints();
}

static unsigned int edit_count(void)
{
    return editing_row == LUT_INFO_INPUT ? LUT_INPUT_ROWS : 2;
}

static const char *input_caption(unsigned int index)
{
    if (editing_row == LUT_INFO_PREVIEW) return index ? "FULL" : "STANDARD";
    if (editing_row == LUT_INFO_STILL_PRECISION) return index ? "MAX" : "AUTO";
    static char auto_text[56];
    const struct lut_entry *entry = entry_at(level_focus);
    if (!index) {
        auto_text[0] = 0;
        Focalized_xt20LutAppendText(auto_text, sizeof auto_text, "AUTO \302\267 ");
        /* AUTO is what the files declare, whatever is chosen now. */
        Focalized_xt20LutAppendText(auto_text, sizeof auto_text,
                    profile_names[entry && entry->input_detected < 4 ? entry->input_detected : 0]);
        return auto_text;
    }
    return profile_names[index < 4 ? index : 0];
}

static unsigned int input_current(void)
{
    if (editing_row == LUT_INFO_PREVIEW) return FM_LutEngine_previewFull();
    if (editing_row == LUT_INFO_STILL_PRECISION) return FM_LutEngine_stillMax();
    const struct lut_entry *entry = entry_at(level_focus);
    if (!entry || entry->input == entry->input_detected) return 0;
    return entry->input;
}

static void input_page(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    fill(FOCAL_ID("input-scrim"), 0, 0, 720, 480, theme->popup_scrim);
    fill(FOCAL_ID("input-panel"), LUT_PANEL_LEFT, 0, 720 - LUT_PANEL_LEFT, 480,
         theme->popup_background);
    text_at(FOCAL_ID("input-title"), info_labels[editing_row], 24, FOCAL_LAYER_GL_FONT_REGULAR,
            theme->text, 2, 0, LUT_PANEL_LEFT + 25, 12, 300, 32);
    for (unsigned int i = 0; i < edit_count(); ++i) {
        const float y = (float)(LUT_ROWS_TOP + 20 + i * LUT_ROW_PITCH);
        const int focused = (int)i == input_row;
        const int current = (int)input_current() == (int)i;
        FOCAL_KEYED(i) {
            if (focused) {
                fill(FOCAL_ID("input-focus"), LUT_PANEL_LEFT, y - 6,
                     720 - LUT_PANEL_LEFT, LUT_ROW_PITCH, theme->row_selected_unfocused);
                fill(FOCAL_ID("input-bar"), LUT_PANEL_LEFT, y - 6, 6, LUT_ROW_PITCH,
                     theme->accent_red);
            }
            if (current) {
                CLAY(FOCAL_ID("input-check"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(28), CLAY_SIZING_FIXED(28)},
                               .childAlignment = {.x = CLAY_ALIGN_X_CENTER,
                                                  .y = CLAY_ALIGN_Y_CENTER}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                                 .offset = {LUT_PANEL_LEFT + 22, y + 4}},
                }) {
                    FOCAL_CHECKMARK(.text_size = 24, .accent = FOCAL_ACCENT_RED,
                                    .tone = FOCAL_CHECKMARK_CONTRAST);
                }
            }
            text_at(FOCAL_ID("input-label"), input_caption(i), 29,
                    FOCAL_LAYER_GL_FONT_REGULAR, theme->text, 0, 0,
                    LUT_PANEL_LEFT + 62, y + 2, 500, 40);
        }
    }
    input_hints();
}

/* ---- The modal control ------------------------------------------------- */

static void accept_input(void)
{
    const unsigned int choice = (unsigned int)input_row;
    if (input_for_conversion && !choice)
        return;
    int result;
    if (editing_row == LUT_INFO_PREVIEW) result = FM_LutEngine_setPreviewFull(choice != 0);
    else if (editing_row == LUT_INFO_STILL_PRECISION) result = FM_LutEngine_setStillMax(choice != 0);
    else result = lut_catalog_set_input((unsigned int)level_focus,
                              choice ? (enum lut_input)choice : LUT_INPUT_UNKNOWN);
    if (!result) {
        screen_mode = input_for_conversion ? LUT_MODE_CONFIRM : LUT_MODE_INFO;
        input_for_conversion = 0;
        ++focus_serial;
    }
}

static void opacity_page(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    const struct Focal_PickerStyle *picker = &theme->picker;
    const struct lut_entry *entry = entry_at(level_focus);
    char heading[80], pct[16];
    heading[0] = 0;
    pct[0] = 0;
    Focalized_xt20LutAppendText(heading, sizeof heading, "LUT OPACITY");
    if (entry && entry->name[0]) {
        Focalized_xt20LutAppendText(heading, sizeof heading, " \302\267 ");
        Focalized_xt20LutAppendText(heading, sizeof heading, entry->name);
    }
    append_uint(pct, sizeof pct, opacity_draft);
    Focalized_xt20LutAppendText(pct, sizeof pct, "%");
    /* Translucent bottom strip so the live image stays visible while scrubbing. */
    const float panel_x = 60.0f, panel_y = 336.0f, panel_w = 600.0f, panel_h = 84.0f;
    const float bar_x = panel_x + 20.0f, bar_y = panel_y + 52.0f, bar_w = panel_w - 40.0f, bar_h = 10.0f;
    const float fill_w = (bar_w * (float)opacity_draft) / 100.0f;
    fill(FOCAL_ID("opacity-bg"), panel_x, panel_y, panel_w, panel_h, picker->strip_background);
    text_at(FOCAL_ID("opacity-title"), heading, 22, FOCAL_LAYER_GL_FONT_REGULAR,
            theme->text, 1, 0, panel_x + 20.0f, panel_y + 12.0f, 460.0f, 30.0f);
    text_at(FOCAL_ID("opacity-pct"), pct, 26, FOCAL_LAYER_GL_FONT_REGULAR,
            theme->text, 1, 0, panel_x + panel_w - 100.0f, panel_y + 10.0f, 80.0f, 32.0f);
    fill(FOCAL_ID("opacity-track"), bar_x, bar_y, bar_w, bar_h, picker->track_background);
    if (fill_w > 0.0f)
        fill(FOCAL_ID("opacity-fill"), bar_x, bar_y, fill_w, bar_h, theme->accent_red);
    fill(FOCAL_ID("opacity-thumb"), bar_x + fill_w - 3.0f, bar_y - 4.0f, 6.0f, bar_h + 8.0f, theme->text);
    input_hints();
}

static unsigned int step_opacity_value(unsigned int current, int delta_steps)
{
    int next = (int)current + delta_steps * LUT_OPACITY_STEP;
    if (next < FM_LUT_OPACITY_MIN) next = FM_LUT_OPACITY_MIN;
    if (next > 100) next = 100;
    return (unsigned int)next;
}

static void accept_opacity(void)
{
    const struct lut_entry *entry = entry_at(level_focus);
    if (entry) (void)FM_LutEngine_setOpacity(entry->path, opacity_draft);
    screen_mode = LUT_MODE_INFO;
    ++focus_serial;
}

static void cancel_opacity(void)
{
    FM_LutEngine_previewOpacity(opacity_before);
    screen_mode = LUT_MODE_INFO;
    ++focus_serial;
}

static void open_input(void)
{
    const struct lut_entry *entry = entry_at(level_focus);
    if (editable_info_row(info_row) && entry) {
        if (info_row == LUT_INFO_OPACITY) {
            opacity_before = (unsigned char)FM_LutEngine_opacityForPath(entry->path);
            opacity_draft = opacity_before;
            FM_LutEngine_previewOpacity(opacity_draft);
            screen_mode = LUT_MODE_OPACITY;
            ++focus_serial;
            return;
        }
        input_for_conversion = 0;
        editing_row = info_row;
        input_row = (int)input_current();
        screen_mode = LUT_MODE_INPUT;
        ++focus_serial;
    }
}

static void hint_selected(void *context, unsigned int index)
{
    (void)context;
    if (screen_mode == LUT_MODE_LEVEL) {
        if (!lut_count() || index == LUT_HINT_BACK) close_screen();
        else if (index == LUT_HINT_ACCEPT) apply_focus();
        else if (index == LUT_HINT_INFO) { screen_mode = LUT_MODE_INFO; ++focus_serial; }
    } else if (screen_mode == LUT_MODE_INFO) {
        close_screen();
    } else if (screen_mode == LUT_MODE_INPUT) {
        if (index == 0) accept_input();
        else {
            screen_mode = input_for_conversion ? LUT_MODE_LEVEL : LUT_MODE_INFO;
            input_for_conversion = 0;
            ++focus_serial;
        }
    } else if (screen_mode == LUT_MODE_OPACITY) {
        if (index == 0) accept_opacity();
        else cancel_opacity();
    } else if (screen_mode == LUT_MODE_CONVERT) {
        FM_LutConvert_cancel();
    }
    Focal_invalidateCurrent();
}

static void control_move(void *context, int delta)
{
    (void)context;
    if (screen_mode == LUT_MODE_LEVEL && delta < 0) close_screen();
    else if (screen_mode == LUT_MODE_LEVEL) {
        if (lut_count()) { screen_mode = LUT_MODE_INFO; ++focus_serial; }
    } else if (screen_mode == LUT_MODE_INFO) {
        if (delta < 0) { screen_mode = LUT_MODE_LEVEL; ++focus_serial; }
        else open_input();
    } else if (screen_mode == LUT_MODE_OPACITY) {
        opacity_draft = (unsigned char)step_opacity_value(opacity_draft, delta);
        FM_LutEngine_previewOpacity(opacity_draft);
    } else if (screen_mode == LUT_MODE_INPUT && delta < 0) {
        screen_mode = input_for_conversion ? LUT_MODE_LEVEL : LUT_MODE_INFO;
        input_for_conversion = 0;
        ++focus_serial;
    }
    Focal_invalidateCurrent();
}

static void control_step(void *context, int steps, uint8_t dial)
{
    (void)context;
    if (screen_mode == LUT_MODE_LEVEL) {
        if (dial) {
            const struct lut_entry *entry = entry_at(level_focus);
            if (entry && entry->status == LUT_READY) {
                unsigned int cur = FM_LutEngine_opacityForPath(entry->path);
                unsigned int next = step_opacity_value(cur, steps);
                if (next != cur) {
                    (void)FM_LutEngine_setOpacity(entry->path, next);
                    ++focus_serial;
                }
            }
        } else {
            focus_to(level_focus + steps);
        }
    } else if (screen_mode == LUT_MODE_OPACITY) {
        opacity_draft = (unsigned char)step_opacity_value(opacity_draft, steps);
        FM_LutEngine_previewOpacity(opacity_draft);
    } else if (screen_mode == LUT_MODE_INFO) {
        int next = info_row + steps;
        if (next < 0) next = 0;
        if (next >= LUT_INFO_ROWS) next = LUT_INFO_ROWS - 1;
        info_row = next;
    } else if (screen_mode == LUT_MODE_INPUT) {
        int next = input_row + steps;
        if (next < 0) next = 0;
        if (next >= (int)edit_count()) next = (int)edit_count() - 1;
        input_row = next;
    }
    Focal_invalidateCurrent();
}

static void control_accept(void *context)
{
    (void)context;
    if (screen_mode == LUT_MODE_LEVEL) apply_focus();
    else if (screen_mode == LUT_MODE_INFO) open_input();
    else if (screen_mode == LUT_MODE_OPACITY) accept_opacity();
    else if (screen_mode == LUT_MODE_INPUT) accept_input();
    Focal_invalidateCurrent();
}

static void control_cancel(void *context)
{
    (void)context;
    if (screen_mode == LUT_MODE_LEVEL) back_to_live();
    else if (screen_mode == LUT_MODE_INFO) { screen_mode = LUT_MODE_LEVEL; ++focus_serial; }
    else if (screen_mode == LUT_MODE_OPACITY) cancel_opacity();
    else if (screen_mode == LUT_MODE_INPUT) {
        screen_mode = input_for_conversion ? LUT_MODE_LEVEL : LUT_MODE_INFO;
        input_for_conversion = 0;
        ++focus_serial;
    } else if (screen_mode == LUT_MODE_CONVERT) {
        FM_LutConvert_cancel();
    }
    Focal_invalidateCurrent();
}

static void conversion_answered(void *context, int accepted, int dismissed)
{
    (void)context;
    (void)dismissed;
    const struct lut_entry *entry = entry_at(level_focus);
    if (accepted && screen_mode == LUT_MODE_CONFIRM && entry &&
        entry->status == LUT_NOT_PREPARED) {
        strcpy(conversion_path, entry->path);
        lut_engine_preview_end();
        preview_awaiting = 0;
        conversion_percent = 0;
        conversion_generation = lut_catalog_generation();
        if (FM_LutConvert_start(entry) == 0) {
            screen_mode = LUT_MODE_CONVERT;
        } else {
            conversion_error = "Conversion unavailable.";
            screen_mode = LUT_MODE_ERROR;
        }
    } else {
        screen_mode = LUT_MODE_LEVEL;
    }
    ++focus_serial;
    FM_FocalHost_redraw();
}

static const struct Focal_ConfirmationDelegate conversion_delegate = {
    .answered = conversion_answered,
};

static void conversion_dialog(void)
{
    struct Focal_Confirmation dialog = {0};
    const int confirm = screen_mode == LUT_MODE_CONFIRM;
    if (confirm) {
        const struct lut_entry *entry = entry_at(level_focus);
        char estimate[32] = "About ";
        /* The opt-in prompt is an estimate, including SD card reads. */
        const unsigned int edge = entry ? entry->edge : 33;
        append_uint(estimate, sizeof estimate, edge <= 33 ? 20 : 60);
        Focalized_xt20LutAppendText(estimate, sizeof estimate, " s.");
        Focal_textSet(&dialog.lines[0], "Convert this LUT?");
        Focal_textSet(&dialog.lines[1], estimate);
        Focal_textSet(&dialog.cancel, "BACK");
        dialog.line_count = 2;
    } else {
        Focal_textSet(&dialog.lines[0], conversion_error);
        dialog.line_count = 1;
    }
    Focal_textSet(&dialog.accept, "OK");
    FOCAL_CONFIRMATION(.id = FOCAL_ID("conversion-confirm").id, .dialog = &dialog,
        .delegate = &conversion_delegate, .context = 0,
        .focus = {.index = 0, .serial = focus_serial}, .presented = 1, .single = !confirm,
        .plain = 1, .wide = 1, .attach_to_root = 1, .accent = FOCAL_ACCENT_RED,
        .content = {.background = {28, 28, 30, 255}, .text = {240, 240, 242, 255}});
}

static void conversion_progress(void)
{
    const struct Focal_Theme *theme = Focal_theme();
    char text[20] = "PREPARING ";
    append_uint(text, sizeof text, conversion_percent);
    Focalized_xt20LutAppendText(text, sizeof text, "%");
    fill(FOCAL_ID("conversion-progress"), LUT_CARD_LEFT, LUT_CARD_TOP, LUT_CARD_WIDTH, 70,
         theme->picker.strip_background);
    fill(FOCAL_ID("conversion-track"), LUT_CARD_LEFT + 12, LUT_CARD_TOP + 48,
         LUT_CARD_WIDTH - 24, 6, theme->row_selected_unfocused);
    if (conversion_percent)
        fill(FOCAL_ID("conversion-fill"), LUT_CARD_LEFT + 12, LUT_CARD_TOP + 48,
             (LUT_CARD_WIDTH - 24) * conversion_percent / 100, 6, theme->accent_red);
    text_at(FOCAL_ID("conversion-percent"), text, 24, FOCAL_LAYER_GL_FONT_REGULAR,
            theme->text, 0, 0, LUT_CARD_LEFT + 12, LUT_CARD_TOP + 8, LUT_CARD_WIDTH - 24, 32);
    const struct Focal_FooterHint hint = {
        .glyph_role = FOCAL_FOOTER_GLYPH_CANCEL, .text = "CANCEL",
    };
    FOCAL_KEY_ACTION_ROW(.hints = &hint, .count = 1, .placement = FOCAL_KEY_ACTION_PICKER,
        .anchor = FOCAL_ID("screen").id, .delegate = &lut_hint_delegate, .context = 0);
}

static int conversion_tick(void *context)
{
    struct lut_state *state = context;
    if (!Focalized_xt20LutLevelVisible || screen_mode != LUT_MODE_CONVERT) {
        state->watching_conversion = 0;
        return 0;
    }
    struct FM_LutConvertStatus status = FM_LutConvert_status();
    if (status.state == FM_LUT_CONVERSION_DONE) {
        int position = lut_catalog_find(conversion_path);
        if (usable(position)) {
            screen_mode = LUT_MODE_LEVEL;
            level_focus = position;
            preview_focus();
        } else if (lut_catalog_state() == LUT_CATALOG_NO_CARD) {
            conversion_error = "No SD card.";
            screen_mode = LUT_MODE_ERROR;
        } else if (lut_catalog_state() == LUT_CATALOG_READY &&
                   lut_catalog_generation() - conversion_generation >= 2u) {
            conversion_error = "Unreadable LUT.";
            screen_mode = LUT_MODE_ERROR;
        }
    } else if (status.state == FM_LUT_CONVERSION_FAILED) {
        conversion_error = status.error ? status.error : "Conversion failed.";
        screen_mode = LUT_MODE_ERROR;
    } else if (status.state == FM_LUT_CONVERSION_CANCELLED) {
        screen_mode = LUT_MODE_LEVEL;
    }
    if (screen_mode != LUT_MODE_CONVERT) {
        state->watching_conversion = 0;
        ++focus_serial;
        Focal_relayout(state);
        return 0;
    }
    if (status.percent != conversion_percent) {
        conversion_percent = status.percent;
        Focal_relayout(state);
    }
    Focal_work(state, FM_FOCAL_CHANGE_FRAME, conversion_tick);
    return 1;
}

static int preview_tick(void *state)
{
    if (!Focalized_xt20LutLevelVisible || !preview_awaiting) {
        preview_waiting = 0;
        return 0;
    }
    if (preview_result() != 0) {
        preview_awaiting = 0;
        preview_waiting = 0;
        publish_probe();
        Focal_relayout(state);
        return 0;
    }
    Focal_work(state, FM_FOCAL_CHANGE_FRAME, preview_tick);
    return 1;
}

/* The LUT screens are modal: their layer owns every key until they close.
 * Focus is requested again each pass so the wheel's row focus underneath
 * cannot take one. */
static int lut_respond(void *context, uint16_t layer, const struct Focal_Event *event)
{
    (void)layer;
    (void)context;
    switch (event->kind) {
    case FOCAL_MOVE:
        if (event->direction == FOCAL_LEFT || event->direction == FOCAL_RIGHT)
            control_move(0, event->direction == FOCAL_LEFT ? -1 : 1);
        else
            /* DOWN is the next choice, UP the previous, in the column's
             * top-to-bottom order. */
            control_step(0, event->direction == FOCAL_DOWN ? 1 : -1, 0);
        return 1;
    case FOCAL_ADJUST:
        if (event->amount) control_step(0, event->amount, event->dial != FOCAL_DIAL_NONE);
        return 1;
    case FOCAL_ACTIVATE:
        control_accept(0);
        return 1;
    case FOCAL_BACK:
        control_cancel(0);
        return 1;
    default:
        return 0;
    }
}

static int draw_lut_page(void)
{
    publish_probe();
    FOCAL_COMPONENT(LutPicker) {
        struct lut_state *state = FOCAL_STATE(struct lut_state);
        const Clay_ElementId screen = FOCAL_ID("screen");
        if (!state) return 1;
        if (screen_mode == LUT_MODE_CONVERT && !state->watching_conversion) {
            state->watching_conversion = 1;
            Focal_work(state, FM_FOCAL_CHANGE_FRAME, conversion_tick);
        }
        if (preview_awaiting && !preview_waiting) {
            preview_waiting = 1;
            Focal_work(state, FM_FOCAL_CHANGE_FRAME, preview_tick);
        }
        FOCAL_LAYER(screen,
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}},
            .interactive = true) {
            if (screen_mode == LUT_MODE_LEVEL || screen_mode == LUT_MODE_CONFIRM ||
                screen_mode == LUT_MODE_CONVERT || screen_mode == LUT_MODE_ERROR) {
                level_title();
                level_column();
                if (screen_mode == LUT_MODE_CONVERT) {
                    conversion_progress();
                } else {
                    level_card();
                    if (screen_mode == LUT_MODE_LEVEL) level_hints();
                }
            } else if (screen_mode == LUT_MODE_OPACITY) {
                opacity_page();
            } else if (screen_mode == LUT_MODE_INFO) {
                info_page();
            } else {
                input_page();
            }
        }
        Focal_own(screen.id, lut_respond, 0, 0, state);
        if (screen_mode == LUT_MODE_CONFIRM || screen_mode == LUT_MODE_ERROR)
            conversion_dialog();
        else
            Focal_focus(screen.id, screen.id);
    }
    return 1;
}

/* ---- I.Q. rows --------------------------------------------------------- */

__attribute__((target("general-regs-only"))) static void publish_probe(void)
{
    struct Focalized_xt20LutProbe *probe = &Focalized_xt20LutProbe;
    const struct lut_entry *entry = entry_at(level_focus);
    memset(probe, 0, sizeof *probe);
    probe->open = Focalized_xt20LutLevelVisible;
    probe->mode = screen_mode;
    probe->focus = (unsigned int)(level_focus < 0 ? 0 : level_focus);
    probe->count = lut_count();
    probe->held = held_index() < 0 ? 0xffffffffu : (unsigned int)held_index();
    probe->info_row = (unsigned int)info_row;
    probe->input_row = (unsigned int)input_row;
    probe->awaiting = preview_awaiting;
    probe->serial = focus_serial;
    probe->notice = Focalized_xt20LutNoticeVisible;
    probe->base = (unsigned int)FM_LutEngine_entryBase(entry);
    if (entry) {
        memcpy(probe->name, entry->name, sizeof probe->name - 1u);
        memcpy(probe->short_name, entry->short_name, sizeof probe->short_name - 1u);
        memcpy(probe->description, entry->description, sizeof probe->description - 1u);
    }
}

/* ---- The lock notice --------------------------------------------------- */

static void open_lut_notice(void)
{
    Focalized_xt20LutNoticeVisible = 1;
    ++notice_serial;
    publish_probe();
    FM_FocalHost_redraw();
}

static void notice_answered(void *context, int accepted, int dismissed)
{
    (void)context;
    (void)accepted;
    (void)dismissed;
    Focalized_xt20LutNoticeVisible = 0;
    publish_probe();
    FM_FocalHost_redraw();
}

static const struct Focal_ConfirmationDelegate notice_delegate = {
    .answered = notice_answered,
};

static int draw_lut_notice(void)
{
    FOCAL_COMPONENT(LutNotice) {
        struct Focal_Confirmation dialog;
        memset(&dialog, 0, sizeof dialog);
        Focal_textSet(&dialog.lines[0], "Set by the LUT.");
        Focal_textSet(&dialog.lines[1], "Choose a film simulation to change it.");
        Focal_textSet(&dialog.accept, "OK");
        dialog.line_count = 2;
        FOCAL_CONFIRMATION(.id = FOCAL_ID("notice").id, .dialog = &dialog,
            .delegate = &notice_delegate, .context = 0,
            .focus = {.index = 0, .serial = notice_serial},
            .presented = 1, .single = 1, .plain = 1, .wide = 1,
            .attach_to_root = 1, .accent = FOCAL_ACCENT_RED,
            .content = {.background = {28, 28, 30, 255},
                        .text = {240, 240, 242, 255}});
    }
    return 1;
}

/* Only the extra choice uses Focal's cursor. Returning to a native choice
 * resumes stock's own wheel at that choice. */
static int fn_lut_key(struct Focal_Event *event)
{
    if (Focalized_xt20LutLevelVisible) {
        if (event->kind == FOCAL_KEY) {
            if (event->key == FOCALIZED_KEY_CAPTURE) keep_focus();
            if (event->key == FOCALIZED_KEY_CAPTURE || event->key == FOCALIZED_KEY_PLAYBACK)
                Focalized_xt20ImageQualityEndLutPreview();
            return 0;
        }
        if (FM_FocalHost_dispatch(event)) xpp_focal_input_sound();
        return 1;
    }
    const unsigned int count = Focalized_xt20ImageQualityCount();
    if (count < 2) return 0;
    const unsigned int extra = count - 1u;
    const unsigned int index = Focalized_xt20ImageQualityIndex();
    if (index == extra && (event->kind == FOCAL_ACTIVATE ||
            (event->kind == FOCAL_MOVE && event->direction == FOCAL_RIGHT)))
        return Focalized_xt20ImageQualityOpenLut(index);
    int direction = 0;
    if (event->kind == FOCAL_MOVE)
        direction = event->direction == FOCAL_UP ? -1 : event->direction == FOCAL_DOWN;
    else if (event->kind == FOCAL_ADJUST)
        direction = event->amount;
    if (!direction) return 0;
    if (index == extra) {
        const unsigned int target = direction < 0 ? extra - 1u : 0u;
        (void)Focalized_xt20NativeFnLutFocus(target);
        const unsigned int cursor = Focalized_xt20ImageQualityIndex();
        if (cursor == target) return 1;
        /* Stock's cursor waits at the other end: its own list wraps to the
         * target on this same key. */
        if (cursor == extra - 1u - target) return 0;
        xpp_focal_tap_start(XPP_FOCAL_TAP_FN_FOCUS, target);
        return 1;
    }
    if ((direction < 0 && !index) || (direction > 0 && index + 1u == extra))
        return Focalized_xt20NativeFnLutFocus(extra);
    return 0;
}

void (*const Focalized_xt20LutOpenPage)(void) = open_screen;
void (*const Focalized_xt20LutCancelPage)(void) = Focalized_xt20LutCancelEntry;
void (*const Focalized_xt20LutKeepPage)(void) = Focalized_xt20LutKeepEntry;
void (*const Focalized_xt20LutPreviewChoice)(void) = preview_choice;
int (*const Focalized_xt20LutFnKey)(struct Focal_Event *) = fn_lut_key;
int (*const Focalized_xt20LutDrawPage)(void) = draw_lut_page;
void (*const Focalized_xt20LutOpenNotice)(void) = open_lut_notice;
int (*const Focalized_xt20LutDrawNotice)(void) = draw_lut_notice;
