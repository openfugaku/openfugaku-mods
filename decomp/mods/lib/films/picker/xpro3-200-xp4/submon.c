/* lib/films/picker/xpro3-200-xp4 SUB MONITOR film box: the added film's own box on the X-Pro3's rear sub monitor, and the
 * battery level on every film box.
 *
 * The sub monitor (176x176 colour memory LCD, 4 bits a pixel) is drawn by stock task cdotlcd (0x10f1af4) from the
 * requests of the UILIB overlay's renderer (submon_render 0x3583710, ui task). On the REC screen the film box is one
 * 176x176 glyph of cdot_glyph_table (0x11f..0x130), and stock draws the WB and ISO values over it. An added film runs
 * over PROVIA, so the renderer asks cdot_draw_glyphs for PROVIA's box, glyph 0x12e at (0, 0) (#2094's submon.c;
 * emulator: submon_objects[0] is the box's glyph id and the screen shows that glyph).
 *
 * While an added film is the FILM SIMULATION choice (and develops as itself: FM_filmAddedEnabled, as rec_icon.c),
 * that one request becomes cdot_draw_image (0x10f1370, stock's opaque blit, a CPU copy) of the film's box
 * (lib/films/xt3-icons/xpro3-200-xp4: the build's film_xe4_submon_boxes, every added film's box in the glyph's format,
 * packed with LZ4), unpacked into box_pixels when the film changes; WB, ISO and the rest stay stock-drawn on top. The
 * glyph table itself is not written: it lies in the stock image (emulator: a build that pointed glyph 0x12e's record
 * at the box stalled at the first film change). Packed, all 17 boxes take 16 KB of the X-Pro3's mod data, where
 * film-sims' nine took 139 KB unpacked and KO's eight did not fit.
 *
 * Battery: this screen has none, but STANDARD (the detailed screen) does: stock's picker 0x1186f7c draws one of the
 * 33x18 battery glyphs of its table submon_battery_glyphs (by battery status) at the bottom right, where this screen
 * has the ISO value. Right after each box request (stock's or an added film's) the same glyph for the UI's battery
 * status (ui_battery_status), stood upright, goes to the bottom left corner, BATTERY_X/Y, left of stock's ISO label:
 * the box's own pixels there with the glyph's white pixels painted white, or black on the boxes whose WB and ISO stock
 * writes in black (light bottoms), through stock's blit (see STRIP_ROWS). SET UP > SUB MONITOR > BATTERY turns it off
 * and on (default ON), kept as {"battery": "on" | "off"} in section "sub_monitor" of FUJIMOD/SETTINGS.JSN.
 *
 * ISO label: on a film box stock draws the ISO value as two elements, the "ISO" / "ISO AUTO1"..
 * "AUTO3" label, one 40x40 glyph of ids 305..312, and the number, a text element. The UILIB overlay sends each image
 * element as its own cdot_draw_glyphs request (0x359abe4 copies the element's zero-ended id list and calls it through
 * the veneer 0x3932658), so the label is a request {id, 0}. SET UP > SUB MONITOR > ISO (default ON) turns the label
 * off: while a film box is the scene (submon_objects[0]) that request is dropped, and the box's own pixels stay under
 * the number. Kept as "iso": "on" | "off" in
 * the same section.
 *
 * Stock redraws the screen only when its object list changes, and a film change under PROVIA or a battery change
 * leaves it as it was, so after a change:
 * - the live-view sync (refresh.c) posts a redraw to the ui task (x70_menu_post), which runs the renderer once with
 *   the previous list marked stale (submon_prev_objects[0]) if the sub monitor shows a film box scene;
 * - any render meanwhile marks the previous list stale at its entry and draws everything.
 * The boxes are const data in the mod image, unpacked into one static buffer: no heap, no card reads, no timers,
 * nothing written outside RAM. #2094's version read them from SD card files.
 *
 * LUT films (lut_cards.c rows; their provider, the lut-films feature, draws each row's box on the camera from its table): a
 * LUT film also runs over PROVIA, so while one is selected (film_lut_selected) the same request draws the box the
 * provider draws over PROVIA's in the same buffer (film_lut_submon_box), with the battery over it. That part needs no artwork of
 * the added films', so it stays on a body built without it (XP4_FILMS_NO_ART), where the added films keep stock's
 * PROVIA box. */
#include <string.h>
#include "x70mod.h"
#include "fm_film_xp4.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "fm_hook.h"
#include "film_xe4.h"
#include "fm_film_body.h"          /* lib/films (xpp/choice.c: film_choice_key) and the X-Pro3 binding */
#if defined(XPP_FILM_SUBMON)
#ifndef XP4_FILMS_NO_ART
#include "film_xe4_icons.h"
#include "lz4.h"
#endif

enum {
    PROVIA_BOX = 0x12e, FIRST_BOX = 0x11f, LAST_BOX = 0x130, BOX_W = 176, BOX_H = 176, BOX_STRIDE = 88,
    FIRST = XE4_FILM_FIRST, NONE = 0xffffffffu, BOX_BYTES = BOX_STRIDE * BOX_H,
    LUT_BOX = 0x80,        /* current(): LUT_BOX | row for a LUT film row (above the added films' keys 0x20..) */
    GLYPH_W = 33, GLYPH_H = 18, GLYPH_STRIDE = (GLYPH_W + 1) / 2,
    /* The battery stands upright: the glyph turned a quarter turn clockwise, its terminal up and its bars filling from
     * below. Stock's ISO label starts at x 49 with a four-digit ISO and 20 px further left for each further digit (x 29
     * at five digits: emulator, owner's camera at ISO 12800), so the battery is centred in x 0..28 (an even x for the
     * blit below) and on the ISO value's rows, y 133..168. */
    BATTERY_X = 6, BATTERY_Y = 134, BATTERY_W = 18, BATTERY_H = 33, BATTERY_STRIDE = (BATTERY_W + 1) / 2,
    BATTERY_STATES = 8, BATTERY_AC = 10, AC_GLYPH = 0x45, WHITE = 0xe, FIRST_ISO_LABEL = 305, LAST_ISO_LABEL = 312,
    /* cdot_draw_image's blit (cdotlcd case 3, 0x10f1e44) takes its x as both column and row: it reads the message's x
     * (+0x18) for the framebuffer address `0x58 * x + x / 2` and never its y (+0x1c; emulator: an image sent to (8, 139)
     * landed at (8, 8)). Stock blits only at (0, 0). So the battery goes out as a strip from (BATTERY_X, BATTERY_X) down
     * to its bottom row: the box's own pixels, the battery in the last BATTERY_H rows. */
    STRIP_ROWS = BATTERY_Y + BATTERY_H - BATTERY_X, GLYPH_ROW = BATTERY_Y - BATTERY_X,
};
typedef char battery_upright[BATTERY_W == GLYPH_H && BATTERY_H == GLYPH_W && BATTERY_X % 2 == 0 ? 1 : -1];
#define BOX_BIT(id) (1u << ((id) - FIRST_BOX))
/* Boxes on which stock writes the WB and ISO values in black (emulator): ACROS and
 * MONOCHROME with their filters (grey bottoms), CLASSIC CHROME (orange), ETERNA (white); F-LOG (green) by its art. */
#define BLACK_TEXT (BOX_BIT(0x11f) | BOX_BIT(0x120) | BOX_BIT(0x121) | BOX_BIT(0x122) | BOX_BIT(0x124) | \
                    BOX_BIT(0x125) | BOX_BIT(0x126) | BOX_BIT(0x127) | BOX_BIT(0x129) | BOX_BIT(0x12a) | BOX_BIT(0x12b))

struct cdot_glyph { unsigned int width, height; const unsigned char *data; };
struct submon_battery_glyph { unsigned char x, y; unsigned short glyph; };

extern int cdot_draw_image(const void *data, unsigned int x, unsigned int y, unsigned int w, unsigned int h,
                           void (*done)(int));
extern const struct cdot_glyph cdot_glyph_table[];
extern const struct submon_battery_glyph submon_battery_glyphs[BATTERY_STATES];
extern volatile unsigned char ui_battery_status;    /* eBatteryStatus */
extern volatile unsigned int film_choice_key;       /* lib/films xpp/choice.c */
int FM_filmAddedEnabled(unsigned int key);          /* lib/films xpp/choice.c (film_sims.h) */
extern volatile unsigned int submon_objects[];      /* the renderer's object list: [0] = record 0's glyph id */
extern volatile unsigned int submon_prev_objects[]; /* its copy of the last list drawn */
extern char submon_render[];                        /* UILIB overlay renderer (ui task), entry hooked below */
void film_xe4_submon_glyphs_hook_stock(void);       /* stock cdot_draw_glyphs (FM_HOOK_ENTRY_ARGS below) */
extern volatile int film_lut_selected;              /* lut_cards.c: the LUT film row in effect, or -1 */
/* The LUT films' provider (lut-films' lut_submon.c), if linked: 1 if LUT film row `row` has a box; with `out`
 * (BOX_BYTES, holding PROVIA's box), the row's box is drawn there (film_lut_cards.h). */
int film_lut_submon_box(int row, unsigned char *out) __attribute__((weak));

#ifndef XP4_FILMS_NO_ART
/* Every added film has a box (film-sims' nine, KO's film sims' eight). */
typedef char boxes_cover_films[FILM_XE4_BOXES == XE4_FILM_COUNT ? 1 : -1];
typedef char box_bytes[FILM_XE4_SUBMON_BYTES == BOX_BYTES ? 1 : -1];
#endif
/* The box in box_pixels: current()'s value it was made for (an added film's key, or LUT_BOX | row), NONE before the
 * first. */
static unsigned char box_pixels[BOX_BYTES] __attribute__((aligned(64)));
static unsigned int unpacked = NONE;

/* shown: what the last box request drew, state(); asked: the state a posted redraw was for. */
static volatile unsigned int shown = NONE, asked = NONE, posted;
static unsigned char battery[BATTERY_STRIDE * STRIP_ROWS] __attribute__((aligned(8)));
/* Diagnostics, read by the tests and emulator walks. */
X70_SHARED volatile unsigned int film_xe4_submon_draws, film_xe4_submon_redraws, film_xe4_submon_batteries;
/* SUB MONITOR > BATTERY and ISO (the settings section and menu rows below); labels dropped, for the tests. */
X70_SHARED volatile int film_xe4_submon_battery_on = 1, film_xe4_submon_iso_on = 1;
X70_SHARED volatile unsigned int film_xe4_submon_iso_hidden;

/* The film whose box shows, 0 for stock's: an added film's key, or LUT_BOX | row for a LUT film row with a box. An
 * added film that develops as PROVIA (films off, or its set's mod not in the build) keeps PROVIA's box. */
static unsigned int current(void)
{
    int row = film_lut_selected;
#ifndef XP4_FILMS_NO_ART
    unsigned int key = film_choice_key;
    if (key - FIRST < FILM_XE4_BOXES && FM_filmAddedEnabled(key)) return key;
#endif
    if (row >= 0 && row < FILM_BODY_CARDS && film_lut_submon_box && film_lut_submon_box(row, 0))
        return LUT_BOX | (unsigned int)row;
    return 0;
}

/* current()'s box pixels, made once per change of film (unpacked, or built by the provider); 0 if that fails. */
static const unsigned char *box_of(unsigned int which)
{
    if (unpacked == which) return box_pixels;
    unpacked = NONE;
    if (which & LUT_BOX) {
        const struct cdot_glyph *provia = &cdot_glyph_table[PROVIA_BOX];
        if (!film_lut_submon_box || provia->width != BOX_W || provia->height != BOX_H) return 0;
        memcpy(box_pixels, provia->data, sizeof box_pixels);
        if (!film_lut_submon_box((int)(which & ~(unsigned int)LUT_BOX), box_pixels)) return 0;
    } else {
#ifndef XP4_FILMS_NO_ART
        const struct film_xe4_submon_box *box = &film_xe4_submon_boxes[which - FIRST];
        if (LZ4_decompress_safe((const char *)box->lz4, (char *)box_pixels, (int)box->size, (int)sizeof box_pixels) !=
            (int)sizeof box_pixels)
            return 0;
#else
        return 0;
#endif
    }
    unpacked = which;
    return box_pixels;
}

/* The battery glyph stock's STANDARD screen shows for the battery status; AC power: the set's bolt. 0: none. */
static unsigned int battery_glyph(void)
{
    unsigned int status = ui_battery_status;
    if (!film_xe4_submon_battery_on) return 0;
    if (status < BATTERY_STATES) return submon_battery_glyphs[status].glyph;
    return status == BATTERY_AC ? AC_GLYPH : 0;
}

static unsigned int state(void)
{
    return current() | battery_glyph() << 8 | (unsigned int)!film_xe4_submon_iso_on << 16;
}

static void drawn(int status)
{
    (void)status;
}

/* The battery over `box` (176x176 glyph pixels) at BATTERY_X/Y, after the box's own request. The strip above it is
 * the box's own pixels in a column where stock draws nothing over the box (its WB value and ISO label start at x 29 or
 * further right, and come after this request). */
static void draw_battery(const unsigned char *box, int black)
{
    unsigned int glyph = battery_glyph(), x, y;
    const struct cdot_glyph *mark;

    if (!glyph) return;
    mark = &cdot_glyph_table[glyph];
    if (mark->width != GLYPH_W || mark->height != GLYPH_H) return;
    for (y = 0; y < STRIP_ROWS; ++y) {
        const unsigned char *under = box + (BATTERY_X + y) * BOX_STRIDE + BATTERY_X / 2;
        unsigned char *to = battery + y * BATTERY_STRIDE;
        for (x = 0; x < BATTERY_STRIDE; ++x) to[x] = under[x];
        if (y < GLYPH_ROW) continue;
        for (x = 0; x < BATTERY_W; ++x) {
            /* Upright pixel (x, row) is the glyph's (row, GLYPH_H - 1 - x): its left end, the terminal, on top. */
            unsigned int column = y - GLYPH_ROW, line = GLYPH_H - 1 - x, shift = x & 1 ? 0 : 4;
            if ((mark->data[line * GLYPH_STRIDE + column / 2] >> (column & 1 ? 0 : 4) & 15) != WHITE) continue;
            to[x / 2] = (to[x / 2] & ~(15u << shift)) | (black ? 0 : WHITE) << shift;
        }
    }
    if (cdot_draw_image(battery, BATTERY_X, BATTERY_X, BATTERY_W, STRIP_ROWS, drawn) == 0) ++film_xe4_submon_batteries;
}

/* cdot_draw_glyphs(ids, x, y, done): a film box request, {box, 0} at (0, 0) with no callback; or, with ISO off, the
 * ISO label's request {label, 0} on a film box scene, which is dropped. */
int film_xe4_submon_glyphs_hook(unsigned int *args)
{
    const unsigned short *ids = (const unsigned short *)args[0];
    const struct cdot_glyph *record;
    const unsigned char *pixels;
    unsigned int box, key, scene = submon_objects[0];

    if (ids && !film_xe4_submon_iso_on && ids[0] >= FIRST_ISO_LABEL && ids[0] <= LAST_ISO_LABEL && ids[1] == 0 &&
        scene >= FIRST_BOX && scene <= LAST_BOX) {
        ++film_xe4_submon_iso_hidden;
        args[0] = 0;
        return 1;
    }
    if (!ids || ids[0] < FIRST_BOX || ids[0] > LAST_BOX || ids[1] != 0 || args[1] || args[2] || args[3]) return 0;
    box = ids[0];
    key = box == PROVIA_BOX ? current() : 0;
    pixels = key ? box_of(key) : 0;
    shown = state();
    asked = NONE;                                   /* a box is being drawn: any earlier redraw request is settled */
    if (pixels && cdot_draw_image(pixels, 0, 0, BOX_W, BOX_H, drawn) == 0) {
        ++film_xe4_submon_draws;
        draw_battery(pixels, 0);
        args[0] = 0;
        return 1;
    }
    /* Stock's box (or the added one did not unpack, or the queue refused it): stock's request first, then the battery
     * over it. */
    args[0] = FM_ENTRY_ARGS_STOCK(film_xe4_submon_glyphs_hook, int (const unsigned short *, unsigned int, unsigned int,
                                                          void (*)(int)))(ids, 0, 0, 0);
    if (key) shown = NONE;                          /* the added box did not go out: try again on the next sync */
    record = &cdot_glyph_table[box];
    if (record->width == BOX_W && record->height == BOX_H) draw_battery(record->data, (BLACK_TEXT & BOX_BIT(box)) != 0);
    return 1;
}
FM_HOOK_ENTRY_ARGS(cdot_draw_glyphs, film_xe4_submon_glyphs_hook);

static void redraw(void)     /* ui task */
{
    void (*volatile render)(void) = (void (*)(void))(void *)submon_render;   /* out of branch reach: blx */
    unsigned int box = submon_objects[0];
    posted = 0;
    if (box < FIRST_BOX || box > LAST_BOX || state() == shown) return;  /* another scene: its next draw is full */
    submon_prev_objects[0] = NONE;                  /* the previous list differs: stock redraws the whole screen */
    ++film_xe4_submon_redraws;
    render();
}

void film_xe4_submon_sync(void)          /* refresh.c, live-view sync: one post per change */
{
    unsigned int want = state();
    if (want == shown || want == asked || posted) return;
    asked = want;
    posted = 1;
    if (x70_menu_post(redraw) < 0) {
        posted = 0;
        asked = NONE;
    }
}
FM_ON(FM_FilmXp4LiveSynced, film_xe4_submon_sync);

int film_xe4_submon_render_hook(unsigned int *args)
{
    (void)args;
    if (state() != shown) submon_prev_objects[0] = NONE;
    return 0;
}
FM_ARM32_LONG_ENTRY_ARGS(submon_render, film_xe4_submon_render_hook);

/* {"battery": "on" | "off", "iso": "on" | "off"}; a missing field keeps ON. */
static char settings_buffer[48];
/* 1: the field is there and sets *on; 0: it is missing; -22: anything but "on" or "off". */
static int decode_switch(struct x70_json *json, const char *name, int *on)
{
    char word[4];
    int field = x70_json_find(json, 0, name);
    if (field < 0) return 0;
    if (x70_json_string(json, field, word, sizeof word) < 0) return -22;
    *on = !strcmp(word, "on");
    if (!*on && strcmp(word, "off")) return -22;
    return 1;
}
static int settings_decode(const char *text, int length)
{
    jsmntok_t tokens[5];
    struct x70_json json;
    int battery = 1, iso = 1, found_battery, found_iso;
    if (x70_json_parse(&json, text, length, tokens, 5) || tokens[0].type != JSMN_OBJECT) return -22;
    found_battery = decode_switch(&json, "battery", &battery);
    found_iso = decode_switch(&json, "iso", &iso);
    if (found_battery < 0 || found_iso < 0 || tokens[0].size != found_battery + found_iso) return -22;
    film_xe4_submon_battery_on = battery;
    film_xe4_submon_iso_on = iso;
    return 1;
}
static int settings_encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, film_xe4_submon_battery_on ? "{\"battery\":\"on\"," : "{\"battery\":\"off\",");
    x70_json_text(writer, film_xe4_submon_iso_on ? "\"iso\":\"on\"}" : "\"iso\":\"off\"}");
    return writer->error ? -28 : 0;
}
X70_SHARED struct x70_settings_file film_xe4_submon_settings =
    X70_SETTINGS_SECTION("sub_monitor", settings_decode, settings_encode, settings_buffer, sizeof settings_buffer, 0);

/* SET UP > SUB MONITOR: a SET-UP section row opening a page, as HIDE FILMS (lib/menu/xpp serves pages from SET-UP lists
 * only); key 0x172 after HIDE FILMS 0x16f and DEVTOOLS 0x170 (0x171 is the X-T4's sd-autostart). The page holds the
 * CLASSIC screen's own items, BATTERY and ISO, as stock's SUB MONITOR SETTING > STANDARD holds that screen's items. A
 * change shows at the next live-view sync (film_xe4_submon_sync), like a battery change. */
extern struct x70_menu_node ui_setup_menu_node;
static const struct x70_menu_page submon_page = {.title = "SUB MONITOR"};
X70_MENU_ITEM(film_xe4_submon_item, PAGE) = {
    .parent = &ui_setup_menu_node, .key = 0x172, .label = "SUB MONITOR", .page = &submon_page
};
static const struct x70_setting_choice switch_choices[] = {{"on", 1}, {"off", 0}, {0, 0}};
static const char *const switch_labels[] = {"ON", "OFF"};
X70_MENU_ITEM(film_xe4_submon_battery_item, VALUE) = {
    .parent_item = &film_xe4_submon_item, .key = 0, .label = "BATTERY",
    .file = &film_xe4_submon_settings, .value = &film_xe4_submon_battery_on,
    .choices = switch_choices, .choice_labels = switch_labels,
};
/* The ISO label on film boxes (film_xe4_submon_glyphs_hook). */
X70_MENU_ITEM(film_xe4_submon_iso_item, VALUE) = {
    .parent_item = &film_xe4_submon_item, .key = 1, .label = "ISO",
    .file = &film_xe4_submon_settings, .value = &film_xe4_submon_iso_on,
    .choices = switch_choices, .choice_labels = switch_labels,
};

static void settings_start(void) { x70_settings_start(&film_xe4_submon_settings, 300); }
FM_ON(FM_BootScreenOn, settings_start);
#endif
