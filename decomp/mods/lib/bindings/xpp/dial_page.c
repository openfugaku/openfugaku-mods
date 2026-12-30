/* DIAL SETTING's data (dial_page.h) over this library's bindings. */
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "x70_settings.h"
#include "fujimod_bindings.h"
#include "fujimod_binding_actions.h"
#include "fujimod_binding_config.h"
#include "bindings_catalog.h"
#include "dial_page.h"
#include <string.h>

#ifdef XPP_CONTROLS_DIAL_PAGE
#ifndef XPP_CONTROLS_DIAL_BODY
#error "A target with XPP_CONTROLS_DIAL_PAGE names its controls in XPP_CONTROLS_DIAL_BODY (dial_body.h)"
#endif
#include XPP_CONTROLS_DIAL_BODY

#define places Controls_dialBody.places
#define PLACE_COUNT Controls_dialBody.place_count

/* A control before a change: its action, and the value names if it had any. */
struct kept_control {
    int place, action;
    unsigned int count;
    unsigned int keys[CONTROLS_DIAL_POSITIONS];
};
static struct kept_control kept[2] = {{.place = -1}, {.place = -1}};

static int known(int place) { return place >= 0 && place < PLACE_COUNT; }

static void save(void) { FM_NativeSettingsRequestSave(&fujimod_bindings_settings, 0); }

/* The catalog's index of a mark, or -1. */
static int catalog_position(int place, unsigned int position)
{
    unsigned int index;
    if (!known(place) || position >= places[place].positions) return -1;
    for (index = 0; index < fujimod_controls[places[place].control].count; ++index)
        if (!strcmp(fujimod_control_positions[places[place].control][index], places[place].marks[position]))
            return (int)index;
    return -1;
}

unsigned int ui_setting_current_value(unsigned int setting);

/* What the camera itself does with a place. */
static const char *stock_name(int place, int brief)
{
    const struct Controls_DialPlace *of = &places[place];
    const char *const *names = brief ? of->stock_briefs : of->stock_names;
    return names[of->stock_setting && ui_setting_current_value(of->stock_setting) == 1];
}

static int bound(int place) { return READ(fujimod_bindings[places[place].control]); }

/* The action whose values the place lists. */
static int own(int place) { return places[place].own_action; }
static int listed(int place) { return own(place) ? own(place) : bound(place); }

unsigned int Controls_dialPositions(int place) { return known(place) ? places[place].positions : 0; }

const char *Controls_dialPositionName(int place, unsigned int position)
{
    if (!known(place) || position >= places[place].positions) return "";
    return (places[place].labels ? places[place].labels : places[place].marks)[position];
}

int Controls_dialPositionMoved(int place, unsigned int position)
{
    const int index = catalog_position(place, position);
    return index >= 0 && own(place) && bound(place) == own(place) &&
        bindings_position_value(places[place].control, (unsigned int)index) !=
            fujimod_controls[places[place].control].keys[index];
}

int Controls_dialAction(int place)
{
    unsigned int position;
    if (!known(place)) return FUJIMOD_BINDING_STOCK;
    if (!own(place)) return bound(place);
    for (position = 0; position < places[place].positions; ++position)
        if (Controls_dialPositionMoved(place, position)) return own(place);
    return FUJIMOD_BINDING_STOCK;
}

/* In the order the page lists them. */
static const struct { unsigned char action; unsigned short glyph; const char *brief; } faces[] = {
    {FUJIMOD_BINDING_ISO, 0xf03d, "ISO"},
    {FUJIMOD_BINDING_FILM_SIMULATION, 0xf06a, "FILM"},
    {FUJIMOD_BINDING_CUSTOM_SETTING, 0xf1ba, "CUSTOM"},
    {FUJIMOD_BINDING_SELECT_RECIPE, 0xf069, "RECIPE"},
    {FUJIMOD_BINDING_ASPECT_RATIO, 0xf1f1, "ASPECT"},
    {FUJIMOD_BINDING_WHITE_BALANCE, 0xf076, "WB"},
    {FUJIMOD_BINDING_DRANGE, 0xf064, "D RANGE"},
    {FUJIMOD_BINDING_HIGHLIGHT, 0xf230, "H TONE"},
    {FUJIMOD_BINDING_SHADOW, 0xf231, "S TONE"},
    {FUJIMOD_BINDING_STILLCOLOR, 0xf082, "COLOR"},
    {FUJIMOD_BINDING_SHARPNESS, 0xf217, "SHARP"},
    {FUJIMOD_BINDING_NR, 0xf207, "NR"},
    {FUJIMOD_BINDING_QUALITY, 0xf063, "QUALITY"},
    {FUJIMOD_BINDING_PIXEL, 0xf056, "SIZE"},
    {FUJIMOD_BINDING_PHOTOMETRYMODE, 0xf091, "METER"},
    {FUJIMOD_BINDING_SHUTTER_TYPE, 0xf1c1, "SHUTTER"},
    {FUJIMOD_BINDING_SELFTIMER, 0xf1ce, "TIMER"},
    {FUJIMOD_BINDING_D_RANGE_PRIORITY, 0xf13a, "DR PRIO"},
    {FUJIMOD_BINDING_TONE_CURVE, 0xf083, "CURVE"},
    {FUJIMOD_BINDING_CLARITY, 0xf12c, "CLARITY"},
    {FUJIMOD_BINDING_FILM_GRAIN, 0xf186, "GRAIN"},
    {FUJIMOD_BINDING_COLOR_CHROME_EFFECT, 0xf2b7, "CHROME"},
    {FUJIMOD_BINDING_COLOR_CHROME_FX_BLUE, 0xf0f0, "FX BLUE"},
    {FUJIMOD_BINDING_HIGHLIGHT_ROLLOFF, 0xf183, "ROLLOFF"},
    {FUJIMOD_BINDING_VIGNETTE, 0xf097, "VIGNETTE"},
    {FUJIMOD_BINDING_FILM_FRAME, 0xf1bb, "FRAME"},
    {FUJIMOD_BINDING_LIGHT_LEAKS, 0xf12d, "LEAKS"},
    {FUJIMOD_BINDING_FRAMING_GUIDELINE, 0xf19f, "GUIDES"},
    {FUJIMOD_BINDING_SURROUND_VIEW, 0xf0b4, "OUTSIDE"},
    {FUJIMOD_BINDING_RAW_VIEW_ASSIST, 0xf1ac, "RAW VIEW"},
    {FUJIMOD_BINDING_SNAP_FOCUS_DISTANCE, 0xf1cd, "SNAP"},
    {FUJIMOD_BINDING_DRIVE, 0xf2a6, "DRIVE"},
    {FUJIMOD_BINDING_NEXT_FRAMING_GUIDELINE, 0xf11d, "GUIDE"},
    {FUJIMOD_BINDING_SNAP_FOCUS, 0xf1cd, "SNAP"},
    {FUJIMOD_BINDING_RAW_VIEW, 0xf135, "RAW"},
};

/* A dial or lever sets one of an action's values. A trigger has none. */
static int offered(int place, int action)
{
    /* A press of FRAMING GUIDELINE is NEXT FRAMING GUIDELINE. A saved choice
     * of the action that only does that stays listed. */
    if (action == FUJIMOD_BINDING_NEXT_FRAMING_GUIDELINE && places[place].kind == CONTROLS_PRESS &&
        bound(place) != action && bindings_action_enrolled(FUJIMOD_BINDING_FRAMING_GUIDELINE)) return 0;
    return bindings_action_enrolled(action) && FUJIMOD_BINDING_CHOICE_ALLOWED(places[place].control, action) &&
        (places[place].kind == CONTROLS_PRESS || bindings_action_options(action));
}

unsigned int Controls_dialChoices(int place, unsigned char *actions)
{
    unsigned int count = 0, i;
    int action;
    if (!known(place)) return 0;
    actions[count++] = FUJIMOD_BINDING_STOCK;
    for (i = 0; i < sizeof faces / sizeof faces[0]; ++i)
        if (offered(place, faces[i].action)) actions[count++] = faces[i].action;
    /* Then what a mod enrolled without a face here. */
    for (action = FUJIMOD_BINDING_STOCK + 1; action < FUJIMOD_BINDING_COUNT && count < CONTROLS_DIAL_CHOICES; ++action) {
        for (i = 0; i < count && actions[i] != action; ++i) {}
        if (i == count && offered(place, action)) actions[count++] = (unsigned char)action;
    }
    return count;
}

const char *Controls_dialActionName(int place, int action)
{
    static char name[48];
    const int press = known(place) && places[place].kind == CONTROLS_PRESS;
    if (action == FUJIMOD_BINDING_STOCK && known(place)) return stock_name(place, 0);
    if (action == FUJIMOD_BINDING_STOCK ||
        !(press ? bindings_action_press_label : bindings_action_label)(action, name, sizeof name)) return "STOCK";
    return name;
}

const char *Controls_dialActionBrief(int place, int action)
{
    unsigned int i;
    if (action == FUJIMOD_BINDING_STOCK && known(place)) return stock_name(place, 1);
    for (i = 0; i < sizeof faces / sizeof faces[0]; ++i)
        if (faces[i].action == action) return faces[i].brief;
    return Controls_dialActionName(-1, action);
}

unsigned short Controls_dialActionGlyph(int action)
{
    unsigned int i;
    for (i = 0; i < sizeof faces / sizeof faces[0]; ++i)
        if (faces[i].action == action) return faces[i].glyph;
    return 0;
}

int Controls_dialOwner(int action, int place)
{
    int other;
    if (action == FUJIMOD_BINDING_STOCK || !known(place) || places[place].kind == CONTROLS_PRESS) return -1;
    for (other = 0; other < PLACE_COUNT; ++other)
        if (other != place && places[other].kind != CONTROLS_PRESS && bound(other) == action) return other;
    return -1;
}

/* ---- changes ------------------------------------------------------------- */

static void keep(struct kept_control *out, int place)
{
    const int control = places[place].control;
    const struct bindings_config_view config = bindings_config(control);
    unsigned int index;
    out->place = place;
    out->action = bound(place);
    out->count = config.position_count && *config.position_count ? fujimod_controls[control].count : 0;
    for (index = 0; index < out->count; ++index) out->keys[index] = bindings_position_value(control, index);
}

static void restore(const struct kept_control *from)
{
    const int control = places[from->place].control;
    unsigned int index;
    fujimod_binding_set(control, from->action);
    for (index = 0; index < from->count; ++index) bindings_position_set(control, index, from->keys[index]);
}

void Controls_dialForget(void) { kept[0].place = kept[1].place = -1; }
int Controls_dialCanUndo(void) { return kept[0].place >= 0; }

void Controls_dialUndo(void)
{
    const struct kept_control first = kept[0], second = kept[1];
    if (first.place < 0) return;
    Controls_dialForget();
    restore(&first);
    if (second.place >= 0) restore(&second);
    save();
}

void Controls_dialAssign(int place, int action)
{
    const int owner = Controls_dialOwner(action, place);
    if (!known(place) || own(place) || bound(place) == action) return;
    keep(&kept[0], place);
    kept[1].place = -1;
    if (owner >= 0) {
        keep(&kept[1], owner);
        fujimod_binding_set(places[owner].control, FUJIMOD_BINDING_STOCK);
    }
    fujimod_binding_set(places[place].control, action);
    save();
}

void Controls_dialReset(int place)
{
    if (Controls_dialAction(place) == FUJIMOD_BINDING_STOCK) return;
    keep(&kept[0], place);
    kept[1].place = -1;
    fujimod_binding_set(places[place].control, FUJIMOD_BINDING_STOCK);
    save();
}

/* ---- values -------------------------------------------------------------- */

/* A place's own values are listed as the dial has them, then the mods' own. */
static unsigned int value_key(int place, unsigned int value)
{
    if (own(place) && value < places[place].positions) {
        const int index = catalog_position(place, value);
        if (index >= 0) return fujimod_controls[places[place].control].keys[index];
    }
    return bindings_action_key_at(listed(place), value);
}

static int value_of_key(int place, unsigned int key)
{
    unsigned int value;
    for (value = 0; value < Controls_dialValues(place); ++value)
        if (value_key(place, value) == key) return (int)value;
    return -1;
}

unsigned int Controls_dialValues(int place)
{ return known(place) && places[place].positions ? bindings_action_options(listed(place)) : 0; }

int Controls_dialValue(int place, unsigned int position)
{
    const int index = catalog_position(place, position);
    unsigned int key;
    if (index < 0) return -1;
    key = own(place) && bound(place) != own(place) ?
        fujimod_controls[places[place].control].keys[index] :
        bindings_position_value(places[place].control, (unsigned int)index);
    return value_of_key(place, key);
}

int Controls_dialTakes(int place, unsigned int position, unsigned int value)
{
    const int index = catalog_position(place, position);
    unsigned int key;
    int option;
    if (index < 0 || value >= Controls_dialValues(place)) return 0;
    key = value_key(place, value);
    if (own(place) && key == fujimod_controls[places[place].control].keys[index]) return 1;
    option = bindings_action_index(listed(place), key);
    return option >= 0 && bindings_action_option_allowed(listed(place), (unsigned int)option);
}

void Controls_dialSetValue(int place, unsigned int position, unsigned int value)
{
    const int index = catalog_position(place, position);
    if (index < 0 || !Controls_dialTakes(place, position, value)) return;
    if (own(place) && bound(place) != own(place)) fujimod_binding_set(places[place].control, own(place));
    bindings_position_set(places[place].control, (unsigned int)index, value_key(place, value));
    /* The last moved position came home: the dial is stock's again. */
    if (own(place) && Controls_dialAction(place) == FUJIMOD_BINDING_STOCK)
        fujimod_binding_set(places[place].control, FUJIMOD_BINDING_STOCK);
    Controls_dialForget();
    save();
}

unsigned int Controls_dialValueResource(int place, unsigned int value)
{ return bindings_stock_caption_resource(listed(place), value_key(place, value)); }

void Controls_dialValueLabel(int place, unsigned int value, char *out, unsigned int capacity)
{
    const int index = bindings_action_index(listed(place), value_key(place, value));
    out[0] = 0;
    if (index >= 0) bindings_action_option_label(listed(place), (unsigned int)index, out, capacity);
}

unsigned short Controls_dialValueGlyph(int place, unsigned int value, const char **brief)
{
    static const struct { unsigned char action, key; unsigned short glyph; const char *brief; } icons[] = {
#define FILM(...) {FUJIMOD_BINDING_FILM_SIMULATION, __VA_ARGS__}
#define WB(...) {FUJIMOD_BINDING_WHITE_BALANCE, __VA_ARGS__}
        FILM(0, 0xf06a, "PROVIA"), FILM(3, 0xf06b, "Velvia"), FILM(1, 0xf06c, "ASTIA"), FILM(14, 0xf268, "CLASSIC"),
        FILM(13, 0xf201, "NEG. Hi"), FILM(12, 0xf202, "NEG. Std"), FILM(5, 0xf06e, "SEPIA"),
        WB(0, 0xf10c, "AUTO"), WB(4, 0xf1c4, "KELVIN"), WB(5, 0xf077, "DAYLIGHT"), WB(6, 0xf078, "SHADE"),
        WB(7, 0xf07a, "FLUOR. 1"), WB(8, 0xf07b, "FLUOR. 2"), WB(9, 0xf07c, "FLUOR. 3"),
        WB(10, 0xf079, "INCAND."), WB(11, 0xf07d, "UNDERWATER"),
#undef FILM
#undef WB
    };
    const unsigned int key = value_key(place, value);
    unsigned int i;
    for (i = 0; i < sizeof icons / sizeof icons[0]; ++i)
        if (icons[i].action == listed(place) && icons[i].key == key) { *brief = icons[i].brief; return icons[i].glyph; }
    return 0;
}
#endif
