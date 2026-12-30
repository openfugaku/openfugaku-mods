/* The film editor's Focal page and plot geometry. */
#include <string.h>
#include "focal_layout_text.h"
#include "focal_ui.h"
#include "Custom.h"
#include "KeyActionRow.h"
#include "focal_components.h"
#include "../film-editor/xpp/surface.h"
#include "xt20_film_editor_page.h"

#pragma weak FM_FilmEditor_surface
#pragma weak FM_FilmEditor_plot

enum { PANEL_WIDTH = 640, PANEL_TOP = 228, PANEL_HEIGHT = 212 };
static const Clay_Color white = {255, 255, 255, 255};
static const Clay_Color black = {0, 0, 0, 255};
static const Clay_Color red = {255, 0, 0, 255};
static const Clay_Color shade = {0, 0, 0, 160};
static const Clay_Color title_shade = {0, 0, 0, 78};
static const Clay_TextElementConfig editor_font = {
    .fontSize = 28, .letterSpacing = 2, .wrapMode = CLAY_TEXT_WRAP_NONE,
};

static void plot_rect(void *opaque, int x, int y, int w, int h,
                      enum FM_FilmPlotRole role, unsigned int alpha)
{
    struct Focalized_FilmEditorPlot *g = opaque;
    unsigned int i = g->count;
    int right = x + w, bottom = y + h;
    unsigned char ink = g->dark_ink || role == FM_FILM_PLOT_ACCENT ? 0 : 255;
    unsigned char r = role == FM_FILM_PLOT_ACCENT ? 255 : ink;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > g->width) right = g->width;
    if (bottom > g->height) bottom = g->height;
    if (x >= right || y >= bottom || i == PLOT_VERTICES) return;
    x += g->x;
    right += g->x;
    y += g->y;
    bottom += g->y;
    g->vertices[i] = (struct Focalized_FilmEditorVertex){x, y, {r, ink, ink, alpha}};
    g->vertices[i + 1] = (struct Focalized_FilmEditorVertex){right, y, {r, ink, ink, alpha}};
    g->vertices[i + 2] = (struct Focalized_FilmEditorVertex){right, bottom, {r, ink, ink, alpha}};
    g->vertices[i + 3] = (struct Focalized_FilmEditorVertex){x, bottom, {r, ink, ink, alpha}};
    g->count += 4;
}

static void bar(Clay_ElementId id, int x, int y, int w, int h, Clay_Color color)
{
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(h)}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
        .backgroundColor = color,
    }) {}
}

static int text_width(const char *text, unsigned int length)
{
    Clay_StringSlice slice = {.chars = text, .baseChars = text, .length = (int32_t)length};
    Clay_TextElementConfig font = editor_font;
    return (int)Focal_measureText(slice, &font).width;
}

static void label_in_box(Clay_ElementId id, int x, int y, int w, int h,
                         const char *text, Clay_Color color, Clay_LayoutAlignmentX alignment)
{
    unsigned int length = strlen(text);
    Clay_TextElementConfig font = editor_font;
    font.textColor = color;
    while (length && text_width(text, length) > w) --length;
    CLAY(id, {
        .layout = {.sizing = {CLAY_SIZING_FIXED(w), CLAY_SIZING_FIXED(h)},
                   .childAlignment = {.x = alignment, .y = CLAY_ALIGN_Y_CENTER}},
        .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .offset = {x, y}},
    }) {
        CLAY_TEXT(Focal_text(text, length), font);
    }
}

static void label(Clay_ElementId id, int x, int y, int w, const char *text,
                  Clay_Color color, Clay_LayoutAlignmentX alignment)
{
    label_in_box(id, x, y, w, 44, text, color, alignment);
}

static void plot(int x, int y, int w, int h, int dark_ink,
                 enum FM_FilmEditorPanel panel, int thumbnail)
{
    Focalized_xt20FilmEditorPlot.x = x; Focalized_xt20FilmEditorPlot.y = y;
    Focalized_xt20FilmEditorPlot.width = w; Focalized_xt20FilmEditorPlot.height = h; Focalized_xt20FilmEditorPlot.dark_ink = dark_ink;
    const struct FM_FilmPlot sink = {w, h, &Focalized_xt20FilmEditorPlot, plot_rect};
    FM_FilmEditor_plot(&sink, panel, thumbnail);
}

static char *put_number(char *p, unsigned int n)
{
    if (n >= 10) p = put_number(p, n / 10);
    *p++ = '0' + n % 10;
    return p;
}

static const char *const titles[] = {"TONE CURVE", "COLOR", "SATURATION / HUE", "BRIGHT SAT"};

static char *put_signed(char *p, int n, int sign)
{
    if (n < 0) { *p++ = '-'; n = -n; }
    else if (sign) *p++ = '+';
    return put_number(p, (unsigned int)n);
}

static char *put_fixed(char *p, int n, int unit, int digits)
{
    unsigned int value = (unsigned int)(n < 0 ? -n : n);
    unsigned int scale = digits == 1 ? 10 : 100;
    value = (scale * value + (unsigned int)unit / 2) / (unsigned int)unit;
    if (n < 0) *p++ = '-';
    p = put_number(p, value / scale);
    *p++ = '.';
    if (digits == 2) *p++ = '0' + value / 10 % 10;
    *p++ = '0' + value % 10;
    *p = 0;
    return p;
}

static void home_tiles(int x, const struct FM_FilmEditorSurface *state)
{
    for (int group = 0; group < FM_FILM_EDITOR_ROWS; ++group) {
        int y = 72 + 60 * group, selected = state->selected == group;
        Clay_Color color = selected ? black : white;
        bar(FOCAL_IDI("tile", group), x + 80, y, 538, 54, selected ? white : shade);
        label(FOCAL_IDI("group", group), x + 94, y + 4, 230,
              group == FM_FILM_EDITOR_CHROMA - 1 ? "SATURATION" : titles[group], color, CLAY_ALIGN_X_LEFT);
        if (state->sources[group])
            label(FOCAL_IDI("source", group), x + 336, y + 4, 220, state->sources[group], color, CLAY_ALIGN_X_LEFT);
        if (state->thumbnails & (1u << group))
            plot(x + 562, y + 4, 52, 46, selected, (enum FM_FilmEditorPanel)(group + 1), 1);
    }
    bar(FOCAL_ID("marker"), x + 72, 88 + 60 * state->selected, 6, 23, red);
}

static void curve_panel(int x, const struct FM_FilmEditorSurface *state)
{
    char point[16] = "POINT ", output[16] = "OUTPUT ";
    strcpy(put_number(point + 6, (unsigned int)(state->selected + 1)), "/10");
    strcpy(put_number(output + 7, (unsigned int)state->output), "%");
    label(FOCAL_ID("point"), x + 400, PANEL_TOP + 14, 225, point, white, CLAY_ALIGN_X_LEFT);
    label(FOCAL_ID("output"), x + 400, PANEL_TOP + 62, 225, output, white, CLAY_ALIGN_X_LEFT);
    label(FOCAL_ID("saved"), x + 400, PANEL_TOP + 140, 225, "GRAY: SAVED", white, CLAY_ALIGN_X_LEFT);
    plot(x + 40, PANEL_TOP + 16, 330, 180, 0, FM_FILM_EDITOR_CURVE, 0);
}

static void matrix_panel(int x, const struct FM_FilmEditorSurface *state)
{
    const char *const rgb[] = {"R", "G", "B"};
    label(FOCAL_ID("out"), x + 14, PANEL_TOP - 2, 72, "OUT", white, CLAY_ALIGN_X_LEFT);
    for (int i = 0; i < 3; ++i) {
        label(FOCAL_IDI("column", i), x + 58 + i * 132, PANEL_TOP - 2, 124, rgb[i], white, CLAY_ALIGN_X_CENTER);
        label(FOCAL_IDI("row", i), x + 24, PANEL_TOP + 40 + i * 50, 34, rgb[i], white, CLAY_ALIGN_X_LEFT);
    }
    for (int i = 0; i < 9; ++i) {
        int left = x + 58 + (i % 3) * 132, y = PANEL_TOP + 40 + (i / 3) * 50;
        int selected = i == state->selected;
        char line[16];
        put_fixed(line, state->matrix[i], 1024, 2);
        bar(FOCAL_IDI("cell", i), left, y + 6, 125, 41, selected ? white : (Clay_Color){0, 0, 0, 120});
        label(FOCAL_IDI("coefficient", i), left, y, 116, line, selected ? black : white, CLAY_ALIGN_X_RIGHT);
    }
    plot(x + 470, PANEL_TOP + 30, 140, 140, 0, FM_FILM_EDITOR_MATRIX, 0);
    label(FOCAL_ID("colors"), x + 470, PANEL_TOP + 168, 140, "COLORS", white, CLAY_ALIGN_X_CENTER);
}

static void scale(int x, int y, int control, int value, int lo, int hi, Clay_Color color)
{
    bar(FOCAL_IDI("axis", control), x, y, 261, 2, color);
    for (int tick = 0; tick <= 10; ++tick) {
        int height = tick == 5 ? 7 : 4;
        bar(FOCAL_IDI("tick", control * 11 + tick), x + 26 * tick, y - height, 2, height + 5, color);
    }
    if (value < lo) value = lo;
    if (value > hi) value = hi;
    bar(FOCAL_IDI("indicator", control), x + 260 * (value - lo) / (hi - lo) - 4, y - 12, 9, 8, red);
}

static void chroma_panel(int x, const struct FM_FilmEditorSurface *state)
{
    for (int i = 0; i < 2; ++i) {
        int y = PANEL_TOP + 20 + i * 96, selected = i == state->selected;
        Clay_Color color = selected ? black : white;
        char line[16];
        if (selected) bar(FOCAL_IDI("selection", i), x + 16, y + 4, 445, 85, white);
        label(FOCAL_IDI("control", i), x + 30, y + 2, 230, i ? "HUE" : "SATURATION", color, CLAY_ALIGN_X_LEFT);
        if (i) {
            char *p = line;
            if (state->hue >= 0) *p++ = '+';
            strcpy(put_fixed(p, state->hue, 10, 1), " DEG");
        } else {
            line[0] = 'x';
            put_fixed(line + 1, state->saturation, 1024, 2);
        }
        label(FOCAL_IDI("value", i), x + 290, y + 2, 158, line, color, CLAY_ALIGN_X_RIGHT);
        scale(x + 180, y + 70, i, i ? state->hue : state->saturation, i ? -300 : 0, i ? 300 : 2048, color);
    }
    plot(x + 490, PANEL_TOP + 32, 120, 120, 0, FM_FILM_EDITOR_CHROMA, 0);
    label(FOCAL_ID("chroma"), x + 470, PANEL_TOP + 152, 160, "CHROMA", white, CLAY_ALIGN_X_CENTER);
}

static void luma_panel(int x, const struct FM_FilmEditorSurface *state)
{
    int s = state->selected, kind = s < 5 ? 0 : s < 10 ? 1 : 2, band = s < 10 ? s % 5 : s - 10;
    char line[32];
    strcpy(line, kind < 2 ? "BAND " : "EDGE ");
    strcpy(put_number(line + 5, (unsigned int)(band + 1)), kind < 2 ? " OF 5" : " OF 4");
    label(FOCAL_ID("band"), x + 40, PANEL_TOP + 112, 260, line, white, CLAY_ALIGN_X_LEFT);
    if (kind < 2) {
        int lo = band ? state->bounds[band - 1] : 0;
        int hi = band < 4 ? state->bounds[band] - 1 : 255;
        strcpy(line, "NO TONES");
        if (hi >= lo) {
            strcpy(line, "TONES ");
            char *p = put_number(line + 6, (unsigned int)lo);
            *p++ = '-';
            *put_number(p, (unsigned int)hi) = 0;
        }
        label(FOCAL_ID("tones"), x + 300, PANEL_TOP + 112, 300, line, white, CLAY_ALIGN_X_RIGHT);
    }
    label(FOCAL_ID("luma-control"), x + 40, PANEL_TOP + 156, 260,
          kind == 0 ? "BRIGHT BOOST" : kind == 1 ? "SATURATION" : "EDGE AT Y", white, CLAY_ALIGN_X_LEFT);
    if (kind == 0) *put_signed(line, state->corrections[band], 1) = 0;
    else if (kind == 1) { line[0] = 'x'; put_fixed(line + 1, state->gains[band], 256, 2); }
    else *put_number(line, (unsigned int)state->bounds[band]) = 0;
    label(FOCAL_ID("luma-value"), x + 300, PANEL_TOP + 156, 300, line, white, CLAY_ALIGN_X_RIGHT);
    plot(x + 40, PANEL_TOP + 14, 560, 96, 0, FM_FILM_EDITOR_LUMA, 0);
}

static void draw_editor_page(void)
{
    const struct FM_FilmEditorSurface state = FM_FilmEditor_surface();
    int x = ((int)Focal_screenSize().width - PANEL_WIDTH) / 2;
    int width = (int)Focal_screenSize().width, height = (int)Focal_screenSize().height;
#define UP_DOWN "\xef\x80\x87\xef\x80\x84 "
#define SIDES "\xef\x80\x88 "
#define EXIT {FOCAL_FOOTER_GLYPH_CANCEL, 0, "EXIT"}
    static const struct Focal_FooterHint hints[][3] = {
        {{0, 0, SIDES "SOURCE"}, {FOCAL_FOOTER_GLYPH_CONFIRM, 0, "TUNE"}, EXIT},
        {{0, 0, UP_DOWN "POINT"}, {0, 0, SIDES "MOVE"}, EXIT},
        {{0, 0, UP_DOWN "CELL"}, {0, 0, SIDES "VALUE"}, EXIT},
        {{0, 0, UP_DOWN "PICK"}, {0, 0, SIDES "ADJUST"}, EXIT},
        {{0, 0, UP_DOWN "ITEM"}, {0, 0, SIDES "ADJUST"}, EXIT},
    };
#undef UP_DOWN
#undef SIDES
#undef EXIT
    int footer_top = PANEL_TOP + PANEL_HEIGHT;
    int footer_height = height - footer_top;
    enum { TITLE_TOP = 8, TITLE_HEIGHT = 37 };
    char name[30];
    unsigned int n = 0;
    for (; state.name[n] && n < sizeof name - 2; ++n) {
        char c = state.name[n];
        name[n] = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
    }
    if (state.dirty) name[n++] = '*';
    name[n] = 0;

    Focalized_xt20FilmEditorPlot.count = 0;
    FOCAL_COMPONENT(Focalized_XT20FilmEditor) {
        CLAY(FOCAL_ID("editor"), {
            .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
        }) {
            if (state.panel == FM_FILM_EDITOR_HOME) {
                int right = 54 + text_width(name, n) + 24;
                if (right < 440) right = 440;
                if (right > 620) right = 620;
                bar(FOCAL_ID("title-band"), x + 40, TITLE_TOP, right - 39, TITLE_HEIGHT, title_shade);
                label_in_box(FOCAL_ID("name"), x + 54, TITLE_TOP, right - 78, TITLE_HEIGHT, name, white, CLAY_ALIGN_X_LEFT);
                home_tiles(x, &state);
            } else {
                bar(FOCAL_ID("title-band"), x + 40, TITLE_TOP, 581, TITLE_HEIGHT, title_shade);
                label_in_box(FOCAL_ID("title"), x + 54, TITLE_TOP, 325, TITLE_HEIGHT, titles[state.panel - 1], white, CLAY_ALIGN_X_LEFT);
                label_in_box(FOCAL_ID("name"), x + 379, TITLE_TOP, 227, TITLE_HEIGHT, name, white, CLAY_ALIGN_X_RIGHT);
                bar(FOCAL_ID("panel"), x, PANEL_TOP, PANEL_WIDTH, PANEL_HEIGHT, shade);
                switch (state.panel) {
                case FM_FILM_EDITOR_CURVE: curve_panel(x, &state); break;
                case FM_FILM_EDITOR_MATRIX: matrix_panel(x, &state); break;
                case FM_FILM_EDITOR_CHROMA: chroma_panel(x, &state); break;
                case FM_FILM_EDITOR_LUMA: luma_panel(x, &state); break;
                default: break;
                }
            }
            bar(FOCAL_ID("help-band"), x, footer_top, PANEL_WIDTH, footer_height, shade);
            /* The row stands on its anchor's bottom margin: this box centers it in the band. */
            const struct Focal_KeyActionStyle *keys = &Focal_theme()->key_action;
            bar(FOCAL_ID("keys"), x, footer_top, PANEL_WIDTH,
                (footer_height + keys->height) / 2 + keys->bottom, (Clay_Color){0});
            FOCAL_KEY_ACTION_ROW(.hints = hints[state.panel], .count = 3,
                                 .placement = FOCAL_KEY_ACTION_PANEL, .anchor = FOCAL_ID("keys").id);
            CLAY(FOCAL_ID("plot"), {
                .layout = {.sizing = {CLAY_SIZING_FIXED(width), CLAY_SIZING_FIXED(height)}},
                .floating = {.attachTo = CLAY_ATTACH_TO_PARENT, .zIndex = 1},
            }) {
                Focal_Custom(FOCAL_ID("geometry"), (unsigned int)Focalized_xt20FilmEditorDrawer, ++Focalized_xt20FilmEditorPlotRevision, 0, width, height);
            }
        }
    }
}

void (*const Focalized_xt20FilmEditorDrawPage)(void) = draw_editor_page;
