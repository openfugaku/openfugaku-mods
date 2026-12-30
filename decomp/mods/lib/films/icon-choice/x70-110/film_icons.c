/* SCREEN SET-UP > FILM ICONS: STOCK / TILES / FRAMES (lib/films/icon-packs), X70 1.10.
 * One choice row and one SETTINGS.JSN section ("film_icons": {"pack"}). The
 * pack applies at once: every film icon's next draw uses it. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_menu.h"
#include "x70_bitmaps.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "film_icon_packs.h"
#include "fm_word_access.h"
#include "../../../settings/generated/film_icons.generated.h"

extern struct x70_menu_node ui_screen_setup_node;

/* Requested pack: the row's value and the saved one. The drawn pack is
 * film_icon_pack_current(); they differ only while a pack is refused. */
X70_SHARED volatile int film_icon_pack_setting;
static char film_icons_settings_buffer[64];

static void apply(int value)
{
    if (film_icon_pack_select((unsigned int)value) < 0)
        film_icon_pack_setting = (int)film_icon_pack_current();
}

/* Option samples: PROVIA as each pack draws it, beside the option's name, so
 * the popup previews every pack whichever is drawn. The ids the packs answer
 * follow the drawn pack, so each sample is its own declaration, filled once
 * from the stock picker blob (STOCK) or built like the pack's own (TILES,
 * FRAMES). Declarations and their data must be in the region; stock's drawn
 * objects may keep the data, so it never changes once built. Until then, or
 * if a sample does not fit, the options show their names only. */
#define SAMPLE_BYTES 4352u   /* the three samples: 1724 + 1264 + 1264, 8-aligned */
#define SAMPLE_SLUG 0u     /* provia: first in film_icon_pack_ids */
#define SAMPLE_INDENT 49   /* lib/menu CHOICE_ICON_INDENT: names after an icon */
extern unsigned short *x70_bitmap_data_stock(unsigned int id);
static unsigned long long sample_data[SAMPLE_BYTES / 8];
struct x70_bitmap_resource film_icon_samples[FILM_ICON_PACKS + 1];
static int samples_ready;
static const struct x70_text_resource captions[FILM_ICON_PACKS + 1] = {
    {.magic = X70_TEXT_RESOURCE_MAGIC, .text = "STOCK", .icon = X70_RESOURCE_ID(film_icon_samples[0]), .indent = SAMPLE_INDENT},
    {.magic = X70_TEXT_RESOURCE_MAGIC, .text = "TILES", .icon = X70_RESOURCE_ID(film_icon_samples[1]), .indent = SAMPLE_INDENT},
    {.magic = X70_TEXT_RESOURCE_MAGIC, .text = "FRAMES", .icon = X70_RESOURCE_ID(film_icon_samples[2]), .indent = SAMPLE_INDENT},
};

/* The row's value stays the plain name: the card page draws a value with
 * an icon from the icon column, over the row's own icon. */
static const struct x70_text_resource values[FILM_ICON_PACKS + 1] = {
    {.magic = X70_TEXT_RESOURCE_MAGIC, .text = "STOCK"},
    {.magic = X70_TEXT_RESOURCE_MAGIC, .text = "TILES"},
    {.magic = X70_TEXT_RESOURCE_MAGIC, .text = "FRAMES"},
};

/* A stock GVFF's length: header, paints, then each path record. */
static unsigned int gvff_size(const unsigned char *t)
{
    unsigned int paths = FM_readLe32(t + 0x14), end = 56 + 36 * FM_readLe32(t + 0x18), segments;
    while (paths-- && end < SAMPLE_BYTES) {
        segments = FM_readLe32(t + end + 44);
        end += 52 + segments + 4 - segments % 4 + FM_readLe32(t + end + 48);
    }
    return end;
}

/* From the settings load, where a saved pack is built too: the stock
 * getters are ready there. Bypasses the pack alias for stock's blobs. */
static void build_samples(void)
{
    const unsigned char *stock = (const unsigned char *)x70_bitmap_data_stock(X70_STOCK_ICON_FILM_PROVIA);
    const unsigned char *template = (const unsigned char *)x70_bitmap_data_stock(FILM_ICON_PACK_TEMPLATE_PICKER);
    unsigned char *at = (unsigned char *)sample_data, *end = at + SAMPLE_BYTES;
    unsigned int pack, size, i;
    if (samples_ready || !stock || stock[0] != 'G' || film_icon_pack_check_template(template, 0)) return;
    for (pack = 0; pack <= FILM_ICON_PACKS; ++pack) {
        size = pack ? film_icon_pack_blob_size(&film_icon_packs[pack - 1], SAMPLE_SLUG) : gvff_size(stock);
        if (size > (unsigned int)(end - at)) return;
        if (pack) film_icon_pack_build(at, &film_icon_packs[pack - 1], SAMPLE_SLUG, 0, template);
        else for (i = 0; i < size; ++i) at[i] = stock[i];
        film_icon_samples[pack].width = film_icon_samples[pack].height = 36;
        film_icon_samples[pack].data = at;
        film_icon_samples[pack].size = size;
        film_icon_samples[pack].magic = X70_BITMAP_RESOURCE_MAGIC;
        at += (size + 7) & ~7u;
    }
    samples_ready = 1;
}

static unsigned int option_resource(const struct x70_menu_item *item, unsigned int index)
{
    (void)item;
    return samples_ready && index <= FILM_ICON_PACKS ? X70_RESOURCE_ID(captions[index]) : 0;
}

static unsigned int value_resource(const struct x70_menu_item *item)
{
    unsigned int pack = (unsigned int)film_icon_pack_setting;
    (void)item;
    return pack <= FILM_ICON_PACKS ? X70_RESOURCE_ID(values[pack]) : 0;
}

int film_icons_decode(const char *text, int length)
{
    build_samples();
    settings_film_icons_t candidate;
    if (json_parse_settings_film_icons_with_len(text, length, &candidate)) return -22;
    /* The generated enum starts with UNSET; STOCK is its first name. */
    film_icon_pack_setting = candidate.pack ? (int)candidate.pack - 1 : 0;
    apply(film_icon_pack_setting);
    return 1;
}

int film_icons_encode(struct x70_json_writer *writer)
{
    settings_film_icons_t candidate;
    json_defaults_settings_film_icons(&candidate);
    candidate.pack = (settings_film_icons_pack_t)(film_icon_pack_setting + 1);
    return json_emit_settings_film_icons(&candidate, 0, writer);
}

X70_SHARED struct x70_settings_file film_icons_settings =
    X70_SETTINGS_SECTION("film_icons", film_icons_decode, film_icons_encode,
                         film_icons_settings_buffer, sizeof film_icons_settings_buffer, 0);

/* Names are the saved values; enum order matches the schema and the packs. */
static const struct x70_setting_choice choices[] = {
    {"stock", FILM_ICON_PACK_STOCK}, {"tiles", 1}, {"frames", 2}, {0, 0}};
static const char *const labels[] = {"STOCK", "TILES", "FRAMES"};
typedef char film_icons_choice_count[sizeof labels / sizeof *labels == FILM_ICON_PACKS + 1 ? 1 : -1];

X70_MENU_ITEM(film_icons_item, VALUE) = {
    .parent = &ui_screen_setup_node, .key = 0x1a1, .label = "FILM ICONS",
    .file = &film_icons_settings, .value = &film_icon_pack_setting,
    .choices = choices, .choice_labels = labels, .changed = apply,
    .choice_resource_fn = option_resource, .value_resource_fn = value_resource,
};

static void film_icons_boot(void)
{
    x70_settings_start(&film_icons_settings, 300);
}
FM_ON(FM_BootBackground, film_icons_boot);
