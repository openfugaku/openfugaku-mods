/* Added films in playback RAW CONVERSION > FILM SIMULATION.
 *
 * Stock keeps a conversion's film as two codes in the conversion state: a
 * color code (+0x8) and, in the word that holds COLOR for a color film
 * (+0x1c, 1..5), a monochrome code (6..10).
 * ui_update_raw_conversion_setting writes them from the picker's keys 0..10
 * and develops any other key as PROVIA; playback_display_convert_properties
 * maps them back to the native film for development and the MakerNote.
 *
 * An added film is PROVIA's color code; the conversion's own film is
 * lib/film-engine's (FM_FilmConversion_film), so COLOR stays the
 * conversion's own and setting COLOR keeps the film. The picker's rows follow
 * the shared film order; added rows show their shooting picker artwork and
 * name. */
#include "fm_event.h"
#include "api.h"
#include "x70mod.h"
#include "x70_mod_settings.h"
#include "film_raw_conversion.generated.h"
#include "x70_walkthrough_native.h"
#include "fm_films.h"
#include "fm_raw_conversion.h"
#include "x70_menu_abi.h"
#include "x70_item_record.h"
#include "ui/menus/ui_drawing.h"

#define CARD_COUNT (FILM_RAW_CARD_LAST - FILM_RAW_CARD_FIRST + 1)
#define CARD_KEY_FIRST (FILM_RAW_FIRST + FILM_RAW_BUILTIN_COUNT)
#define CHOICE_END 0x7ffffffeu

/* lib/films: the shared catalog in picker order and its change observers. */
extern volatile unsigned int film_builtin_enabled, film_cards_enabled;
unsigned int film_catalog_count(void);
int film_catalog_id(unsigned int index);
unsigned int film_catalog_resource(unsigned int index);
unsigned int film_identity_icon(int id);

extern const unsigned int ui_film_raw_conversion_children[], ui_film_raw_conversion_records[];
extern unsigned int ui_film_raw_conversion_node[];
void ui_update_raw_conversion_setting(int setting, int key);
void film_raw_update_stock(int setting, int key);

/* Keys are the shooting picker's: built-in enums, then card films by ID. */
static int added(unsigned int value)
{
    return (film_builtin_enabled && value >= FILM_RAW_FIRST && value < CARD_KEY_FIRST) ||
        (film_cards_enabled && value >= FILM_RAW_CARD_FIRST && value <= FILM_RAW_CARD_LAST);
}
static unsigned int key_value(unsigned int key)
{
    return key < CARD_KEY_FIRST ? key : key - CARD_KEY_FIRST + FILM_RAW_CARD_FIRST;
}
static unsigned int value_key(unsigned int value)
{
    return value < FILM_RAW_CARD_FIRST ? value : value - FILM_RAW_CARD_FIRST + CARD_KEY_FIRST;
}

/* The last committed picker key, for walkthrough option observation. */
X70_SHARED unsigned int film_raw_conversion_key;
/* Optional tone extension of RAW CONVERSION's other rows (tone-steps):
 * nonzero when it committed the key itself. */
int tone_steps_raw_update(int setting, int key) __attribute__((weak));

/* Picker key -> conversion state; stock keys clear an added film first. */
void film_raw_update(int setting, int key)
{
    if (setting == FILM_RAW_SETTING) {
        unsigned int value = key_value((unsigned int)key);
        film_raw_conversion_key = (unsigned int)key;
        if ((unsigned int)key >= FILM_RAW_FIRST && added(value)) (void)FM_FilmConversion_set(value);
        else FM_FilmConversion_clear();
        film_raw_update_stock(setting, (unsigned int)key >= FILM_RAW_FIRST ? 0 : key);
        return;
    }
    if (tone_steps_raw_update && tone_steps_raw_update(setting, key)) return;
    film_raw_update_stock(setting, key);
}

static unsigned int current(void *context)
{
    FM_FilmId film;
    (void)context;
    return FM_FilmConversion_film(&film) && added(film) ? value_key(film) : X70_MOD_VALUE_NONE;
}
static void apply(void *context, unsigned int key)
{
    (void)context;
    ui_update_raw_conversion_setting(FILM_RAW_SETTING, (int)key);
}
static void clear(void *context, unsigned int key)
{
    (void)context;
    (void)key;
}
static int status(void *context, unsigned int key)
{
    (void)context;
    return added(key_value(key)) ? 0 : 3;
}
static const char *const names[] = {
    "eterna", "classic_negative", "bleach_bypass", "nostalgic_negative", "reala_ace",
    "neutral", "acros", "acros_yellow", "acros_red", "acros_green",
    "card_200", "card_201", "card_202", "card_203", "card_204", "card_205", "card_206", "card_207",
    "card_208", "card_209", "card_210", "card_211", "card_212", "card_213", "card_214", "card_215"
};
_Static_assert(sizeof names / sizeof names[0] == FILM_RAW_BUILTIN_COUNT + CARD_COUNT, "one name per added film");
X70_STOCK_CHOICE(film_raw_choice, FILM_RAW_SETTING, FILM_RAW_FIRST, "raw_conversion_film", names,
    .current = current, .apply = apply, .clear = clear, .status = status);

/* RAW CONVERSION opens on the film the RAF was shot with (lib/film-engine). */
static void raw_open(const struct FM_RawConversionOpened *event)
{
    FM_FilmId film;
    (void)event;
    if (FM_FilmConversion_film(&film) && added(film)) film_raw_conversion_key = value_key(film);
}
FM_ON(FM_RawConversionOpened, raw_open);

/* Picker rows in the shared film order. Stock rows keep their records;
 * added rows take their picker artwork and their name (picker word 3). */
X70_SHARED unsigned int film_raw_children[2 * FILM_RAW_CAPACITY] = {FILM_RAW_STOCK_CHILDREN};
X70_SHARED unsigned int film_raw_records[8 * FILM_RAW_CAPACITY];
/* Native film -> stock RAW CONVERSION key (0 also marks films stock lacks). */
static const unsigned char stock_key[FILM_RAW_FIRST] = {0, 2, 0, 1, 0, 10, 0, 6, 7, 8, 9, 5, 4, 3};

static const unsigned int *stock_record(unsigned int key)
{
    unsigned int row;
    for (row = 0; row < FILM_RAW_STOCK_ROWS; ++row)
        if (ui_film_raw_conversion_children[2 * row] == key) return &ui_film_raw_conversion_records[8 * row];
    return ui_film_raw_conversion_records;
}

static unsigned int row_key(unsigned int index)
{
    int id = film_catalog_id(index);
    return id < FILM_RAW_FIRST ? stock_key[id] : value_key((unsigned int)id);
}

static void publish(void)
{
    unsigned int n = film_catalog_count(), row, k;
    film_raw_children[0] = CHOICE_END;
    film_raw_children[1] = 0;
    for (k = 0; k < 8; ++k) film_raw_records[8 * n + k] = 0xffffffff;
    for (row = 0; row < n; ++row) {
        int id = film_catalog_id(row);
        unsigned int *record = film_raw_records + 8 * row;
        if (id < FILM_RAW_FIRST) {
            const unsigned int *source = stock_record(stock_key[id]);
            for (k = 0; k < 8; ++k) record[k] = source[k];
        } else {
            for (k = 0; k < 8; ++k) record[k] = 0;
            record[1] = film_identity_icon(id);
            record[3] = film_catalog_resource(row);
        }
    }
    film_raw_children[2 * n] = CHOICE_END;
    film_raw_children[2 * n + 1] = 0;
    /* Publish the first key last, after every record and later key. */
    for (row = n; row > 0; --row) {
        film_raw_children[2 * (row - 1) + 1] = 0;
        film_raw_children[2 * (row - 1)] = row_key(row - 1);
    }
}
/* The selected row's name beside the picker (word 3). Stock names are catalog
 * strings, right-aligned in the catalog's width from their x. Added names are
 * supplementary strings, which stock always draws from the left
 * (ov48b_resource_metric answers 0), so move their x to end where stock's do. */
int ov48b_resource_advance(unsigned int resource);
int ov48b_resource_width(unsigned int resource);
static void picker_name(const struct item_019c *record)
{
    const struct x70_item_record *item = (const struct x70_item_record *)record;
    struct x70_item_record moved;
    struct spair_019c size;
    unsigned int index, count = film_catalog_count();
    for (index = 0; index < count; ++index)
        if (film_catalog_id(index) >= FILM_RAW_FIRST && film_catalog_resource(index) == item->id) {
            moved = *item;
            overlay_get_resource_pixel_size(item->id, &size);
            moved.x = (short)(ov48b_resource_width(item->id) +
                              ov48b_resource_advance(ui_film_raw_conversion_records[3]) - size.x);
            overlay_draw_resource_item((const struct item_019c *)&moved);
            return;
        }
    overlay_draw_resource_item(record);
}
FM_HOOK_CALL(overlay_draw_choice_list, overlay_draw_resource_item, 10, picker_name);

/* The picker's list draws word 1: stock's film icons are 48-unit font glyphs,
 * the added films' are the 36x36 shooting artwork of the same canister. Draw
 * that over the glyphs' ink: LCD 611-657 wide and 8-39 down the row on the
 * X-E2S, where the artwork at its own size is 610-645 and 4-31. Only this
 * picker lists artwork in word 1. Call 4 redraws the selected row. */
#define ICON_X 1
#define ICON_Y 3
#define ICON_WIDTH 45
#define ICON_HEIGHT 41
static void picker_icon(const struct item_019c *record)
{
    const struct x70_item_record *item = (const struct x70_item_record *)record;
    struct x70_item_record scaled;
    unsigned int index, count = film_catalog_count();
    for (index = 0; index < count; ++index)
        if (film_catalog_id(index) >= FILM_RAW_FIRST && film_raw_records[8 * index + 1] == item->id) {
            scaled = *item;
            scaled.x += ICON_X;
            scaled.y += ICON_Y;
            scaled.width = ICON_WIDTH;
            scaled.height = ICON_HEIGHT;
            scaled.halign = 0;
            scaled.scale_x = scaled.scale_y = 100;
            overlay_draw_resource_item((const struct item_019c *)&scaled);
            return;
        }
    overlay_draw_resource_item(record);
}
FM_HOOK_CALL(overlay_draw_choice_list, overlay_draw_resource_item, 3, picker_icon);
FM_HOOK_CALL(overlay_draw_choice_list, overlay_draw_resource_item, 4, picker_icon);

/* The node words that point at the picker's tables: words 6 and 7 of the
 * X70 family's 36-byte node; the X30's 44-byte node keeps them 8 bytes higher. */
#if X70_MENU_NODE_BYTES == 0x24
FM_HOOK_WORD((unsigned int)&ui_film_raw_conversion_node[6], (unsigned int)film_raw_children,
              (unsigned int)ui_film_raw_conversion_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)&ui_film_raw_conversion_node[7], (unsigned int)film_raw_records,
              (unsigned int)ui_film_raw_conversion_records, FM_PHASE_MAIN);
#else
X70_MENU_NODE_WORD(ui_film_raw_conversion_node, 0x18, (unsigned int)film_raw_children,
                   (unsigned int)ui_film_raw_conversion_children, FM_PHASE_STARTUP);
X70_MENU_NODE_WORD(ui_film_raw_conversion_node, 0x1c, (unsigned int)film_raw_records,
                   (unsigned int)ui_film_raw_conversion_records, FM_PHASE_MAIN);
#endif

NATIVE_LAYOUT;
NATIVE_SETTING(film_raw_conversion_picker, film_raw_conversion_picker, (unsigned int)ui_film_raw_conversion_node,
    FILM_RAW_SETTING, film_raw_children, 0, FILM_RAW_STOCK_ROWS, 0, 0, 0,
    (unsigned int)&film_raw_conversion_key, 1, 0, 0);
#if FILM_RAW_BUILTINS
#define BUILTIN_RANGE(first, count) \
    NATIVE_CHOICE_RANGE(film_raw_builtin_films_##first, film_raw_children, first, first, count);
FILM_RAW_BUILTIN_RANGES(BUILTIN_RANGE)
#endif
#if FILM_RAW_CARDS
NATIVE_CHOICE_RANGE(film_raw_card_films, film_raw_children, CARD_KEY_FIRST, CARD_KEY_FIRST, CARD_COUNT);
#endif

static void changed(const struct FM_FilmsChanged *event)
{
    (void)event;
    publish();
}
FM_ON(FM_FilmsChanged, changed);

X70_SHARED unsigned int film_raw_conversion_status;
static void initialize(void)
{
    publish();
    film_raw_conversion_status = (unsigned int)film_raw_choice_register();
}
FM_ON(FM_BootScreenOn, initialize);
