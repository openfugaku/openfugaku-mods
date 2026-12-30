#include "NumberPad.h"
#include "components_internal.h"
#include "focal_control.h"
#include "focal_presentation.h"
#include "x70_icons.h"
#include <string.h>

enum { PAD_WIDTH = 276, PAD_INSET = 8, PAD_GAP = 6, PAD_KEYS = 14, PAD_OK = 13, PAD_DELETE = 12 };
enum { PAD_TEXT = 16 };

/* U+2212 MINUS SIGN leads a negative value, as the camera prints it. */
static const char minus[] = "\xe2\x88\x92";
static const char *const labels[PAD_KEYS] = {"7", "8", "9", "4", "5", "6", "1", "2", "3",
    "\xc2\xb1", "0", ".", "", "OK"};

struct number_pad {
    struct Focal_NumberPadProps props;
    uint32_t control_id;
    char text[PAD_TEXT];
    uint8_t at, fresh, was_presented;
};

/* Each key's row and first and last column; OK spans two. */
static void place(unsigned int at, unsigned int *row, unsigned int *from, unsigned int *to)
{
    *row = at < 12 ? at / 3 : 4;
    *from = at < 12 ? at % 3 : at == PAD_DELETE ? 0 : 1;
    *to = at < 12 ? at % 3 : at == PAD_DELETE ? 0 : 2;
}

unsigned int Focal_NumberPad_step(unsigned int at, unsigned int direction)
{
    unsigned int row, from, to;
    if (at >= PAD_KEYS) return 0;
    place(at, &row, &from, &to);
    const int column = direction == 2 ? (int)from - 1 : direction == 3 ? (int)to + 1 : (int)from;
    const int next_row = (int)row + (direction == 0 ? -1 : direction == 1 ? 1 : 0);
    for (unsigned int key = 0; key < PAD_KEYS; ++key) {
        place(key, &row, &from, &to);
        if ((int)row == next_row && (int)from <= column && column <= (int)to) return key;
    }
    return at;
}

static int negative(const char *text) { return !strncmp(text, minus, sizeof minus - 1); }

void Focal_NumberPad_type(char *text, unsigned int capacity, int fresh, unsigned int at,
                          int decimals)
{
    const unsigned int length = (unsigned int)strlen(text);
    if (at == 9) {
        if (negative(text)) memmove(text, text + sizeof minus - 1, length - (sizeof minus - 1) + 1);
        else if (length + sizeof minus <= capacity) {
            memmove(text + sizeof minus - 1, text, length + 1);
            memcpy(text, minus, sizeof minus - 1);
        }
        return;
    }
    if (fresh) text[0] = 0;
    unsigned int used = (unsigned int)strlen(text);
    if (at == PAD_DELETE) {
        if (!used) return;
        /* A minus sign goes whole. */
        if (used == sizeof minus - 1 && negative(text)) text[0] = 0;
        else text[used - 1] = 0;
        return;
    }
    if (at == 11) {
        if (!decimals || strchr(text, '.')) return;
        const unsigned int digits = used - (negative(text) ? sizeof minus - 1 : 0);
        if (!digits && used + 1 < capacity) text[used++] = '0';
        if (used + 1 < capacity) { text[used++] = '.'; text[used] = 0; }
        return;
    }
    if (at >= 11 || used + 1 >= capacity || used >= 7 + (negative(text) ? sizeof minus - 1 : 0)) return;
    text[used] = labels[at][0];
    text[used + 1] = 0;
}

int Focal_NumberPad_value(const char *text, float *value)
{
    const int sign = negative(text);
    const char *at = text + (sign ? sizeof minus - 1 : 0);
    float whole = 0.0f, scale = 0.0f;
    int digits = 0;
    for (; *at; ++at) {
        if (*at == '.') { if (scale) return 0; scale = 1.0f; continue; }
        if (*at < '0' || *at > '9') return 0;
        whole = whole * 10.0f + (float)(*at - '0');
        if (scale) scale *= 10.0f;
        ++digits;
    }
    if (!digits) return 0;
    *value = (sign ? -whole : whole) / (scale ? scale : 1.0f);
    return 1;
}

static void format(char *out, float value, int decimals)
{
    const int negative_value = value < 0.0f;
    const float magnitude = negative_value ? -value : value;
    unsigned int whole, fraction = 0, length = 0;
    if (decimals) {
        const unsigned int hundredths = (unsigned int)(magnitude * 100.0f + 0.5f);
        whole = hundredths / 100;
        fraction = hundredths % 100;
    } else whole = (unsigned int)(magnitude + 0.5f);
    if (negative_value && (whole || fraction)) { memcpy(out, minus, sizeof minus - 1); length = sizeof minus - 1; }
    char digits[8];
    unsigned int count = 0;
    do { digits[count++] = (char)('0' + whole % 10); whole /= 10; } while (whole && count < sizeof digits);
    while (count) out[length++] = digits[--count];
    if (decimals) {
        out[length++] = '.';
        out[length++] = (char)('0' + fraction / 10);
        out[length++] = (char)('0' + fraction % 10);
    }
    out[length] = 0;
}

static void finish(struct number_pad *pad)
{
    const struct Focal_NumberPadDelegate *delegate = pad->props.delegate;
    float value;
    if (!Focal_NumberPad_value(pad->text, &value)) {
        if (delegate->dismiss) delegate->dismiss(pad->props.context);
        return;
    }
    if (value < pad->props.minimum) value = pad->props.minimum;
    if (value > pad->props.maximum) value = pad->props.maximum;
    if (pad->props.step > 0.0f) {
        const float steps = value / pad->props.step;
        value = (float)(int)(steps + (steps < 0.0f ? -0.5f : 0.5f)) * pad->props.step;
    }
    if (delegate->done) delegate->done(pad->props.context, value);
}

static void press(struct number_pad *pad, unsigned int at)
{
    pad->at = (uint8_t)at;
    if (at == PAD_OK) { finish(pad); return; }
    if (at == 11 && !pad->props.decimals) return;
    Focal_NumberPad_type(pad->text, sizeof pad->text, pad->fresh && at != 9, at, pad->props.decimals);
    pad->fresh = 0;
    Focal_relayout(pad);
}

static void move(void *context, int delta)
{
    struct number_pad *pad = context;
    pad->at = (uint8_t)Focal_NumberPad_step(pad->at, delta < 0 ? 2 : 3);
    Focal_relayout(pad);
}

static void step(void *context, int amount, uint8_t dial)
{
    struct number_pad *pad = context;
    if (dial) {
        const int at = (int)pad->at + amount;
        pad->at = (uint8_t)(at < 0 ? 0 : at >= PAD_KEYS ? PAD_KEYS - 1 : at);
    } else pad->at = (uint8_t)Focal_NumberPad_step(pad->at, amount > 0 ? 0 : 1);
    Focal_relayout(pad);
}

static void accept(void *context) { struct number_pad *pad = context; press(pad, pad->at); }

static void dismiss(void *context)
{
    const struct number_pad *pad = context;
    if (pad->props.delegate->dismiss) pad->props.delegate->dismiss(pad->props.context);
}

static void dismissed(void *context)
{
    const struct number_pad *pad = context;
    if (pad->props.delegate->dismissed) pad->props.delegate->dismissed(pad->props.context);
}

static int app_key(void *context, unsigned int key)
{
    (void)context;
    (void)key;
    return 1;
}

static void tap(void *context, uint32_t element)
{
    struct number_pad *pad = context;
    for (unsigned int key = 0; key < PAD_KEYS; ++key)
        if (Focal_childID(pad->control_id, key + 1u) == element) { press(pad, key); return; }
}

static void line(const char *text, unsigned int size, Clay_Color ink, uint16_t font)
{
    CLAY_TEXT(Focal_text(text, strlen(text)), CLAY_TEXT_CONFIG({
        .fontSize = size, .fontId = font, .textColor = ink, .wrapMode = CLAY_TEXT_WRAP_NONE}));
}

static void header(const struct number_pad *pad, const struct Focal_Theme *theme)
{
    Clay_Color dim = theme->text, faint = theme->text;
    dim.a *= 0.7f;
    faint.a *= 0.5f;
    char minimum[16], maximum[16], range[40];
    format(minimum, pad->props.minimum, pad->props.decimals);
    format(maximum, pad->props.maximum, pad->props.decimals);
    strcpy(range, minimum);
    strcat(range, " to ");
    strcat(range, maximum);
    CLAY(FOCAL_ID("header"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = PAD_GAP,
                   .padding = {.left = 6, .right = 6, .top = 2, .bottom = 4},
                   .childAlignment = {.x = CLAY_ALIGN_X_RIGHT}},
    }) {
        CLAY(FOCAL_ID("name"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)}}}) {
            line(pad->props.name ? pad->props.name : "", 24, dim, 0);
        }
        CLAY(FOCAL_ID("typed"), {
            .layout = {.sizing = {CLAY_SIZING_FIT(0), CLAY_SIZING_FIXED(30)}, .childGap = 2,
                       .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}},
        }) {
            line(pad->text, 30, theme->text, 1);
            CLAY(FOCAL_ID("caret"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(3), CLAY_SIZING_FIXED(28)}},
                .backgroundColor = theme->text,
            }) {}
        }
        line(range, 23, faint, 0);
    }
}

static void key(const struct number_pad *pad, const struct Focal_Theme *theme, unsigned int at)
{
    const enum Focal_MaterialRole role = at == PAD_OK ? FOCAL_SURFACE_CONFIRM :
        at == 9 || at == 11 || at == PAD_DELETE ? FOCAL_SURFACE_SPECIAL_KEY : FOCAL_SURFACE_KEY;
    const struct Focal_Material fill = Focal_Material_surface(theme->material, role);
    const struct Focal_Material focus = Focal_Material_surface(theme->material, FOCAL_SURFACE_FOCUS);
    Clay_Color ink = theme->text;
    if (at == 11 && !pad->props.decimals) ink.a *= 0.25f;
    CLAY((Clay_ElementId){.id = Focal_childID(pad->control_id, at + 1u)}, {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .childAlignment = {.x = CLAY_ALIGN_X_CENTER, .y = CLAY_ALIGN_Y_CENTER}},
        FOCAL_MATERIAL_FILL(fill),
        .border = pad->at == at ? focus.edge : fill.edge,
        .cornerRadius = Focal_Material_corners(theme->material, 10),
        .interactive = true,
    }) {
        if (at == PAD_DELETE) FOCAL_VECTOR_ICON(.id = X70_ICON_DELETE, .width = 28, .height = 28, .color = ink);
        else line(labels[at], 24, ink, 0);
    }
}

void Focal_NumberPad(struct Focal_NumberPadProps props)
{
    if (!props.delegate) return;
    FOCAL_COMPONENT(NumberPad) {
        const Clay_ElementId id = props.id ? (Clay_ElementId){.id = props.id} : FOCAL_ID("pad");
        struct number_pad *pad = FOCAL_STATE(struct number_pad);
        const struct Focal_Theme *theme = Focal_theme();
        if (!pad || !theme) return;
        if (props.presented && !pad->was_presented) {
            format(pad->text, props.value, props.decimals);
            pad->at = PAD_OK;
            pad->fresh = 1;
        }
        pad->was_presented = props.presented;
        pad->props = props;
        const Clay_ElementId control = FOCAL_ID("control");
        pad->control_id = control.id;
        const struct Focal_ControlProps input = {.on_move = move, .on_step = step,
            .on_accept = accept, .on_cancel = dismiss, .on_tap = tap, .on_key = app_key,
            .context = pad, .dial_steps = 1};
        const Clay_Dimensions screen = Focal_screenSize();
        const struct Focal_PresentationStyle style = {.push = {.underneath_scale = 1.0f},
            .z = FOCAL_POPUP_OUTSIDE_Z};
        const struct Focal_PresentationProps presentation = {
            .presented = props.presented, .attach_to_root = 1,
            .attach = {.element = CLAY_ATTACH_POINT_LEFT_TOP, .parent = CLAY_ATTACH_POINT_LEFT_TOP},
            .panel_offset = {screen.width - PAD_WIDTH, 0}, .panel_size = {PAD_WIDTH, screen.height},
            .closed_offset = PAD_WIDTH, .dismiss_direction = 0xff,
            .focus_id = control.id, .on_dismiss = dismiss, .on_dismissed = dismissed, .context = pad,
        };
        const struct Focal_Material panel = Focal_Material_surface(theme->material, FOCAL_SURFACE_PANEL);
        if (Focal_Presentation_open(id, &style, &presentation)) {
            FOCAL_CONTROL(control, &input, .sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}) {
                CLAY(FOCAL_ID("sheet"), {
                    .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                               .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = PAD_GAP,
                               .padding = CLAY_PADDING_ALL(PAD_INSET)},
                    FOCAL_MATERIAL_FILL(panel), .border = panel.edge,
                }) {
                    header(pad, theme);
                    for (unsigned int row = 0; row < 5; ++row) FOCAL_KEYED(row) {
                        CLAY(FOCAL_ID("keys"), {
                            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                                       .childGap = PAD_GAP},
                        }) {
                            if (row < 4) for (unsigned int column = 0; column < 3; ++column) key(pad, theme, row * 3 + column);
                            else {
                                CLAY(FOCAL_ID("delete-cell"), {.layout = {.sizing = {
                                    CLAY_SIZING_FIXED((PAD_WIDTH - 2 * PAD_INSET - 2 * PAD_GAP) / 3.0f), CLAY_SIZING_GROW(0)}}}) { key(pad, theme, PAD_DELETE); }
                                key(pad, theme, PAD_OK);
                            }
                        }
                    }
                }
            }
            Focal_Presentation_close();
        }
    }
}
