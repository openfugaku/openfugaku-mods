/* FILM ICONS packs on the X100F 2.12: the bitmap fetch hook, the film icon ids and the
 * STOCK artwork of the films stock has none for (README.md "X100F 2.12").
 *
 * Stock draws an icon resource through resource_data 0x25d5f94, whose icon range
 * (0xff000000..) is icon_data 0x25dad9c: the data pointer of the id's 12-byte record
 * (stock's table 0x341648, or lib/xpp-icons' table for mod icons). Its only caller is
 * resource_data, and every film icon surface (I.Q. picker and its row value, Fn, Q tile,
 * custom-setting editor, recipes) draws through it. The drawn-object cache
 * (0x25d5a20) matches an object by (id, position, data pointer), so a different pointer
 * draws anew, as on the X70 (ov48b_find_object). The entry hook asks
 * x70_bitmap_data_alias first; with no pack selected it answers nothing.
 */
#include "x70mod.h"
#include "xpp_icons.h"
#include "x70_lifetime.h"
#include "film_icon_packs.h"
#include "film_stock_art.h"
#include "film_xt20_icons.h"

/* CARD FILMS (film-sims-x100f cards.c, weak): a card row's icon slot id draws as its film's slug id (the file's `icon`,
 * else its base's), through the pack's alias for that id or stock's own data for it, so every pack, STOCK included,
 * draws a card film as the film it names. */
extern unsigned int film_card_icon_target(unsigned int id) __attribute__((weak));
void icon_data_hook_stock(void);
int icon_data_hook(unsigned int *args)
{
    unsigned int target = film_card_icon_target ? film_card_icon_target(args[0]) : 0;
    const unsigned short *alias = x70_bitmap_data_alias(target ? target : args[0]);
    if (!alias && target && target != args[0]) {
        args[0] = (unsigned int)FM_ENTRY_ARGS_STOCK(icon_data_hook, const void *(unsigned int))(target);
        return 1;
    }
    if (!alias) return 0;
    args[0] = (unsigned int)alias;
    return 1;
}
FM_HOOK_ENTRY_ARGS(icon_data, icon_data_hook);   /* str r11, [sp, #-4]! */

/* Stock's own data for an icon id, past the alias (pack templates, donors). */
const void *film_icon_pack_stock_blob(unsigned int id)
{
    return FM_ENTRY_ARGS_STOCK(icon_data_hook, const void *(unsigned int))(id);
}

/* The packs' blobs: stock's main heap (dlmalloc, x100f-212 memory notes 3.1: task context,
 * a mod may take up to ~1.3 MiB, NULL on failure), freed when STOCK is back. */
extern void *malloc(unsigned int bytes);
extern void free(void *block);
void *film_icon_pack_heap(unsigned int bytes) { return malloc(bytes); }
void film_icon_pack_heap_free(void *block) { if (block) free(block); }

/* Neutral and LEICA X have no stock artwork: film-sims' rows draw these records, so a pack
 * can answer them with its own Neutral and LEICA X art. They start as the donor's data
 * (PROVIA, Classic Chrome), then point at the STOCK art cut below. */
XPP_ICON_SLOT(film_icon_neutral_picker);
XPP_ICON_SLOT(film_icon_neutral_q);
XPP_ICON_SLOT(film_icon_neutral_value);
XPP_ICON_SLOT(film_icon_leica_x_picker);
XPP_ICON_SLOT(film_icon_leica_x_q);
XPP_ICON_SLOT(film_icon_leica_x_value);

#define ICON(n) (0xff000000u | (n))
/* film-sims' added films (allow bits 0..4), 0 for a film not on the card. */
#if (XPP_FILM_SIMS_ALLOW) & 0x01u
#define ETERNA_ICONS {XPP_ICON_WORD(film_xt20_eterna_picker_icon), XPP_ICON_WORD(film_xt20_eterna_q_icon)}
#define ETERNA_VALUE XPP_ICON_WORD(film_xt20_eterna_badge_icon)
#else
#define ETERNA_ICONS {0, 0}
#define ETERNA_VALUE 0
#endif
#if (XPP_FILM_SIMS_ALLOW) & 0x02u
#define CLASSIC_NEG_ICONS {XPP_ICON_WORD(film_xt20_classic_neg_picker_icon), XPP_ICON_WORD(film_xt20_classic_neg_q_icon)}
#define CLASSIC_NEG_VALUE XPP_ICON_WORD(film_xt20_classic_neg_badge_icon)
#else
#define CLASSIC_NEG_ICONS {0, 0}
#define CLASSIC_NEG_VALUE 0
#endif
#if (XPP_FILM_SIMS_ALLOW) & 0x04u
#define BLEACH_BYPASS_ICONS {XPP_ICON_WORD(film_xt20_bleach_bypass_picker_icon), XPP_ICON_WORD(film_xt20_bleach_bypass_q_icon)}
#define BLEACH_BYPASS_VALUE XPP_ICON_WORD(film_xt20_bleach_bypass_badge_icon)
#else
#define BLEACH_BYPASS_ICONS {0, 0}
#define BLEACH_BYPASS_VALUE 0
#endif
#if (XPP_FILM_SIMS_ALLOW) & 0x08u
#define NOSTALGIC_NEG_ICONS {XPP_ICON_WORD(film_xt20_nostalgic_neg_picker_icon), XPP_ICON_WORD(film_xt20_nostalgic_neg_q_icon)}
#define NOSTALGIC_NEG_VALUE XPP_ICON_WORD(film_xt20_nostalgic_neg_badge_icon)
#else
#define NOSTALGIC_NEG_ICONS {0, 0}
#define NOSTALGIC_NEG_VALUE 0
#endif
#if (XPP_FILM_SIMS_ALLOW) & 0x10u
#define REALA_ACE_ICONS {XPP_ICON_WORD(film_xt20_reala_ace_picker_icon), XPP_ICON_WORD(film_xt20_reala_ace_q_icon)}
#define REALA_ACE_VALUE XPP_ICON_WORD(film_xt20_reala_ace_badge_icon)
#else
#define REALA_ACE_ICONS {0, 0}
#define REALA_ACE_VALUE 0
#endif

/* (picker 36x36, Q 80x48) in icon_packs.py SLUGS order. Stock ids: the I.Q. picker
 * (recmenu_fsim and its ACROS/MONOCHROME children, word 4) and the Q list
 * (quickmenu_fsim, word 0) of the X100F 2.12. The five X100VI films use the same
 * generated icon records as their picker rows. Neutral and LEICA X use the records above. This body has
 * no card-film or NEW FILM artwork (custom, new: 0). */
const unsigned int film_icon_pack_ids[FILM_ICON_PACK_SLUGS][2] = {
    {ICON(0x475), ICON(0x4d4)},     /* provia */
    {ICON(0x476), ICON(0x4d5)},     /* velvia */
    {ICON(0x477), ICON(0x4d6)},     /* astia */
    {ICON(0x478), ICON(0x4d7)},     /* classic-chrome */
    {ICON(0x479), ICON(0x4d8)},     /* pro-neg-hi */
    {ICON(0x47a), ICON(0x4d9)},     /* pro-neg-std */
    {ICON(0x54a), ICON(0x4de)},     /* monochrome */
    {ICON(0x54c), ICON(0x4df)},     /* mono-ye */
    {ICON(0x54e), ICON(0x4e0)},     /* mono-r */
    {ICON(0x550), ICON(0x4e1)},     /* mono-g */
    {ICON(0x47b), ICON(0x4e2)},     /* sepia */
    ETERNA_ICONS,                   /* eterna */
    BLEACH_BYPASS_ICONS,            /* bleach-bypass */
    CLASSIC_NEG_ICONS,              /* classic-neg */
    NOSTALGIC_NEG_ICONS,            /* nostalgic-neg */
    REALA_ACE_ICONS,                /* reala-ace */
    {XPP_ICON_WORD(film_icon_neutral_picker), XPP_ICON_WORD(film_icon_neutral_q)},
    {ICON(0x53e), ICON(0x4da)},     /* acros */
    {ICON(0x541), ICON(0x4db)},     /* acros-ye */
    {ICON(0x544), ICON(0x4dc)},     /* acros-r */
    {ICON(0x547), ICON(0x4dd)},     /* acros-g */
    {XPP_ICON_WORD(film_icon_leica_x_picker), XPP_ICON_WORD(film_icon_leica_x_q)},
    {0, 0},                         /* custom */
    {0, 0},                         /* new */
};
/* The I.Q. FILM SIMULATION row draws the current film's 150x42 value strip (word 1 of
 * recmenu_fsim and its ACROS/MONOCHROME children); a pack answers it with the film's
 * picker art at the strip's left, like stock's canister. The added films draw strips of
 * their own (film-sims' rows): the X100VI's strips for its five films, and the records
 * below for Neutral and LEICA X (STOCK art cut from MONOCHROME's strips). Card films draw
 * their slot, which film_card_icon_target turns into the strip of the film it names.
 * The pack strips are built in the stock strip's own container. */
const unsigned int film_icon_pack_value_ids[FILM_ICON_PACK_SLUGS] = {
    ICON(0x58a), ICON(0x58b), ICON(0x58c), ICON(0x58d), ICON(0x58e), ICON(0x58f),   /* provia..pro-neg-std */
    ICON(0x549), ICON(0x54b), ICON(0x54d), ICON(0x54f), ICON(0x590),                /* monochrome +Ye/R/G, sepia */
    ETERNA_VALUE, BLEACH_BYPASS_VALUE, CLASSIC_NEG_VALUE, NOSTALGIC_NEG_VALUE, REALA_ACE_VALUE,
    XPP_ICON_WORD(film_icon_neutral_value),
    ICON(0x53d), ICON(0x540), ICON(0x543), ICON(0x546),                             /* acros +Ye/R/G */
    XPP_ICON_WORD(film_icon_leica_x_value), 0, 0,                                   /* leica-x, custom, new */
};

/* The X70's restyled STOCK icons are its own; this body answers nothing under STOCK. */
const struct film_stock_icon film_stock_icons[] = {{0, 0}};

/* STOCK art for Neutral and LEICA X, cut once on the ui task (film_icon_stock_art) into
 * the region: stock's drawn objects may keep the data, so it never moves or changes. */
#define STOCK_ART_BYTES 6400u
static unsigned long long stock_art_data[STOCK_ART_BYTES / 8];
static struct xpp_icon_record *const stock_slots[FILM_STOCK_ART_COUNT] = {
    &film_icon_neutral_picker, &film_icon_neutral_q, &film_icon_neutral_value,
    &film_icon_leica_x_picker, &film_icon_leica_x_q, &film_icon_leica_x_value};
static const unsigned int donors[FILM_STOCK_ART_COUNT] = {ICON(0x475), ICON(0x4d4), ICON(0x58a),
                                                          ICON(0x478), ICON(0x4d7), ICON(0x58d)};
static const unsigned short sizes[FILM_STOCK_ART_COUNT][2] = {{36, 36}, {80, 48}, {150, 42},
                                                              {36, 36}, {80, 48}, {150, 42}};
/* 1 cut, -5 a template differs from the plan (donor art stays); for walkthroughs. */
int film_icon_stock_art_status;

void film_icon_stock_art(void)
{
    unsigned char *at = (unsigned char *)stock_art_data, *end = at + STOCK_ART_BYTES;
    unsigned int i, size[FILM_STOCK_ART_COUNT];
    if (film_icon_stock_art_status) return;
    for (i = 0; i < FILM_STOCK_ART_COUNT; ++i) {
        size[i] = film_stock_art_size(&film_stock_art[i],
                                      film_icon_pack_stock_blob(film_stock_art[i].template_id));
        if (!size[i]) { film_icon_stock_art_status = FILM_ICON_PACK_TEMPLATE; return; }
    }
    for (i = 0; i < FILM_STOCK_ART_COUNT; ++i) {
        if (size[i] > (unsigned int)(end - at)) { film_icon_stock_art_status = FILM_ICON_PACK_NO_MEMORY; return; }
        film_stock_art_build(at, &film_stock_art[i], film_icon_pack_stock_blob(film_stock_art[i].template_id));
        at += (size[i] + 7u) & ~7u;
    }
    for (i = 0, at = (unsigned char *)stock_art_data; i < FILM_STOCK_ART_COUNT; ++i) {
        stock_slots[i]->data = at;
        at += (size[i] + 7u) & ~7u;
    }
    film_icon_stock_art_status = 1;
}

/* Before any menu draws: the donors' artwork, so the rows never draw empty. */
static void slots_boot(void)
{
    unsigned int i;
    for (i = 0; i < FILM_STOCK_ART_COUNT; ++i) {
        stock_slots[i]->width = sizes[i][0];
        stock_slots[i]->height = sizes[i][1];
        stock_slots[i]->data = film_icon_pack_stock_blob(donors[i]);
        stock_slots[i]->kind = 1;
    }
}
X70_INIT_LATE(slots_boot);
