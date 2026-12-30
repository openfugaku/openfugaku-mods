/* chooser_records and fn_open_chooser_hook, compiled from menu_entries.c (test_chooser_records.py puts the engine's own
 * functions in engine_functions.h): every Fn chooser shares one set of records, which hold the open entry's texts. */
#include <assert.h>

enum { TAG = 0x1000000, XPP_MENU_ENTRIES = 4, XPP_MENU_VALUES = 5, PIXEL_CHOOSER_KEY = 0x55, FIRST_ITEM = 2 };

struct menu_resource { unsigned int words[12]; };
struct xpp_menu_item { unsigned int (*choice_resource_fn)(const struct xpp_menu_item *, unsigned int); };

static struct menu_resource chooser_resources[XPP_MENU_VALUES];
static const unsigned int counts[XPP_MENU_ENTRIES] = {3, 2, 5, 0};
static int chooser, pressed, hidden = -1, mode = 1, opened_chooser;
static struct menu_resource opened[XPP_MENU_VALUES];
int xpp_menu_fn_virtual_entry;

static unsigned int glyph(const struct xpp_menu_item *owned, unsigned int v) { (void)owned; return v == 1 ? 0xff000123 : 0; }
static const struct xpp_menu_item glyphs = {glyph}, plain;
static void prepare(void) {}
static int menu_mode(void) { return mode; }
static int fn_entry(void) { return pressed; }
static int is_item(unsigned int e) { return e >= FIRST_ITEM; }
static const struct xpp_menu_item *item(unsigned int e) { return e == FIRST_ITEM ? &glyphs : &plain; }
static int entry_hidden(unsigned int e) { return (int)e == hidden; }
static int show_values(unsigned int e) { (void)e; return 0; }
static unsigned int count_of(unsigned int e) { return counts[e]; }
static unsigned int title_label(unsigned int e) { return e; }
static unsigned int value_label(unsigned int e, unsigned int v) { return 0x100 * (e + 1) + v; }
#define FN_ONLY(e) 0

/* Stock opens the menu here: the records must be this entry's already. */
int fn_record_menu_open(unsigned int key)
{
    unsigned int v;
    assert(key == PIXEL_CHOOSER_KEY);
    opened_chooser = chooser;
    for (v = 0; v < XPP_MENU_VALUES; ++v) opened[v] = chooser_resources[v];
    return 1;
}

#include "engine_functions.h"

static void press(int e) { unsigned int args[2] = {0, 0}; pressed = e; opened_chooser = 0; assert(fn_open_chooser_hook(args)); }

static void shows(unsigned int e)
{
    unsigned int v;
    assert(opened_chooser == (int)e + 1);
    for (v = 0; v < counts[e]; ++v) {
        unsigned int word = e == FIRST_ITEM && mode && v == 1 ? 0xff000123 : TAG | value_label(e, v);
        assert(opened[v].words[0] == (TAG | title_label(e)));
        assert(opened[v].words[2] == word && opened[v].words[4] == word);
    }
}

int main(void)
{
    unsigned int args[2] = {0, 0}, v;
    press(0); shows(0);
    press(1); shows(1);                         /* another setting's button after the first chooser */
    press(0); shows(0);
    press(2); shows(2);                         /* the longest list, with a glyph for one value */
    mode = 0; press(2); shows(2);               /* text where glyphs are not drawn */
    press(1); shows(1);

    hidden = 0;                                 /* refused: nothing opens, the records stay */
    press(0);
    assert(!opened_chooser && !chooser && chooser_resources[0].words[0] == (TAG | title_label(1)));
    press(3);                                   /* no values */
    assert(!opened_chooser && !chooser);
    pressed = -1;                               /* a stock function */
    assert(!fn_open_chooser_hook(args) && !chooser);
    for (v = 0; v < counts[1]; ++v) assert(chooser_resources[v].words[2] == (TAG | value_label(1, v)));
    return 0;
}
