/* BUTTON/DIAL SETTING > DIAL SETTING (the controls mod's data,
 * lib/bindings, dial_page.h, and the camera's own controls, dial_body.h), drawn like FUNCTION (Fn) SETTING: the body from
 * above with the row's control marked, an editor that shows the dial or lever
 * itself, the command dials' TURN and PRESS, and the action sheet.
 *
 *   DIAL SETTING   UP/DOWN control, OK/RIGHT opens it, BACK leaves.
 *   editor         on the action: OK/RIGHT opens the sheet, DOWN the values.
 *                  on the values: LEFT/RIGHT position, UP/DOWN or the command
 *                  dial the value (applied at once), OK the next position.
 *   COMMAND DIALS  UP/DOWN slot, OK opens the sheet, BACK returns.
 *   Q              takes back the last assignment; on a drive dial resets it.
 *
 * A key sets its position at once and lays the page out once. What is drawn
 * follows in TURN_MS: layers move and the dial is drawn at the angle between. */
#include "dial_page.h"
#include "../MenuStack.h"
#include "../input_profile.h"
#include "dial_art.h"
#include "fm_menu_declare.h"
#include "focal_components.h"
#include "focal_layer_tree.h"
#include "focal_ui.h"
#include "Line.h"
#include "KeyActionRow.h"
#include "OptionList.h"
#include "xpp_focal_menu.h"
#include <string.h>

#define COUNT(a) (sizeof (a) / sizeof (a)[0])

enum { S_OVERVIEW, S_EDITOR, S_COMMAND };
enum { E_ACTION, E_VALUES };
enum { SHEET_GONE, SHEET_SHOWN, SHEET_LEAVING };

struct dial_state {
    unsigned char started, screen;
    unsigned char row;                  /* overview row */
    unsigned char place;                /* the editor's control */
    unsigned char position, focus;      /* in the editor */
    unsigned char slot;                 /* COMMAND DIALS row */
    unsigned char sheet;
    unsigned int revision;              /* of what the editor shows */
    unsigned short sheet_serial;        /* one per opening: it opens on the set action */
    unsigned char choice_count, opened_at;
    unsigned char choices[CONTROLS_DIAL_CHOICES];
    struct Focal_Row heading;
};

/* The open page, for tools: laid out this many times, then its state. */
volatile struct {
    unsigned int passes;
    unsigned char open, screen, row, place, position, focus, slot, sheet, choices, choice;
} Focalized_dialSetting;

#define places Controls_dialBody.places
#define body_info Controls_dialBody

static const Clay_Color ink_dim = {150, 150, 150, 255}, ink_unmoved = {105, 105, 105, 255};
static const Clay_Color ink_line = {153, 153, 153, 255};
static const Clay_Color marker_green = {0x78, 0xdc, 0x00, 255};
static const Clay_Color plate_gray = {58, 58, 61, 255};

/* ---- faces: an icon of the camera's font, or words ---------------------- */

struct face {
    char glyph[4];
    char name[FOCAL_TEXT_BYTES];
};

static void glyph_text(char out[4], unsigned short code)
{
    out[0] = (char)(0xe0u | (code >> 12));
    out[1] = (char)(0x80u | ((code >> 6) & 0x3fu));
    out[2] = (char)(0x80u | (code & 0x3fu));
    out[3] = 0;
    if (!code) out[0] = 0;
}

static struct face face_of(const char *name, unsigned short glyph)
{
    struct face out;
    unsigned int n = (unsigned int)strlen(name);
    if (n >= sizeof out.name) n = sizeof out.name - 1;
    memcpy(out.name, name, n);
    out.name[n] = 0;
    glyph_text(out.glyph, glyph);
    return out;
}

/* Drive modes the dial shows as pictures. */
static unsigned short drive_glyph(const char *name)
{
    return !strcmp(name, "MOVIE") ? u'\uf02c' : !strcmp(name, "PANO") ? u'\uf25e' : !strcmp(name, "MULTI") ? u'\uf1ff' : 0;
}

/* The camera's own caption: its leading icon, then its words. */
static struct face value_face(int place, int value)
{
    char text[FOCAL_TEXT_BYTES];
    struct face out;
    const unsigned int resource = value < 0 ? 0 : Controls_dialValueResource(place, (unsigned int)value);
    if (value < 0) return face_of("-", 0);
    const char *brief;
    const unsigned short glyph = Controls_dialValueGlyph(place, (unsigned int)value, &brief);
    if (glyph) return face_of(brief, glyph);
    if (!FM_XppStock_rowText(resource, text)) {
        Controls_dialValueLabel(place, (unsigned int)value, text, sizeof text);
        return face_of(text, places[place].own_action ? drive_glyph(text) : 0);
    }
    if (((unsigned char)text[0] & 0xfeu) != 0xeeu) return face_of(text, 0);
    const char *words = text + 3;
    while (*words == ' ') ++words;
    out = face_of(words, 0);
    memcpy(out.glyph, text, 3);
    out.glyph[3] = 0;
    return out;
}

/* The same value beside the dial, where neighbours leave less room. */
static struct face ring_face(int place, int value)
{
    struct face out = value_face(place, value);
    const unsigned int length = (unsigned int)strlen(out.name);
    if (length && out.name[length - 1] == '%') out.name[length - 1] = 0;
    else if (!strcmp(out.name, "FINE+RAW")) strcpy(out.name, "F+R");
    else if (!strcmp(out.name, "NORMAL+RAW")) strcpy(out.name, "N+R");
    else if (length > 6 && !memcmp(out.name, "CUSTOM", 6)) {
        out.name[1] = out.name[length - 1];
        out.name[2] = 0;
    }
    return out;
}

static struct face action_face(int place, int action)
{
    return face_of(Controls_dialActionBrief(place, action), Controls_dialActionGlyph(action));
}

static struct face stock_face(int place) { return face_of(places[place].stock_text, places[place].stock_glyph); }

static void text_font(const char *words, unsigned short size, unsigned short font, Clay_Color color)
{
    CLAY_TEXT(Focal_text(words, (unsigned int)strlen(words)),
              CLAY_TEXT_CONFIG({.fontSize = size, .fontId = font, .textColor = color, .wrapMode = CLAY_TEXT_WRAP_NONE}));
}
static void text(const char *words, unsigned short size, Clay_Color color) { text_font(words, size, 0, color); }

static void draw_face(const struct face *face, unsigned short size, Clay_Color color)
{
    if (face->glyph[0]) text(face->glyph, 35, color);
    else text(face->name, size, color);
}

/* Words that would run into their neighbour are set smaller. */
static unsigned short fitted(const struct face *face, unsigned int full, unsigned short size)
{
    const unsigned int length = (unsigned int)strlen(face->name);
    return length <= full ? size : length == full + 1 ? size * 4 / 5 : size * 7 / 10;
}

static Clay_Color secondary(void) { return Focal_theme()->group.secondary; }

/* ---- key hints, in the camera font's key caps --------------------------- */

#define KEY_BACK "\xef\x80\x80"
#define KEY_OK "\xef\x80\x81"
#define KEY_DOWN "\xef\x80\x84"
#define KEY_UPDOWN "\xef\x80\x87\xef\x80\x84"
#define KEY_SIDES "\xef\x80\x88"
#define KEY_Q "\xef\x88\x80"

struct hints { struct Focal_FooterHint hint[4]; unsigned int count; };

static void hint(struct hints *hints, const char *words)
{
    if (hints->count < COUNT(hints->hint))
        hints->hint[hints->count++] = (struct Focal_FooterHint){FOCAL_FOOTER_GLYPH_INLINE, 0, words};
}
static void footer(const struct hints *hints)
{
    FOCAL_KEY_ACTION_ROW(.hints = hints->hint, .count = hints->count, .placement = FOCAL_KEY_ACTION_FOOTER);
}

/* ---- the body and its rows ---------------------------------------------- */

#define DIAGRAM_LEFT 30
#define DIAGRAM_TOP 60
#define DIAGRAM_WIDTH 450
#define DIAGRAM_HEIGHT 350
#define ROWS_TOP 72
#define BODY_LEFT 11
#define BODY_WIDTH 398
#define ROW_PITCH 48
#define SUMMARY_Y 242
#define GUTTER_Y 231.0f

static void row_of(unsigned int key, const char *label, const struct face *value, int focused, int opens, int disabled)
{
    struct Focal_Row r = {0};
    struct Focal_GroupStyle style = Focal_theme()->group;
    style.row_height = ROW_PITCH;
    Focal_textSet(&r.label, label);
    if (value) Focal_textSet(&r.value, value->glyph[0] ? value->glyph : value->name);
    r.opens = (unsigned char)(opens != 0);
    r.disabled = (unsigned char)(disabled != 0);
    FOCAL_KEYED((int)key) Focal_GroupRow((struct Focal_GroupRowProps){
        .style = &style, .menu_row = &r, .page_row = 1, .focused = (unsigned char)focused});
}

static void row(unsigned int key, const char *label, const struct face *value, int focused, int opens)
{
    row_of(key, label, value, focused, opens, 0);
}

/* A white line in a box of its own size: a key redraws what the line's box
 * covers, and the drawing under it is not cheap. */
static void leader(unsigned int key, const struct Focal_LinePoint *points, unsigned int count)
{
    struct Focal_LinePoint low = points[0], high = points[0], at[3];
    unsigned int i;
    for (i = 1; i < count; ++i) {
        if (points[i].x < low.x) low.x = points[i].x;
        if (points[i].y < low.y) low.y = points[i].y;
        if (points[i].x > high.x) high.x = points[i].x;
        if (points[i].y > high.y) high.y = points[i].y;
    }
    low.x = (float)((int)low.x - 2);
    low.y = (float)((int)low.y - 2);
    for (i = 0; i < 3; ++i) {
        const struct Focal_LinePoint from = points[i < count ? i : count - 1u];
        at[i] = (struct Focal_LinePoint){from.x - low.x, from.y - low.y};
    }
    FOCAL_LAYER(FOCAL_IDI("leader", key),
        .layout = {.sizing = {CLAY_SIZING_FIXED((float)(int)(high.x - low.x) + 3), CLAY_SIZING_FIXED((float)(int)(high.y - low.y) + 3)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {low.x, low.y}}) {
        FOCAL_LINE((int)key, .color = {255, 255, 255, 255}, .width = 2.0f, .points = {at[0], at[1], at[2]}, .count = count,
                   .box_width = (int)(high.x - low.x) + 3, .box_height = (int)(high.y - low.y) + 3);
    }
}

/* One marker and its leader from the row's edge; `index` keys the pair. */
static void marker_and_leader(unsigned int index, int place, int at_row, int rows_pad)
{
    const short *m = places[place].marker;
    const float row_y = (float)(rows_pad + at_row * ROW_PITCH + ROW_PITCH / 2);
    struct Focal_LinePoint at = {(float)(m[0] + m[2]), (float)(m[1] + m[3] / 2)};
    struct Focal_LinePoint bend = {at.x + 30.0f > DIAGRAM_WIDTH - 20 ? (float)(DIAGRAM_WIDTH - 20) : at.x + 30.0f, at.y};
    const int far = m[0] < 200;
    if (far) {
        /* Across at the row's height, then straight to the marker, rather
         * than one slant over the whole body. */
        at = (struct Focal_LinePoint){(float)(m[0] + m[2] / 2), row_y > m[1] ? (float)(m[1] + m[3]) : (float)m[1]};
        bend = (struct Focal_LinePoint){at.x, row_y};
    }
    if (far && row_y > GUTTER_Y) {
        /* A row below the body: cross between body and summary. */
        bend.y = GUTTER_Y;
        leader(610 + index, (const struct Focal_LinePoint[]){
            {(float)(DIAGRAM_WIDTH - 1), row_y}, {(float)(DIAGRAM_WIDTH - 20), GUTTER_Y}, bend}, 3);
        leader(600 + index, (const struct Focal_LinePoint[]){bend, at}, 2);
    } else leader(600 + index, (const struct Focal_LinePoint[]){{(float)(DIAGRAM_WIDTH - 1), row_y}, bend, at}, 3);
    FOCAL_LAYER(FOCAL_IDI("dial-marker", index),
        .layout = {.sizing = {CLAY_SIZING_FIXED(m[2]), CLAY_SIZING_FIXED(m[3])}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {m[0], m[1]}},
        .backgroundColor = marker_green) {}
}

/* A position may have only a line on the rim, as an exposure dial's thirds. */
static int is_engraved(int place, unsigned int position) { return !(places[place].unnumbered >> position & 1u); }

static void chip(unsigned int index, const char *mark, const struct face *value, int focused, unsigned int width)
{
    CLAY(FOCAL_IDI("chip", index), {
        .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(74)}, .padding = {1, 1, 7, 2},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 5,
                   .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_TOP}},
        .backgroundColor = focused ? (Clay_Color){58, 58, 58, 255} : (Clay_Color){34, 34, 34, 255},
        .cornerRadius = CLAY_CORNER_RADIUS(2),
    }) {
        text(mark, 17, secondary());
        CLAY(FOCAL_IDI("chip-face", index), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(34)},
                       .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}}}) {
            draw_face(value, fitted(value, 5, 20), Focal_theme()->text);
        }
    }
}

/* What the marked control does, below the body. */
static void summary(int place, int command_slot, int command)
{
    const int action = command ? 0 : Controls_dialAction(place);
    unsigned int p;
    FOCAL_LAYER(FOCAL_ID("summary"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(BODY_WIDTH), CLAY_SIZING_FIT(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM, .childGap = 8},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {BODY_LEFT, SUMMARY_Y}}) {
        if (command) {
            char line[96];
            strcpy(line, body_info.slots_title);
            if (command_slot >= 0) { /* the marked one in full: a chip has room for a short name */
                const int slot = body_info.slots[command_slot];
                strcpy(line, places[slot].name);
                strcat(strcat(line, ": "), Controls_dialActionName(slot, Controls_dialAction(slot)));
            }
            text(line, 20, secondary());
            CLAY(FOCAL_ID("chips"), {.layout = {.childGap = 2}}) {
                for (p = 0; p < body_info.slot_count; ++p) {
                    const struct face face = action_face(body_info.slots[p], Controls_dialAction(body_info.slots[p]));
                    chip(p, places[body_info.slots[p]].name, &face, (int)p == command_slot, (BODY_WIDTH - 2 * (body_info.slot_count - 1)) / body_info.slot_count);
                }
            }
        } else if (!action) {
            text(places[place].title, 20, secondary());
            text(Controls_dialActionName(place, action), 22, Focal_theme()->text);
        } else {
            const unsigned int positions = Controls_dialPositions(place);
            unsigned int drawn = 0, total = 0, wide = 0;
            for (p = 0; p < positions; ++p) {
                const struct face face = ring_face(place, Controls_dialValue(place, p));
                wide |= !face.glyph[0] && strlen(face.name) > 4;
            }
            /* ISO and quality need wider chips, so fewer. */
            const unsigned int shown = positions <= 8 ? positions : wide ? 5 : 7;
            char line[96];
            strcpy(line, places[place].title);
            strcat(line, ": ");
            strcat(line, places[place].own_action ? "CUSTOM" : Controls_dialActionName(place, action));
            text(line, 20, secondary());
            CLAY(FOCAL_ID("chips"), {.layout = {.childGap = 2, .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}}}) {
                for (p = 0; p < positions; ++p) {
                    if (places[place].own_action && !Controls_dialPositionMoved(place, p)) continue;
                    if (total++, drawn >= shown || !is_engraved(place, p)) continue;
                    ++drawn;
                    const struct face face = ring_face(place, Controls_dialValue(place, p));
                    chip(p, Controls_dialPositionName(place, p), &face, 0, positions <= 3 ? 96 : wide ? 64 : 48);
                }
                if (drawn < total) {
                    const unsigned int rest = total - drawn;
                    char more[4] = {'+', (char)('0' + rest / 10), (char)('0' + rest % 10), 0};
                    if (rest < 10) { more[1] = more[2]; more[2] = 0; }
                    text(more, 20, secondary());
                }
            }
        }
    }
}

static void title(const char *words)
{
    struct Focal_Text t;
    Focal_textSet(&t, words);
    FOCAL_TITLE_BAR(.title = t);
}

static void diagram_page(const struct dial_state *s)
{
    const int command = s->screen == S_COMMAND, on_command_row = !command && s->row == body_info.command_row;
    const int rows_pad = ROWS_TOP - DIAGRAM_TOP, focused = command ? s->slot : s->row;
    static const struct Focalized_DialArt body = {.drawing = DIAL_ART_BODY, .rest_x = DIAGRAM_LEFT};
    unsigned int i;
    CLAY(FOCAL_ID("dial-setting"), {
        .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                   .padding = {DIAGRAM_LEFT, 0, (uint16_t)(DIAGRAM_TOP - Focal_theme()->title_height), 0}},
    }) {
        CLAY(FOCAL_ID("diagram"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(DIAGRAM_WIDTH), CLAY_SIZING_FIXED(DIAGRAM_HEIGHT)}},
        }) {
            /* Its own layer: a key moves the marker, not the drawing. */
            FOCAL_LAYER(FOCAL_ID("body"),
                .layout = {.sizing = {CLAY_SIZING_FIXED(416), CLAY_SIZING_FIXED(300)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {
                Focalized_DialArt(FOCAL_ID("body-art"), &body, 0, 0);
            }
            if (on_command_row) {
                unsigned int shown = 0;
                for (i = 0; i < body_info.slot_count; ++i)
                    if (places[body_info.slots[i]].kind == CONTROLS_TURN)
                        marker_and_leader(shown++, body_info.slots[i], focused, rows_pad);
            } else marker_and_leader(0, command ? body_info.slots[s->slot] : body_info.rows[s->row], focused, rows_pad);
            summary(body_info.rows[s->row], command ? s->slot : -1, command || on_command_row);
        }
        CLAY(FOCAL_ID("dial-rows"), {
            .layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIT(0)},
                       .padding = {0, 0, (uint16_t)rows_pad, 0}, .layoutDirection = CLAY_TOP_TO_BOTTOM},
        }) {
            for (i = 0; i < (command ? body_info.slot_count : body_info.row_count); ++i) {
                const int place = command ? body_info.slots[i] : body_info.rows[i];
                const int action = Controls_dialAction(place);
                struct face face = action || command ? action_face(place, action) : stock_face(place);
                /* No words beside a command dial's name: the strip has them. */
                if (command && !face.glyph[0]) face.name[0] = 0;
                if (!command && i == body_info.command_row) row(100 + i, "CMD DIALS", 0, i == (unsigned int)focused, 1);
                else row((command ? 200 : 100) + i, places[place].name, &face, i == (unsigned int)focused, 1);
            }
        }
    }
}

/* ---- turning to a position ---------------------------------------------- */

#define WHEEL_CX 240.0f
#define WHEEL_BOX 268.0f
#define WHEEL_R 132.0f
#define VALUE_R 170.0f
#define TURN_MS 110.0

/* Where a position sits on its dial, in degrees clockwise from the first. */
static float mark_degrees(int place, unsigned int position)
{ return position < places[place].positions ? (float)places[place].tenths[position] / 10.0f : 0.0f; }
static int is_lever(int place) { return places[place].kind == CONTROLS_LEVER; }

/* What a page draws at: a dial's is minus its position's place, a lever's is
 * the lever's own angle. Outside the page's record: the render task reads it. */
static struct {
    volatile float shown;
    float from, to;
    double started_ms;
    unsigned char place, live, moving, restart;
    uint32_t art, marks[CONTROLS_DIAL_POSITIONS], values[CONTROLS_DIAL_POSITIONS]; /* layer ids */
} turning;

static float nearest_turn(float from, float to)
{
    while (to - from > 180.0f) to -= 360.0f;
    while (to - from < -180.0f) to += 360.0f;
    return to;
}

static void turn_to(int place, float to)
{
    if (!turning.live || turning.place != place) { /* the page opens at rest */
        turning.shown = turning.to = to;
        turning.place = (unsigned char)place;
        turning.live = 1;
        turning.moving = 0;
    } else if (turning.to != to) {
        turning.from = turning.shown;
        turning.to = to;
        turning.moving = turning.restart = 1;
    }
}

static float mark_radius(int place) { return (float)places[place].mark_radius; }

static float whole(float v) { return (float)(int)(v < 0 ? v - 0.5f : v + 0.5f); }

/* A layer declared at its resting place on the ring, moved back along it. */
static void place_on_ring(uint32_t id, float degrees, float radius)
{
    const uint16_t layer = Focal_Layer_index(id);
    const float at = degrees + turning.shown, rest = degrees + turning.to;
    if (layer == FOCAL_LAYER_NONE) return;
    Focal_setLayerPosition(layer, whole((Focalized_dialSin(at) - Focalized_dialSin(rest)) * radius),
                           whole((Focalized_dialCos(rest) - Focalized_dialCos(at)) * radius));
}

static void place_parts(void)
{
    const uint16_t art = Focal_Layer_index(turning.art);
    unsigned int p;
    if (art != FOCAL_LAYER_NONE) Focal_Layer_redraw(Focal_layerTree(), art);
    if (is_lever(turning.place)) return;
    for (p = 0; p < Controls_dialPositions(turning.place); ++p) {
        const float degrees = mark_degrees(turning.place, p);
        if (is_engraved(turning.place, p)) place_on_ring(turning.marks[p], degrees, mark_radius(turning.place));
        place_on_ring(turning.values[p], degrees, VALUE_R);
    }
}

static int turn_move(void *context, uint16_t layer, double now_ms)
{
    double left;
    (void)context; (void)layer;
    if (!turning.live || !turning.moving) return 0;
    if (turning.restart) { turning.restart = 0; turning.started_ms = now_ms; }
    left = 1.0 - (now_ms - turning.started_ms) / TURN_MS;
    if (left <= 0.0) { left = 0.0; turning.moving = 0; }
    if (left > 1.0) left = 1.0;
    turning.shown = turning.to + (turning.from - turning.to) * (float)(left * left * left);
    place_parts();
    return turning.moving;
}
static int turn_place(void *context, uint16_t layer, double now_ms)
{
    (void)context; (void)now_ms;
    if (!turning.live || !turning.moving) return 0;
    place_parts();
    Focal_startMotion(layer);
    return 0;
}

/* ---- the editor's dial and levers --------------------------------------- */

/* The dial has a layout pass of its own: its layers and the action sheet's
 * together are more than one pass holds, and the sheet's keys leave it be. */
struct dial_view {
    unsigned int revision;
    unsigned char place, position, focus, assigned;
};

/* The ring of assignments: 378 px centred between title and footer. */
static float block_top(void)
{
    const float top = (float)Focal_theme()->title_height;
    return top + (480.0f - (float)Focal_theme()->guide_height - top - 378.0f) / 2.0f;
}

/* The drawing in a layer of its own, cut at the title and the list. */
static void art_window(const struct Focalized_DialArt *art, float x, float y)
{
    const float top = (float)Focal_theme()->title_height;
    const Clay_ElementId window = FOCAL_ID("art-window");
    turning.art = window.id;
    FOCAL_LAYER(window,
        .layout = {.sizing = {CLAY_SIZING_FIXED(480), CLAY_SIZING_FIXED(384)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {0, top}},
        .clip = {.horizontal = true, .vertical = true}) {
        Focalized_DialArt(FOCAL_ID("art"), art, x, y - top);
    }
}

static Clay_ElementDeclaration value_box(float x, float y, int plate)
{
    return (Clay_ElementDeclaration){
        .layout = {.sizing = {CLAY_SIZING_FIXED(64), CLAY_SIZING_FIXED(36)},
                   .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .backgroundColor = plate ? plate_gray : (Clay_Color){0},
        .border = {.color = Focal_theme()->accent_blue, .width = plate ? (Clay_BorderWidth){2, 2, 2, 2, 0} : (Clay_BorderWidth){0}},
    };
}

/* One position's mark, or its assignment, in a layer of its own: each keeps
 * to its circle while the dial turns. */
static void ring_layer(Clay_ElementId id, int place, unsigned int position, float cy, float radius, float w, float h,
                       const struct face *face, unsigned short size, unsigned short font, Clay_Color ink)
{
    const float angle = mark_degrees(place, position) + turning.to;
    FOCAL_LAYER(id,
        .layout = {.sizing = {CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(h)},
                   .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT,
                     .offset = {WHEEL_CX + Focalized_dialSin(angle) * radius - w / 2,
                                cy - Focalized_dialCos(angle) * radius - h / 2}}) {
        if (face->glyph[0]) text(face->glyph, 35, ink);
        else text_font(face->name, size, font, ink);
    }
}

static void ring_mark(const struct dial_view *s, unsigned int p, float cy)
{
    const int place = s->place;
    const char *name = Controls_dialPositionName(place, p);
    const struct face mark = face_of(name, places[place].own_action ? drive_glyph(name) : 0);
    const Clay_ElementId id = FOCAL_IDI("mark", p);
    turning.marks[p] = id.id;
    ring_layer(id, place, p, cy, mark_radius(place), 48, 36, &mark,
               places[place].mark_size, places[place].mark_bold ? FOCAL_LAYER_GL_FONT_BOLD : 0,
               p == s->position ? Focal_theme()->text : ink_dim);
}

/* The assignments have a layout pass of their own: with the marks they are
 * more layers than one pass holds. */
static void dial_values(struct dial_view view)
{
    const int place = view.place;
    const float cy = block_top() + 378.0f / 2.0f;
    unsigned int p;
    for (p = 0; p < Controls_dialPositions(place); ++p) {
        const struct face face = ring_face(place, Controls_dialValue(place, p));
        const Clay_ElementId id = FOCAL_IDI("mark-value", p);
        turning.values[p] = id.id;
        ring_layer(id, place, p, cy, VALUE_R, 64, 38, &face, fitted(&face, 3, 20), 0,
                   p == view.position || !places[place].own_action || Controls_dialPositionMoved(place, p) ?
                   Focal_theme()->text : ink_unmoved);
    }
}
FOCAL_MEMOIZABLE(dial_values, struct dial_view)

static void wheel(const struct dial_view *s)
{
    const int assigned = s->assigned;
    const int place = s->place;
    const unsigned int n = Controls_dialPositions(place);
    const float cy = block_top() + 378.0f / 2.0f, plate = 66.0f;
    const Clay_ElementId ring = FOCAL_ID("wheel");
    struct Focalized_DialArt art = {.turn = &turning.shown, .drawing = DIAL_ART_DIAL, .mark_count = (unsigned char)n};
    char index[4];
    unsigned int p;
    turn_to(place, nearest_turn(turning.to, -mark_degrees(place, s->position)));
    for (p = 0; p < n; ++p)
        art.marks[p] = (struct Focalized_DialMark){
            .sixteenths = (short)(mark_degrees(place, p) * 16.0f),
            .kind = !places[place].lines ? DIAL_MARK_DOT :
                is_engraved(place, p) ? DIAL_MARK_LINE : DIAL_MARK_SHORT_LINE,
            .bright = p == s->position};
    FOCAL_LAYER(ring,
        .layout = {.sizing = {CLAY_SIZING_FIXED(480), CLAY_SIZING_FIXED(444)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {
        glyph_text(index, u'\uf284');
        CLAY(FOCAL_ID("index"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(40), CLAY_SIZING_FIXED(20)},
                       .childAlignment = {CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {WHEEL_CX - 20, cy - WHEEL_R - 20}},
        }) { text(index, 24, s->focus == E_VALUES ? Focal_theme()->accent_blue : Focal_theme()->text); }
        if (assigned && s->focus == E_VALUES) CLAY(FOCAL_ID("value-plate"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(plate), CLAY_SIZING_FIXED(36)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {WHEEL_CX - plate / 2, cy - VALUE_R - 19}},
            .backgroundColor = plate_gray,
            .border = {.color = Focal_theme()->accent_blue, .width = {2, 2, 2, 2}},
        }) {}
        art_window(&art, WHEEL_CX - WHEEL_BOX / 2, cy - WHEEL_BOX / 2);
        for (p = 0; p < n; ++p) if (is_engraved(place, p)) ring_mark(s, p, cy);
        Focal_own(ring.id, 0, turn_move, turn_place, 0);
    }
}

/* A lever over its fixed marks: its assignments stand beside each. */
static void lever(const struct dial_view *s)
{
    const int assigned = s->assigned;
    const int place = s->place;
    const struct Controls_LeverPlan *plan = places[place].plan;
    const float top = (float)Focal_theme()->title_height, cy = block_top() + 378.0f / 2.0f;
    const Clay_ElementId id = FOCAL_ID("lever");
    const struct Focalized_DialArt art = {
        .turn = &turning.shown, .drawing = places[place].drawing};
    unsigned int p;
    turn_to(place, mark_degrees(place, s->position));
    FOCAL_LAYER(id,
        .layout = {.sizing = {CLAY_SIZING_FIXED(480), CLAY_SIZING_FIXED(444)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {
        if (plan) art_window(&art, plan->art_x, top + plan->art_y);
        else art_window(&art, WHEEL_CX - WHEEL_BOX / 2, cy - WHEEL_BOX / 2);
        FOCAL_LAYER(FOCAL_ID("lever-marks"),
            .layout = {.sizing = {CLAY_SIZING_FIXED(480), CLAY_SIZING_FIXED(444)}},
            .floating = {.attachTo = CLAY_ATTACH_TO_PARENT}) {
            for (p = 0; p < Controls_dialPositions(place); ++p) {
                const float angle = mark_degrees(place, p);
                const float sx = Focalized_dialSin(angle), sy = -Focalized_dialCos(angle);
                const int on = p == s->position;
                const float w = plan ? 80 : 40, h = plan ? 34 : 30;
                const float x = plan ? (float)plan->dots[p][0] + 14 : WHEEL_CX + sx * 109 - 20;
                const float y = plan ? top + (float)plan->dots[p][1] - 17 : cy + sy * 109 - 15;
                CLAY(FOCAL_IDI("lever-mark", p), {
                    .layout = {.sizing = {CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(h)},
                               .childAlignment = {plan ? CLAY_ALIGN_X_LEFT : CLAY_ALIGN_X_CENTER, CLAY_ALIGN_Y_CENTER}},
                    .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
                }) { text(Controls_dialPositionName(place, p), plan ? 26 : 28, on ? Focal_theme()->text : ink_dim); }
                if (!assigned) continue;
                const struct face face = ring_face(place, Controls_dialValue(place, p));
                CLAY(FOCAL_IDI("lever-value", p),
                     value_box(plan ? plan->value_x : WHEEL_CX + sx * (VALUE_R - 6 * sx) - 32,
                               plan ? y - 1 : cy + sy * VALUE_R - 19, on && s->focus == E_VALUES)) {
                    draw_face(&face, fitted(&face, 4, 22), Focal_theme()->text);
                }
            }
        }
        Focal_own(id.id, 0, turn_move, turn_place, 0);
    }
}

static void dial_view(struct dial_view view)
{
    if (is_lever(view.place)) lever(&view);
    else wheel(&view);
}
FOCAL_MEMOIZABLE(dial_view, struct dial_view)

/* ---- the editor --------------------------------------------------------- */

static void heading(unsigned int key, const char *words)
{
    CLAY(FOCAL_IDI("values-head", key), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_FIXED(21)},
                                                    .padding = {Focal_theme()->group.padding_left, 8, 0, 0},
                                                    .childAlignment = {.y = CLAY_ALIGN_Y_CENTER}}}) {
        text(words, 18, secondary());
    }
}

/* The dial's action on top, the values at the current position below it. */
static void editor(const struct dial_state *s)
{
    enum { ROWS = 6 };
    const int place = s->place, drive = places[place].own_action != 0, action = Controls_dialAction(place);
    const unsigned int values = drive || action ? Controls_dialValues(place) : 0;
    const struct face face = action && !drive ? action_face(place, action) : stock_face(place);
    const struct dial_view view = {s->revision, s->place, s->position, s->focus, values != 0};
    FOCAL_LAYER_MEMO(FOCAL_ID("dial-view"), dial_view, &view,
        .layout = {.sizing = {CLAY_SIZING_FIXED(480), CLAY_SIZING_FIXED(444)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT});
    if (values && !is_lever(place)) FOCAL_LAYER_MEMO(FOCAL_ID("dial-values"), dial_values, &view,
        .layout = {.sizing = {CLAY_SIZING_FIXED(480), CLAY_SIZING_FIXED(444)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT});
    FOCAL_LAYER(FOCAL_ID("values"),
        .layout = {.sizing = {CLAY_SIZING_FIXED(240), CLAY_SIZING_FIXED(378)}, .layoutDirection = CLAY_TOP_TO_BOTTOM},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {480, block_top()}}) {
        heading(0, drive ? "ASSIGNMENT" : is_lever(place) ? "SWITCH CHANGES" : "DIAL CHANGES");
        row(290, action && drive ? "CUSTOM" : Controls_dialActionBrief(place, action), &face,
            !drive && s->focus == E_ACTION, !drive);
        if (values) {
            const int set = Controls_dialValue(place, s->position);
            const unsigned int current = set < 0 ? 0 : (unsigned int)set;
            unsigned int first = current > 2 ? current - 2 : 0, k;
            char words[32] = "VALUE AT ";
            if (values <= ROWS) first = 0;
            else if (first > values - ROWS) first = values - ROWS;
            strcat(words, Controls_dialPositionName(place, s->position));
            heading(1, words);
            for (k = 0; k < ROWS && first + k < values; ++k) {
                struct face option = value_face(place, (int)(first + k));
                row_of(300 + k, option.name, option.glyph[0] ? &option : 0,
                       s->focus == E_VALUES && first + k == current, 0,
                       !Controls_dialTakes(place, s->position, first + k));
            }
            /* A grey bar on the row that is set while the focus is above. */
            if (s->focus == E_ACTION) CLAY(FOCAL_ID("set-bar"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(4), CLAY_SIZING_FIXED(ROW_PITCH - 2)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 3,
                             .offset = {0, (float)(21 + ROW_PITCH + 21) + (float)((current - first) * ROW_PITCH)}},
                .backgroundColor = ink_line,
            }) {}
        }
    }
}

static void page_footer(const struct dial_state *s)
{
    struct hints h = {.count = 0};
    const int drive = places[s->place].own_action != 0;
    if (s->sheet != SHEET_GONE) return; /* the sheet has its own */
    if (s->screen != S_EDITOR) {
        hint(&h, KEY_UPDOWN " SELECT");
        hint(&h, s->screen == S_COMMAND ? KEY_OK " CHANGE" : KEY_OK " OPEN");
        if (s->screen == S_COMMAND && Controls_dialCanUndo()) hint(&h, KEY_Q " UNDO");
        hint(&h, KEY_BACK " EXIT");
    } else if (s->focus == E_ACTION) {
        if (Controls_dialAction(s->place)) hint(&h, KEY_DOWN " VALUES");
        hint(&h, KEY_OK " CHANGE");
        if (Controls_dialCanUndo()) hint(&h, KEY_Q " UNDO");
        hint(&h, KEY_BACK " EXIT");
    } else {
        hint(&h, KEY_SIDES " POSITION");
        hint(&h, KEY_UPDOWN " VALUE");
        if (s->position + 1u < Controls_dialPositions(s->place)) hint(&h, KEY_OK " NEXT");
        if (!drive) hint(&h, KEY_BACK " ACTION");
        /* RESET takes EXIT's place; BACK works all the same. */
        else if (Controls_dialCanUndo()) hint(&h, KEY_Q " UNDO");
        else hint(&h, Controls_dialAction(s->place) ? KEY_Q " RESET" : KEY_BACK " EXIT");
    }
    footer(&h);
}

/* ---- the action sheet --------------------------------------------------- */

static int sheet_place(const struct dial_state *s)
{ return s->screen == S_COMMAND ? body_info.slots[s->slot] : s->place; }

static int sheet_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    const struct dial_state *s = context;
    if (index >= s->choice_count) return 0;
    const int action = s->choices[index], owner = Controls_dialOwner(action, sheet_place(s));
    char glyph[4];
    memset(out, 0, sizeof *out);
    Focal_textSet(&out->label, Controls_dialActionName(sheet_place(s), action));
    glyph_text(glyph, Controls_dialActionGlyph(action));
    if (owner >= 0) { /* choosing it moves it here */
        strcpy(out->value.utf8, places[owner].name);
        if (glyph[0]) strcat(strcat(out->value.utf8, " "), glyph);
    } else Focal_textSet(&out->value, index ? glyph : "STOCK"); /* the camera's own, by name */
    return 1;
}
static int sheet_allowed(const void *context, uint32_t index)
{ return index < ((const struct dial_state *)context)->choice_count; }
static int sheet_current(const void *context) { return ((const struct dial_state *)context)->opened_at; }

static void sheet_focused(void *context, unsigned int index)
{
    (void)context;
    Focalized_dialSetting.choice = (unsigned char)index;
}

static void sheet_chosen(void *context, unsigned int index)
{
    struct dial_state *s = context;
    if (index >= s->choice_count) return;
    Controls_dialAssign(sheet_place(s), s->choices[index]);
    ++s->revision;
    s->sheet = SHEET_LEAVING;
    Focal_relayout(s);
}
static void sheet_dismissed(void *context)
{
    struct dial_state *s = context;
    if (s->sheet != SHEET_SHOWN) return;
    s->sheet = SHEET_LEAVING;
    Focal_relayout(s);
}
static void sheet_gone(void *context)
{
    struct dial_state *s = context;
    s->sheet = SHEET_GONE;
    Focal_relayout(s);
}
static int respond(void *context, uint16_t layer, const struct Focal_Event *event);
/* A sheet on its way out no longer owns the keys: the page beneath takes them. */
static int sheet_input(void *context, unsigned int index, const struct Focal_Event *event)
{
    struct dial_state *s = context;
    (void)index;
    return s->sheet == SHEET_LEAVING && respond(s, 0, event);
}

static void open_sheet(struct dial_state *s)
{
    const int place = sheet_place(s), set = Controls_dialAction(place);
    unsigned int k;
    s->choice_count = (unsigned char)Controls_dialChoices(place, s->choices);
    s->opened_at = 0;
    for (k = 0; k < s->choice_count; ++k)
        if (s->choices[k] == set) s->opened_at = (unsigned char)k;
    ++s->sheet_serial;
    s->sheet = SHEET_SHOWN;
    Focalized_dialSetting.choice = s->opened_at;
}

static void action_sheet(struct dial_state *s)
{
    static const struct Focal_FooterHint hints[] = {
        {FOCAL_FOOTER_GLYPH_INLINE, 0, KEY_OK " SET"}, {FOCAL_FOOTER_GLYPH_INLINE, 0, KEY_BACK " CANCEL"},
    };
    static const struct Focal_OptionListSource source = {
        .row = sheet_row, .allowed = sheet_allowed, .current = sheet_current,
    };
    static const struct Focal_OptionListDelegate delegate = {
        .focused = sheet_focused, .chosen = sheet_chosen, .input = sheet_input, .dismissed = sheet_dismissed, .moved_out = sheet_gone,
    };
    if (s->sheet == SHEET_GONE) return;
    memset(&s->heading, 0, sizeof s->heading);
    Focal_textSet(&s->heading.label, places[sheet_place(s)].name);
    FOCAL_KEYED(700 + s->sheet_serial)
        FOCAL_OPTION_LIST(.id = FOCAL_ID("action-options").id, .source = &source, .delegate = &delegate,
                          .context = s, .count = s->choice_count, .current = s->opened_at,
                          .focus = {.index = s->opened_at, .serial = s->sheet_serial}, .title = &s->heading,
                          .hints = hints, .hint_count = COUNT(hints), .presented = s->sheet == SHEET_SHOWN,
                          .accent = FOCAL_ACCENT_BLUE);
}

/* ---- keys --------------------------------------------------------------- */

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
/* The row lists wrap at their ends, as the menu lists do. */
static int next_row(int now, int by, int count) { return (now + by + count) % count; }

static void open_editor(struct dial_state *s, int place)
{
    s->screen = S_EDITOR;
    s->place = (unsigned char)place;
    s->position = 0;
    s->focus = places[place].own_action ? E_VALUES : E_ACTION;
    Controls_dialForget();
}

static void step_value(struct dial_state *s, int by)
{
    const int count = (int)Controls_dialValues(s->place), now = Controls_dialValue(s->place, s->position);
    const int way = by < 0 ? -1 : 1;
    int next = now, at;
    /* Values the position cannot have are grey and stepped over. */
    for (at = now + way; by && at >= 0 && at < count; at += way)
        if (Controls_dialTakes(s->place, s->position, (unsigned int)at)) { next = at; by -= way; }
    if (next != now) Controls_dialSetValue(s->place, s->position, (unsigned int)next);
}

static void page_gone(void *context)
{
    (void)context;
    Focalized_dialSetting.open = 0;
    turning.live = 0;
}

static int respond(void *context, uint16_t layer, const struct Focal_Event *e)
{
    struct dial_state *s = context;
    const int moved = e->kind == FOCAL_MOVE;
    const int up = moved && e->direction == FOCAL_UP, down = moved && e->direction == FOCAL_DOWN;
    const int left = moved && e->direction == FOCAL_LEFT, right = moved && e->direction == FOCAL_RIGHT;
    const int ok = e->kind == FOCAL_ACTIVATE, back = e->kind == FOCAL_BACK;
    const int q = e->kind == FOCAL_KEY && e->key == FOCALIZED_KEY_QUICK_MENU;
    const int adjust = e->kind == FOCAL_ADJUST ? e->amount : 0;
    (void)layer;
    if (s->sheet == SHEET_SHOWN) return 0; /* its own focus takes the keys */
    switch (s->screen) {
    case S_OVERVIEW:
        if (up || down || adjust)
            s->row = (unsigned char)next_row(s->row, down || adjust > 0 ? 1 : -1, (int)body_info.row_count);
        else if (ok || right) {
            if (s->row == body_info.command_row) { s->screen = S_COMMAND; s->slot = 0; Controls_dialForget(); }
            else open_editor(s, body_info.rows[s->row]);
        } else if (back || left) { Focalized_MenuStack_requestBack(); return 1; }
        else return 0;
        break;
    case S_COMMAND:
        if (up || down || adjust)
            s->slot = (unsigned char)next_row(s->slot, down || adjust > 0 ? 1 : -1, (int)body_info.slot_count);
        else if (ok || right) open_sheet(s);
        else if (q) Controls_dialUndo();
        else if (back || left) s->screen = S_OVERVIEW;
        else return 0;
        break;
    case S_EDITOR: {
        const int drive = places[s->place].own_action != 0, last = (int)Controls_dialPositions(s->place) - 1;
        if (s->focus == E_ACTION) {
            if (ok || right) open_sheet(s);
            else if (down) { if (!Controls_dialAction(s->place)) return 1; s->focus = E_VALUES; }
            else if (q) Controls_dialUndo();
            else if (back || left) s->screen = S_OVERVIEW;
            else return up || adjust;
        } else if (left || right || ok) s->position = (unsigned char)clamp(s->position + (left ? -1 : 1), 0, last);
        else if (q && drive) { if (Controls_dialCanUndo()) Controls_dialUndo(); else Controls_dialReset(s->place); }
        else if (back && drive) s->screen = S_OVERVIEW;
        else if (back || (up && !drive && Controls_dialValue(s->place, s->position) <= 0)) s->focus = E_ACTION;
        else if (up || down) step_value(s, down ? 1 : -1);
        else if (adjust) step_value(s, adjust);
        else return 0;
        break;
    }
    }
    ++s->revision;
    Focal_relayout(s);
    return 1;
}

void MenuDialSetting(const struct FM_MenuView *view)
{
    (void)view;
    FOCAL_COMPONENT(MenuDialSetting) {
        struct dial_state *s = FOCAL_STATE(struct dial_state);
        const Clay_ElementId page = FOCAL_ID("dial-page");
        if (!s) return;
        if (!s->started) {
            s->started = 1;
            Controls_dialForget();
        }
        Focal_onCleanup(s, page_gone);
        if (s->screen != S_EDITOR) turning.live = 0;
        FOCAL_LAYER(page,
            .layout = {.sizing = {CLAY_SIZING_FIXED(720), CLAY_SIZING_FIXED(480)},
                       .layoutDirection = CLAY_TOP_TO_BOTTOM},
            .backgroundColor = Focal_theme()->background) {
            title(s->screen == S_OVERVIEW ? "DIAL SETTING" : s->screen == S_COMMAND ? "COMMAND DIALS" :
                  places[s->place].title);
            if (s->screen == S_EDITOR) {
                editor(s);
                CLAY(FOCAL_ID("editor-space"), {.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)}}}) {}
            }
            else diagram_page(s);
            page_footer(s);
            Focal_own(page.id, respond, 0, 0, s);
        }
        action_sheet(s);
        Focalized_dialSetting.open = 1;
        Focalized_dialSetting.screen = s->screen;
        Focalized_dialSetting.row = s->row;
        Focalized_dialSetting.place = s->place;
        Focalized_dialSetting.position = s->position;
        Focalized_dialSetting.focus = s->focus;
        Focalized_dialSetting.slot = s->slot;
        Focalized_dialSetting.sheet = s->sheet;
        Focalized_dialSetting.choices = s->choice_count;
        ++Focalized_dialSetting.passes;
        if (s->sheet == SHEET_GONE && !Focal_focused(page.id)) Focal_focus(page.id, page.id);
    }
}
FM_MENU_VIEW(MenuDialSetting);
