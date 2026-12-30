/* The text and pieces FUJIMOD SET-UP's views share (setup_page_parts.h). */
#include "setup_page_parts.h"

#include "fm_id.h"
#include "VectorIcon.h"
#include "focal_font_metrics.h"
#include "focal_layer_gl.h"
#include "fm_wordmark.h"
#include "x70_icons.h"

#define BUTTON_HEIGHT 60u

/* ---- Text ------------------------------------------------------------------ */

void FM_SetupPage_put(struct FM_SetupPage_Line *line, const char *text)
{
    while (text && *text && line->used + 1u < sizeof line->text) line->text[line->used++] = *text++;
    line->text[line->used] = 0;
}

void FM_SetupPage_putUint(struct FM_SetupPage_Line *line, uint32_t value)
{
    char digits[11];
    unsigned int n = 0;
    do { digits[n++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (n) { char c[2] = {digits[--n], 0}; FM_SetupPage_put(line, c); }
}

void FM_SetupPage_putMib(struct FM_SetupPage_Line *line, uint64_t bytes)
{
    const uint32_t tenths = (uint32_t)((bytes * 10u + 524288u) / 1048576u);
    FM_SetupPage_putUint(line, tenths / 10u);
    FM_SetupPage_put(line, ".");
    FM_SetupPage_putUint(line, tenths % 10u);
}

static void FM_SetupPage_putCount(struct FM_SetupPage_Line *line, uint32_t n, const char *unit)
{
    FM_SetupPage_putUint(line, n);
    FM_SetupPage_put(line, " ");
    FM_SetupPage_put(line, unit);
    if (n != 1u) FM_SetupPage_put(line, "s");
}

void FM_SetupPage_putAgo(struct FM_SetupPage_Line *line, uint32_t minutes)
{
    const uint32_t days = minutes / (24u * 60u);
    if (minutes < 1u) { FM_SetupPage_put(line, "just now"); return; }
    if (minutes < 60u) FM_SetupPage_putCount(line, minutes, "minute");
    else if (days < 1u) FM_SetupPage_putCount(line, minutes / 60u, "hour");
    else if (days < 14u) FM_SetupPage_putCount(line, days, "day");
    else if (days < 60u) FM_SetupPage_putCount(line, days / 7u, "week");
    else FM_SetupPage_putCount(line, days / 30u, "month");
    FM_SetupPage_put(line, " ago");
}

void FM_SetupPage_putBackupAmount(struct FM_SetupPage_Line *line, const struct FM_SetupState *s)
{
    FM_SetupPage_putUint(line, s->backup_done / 8u);
    FM_SetupPage_put(line, " / ");
    FM_SetupPage_putUint(line, s->backup_total / 8u);
    FM_SetupPage_put(line, " MiB");
}

Clay_String FM_SetupPage_copy(const char *text)
{
    unsigned int n = 0;
    while (text && text[n]) ++n;
    return n ? Focal_text(text, n) : (Clay_String){0};
}

void FM_SetupPage_styled(const char *value, unsigned int size, Clay_Color color, uint16_t font)
{
    const Clay_String s = FM_SetupPage_copy(value);
    if (s.length) CLAY_TEXT(s, CLAY_TEXT_CONFIG({.fontId = font, .fontSize = size,
                                                 .textColor = color,
                                                 .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

void FM_SetupPage_text(const char *value, unsigned int size, Clay_Color color)
{
    FM_SetupPage_styled(value, size, color, FOCAL_LAYER_GL_FONT_REGULAR);
}

void FM_SetupPage_paragraph(const char *value, unsigned int size, unsigned int line_height,
                            Clay_Color color)
{
    const Clay_String s = FM_SetupPage_copy(value);
    if (s.length) CLAY_TEXT(s, CLAY_TEXT_CONFIG({.fontSize = size, .lineHeight = line_height,
                                                 .textColor = color,
                                                 .wrapMode = CLAY_TEXT_WRAP_WORDS}));
}

/* ---- Pieces ---------------------------------------------------------------- */

static unsigned int FM_SetupPage_typeBaseline(unsigned int size)
{
    return (unsigned int)(FOCAL_FONT_BASELINE * (float)size + 0.5f);
}

unsigned int FM_SetupPage_releaseBaseline(unsigned int size)
{
    const unsigned int mark = FM_Wordmark_baseline(FM_Wordmark_cell(size));
    const unsigned int type = FM_SetupPage_typeBaseline(size);
    return mark > type ? mark : type;
}

void FM_SetupPage_onBaseline(const char *value, unsigned int size, Clay_Color color,
                             unsigned int baseline)
{
    CLAY(FOCAL_ID("on-baseline"), {
        .layout = {.padding = {.top = (uint16_t)(baseline - FM_SetupPage_typeBaseline(size))}},
    }) { FM_SetupPage_text(value, size, color); }
}

void FM_SetupPage_release(const char *version, unsigned int size)
{
    const unsigned int baseline = FM_SetupPage_releaseBaseline(size);
    const unsigned int cell = FM_Wordmark_cell(size);
    CLAY(FOCAL_ID("release"), {.layout = {.childGap = (uint16_t)(size / 4u)}}) {
        CLAY(FOCAL_ID("wordmark-line"), {
            .layout = {.padding = {.top = (uint16_t)(baseline - FM_Wordmark_baseline(cell))}},
        }) {
            FM_Wordmark(FOCAL_ID("wordmark"), cell, SETUP_WHITE);
        }
        CLAY(FOCAL_ID("version"), {
            .layout = {.padding = {.top = (uint16_t)(baseline - FM_SetupPage_typeBaseline(size))}},
        }) { FM_SetupPage_styled(version, size, SETUP_WHITE, FOCAL_LAYER_GL_FONT_BOLD); }
    }
}

void FM_SetupPage_progress(float fraction, Clay_Color fill)
{
    if (fraction < 0.0f) fraction = 0.0f;
    if (fraction > 1.0f) fraction = 1.0f;
    CLAY(FOCAL_ID("track"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(SETUP_BAR_HEIGHT)}},
        .backgroundColor = SETUP_TRACK,
        .cornerRadius = CLAY_CORNER_RADIUS(SETUP_BAR_HEIGHT / 2u),
    }) {
        if (fraction > 0.0f) CLAY(FOCAL_ID("fill"), {
            .layout = {.sizing = {CLAY_SIZING_PERCENT(fraction), CLAY_SIZING_GROW(0)}},
            .backgroundColor = fill,
            .cornerRadius = CLAY_CORNER_RADIUS(SETUP_BAR_HEIGHT / 2u),
        }) {}
    }
}

/* A white key cap with a black legend, as stock draws them; without a
 * legend, the dial. */
static void FM_SetupPage_keyCap(const char *legend)
{
    CLAY(FOCAL_ID("key"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(26), CLAY_SIZING_FIXED(26)},
                   .padding = {7, 7, 0, 0},
                   .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
        .backgroundColor = SETUP_WHITE, .cornerRadius = CLAY_CORNER_RADIUS(5),
    }) {
        if (legend) FM_SetupPage_text(legend, 17, SETUP_BLACK);
#ifdef FM_SETUP_BOOT_DIAL_ICON
        else FOCAL_VECTOR_ICON(.id = FM_SETUP_BOOT_DIAL_ICON, .width = 20, .height = 20,
                               .color = SETUP_BLACK);
#else
        else CLAY(FOCAL_ID("dial"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(16), CLAY_SIZING_FIXED(16)}},
            .border = {.color = SETUP_BLACK, .width = CLAY_BORDER_ALL(3)},
            .cornerRadius = CLAY_CORNER_RADIUS(8),
        }) {}
#endif
    }
}

void FM_SetupPage_bootInstructions(Clay_Color color)
{
    CLAY(FOCAL_ID("instructions"), {
        .layout = {.childGap = 6, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        FM_SetupPage_text("Hold", SETUP_TEXT_DETAIL, color);
#ifndef FM_SETUP_BOOT_KEY_CAPTION
#define FM_SETUP_BOOT_KEY_CAPTION "Fn"
#define FM_SETUP_BOOT_KEY_ID "fn"
#endif
        FOCAL_KEYED(FM_SETUP_BOOT_KEY_ID) FM_SetupPage_keyCap(FM_SETUP_BOOT_KEY_CAPTION);
        FM_SetupPage_text("+", SETUP_TEXT_DETAIL, color);
        FOCAL_KEYED("dial") FM_SetupPage_keyCap(0);
        FM_SetupPage_text("while switching power on.", SETUP_TEXT_DETAIL, color);
    }
}

void FM_SetupPage_failureCard(const struct FM_SetupError *error)
{
    if (!error->text[0]) return;
    SETUP_CARD("failed", 12, 16) {
        FM_SetupPage_paragraph(error->text, SETUP_TEXT_DETAIL, SETUP_TEXT_DETAIL_LINE,
                               SETUP_WARNING);
    }
}

uint64_t FM_SetupPage_bytesToDownload(const struct FM_SetupState *s, uint64_t *done)
{
    uint64_t total = 0, have = 0;
    for (unsigned int i = 0; i < s->file_count; ++i) {
        if (s->files[i].present) continue;
        total += s->files[i].size;
        have += s->files[i].done;
    }
    if (done) *done = have;
    return total;
}

/* The network the camera joined, is joining or failed to join. */
static int FM_SetupPage_isCurrent(const struct FM_SetupState *s,
                                  const struct FM_SetupNetwork *network)
{
    if (!s->ssid[0] || __builtin_strcmp(s->ssid, network->ssid)) return 0;
    if (s->wifi == FM_SETUP_WIFI_JOINING || s->wifi == FM_SETUP_WIFI_CONNECTED) return 1;
    return s->wifi == FM_SETUP_WIFI_FAILED &&
        (s->wifi_error.failure == FM_SETUP_FAILURE_JOIN ||
         s->wifi_error.failure == FM_SETUP_FAILURE_PASSWORD ||
         s->wifi_error.failure == FM_SETUP_FAILURE_LINK);
}

int FM_SetupPage_currentNetwork(const struct FM_SetupState *s)
{
    for (int index = 0; index < s->network_count; ++index)
        if (FM_SetupPage_isCurrent(s, &s->networks[index])) return index;
    return -1;
}

void FM_SetupPage_row(const struct FM_MenuView *view, struct Focal_GroupRowProps props)
{
    props.focused = (unsigned char)view->focused;
    props.disabled = (unsigned char)(view->node->status != FM_MenuStatus_ENABLED);
    props.accent = SETUP_ACCENT;
    Focal_GroupRow(props);
}

void FM_SetupPage_button(const struct FM_MenuView *view, const char *value)
{
    const struct Focal_Theme *theme = Focal_theme();
    CLAY(FOCAL_ID("button"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(BUTTON_HEIGHT)},
                   .padding = {theme->group.margin, theme->group.margin, 0, 0}},
    }) {
        CLAY(FOCAL_ID("face"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                       .childGap = 10,
                       .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
            .backgroundColor = Focal_Theme_accent(theme, SETUP_ACCENT),
            .border = {.color = SETUP_BLACK, .width = {.bottom = 2}},
        }) {
            if (view->focused) CLAY(FOCAL_ID("stripe"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(theme->focus_stripe_width),
                                      CLAY_SIZING_GROW(0)}},
                .backgroundColor = SETUP_WHITE,
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT},
            }) {}
            FM_SetupPage_text(view->node->label.utf8, SETUP_TEXT_ROW, SETUP_WHITE);
            if (value) FM_SetupPage_text(value, SETUP_TEXT_ROW, SETUP_WHITE);
        }
    }
}

void FM_SetupPage_slotGroup(FM_MenuId child)
{
    struct FM_MenuNode node;
    if (FM_Menu_getNode(child, &node) != FM_Result_DONE) return;
    /* A link shows when the node it refers to does. */
    if (node.kind == FM_MenuKind_LINK &&
        FM_Menu_getNode(node.target, &node) != FM_Result_DONE) return;
    if (node.status == FM_MenuStatus_HIDDEN) return;
    FOCAL_KEYED(child) FOCAL_GROUP("slot") { FM_Menu_slot(child); }
}

#if FM_SETUP_PAGE_APPEARANCE
/* ---- Colors ---------------------------------------------------------------- */

Clay_Color FM_SetupPage_rgb(struct FM_Rgb color)
{
    return (Clay_Color){color.r, color.g, color.b, 255};
}

Clay_Color FM_SetupPage_choiceColor(FM_ActionId action, uint32_t key)
{
    if (FM_Id_number(action) != FM_ACTION_background_color)
        return FM_SetupPage_rgb(FM_Setup_swatch((int)key));
    return FM_SetupPage_rgb(FM_Setup_hueColor(
        key == 0u ? FUJIMOD_SETUP_APPEARANCE_GRAY :
        key == 1u ? FUJIMOD_SETUP_APPEARANCE_BLACK : (int)key - 2));
}

Clay_ElementId FM_SetupPage_choiceID(uint32_t scope, uint32_t key)
{
    return Focal_idIndexed(scope, CLAY_STRING("choice"), key);
}

Clay_BorderElementConfig FM_SetupPage_choiceBorder(int focused)
{
    return focused ?
        (Clay_BorderElementConfig){.color = SETUP_WHITE, .width = CLAY_BORDER_OUTSIDE(3)} :
        (Clay_BorderElementConfig){.color = SETUP_BLACK, .width = CLAY_BORDER_OUTSIDE(1)};
}
#endif
