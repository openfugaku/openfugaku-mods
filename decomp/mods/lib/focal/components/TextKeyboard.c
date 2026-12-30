/* The text keyboard (TextKeyboard.h): presented over the page, a title, the
 * text as a document with a blinking caret, and a phone keyboard's tray of
 * keys across the screen's width under a bar of caret keys. Light keys type,
 * darker keys change shift and layer, delete or move the caret; the return
 * key takes the accent while it would accept. A pressed character rises in a
 * balloon over its key; a long press shows the key's choices in a strip. A
 * touch in the text places the caret; a long press on space blanks the keys
 * and moves the caret as the finger slides. A text that waits for its
 * outcome shows without keys or caret. The title's ‹ goes back. */
#include "TextKeyboard.h"
#include "BackButton.h"
#include "Caret.h"
#include "DropShadow.h"
#include "Monogram.h"
#include "components_internal.h"
#include "key_cap.h"
#include "focal_components.h"
#include "focal_control.h"
#include "focal_footer.h"
#include "focal_gesture.h"
#include "focal_presentation.h"
#include "x70_icons.h"
#include "clay.h"
#include <string.h>

#define TRAY ((Clay_Color){40, 40, 42, 255})
#define LETTER_KEY ((Clay_Color){106, 106, 110, 255})
#define FUNCTION_KEY ((Clay_Color){66, 66, 70, 255})
#define CHOSEN ((Clay_Color){130, 130, 134, 255})
#define HINT ((Clay_Color){170, 170, 174, 255})
#define POPUP_SHADOW_ALPHA 150
/* The text shows this many lines; longer text keeps the caret's in view. */
#define VISIBLE_LINES 2u
#define MAX_LINES 6u

/* The text as laid out in the last pass: each byte's width, where each line
 * starts, and the first line shown; touches find the caret's place in it. */
struct text_layout {
    float widths[FOCAL_KEYBOARD_TEXT];
    uint8_t starts[MAX_LINES + 1];
    uint8_t lines, first, length;
    float left, top, line_height;
};

struct keyboard_state {
    const struct Focal_Keyboard *keyboard;
    const struct Focal_KeyboardDelegate *delegate;
    void *context;
    void (*on_dismissed)(void *context);
    float width, height, tray_top;
    /* What was prepared ahead: every character, and the layer's keys (a
     * hash of their characters, 0 for none yet). */
    uint8_t prefetched;
    uint32_t prefetched_layer;
    uint16_t hold_key, delete_key;
    uint8_t pressed; /* 1 + the key a finger is on, or 0 */
    uint8_t held;    /* 1 + the key a long press began on, or 0 */
    uint8_t hold_taken;
    /* A long press on space moves the caret by the finger's travel from
     * where the caret was; one in the text moves it under the finger. */
    uint8_t trackpad, dragging_caret;
    float track_x, track_y, caret_x, caret_y;
    struct text_layout text;
};

/* Sizes follow the screen's height, from a 480-line layout. */
static float scaled(float height, float value) { return value * height / 480.0f; }

#define TRAY_LINES 330.0f

float Focal_TextKeyboard_trayHeight(float screen_height)
{
    return scaled(screen_height, TRAY_LINES);
}

int Focal_TextKeyboard_keyBox(const struct Focal_Keyboard *keyboard, unsigned int index,
                              float width, float height, struct Focal_KeyboardBox *out)
{
    if (!keyboard || index >= keyboard->key_count || index >= FOCAL_KEYBOARD_KEYS) return 0;
    const struct Focal_KeyboardKey *key = &keyboard->keys[index];
    const float screen = height / TRAY_LINES * 480.0f;
    const float side = scaled(screen, 6.0f), gap = scaled(screen, 7.0f);
    const float bar_top = scaled(screen, 6.0f), bar_height = scaled(screen, 38.0f);
    const float top = bar_top + bar_height + scaled(screen, 8.0f), row_gap = scaled(screen, 10.0f);
    const unsigned int rows = FOCAL_KEYBOARD_ROWS - 1u;
    const float key_height = (height - top - scaled(screen, 8.0f) - (float)(rows - 1u) * row_gap) /
        (float)rows;
    const float unit = (width - 2.0f * side + gap) / (float)FOCAL_KEYBOARD_ROW_UNITS;
    *out = (struct Focal_KeyboardBox){
        .x = side + (float)key->left * unit,
        .y = key->row ? top + (float)(key->row - 1u) * (key_height + row_gap) : bar_top,
        .width = (float)key->width * unit - gap,
        .height = key->row ? key_height : bar_height,
    };
    return 1;
}

/* The long-press strip over the key: one letter key's width per choice. */
static struct Focal_KeyboardBox strip_box(const struct keyboard_state *state, float *cell)
{
    const struct Focal_Keyboard *keyboard = state->keyboard;
    struct Focal_KeyboardBox key = {0}, strip;
    const float pad = scaled(state->height, 4.0f);
    (void)Focal_TextKeyboard_keyBox(keyboard, keyboard->alternatives_key, state->width,
                                    state->tray_top >= 0 ? state->height - state->tray_top : 0,
                                    &key);
    *cell = (state->width - scaled(state->height, 5.0f)) / 10.0f;
    strip.width = (float)keyboard->alternative_count * *cell + 2.0f * pad;
    strip.height = key.height + 2.0f * pad;
    strip.x = key.x + key.width / 2.0f - strip.width / 2.0f;
    if (strip.x + strip.width > state->width - pad) strip.x = state->width - pad - strip.width;
    if (strip.x < pad) strip.x = pad;
    strip.y = key.y - strip.height - scaled(state->height, 6.0f);
    return strip;
}

static Clay_TextElementConfig text_config(unsigned int size, Clay_Color color)
{
    return (Clay_TextElementConfig){.fontSize = (uint16_t)size, .textColor = color,
                                    .wrapMode = CLAY_TEXT_WRAP_NONE};
}

static Clay_String slice(const char *chars, unsigned int length)
{
    return (Clay_String){.length = (int32_t)length, .chars = chars};
}

static unsigned int text_size(const struct keyboard_state *state)
{
    return (unsigned int)scaled(state->height, 32.0f);
}

/* A character key's cap, its balloon while pressed, and a long press's
 * choices. */
static unsigned int key_size(const struct keyboard_state *state)
{
    return (unsigned int)scaled(state->height, 31.0f);
}

static unsigned int balloon_size(const struct keyboard_state *state)
{
    return (unsigned int)scaled(state->height, 44.0f);
}

static unsigned int choice_size(const struct keyboard_state *state)
{
    return (unsigned int)scaled(state->height, 34.0f);
}

static void prefetch(const char *text, unsigned int length, unsigned int size)
{
    Clay_TextElementConfig config = {.fontSize = (uint16_t)size};
    Focal_prefetchText((Clay_StringSlice){.length = (int32_t)length, .chars = text}, &config);
}

/* As a phone keyboard, ready before the first touch: the shown layer's
 * characters as they rise and as they are typed, then every character the
 * keyboard can show as another layer's caps and as long-press choices. A
 * new layer prepares its own characters again. */
static void prepare(struct keyboard_state *state, const struct Focal_Keyboard *keyboard)
{
    char layer[FOCAL_KEYBOARD_KEYS];
    unsigned int count = 0;
    uint32_t hash = 2166136261u;
    for (unsigned int i = 0; i < keyboard->key_count && i < FOCAL_KEYBOARD_KEYS; ++i) {
        const struct Focal_KeyboardKey *key = &keyboard->keys[i];
        if (key->kind != FOCAL_KEYBOARD_CHARACTER || !key->label[0]) continue;
        layer[count++] = key->label[0];
        hash = (hash ^ (unsigned char)key->label[0]) * 16777619u;
    }
    if (count && hash != state->prefetched_layer) {
        state->prefetched_layer = hash;
        prefetch(layer, count, balloon_size(state));
        prefetch(layer, count, text_size(state));
    }
    if (!state->prefetched && keyboard->characters) {
        const unsigned int all = (unsigned int)strlen(keyboard->characters);
        state->prefetched = 1;
        prefetch(keyboard->characters, all, key_size(state));
        prefetch(keyboard->characters, all, choice_size(state));
    }
}

/* Break the text into lines that fit `width`, at spaces where a word fits. */
static void lay_out_text(struct keyboard_state *state, float width)
{
    struct text_layout *layout = &state->text;
    const char *text = state->keyboard->text;
    Clay_TextElementConfig config = text_config(text_size(state), (Clay_Color){0});
    unsigned int length = (unsigned int)strlen(text), line = 0, start = 0, space = 0;
    float x = 0.0f;
    if (length > FOCAL_KEYBOARD_TEXT - 1u) length = FOCAL_KEYBOARD_TEXT - 1u;
    layout->length = (uint8_t)length;
    layout->starts[0] = 0;
    for (unsigned int i = 0; i < length; ++i) {
        layout->widths[i] = state->keyboard->letter_preview ?
            Focal_Monogram_letterWidth(text[i], text_size(state), 0) : Focal_measureText(
                (Clay_StringSlice){.length = 1, .chars = text + i, .baseChars = text + i}, &config).width;
        if (x + layout->widths[i] > width && i > start && line + 1u < MAX_LINES) {
            /* Wrap after the last space on the line, or here mid-word. */
            const unsigned int next = space > start ? space : i;
            layout->starts[++line] = (uint8_t)next;
            x = 0.0f;
            for (unsigned int j = next; j < i; ++j) x += layout->widths[j];
            start = next;
        }
        x += layout->widths[i];
        if (text[i] == ' ') space = i + 1u;
    }
    layout->lines = (uint8_t)(line + 1u);
    layout->starts[layout->lines] = (uint8_t)length;
}

static unsigned int line_of(const struct text_layout *layout, unsigned int cursor)
{
    unsigned int line = 0;
    while (line + 1u < layout->lines && cursor >= layout->starts[line + 1u]) ++line;
    return line;
}

static float x_in_line(const struct text_layout *layout, unsigned int line, unsigned int cursor)
{
    float x = 0.0f;
    for (unsigned int i = layout->starts[line]; i < cursor && i < layout->length; ++i)
        x += layout->widths[i];
    return x;
}

/* The caret place nearest the screen point x, y in the shown text. */
static unsigned int cursor_at(const struct keyboard_state *state, float x, float y)
{
    const struct text_layout *layout = &state->text;
    int row = (int)((y - layout->top) / layout->line_height);
    int line = (int)layout->first + (row < 0 ? 0 : row);
    if (line >= (int)layout->lines) line = (int)layout->lines - 1;
    if (line < 0) line = 0;
    const unsigned int start = layout->starts[line];
    unsigned int end = layout->starts[line + 1u];
    /* A wrapped line ends before the space it wrapped at. */
    if ((unsigned int)line + 1u < layout->lines && end > start &&
        state->keyboard->text[end - 1u] == ' ') --end;
    float edge = layout->left;
    for (unsigned int i = start; i < end; ++i) {
        if (x < edge + layout->widths[i] / 2.0f) return i;
        edge += layout->widths[i];
    }
    return end;
}

static void caret_point(const struct keyboard_state *state, float *x, float *y)
{
    const struct text_layout *layout = &state->text;
    const unsigned int line = line_of(layout, state->keyboard->cursor);
    *x = layout->left + x_in_line(layout, line, state->keyboard->cursor);
    *y = layout->top + ((float)line - (float)layout->first + 0.5f) * layout->line_height;
}

static void place_caret(struct keyboard_state *state, float x, float y)
{
    if (state->delegate && state->delegate->place)
        state->delegate->place(state->context, cursor_at(state, x, y));
}

static int key_at(const struct keyboard_state *state, float x, float y)
{
    const float tray_height = state->height - state->tray_top;
    y -= state->tray_top;
    for (unsigned int i = 0; state->keyboard && i < state->keyboard->key_count; ++i) {
        struct Focal_KeyboardBox box;
        if (!Focal_TextKeyboard_keyBox(state->keyboard, i, state->width, tray_height, &box))
            continue;
        /* Gaps between keys belong to the nearer key, as on a phone. */
        const float half_x = scaled(state->height, 3.5f), half_y = scaled(state->height, 5.0f);
        if (x >= box.x - half_x && x < box.x + box.width + half_x &&
            y >= box.y - half_y && y < box.y + box.height + half_y) return (int)i;
    }
    return -1;
}

static unsigned int choice_at(const struct keyboard_state *state, float x)
{
    float cell;
    const struct Focal_KeyboardBox strip = strip_box(state, &cell);
    const float offset = x - strip.x - scaled(state->height, 4.0f);
    int index = offset < 0 ? 0 : (int)(offset / cell);
    if (index >= state->keyboard->alternative_count) index = state->keyboard->alternative_count - 1;
    return (unsigned int)(index < 0 ? 0 : index);
}

static int tapped(void *context, const struct Focal_Gesture *gesture)
{
    struct keyboard_state *state = context;
    const int key = key_at(state, gesture->local_x, gesture->local_y);
    const int in_text = gesture->local_y < state->tray_top;
    if (gesture->phase == FOCAL_GESTURE_PRESSED) state->pressed = (uint8_t)(key + 1);
    else if (gesture->phase == FOCAL_GESTURE_UNPRESSED) state->pressed = 0;
    else if (gesture->phase == FOCAL_GESTURE_RECOGNIZED) {
        state->pressed = 0;
        if (key >= 0 && state->delegate && state->delegate->tap)
            state->delegate->tap(state->context, (unsigned int)key);
        else if (key < 0 && in_text) place_caret(state, gesture->local_x, gesture->local_y);
    }
    Focal_relayout(state);
    return 1;
}

static void end_hold(struct keyboard_state *state)
{
    state->held = state->pressed = state->hold_taken = 0;
    state->trackpad = state->dragging_caret = 0;
}

static int held(void *context, const struct Focal_Gesture *gesture)
{
    struct keyboard_state *state = context;
    const struct Focal_KeyboardDelegate *delegate = state->delegate;
    const int key = key_at(state, gesture->local_x, gesture->local_y);
    if (!delegate) return 1;
    switch (gesture->phase) {
    case FOCAL_GESTURE_BEGAN:
        if (key < 0 && gesture->local_y < state->tray_top) {
            state->dragging_caret = 1;
            place_caret(state, gesture->local_x, gesture->local_y);
            break;
        }
        if (key >= 0 && state->keyboard->keys[key].kind == FOCAL_KEYBOARD_SPACE) {
            state->trackpad = 1;
            state->track_x = gesture->local_x;
            state->track_y = gesture->local_y;
            caret_point(state, &state->caret_x, &state->caret_y);
            state->pressed = 0;
            break;
        }
        state->held = state->pressed = (uint8_t)(key + 1);
        state->hold_taken = (uint8_t)(key >= 0 && delegate->hold &&
                                      delegate->hold(state->context, (unsigned int)key));
        break;
    case FOCAL_GESTURE_CHANGED:
        if (state->dragging_caret) place_caret(state, gesture->local_x, gesture->local_y);
        else if (state->trackpad)
            place_caret(state, state->caret_x + gesture->local_x - state->track_x,
                        state->caret_y + gesture->local_y - state->track_y);
        else if (state->keyboard->alternative_count && delegate->choose)
            delegate->choose(state->context, choice_at(state, gesture->local_x));
        else state->pressed = (uint8_t)(key + 1);
        break;
    case FOCAL_GESTURE_ENDED:
        if (state->trackpad || state->dragging_caret) {
            /* The caret stays where the finger left it. */
        } else if (state->keyboard->alternative_count) {
            if (delegate->choose) delegate->choose(state->context, choice_at(state, gesture->local_x));
            if (delegate->release) delegate->release(state->context, 1);
        } else if (!state->hold_taken && key >= 0 && delegate->tap) {
            /* A key without choices types when the finger lifts. */
            delegate->tap(state->context, (unsigned int)key);
        }
        end_hold(state);
        break;
    case FOCAL_GESTURE_CANCELED:
        if (state->keyboard->alternative_count && delegate->release)
            delegate->release(state->context, 0);
        end_hold(state);
        break;
    default:
        break;
    }
    Focal_relayout(state);
    return 1;
}

static void button(struct keyboard_state *state, unsigned int which)
{
    if (state->delegate && state->delegate->button)
        state->delegate->button(state->context, which);
    Focal_relayout(state);
}
static void on_move(void *context, int delta)
{ button(context, delta < 0 ? FOCAL_KEYBOARD_LEFT : FOCAL_KEYBOARD_RIGHT); }
static void on_step(void *context, int steps, uint8_t dial)
{
    /* The dial moves the caret. */
    if (dial) button(context, steps < 0 ? FOCAL_KEYBOARD_CARET_BACKWARD : FOCAL_KEYBOARD_CARET_FORWARD);
    else button(context, steps > 0 ? FOCAL_KEYBOARD_UP : FOCAL_KEYBOARD_DOWN);
}
static void on_accept(void *context) { button(context, FOCAL_KEYBOARD_ACTIVATE); }
static void on_cancel(void *context) { button(context, FOCAL_KEYBOARD_BACK); }
static int on_key(void *context, unsigned int key)
{
    struct keyboard_state *state = context;
    if (state->hold_key && key == state->hold_key) button(state, FOCAL_KEYBOARD_HOLD);
    else if (state->delete_key && key == state->delete_key) button(state, FOCAL_KEYBOARD_DELETE_BACKWARD);
    else return state->keyboard->over_picture;
    return 1;
}
static void dismiss(void *context) { button(context, FOCAL_KEYBOARD_BACK); }
static void back_tapped(void *context) { button(context, FOCAL_KEYBOARD_BACK); }
static void dismissed(void *context)
{
    struct keyboard_state *state = context;
    if (state->on_dismissed) state->on_dismissed(state->context);
}

static void icon(unsigned int id, float size, Clay_Color tint)
{
    CLAY(FOCAL_ID("icon"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(size), CLAY_SIZING_FIXED(size)}},
        .backgroundColor = tint,
        .image = {.imageData = (void *)(uintptr_t)id},
    }) {}
}

/* The text as a document: light lines on the page's background, the lines
 * around the caret, and its blinking caret in the accent while the text is
 * being edited. */
static void document(struct keyboard_state *state, const struct Focal_Theme *theme, uint32_t page,
                     Clay_Color accent, int over_picture)
{
    const struct Focal_Keyboard *keyboard = state->keyboard;
    struct text_layout *layout = &state->text;
    const float margin = (float)theme->content_padding_left + scaled(state->height, 6.0f);
    const unsigned int size = text_size(state);
    const float preview_size = scaled(state->height, 52.0f);
    const float preview_space = keyboard->letter_preview ? preview_size + scaled(state->height, 14.0f) : 0;
    Clay_TextElementConfig affix_config = text_config(size, theme->text_disabled);
    const float affix_gap = scaled(state->height, 4.0f);
    const unsigned int prefix_length = (unsigned int)strlen(keyboard->prefix);
    const unsigned int suffix_length = (unsigned int)strlen(keyboard->suffix);
    const float prefix_width = prefix_length ? Focal_measureText(
        (Clay_StringSlice){.length = (int32_t)prefix_length, .chars = keyboard->prefix,
                           .baseChars = keyboard->prefix}, &affix_config).width + affix_gap : 0.0f;
    lay_out_text(state, state->width - 2.0f * margin - preview_space - prefix_width);
    const unsigned int caret_line = line_of(layout, keyboard->cursor);
    layout->first = (uint8_t)(caret_line >= VISIBLE_LINES ? caret_line + 1u - VISIBLE_LINES : 0u);
    layout->left = margin + preview_space + prefix_width;
    layout->top = (float)theme->title_height + scaled(state->height, 10.0f);
    layout->line_height = scaled(state->height, 42.0f);
    const float height = state->tray_top - theme->title_height;
    const struct Focal_Material material = Focal_Material_surface(theme->material, FOCAL_SURFACE_TEXT_AREA);
    CLAY(FOCAL_ID("document"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), over_picture ? CLAY_SIZING_FIXED(height) : CLAY_SIZING_FIT(0)},
                   .padding = {(uint16_t)margin, (uint16_t)margin,
                               (uint16_t)scaled(state->height, 10.0f), 0},
                   .childGap = keyboard->letter_preview ? (uint16_t)scaled(state->height, 14.0f) : 0},
        FOCAL_MATERIAL_FILL(over_picture ? material : (struct Focal_Material){{0}}),
    }) {
        if (keyboard->letter_preview) Focal_Monogram(keyboard->text, preview_size, theme->text);
        CLAY(FOCAL_ID("lines"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            for (unsigned int line = layout->first;
                 line < layout->lines && line < layout->first + VISIBLE_LINES; ++line) {
                const unsigned int start = layout->starts[line], end = layout->starts[line + 1u];
                FOCAL_KEYED(line) {
                    CLAY(FOCAL_ID("line"), {
                        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(layout->line_height)},
                                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER},
                                   .childGap = (uint16_t)affix_gap},
                    }) {
                        /* The field's fixed prefix on the first line and its fixed
                         * suffix after the last one, dim and never edited. */
                        if (line == 0 && prefix_length)
                            CLAY_TEXT(slice(keyboard->prefix, prefix_length), affix_config);
                        if (end > start && keyboard->letter_preview)
                            Focal_Monogram_letters(keyboard->text + start, end - start, size, 0, theme->text);
                        else if (end > start)
                            CLAY_TEXT(slice(keyboard->text + start, end - start), text_config(size, theme->text));
                        if (line + 1u == layout->lines && suffix_length)
                            CLAY_TEXT(slice(keyboard->suffix, suffix_length), affix_config);
                    }
                }
            }
        }
        float x, y;
        caret_point(state, &x, &y);
        const float caret_width = scaled(state->height, 3.0f), caret_height = scaled(state->height, 36.0f);
        if (!keyboard->waiting) CLAY(FOCAL_ID("caret-place"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
            .floating = {.offset = {x - caret_width / 2.0f, y - caret_height / 2.0f},
                         .parentId = page, .attachTo = CLAY_ATTACH_TO_ELEMENT_WITH_ID,
                         .zIndex = FOCAL_KEYBOARD_Z + 1},
        }) {
            FOCAL_CARET("caret", .color = accent, .width = caret_width, .height = caret_height,
                        .rest = (uint32_t)keyboard->cursor << 8 | (uint32_t)layout->length);
        }
    }
}

/* Between the caret keys: what the hold key does to the focused key. */
static void hold_hint(const struct keyboard_state *state, const struct Focal_Theme *theme)
{
    const struct Focal_Keyboard *keyboard = state->keyboard;
    struct Focal_KeyboardBox left, right;
    struct Focal_KeyCaption key;
    if (!state->hold_key || !keyboard->focus_visible || !keyboard->hint[0] ||
        keyboard->alternative_count || state->trackpad || keyboard->key_count < 2u ||
        !Focal_TextKeyboard_keyBox(keyboard, 0, state->width, state->height - state->tray_top, &left) ||
        !Focal_TextKeyboard_keyBox(keyboard, 1, state->width, state->height - state->tray_top, &right))
        return;
    const struct Focal_FooterHint hint = {.glyph_role = FOCAL_FOOTER_GLYPH_Q_LONG_PRESS,
                                          .text = keyboard->hint};
    char *caption = Focal_layoutText(FOCAL_TEXT_BYTES);
    if (!caption || Focal__keyCaption(theme, &hint, caption, FOCAL_TEXT_BYTES, &key) ||
        !key.label[0]) return;
    CLAY(FOCAL_ID("hint"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(right.x - left.x - left.width),
                              CLAY_SIZING_FIXED(left.height)},
                   .childGap = theme->key_action.glyph_gap,
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.offset = {left.x + left.width, left.y}, .attachTo = CLAY_ATTACH_TO_PARENT,
                     .zIndex = FOCAL_KEYBOARD_Z + 2},
    }) {
        key_cap(FOCAL_ID("hint-key"), &key, theme);
        CLAY_TEXT(slice(key.caption, (unsigned int)strlen(key.caption)),
                  text_config(theme->title_total_size, HINT));
    }
}

/* A caret key: its direction, and the command dial turning that way, which
 * moves the caret too. */
static void caret_face(int left, float size, Clay_Color ink)
{
    CLAY(FOCAL_ID("caret-face"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)},
                   .childGap = (uint16_t)(size / 4.0f),
                   .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
    }) {
        FOCAL_KEYED(0) { icon(left ? X70_ICON_CARET_LEFT : X70_ICON_DIAL_RIGHT, size, ink); }
        FOCAL_KEYED(1) { icon(left ? X70_ICON_DIAL_LEFT : X70_ICON_CARET_RIGHT, size, ink); }
    }
}

static int light(const struct Focal_KeyboardKey *key)
{
    return key->kind == FOCAL_KEYBOARD_CHARACTER || key->kind == FOCAL_KEYBOARD_SPACE;
}

static void key_face(const struct keyboard_state *state, unsigned int index,
                     const struct Focal_Theme *theme, Clay_Color accent, int over_picture)
{
    const struct Focal_Keyboard *keyboard = state->keyboard;
    const struct Focal_KeyboardKey *key = &keyboard->keys[index];
    struct Focal_KeyboardBox box;
    const float tray_height = state->height - state->tray_top;
    if (!Focal_TextKeyboard_keyBox(keyboard, index, state->width, tray_height, &box)) return;
    const int pressed = state->pressed == index + 1u;
    const int shifted = key->kind == FOCAL_KEYBOARD_SHIFT && keyboard->shift != FOCAL_KEYBOARD_SHIFT_OFF;
    const int ready = key->kind == FOCAL_KEYBOARD_RETURN && keyboard->accepts;
    Clay_Color face = light(key) ? LETTER_KEY : FUNCTION_KEY, ink = theme->text;
    if (pressed) face = light(key) ? FUNCTION_KEY : LETTER_KEY;
    if (shifted) { face = theme->text; ink = theme->text_selected; }
    if (ready) face = accent;
    if (key->kind == FOCAL_KEYBOARD_RETURN && !ready) ink = theme->text_disabled;
    const int focused = keyboard->focus_visible && keyboard->focus == index && !state->trackpad;
    const float radius = scaled(state->height, 8.0f);
    Clay_CornerRadius corners = CLAY_CORNER_RADIUS(radius);
    Clay_BorderElementConfig edge = {.color = theme->text,
        .width = CLAY_BORDER_OUTSIDE(focused ? (uint16_t)scaled(state->height, 3.0f) : 0)};
    struct Focal_Material plate = {0};
    if (over_picture) {
        const enum Focal_MaterialRole role = light(key) != pressed ? FOCAL_SURFACE_KEY : FOCAL_SURFACE_SPECIAL_KEY;
        const struct Focal_Material material = Focal_Material_surface(theme->material, role);
        if (key->kind != FOCAL_KEYBOARD_RETURN) { plate = material; face = material.fill; }
        else face = accent;
        ink = theme->text;
        corners = Focal_Material_corners(theme->material, radius);
        edge = focused ? Focal_Material_surface(theme->material, FOCAL_SURFACE_KEY_FOCUS).edge : material.edge;
    }
    CLAY(FOCAL_ID("key"), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(box.width), CLAY_SIZING_FIXED(box.height)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.offset = {box.x, box.y}, .attachTo = CLAY_ATTACH_TO_PARENT,
                     .zIndex = FOCAL_KEYBOARD_Z + 2},
        FOCAL_MATERIAL_FILL(plate.gradient ? plate : (struct Focal_Material){face}),
        .cornerRadius = corners,
        .border = edge,
        .interactive = true,
    }) {
        Focal_Material_lines(plate, corners.topLeft);
        /* As a trackpad the keys are blank. */
        const float glyph = scaled(state->height, key->row ? 30.0f : 26.0f);
        if (state->trackpad) {}
        else if (key->kind == FOCAL_KEYBOARD_SHIFT)
            icon(keyboard->shift == FOCAL_KEYBOARD_SHIFT_LOCKED ? X70_ICON_CAPS_LOCK :
                 keyboard->shift == FOCAL_KEYBOARD_SHIFT_ONCE ? X70_ICON_SHIFT_ON : X70_ICON_SHIFT,
                 glyph, ink);
        else if (key->kind == FOCAL_KEYBOARD_DELETE) icon(X70_ICON_DELETE, glyph, ink);
        else if (key->kind == FOCAL_KEYBOARD_CARET_LEFT || key->kind == FOCAL_KEYBOARD_CARET_RIGHT)
            caret_face(key->kind == FOCAL_KEYBOARD_CARET_LEFT, glyph, ink);
        else if (key->label[0] && key->kind == FOCAL_KEYBOARD_CHARACTER && keyboard->letter_preview)
            Focal_Monogram_letters(key->label, 1, key_size(state), 0, ink);
        else if (key->label[0] && !(keyboard->letter_preview && key->kind == FOCAL_KEYBOARD_SPACE))
            CLAY_TEXT(slice(key->label, (unsigned int)strlen(key->label)),
                      text_config(key->kind == FOCAL_KEYBOARD_CHARACTER ?
                                  key_size(state) : theme->title_total_size, ink));
    }
}

static struct Focal_LayerShadow popup_shadow(const struct keyboard_state *state)
{
    return (struct Focal_LayerShadow){
        .color = {0, 0, 0, POPUP_SHADOW_ALPHA},
        .radius = (unsigned int)scaled(state->height, 14.0f),
        .offset_y = (int)scaled(state->height, 4.0f),
    };
}

/* A pressed character rises over its key, larger. */
static void balloon(const struct keyboard_state *state, const struct Focal_Theme *theme, int over_picture)
{
    const struct Focal_Keyboard *keyboard = state->keyboard;
    const unsigned int index = state->pressed - 1u;
    struct Focal_KeyboardBox box;
    if (!state->pressed || keyboard->alternative_count || index >= keyboard->key_count ||
        keyboard->keys[index].kind != FOCAL_KEYBOARD_CHARACTER ||
        !Focal_TextKeyboard_keyBox(keyboard, index, state->width, state->height - state->tray_top, &box))
        return;
    const float grow = scaled(state->height, 9.0f);
    float x = box.x - grow;
    const float width = box.width + 2.0f * grow, height = box.height * 1.25f;
    const float radius = scaled(state->height, 10.0f);
    const struct Focal_Material material = Focal_Material_surface(theme->material, FOCAL_SURFACE_KEY);
    if (x < 2.0f) x = 2.0f;
    if (x + width > state->width - 2.0f) x = state->width - 2.0f - width;
    CLAY(FOCAL_ID("balloon-place"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
        .floating = {.offset = {x, box.y - height - scaled(state->height, 4.0f)},
                     .attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = FOCAL_KEYBOARD_Z + 4},
    }) {
        const struct Focal_LayerShadow shadow = popup_shadow(state);
        FOCAL_DROP_SHADOW("balloon-shadow", .color = shadow.color, .radius = shadow.radius,
                          .offset_y = shadow.offset_y) {
            CLAY(FOCAL_ID("balloon"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)},
                           .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                FOCAL_MATERIAL_FILL(over_picture ? material : (struct Focal_Material){LETTER_KEY}),
                .cornerRadius = over_picture ? Focal_Material_corners(theme->material, radius) : CLAY_CORNER_RADIUS(radius),
            }) {
                const char *label = keyboard->keys[index].label;
                CLAY_TEXT(slice(label, (unsigned int)strlen(label)),
                          text_config(balloon_size(state), theme->text));
            }
        }
    }
}

/* A long press's choices, as iOS shows them: the key's color, the chosen
 * one a little lighter. */
static void choices(const struct keyboard_state *state, const struct Focal_Theme *theme, int over_picture)
{
    const struct Focal_Keyboard *keyboard = state->keyboard;
    float cell;
    if (!keyboard->alternative_count) return;
    const struct Focal_KeyboardBox strip = strip_box(state, &cell);
    const float pad = scaled(state->height, 4.0f);
    const float radius = scaled(state->height, 10.0f);
    const float cell_radius = scaled(state->height, 7.0f);
    const struct Focal_Material material = Focal_Material_surface(theme->material, FOCAL_SURFACE_KEY);
    const struct Focal_Material focus = Focal_Material_surface(theme->material, FOCAL_SURFACE_KEY_FOCUS);
    CLAY(FOCAL_ID("choices-place"), {
        .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIT(0)}},
        .floating = {.offset = {strip.x, strip.y}, .attachTo = CLAY_ATTACH_TO_PARENT,
                     .zIndex = FOCAL_KEYBOARD_Z + 4},
    }) {
        const struct Focal_LayerShadow shadow = popup_shadow(state);
        FOCAL_DROP_SHADOW("choices-shadow", .color = shadow.color, .radius = shadow.radius,
                          .offset_y = shadow.offset_y) {
            CLAY(FOCAL_ID("choices"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(strip.width), CLAY_SIZING_FIXED(strip.height)},
                           .padding = CLAY_PADDING_ALL((uint16_t)pad)},
                FOCAL_MATERIAL_FILL(over_picture ? material : (struct Focal_Material){LETTER_KEY}),
                .cornerRadius = over_picture ? Focal_Material_corners(theme->material, radius) : CLAY_CORNER_RADIUS(radius),
            }) {
                for (unsigned int i = 0; i < keyboard->alternative_count && i < FOCAL_KEYBOARD_ALTERNATIVES; ++i) {
                    FOCAL_KEYED(i) {
                        CLAY(FOCAL_ID("choice"), {
                            .layout = {.sizing = {CLAY_SIZING_FIXED(cell), CLAY_SIZING_GROW(0)},
                                       .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
                            .backgroundColor = !over_picture && i == keyboard->alternative ? CHOSEN : (Clay_Color){0},
                            .cornerRadius = over_picture ? Focal_Material_corners(theme->material, cell_radius) : CLAY_CORNER_RADIUS(cell_radius),
                            .border = over_picture && i == keyboard->alternative ? focus.edge : (Clay_BorderElementConfig){{0}},
                        }) {
                            CLAY_TEXT(slice(keyboard->alternatives + i, 1),
                                      text_config(choice_size(state), theme->text));
                        }
                    }
                }
            }
        }
    }
}

void Focal_TextKeyboard(struct Focal_TextKeyboardProps props)
{
    FOCAL_COMPONENT(TextKeyboard) {
        struct keyboard_state *state = FOCAL_STATE(struct keyboard_state);
        const struct Focal_Theme *theme = Focal_theme();
        if (!state || !props.keyboard || !theme) return;
        const Clay_Dimensions screen = Focal_screenSize();
        const Clay_Color accent = props.keyboard->over_picture ?
            Focal_Material_surface(theme->material, FOCAL_SURFACE_CONFIRM).fill :
            Focal_Theme_accent(theme, props.accent);
        state->keyboard = props.keyboard;
        state->delegate = props.delegate;
        state->context = props.context;
        state->on_dismissed = props.on_dismissed;
        state->hold_key = props.hold_key;
        state->delete_key = props.delete_key;
        state->width = screen.width;
        state->height = screen.height;
        state->tray_top = screen.height - Focal_TextKeyboard_trayHeight(screen.height);
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("keyboard");
        const Clay_ElementId keys = FOCAL_ID("keys");
        const struct Focal_ControlProps control = {
            .on_move = on_move, .on_step = on_step, .on_accept = on_accept,
            .on_cancel = on_cancel, .on_key = on_key, .context = state, .dial_steps = 1,
        };
        const struct Focal_PresentationStyle style = {
            .push = {props.keyboard->over_picture ? 0.0f : theme->push_sheet_scrim.a / 255.0f, 1.0f, 0.0f},
            .scrim_color = {0, 0, 0, 255},
            .z = FOCAL_KEYBOARD_Z,
        };
        const struct Focal_PresentationProps presentation = {
            .presented = props.presented,
            .attach_to_root = 1,
            .attach = {.element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP},
            .panel_size = {screen.width, screen.height},
            .panel_background = props.keyboard->over_picture ? (Clay_Color){0} : theme->background,
            .closed_offset = screen.width,
            .focus_id = keys.id,
            .dismiss_direction = 0xff,
            .on_dismiss = dismiss,
            .on_dismissed = dismissed,
            .context = state,
        };
        if (Focal_Presentation_open(id, &style, &presentation)) {
            if (!props.keyboard->waiting) prepare(state, props.keyboard);
            FOCAL_CONTROL(keys, &control, .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                          .layoutDirection = CLAY_TOP_TO_BOTTOM) {
                (void)Focal_Gesture_attach(keys.id, FOCAL_GESTURE_TAP, 0, tapped, state);
                (void)Focal_Gesture_attach(keys.id, FOCAL_GESTURE_LONG_PRESS, 0, held, state);
                FOCAL_FULL_PAGE_TITLE(.title = &props.keyboard->title,
                                      .appearance = props.keyboard->over_picture ? FOCAL_TITLE_APPEARANCE_MATERIAL_FULL_PAGE :
                                          FOCAL_TITLE_APPEARANCE_LIVE_FULL_PAGE);
                FOCAL_BACK_BUTTON(.on_back = back_tapped, .context = state,
                                  .z_index = FOCAL_KEYBOARD_Z + 1);
                document(state, theme, keys.id, accent, props.keyboard->over_picture);
                if (!props.keyboard->waiting) CLAY(FOCAL_ID("tray"), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(screen.width), CLAY_SIZING_FIXED(
                        Focal_TextKeyboard_trayHeight(screen.height))}},
                    .floating = {.offset = {0, state->tray_top}, .attachTo = CLAY_ATTACH_TO_PARENT,
                                 .zIndex = FOCAL_KEYBOARD_Z + 1},
                    FOCAL_MATERIAL_FILL(props.keyboard->over_picture ?
                        Focal_Material_surface(theme->material, FOCAL_SURFACE_TRAY) :
                        (struct Focal_Material){TRAY}),
                }) {
                    for (unsigned int i = 0; i < props.keyboard->key_count && i < FOCAL_KEYBOARD_KEYS; ++i)
                        FOCAL_KEYED(i) { key_face(state, i, theme, accent, props.keyboard->over_picture); }
                    hold_hint(state, theme);
                    balloon(state, theme, props.keyboard->over_picture);
                    choices(state, theme, props.keyboard->over_picture);
                }
            }
            Focal_Presentation_close();
        }
    }
}

void (*const Focal_TextEntryDrawKeyboard)(struct Focal_TextKeyboardProps props) = Focal_TextKeyboard;
