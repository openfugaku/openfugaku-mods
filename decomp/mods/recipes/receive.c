/* RECEIVE BY SOUND: the acoustic receiver's decoded recipe into RECIPES.
 *
 * Every payload version becomes one recipe JSON document here, and the
 * document is what the review rows and the save both come from:
 * versions 1 (TLV) and 2 (compact, handed on expanded by the modem; a
 * compact payload reaching this file directly is expanded here) decode
 * through recipes/receive_fields.c into the recipe file model, which the
 * JSON writer turns into the document; version 3 (a share payload)
 * expands its heatshrink stream with lib/recipe-share. The rows are the
 * document's. The save is FM_Recipes_importDocument (xpp/catalog.c),
 * which parses the document, makes its name unique and queues the save
 * through rx_import_settings. The save lands when the menu closes, as
 * every recipe save on this body does (catalog.c runs card operations
 * with the menu closed).
 *
 * (The generic recipes mod's recipes_create() is not in an X-T20 image:
 * recipes/mod.json's "xpp" section replaces the generic sources with the XPP
 * ones, so card.c is not built there.) */
#if defined(XPP_RECIPES_FILES) && \
    (!defined(XPP_RECIPES_RECEIVE_BY_SOUND) || XPP_RECIPES_RECEIVE_BY_SOUND)
#include <stdbool.h>
#include <string.h>
#include "x70mod.h"
#include "receive.h"
#include "receive_fields.h"
#include "upgrade.h"
#include "xpp/recipes_xpp.h"
#include "custom_settings_xpp.generated.h"
#include "../lib/custom-settings/include/fm_custom_setting.h"
#include "acoustic_modem.h"
#include "recipe_share.h"
#include "fm_recipe_bundle.h"
#include "../lib/films/files/include/fm_film_files_result.h"

/* XPP catalog (xpp/menu.c). */
void rx_receive_queued(void) __attribute__((weak));
/* The camera's own limits for a decoded field: its menus' ranges (below),
 * and a custom setting whose mod is not on the card keeps its default (as
 * the recipes' file parser refuses anything else). Weak in
 * receive_fields.c's decode: this is the body's answer. */
static int custom_setting_of(unsigned char id)
{
    switch (id) {
    case 12: return FM_CUSTOM_VALUE_CLARITY;
    case 15: return FM_CUSTOM_VALUE_COLOR_CHROME_EFFECT;
    case 16: return FM_CUSTOM_VALUE_COLOR_CHROME_FX_BLUE;
    case 17: return FM_CUSTOM_VALUE_D_RANGE_PRIORITY;
    case 30: return FM_CUSTOM_VALUE_HALATION_STRENGTH;
    case 31: return FM_CUSTOM_VALUE_HALATION_COLOR;
    case 32: return FM_CUSTOM_VALUE_HALATION_SIZE;
    case 33: return FM_CUSTOM_VALUE_LIGHT_LEAKS_LEVEL;
    case 34: return FM_CUSTOM_VALUE_LIGHT_LEAKS_COLOR;
    case 35: return FM_CUSTOM_VALUE_LIGHT_LEAKS_EXPIRED;
    case 36: return FM_CUSTOM_VALUE_FILM_BORDERS_ENABLED;
    case 37: return FM_CUSTOM_VALUE_FILM_BORDERS_STYLE;
    case 38: return FM_CUSTOM_VALUE_NEGATIVE;
    case 39: return FM_CUSTOM_VALUE_DATE_STAMP_ENABLED;
    case 40: return FM_CUSTOM_VALUE_DATE_STAMP_STYLE;
    case 41: return FM_CUSTOM_VALUE_DATE_STAMP_FORMAT;
    case 42: return FM_CUSTOM_VALUE_DATE_STAMP_CORNER;
    default: return -1;
    }
}

/* The X-Processor Pro body's own ranges, in SPEC wire units (the values its
 * menus offer; a recipe value outside them cannot be applied). The XPP
 * decoder skips a value this body does not offer as well, so this is the
 * first filter, not the only one. */
static int body_range(unsigned char id, int wire)
{
    switch (id) {
    case 2: return wire >= 0 && wire <= 3;                    /* DYNAMIC RANGE */
    case 3: return wire >= 0 && wire <= 11;                   /* WHITE BALANCE (no priority modes) */
    case 4: return wire >= 2500 && wire <= 10000;             /* KELVIN */
    case 5: case 6: return wire >= -9 && wire <= 9;           /* WB SHIFT */
    case 7: case 8: return wire >= -4 && wire <= 8;           /* HIGHLIGHT/SHADOW (halves, -2..+4) */
    case 9: return wire >= -4 && wire <= 4;                   /* COLOR */
    case 10: return wire >= -4 && wire <= 4;                  /* SHARPNESS */
    case 11: return wire >= -4 && wire <= 4;                  /* NOISE REDUCTION */
    case 12: return wire >= -5 && wire <= 5;                  /* CLARITY */
    case 13: return wire >= 0 && wire <= 2;                   /* the camera's own GRAIN EFFECT: no AUTO */
    case 14: return wire >= 0 && wire <= 1;                   /* GRAIN SIZE: kept in the file, not applied */
    case 18: return wire >= -3 && wire <= 51200;              /* ISO (-1..-3 are AUTO) */
    case 19: return wire >= -15 && wire <= 15;                /* EXPOSURE COMPENSATION */
    case 20: case 21: case 22: case 23: case 24: case 25:
    case 26: case 27: case 28: return wire >= 0;              /* AUTO ISO presets */
    case 1: return wire >= 0 && wire < 20;                    /* FILM index */
    default: return 1;
    }
}

int recipes_receive_fields_body_accepts(unsigned char id, int wire)
{
    int custom = custom_setting_of(id);
    if (custom >= 0) {
        const struct fm_custom_value_format *format = &fm_custom_value_formats[custom];
        const unsigned int setting = format->setting;
        if (!FM_CustomSetting_owner(setting) && !FM_CustomSetting_isGlobal(setting) &&
            wire != format->initial) return 0;
        return 1;
    }
    return body_range(id, wire);
}

static int reviewed;
static char document[RX_TEXT];
static int document_length;
static struct FM_RecipeShare share_work X70_DATA_REGION_BULK(recipes_share_work);

static int upgrade_share_document(int n)
{
    int up = FM_RecipeUpgrade(document, n, document, sizeof document);
    return up < 0 ? -22 : up ? up : n;
}

/* The SD card's films (lib/films/files), where the build has them. Until they are listed, the importer's own listing
 * of the folder decides. */
bool FM_FilmFiles_ready(void) __attribute__((weak));
unsigned int FM_FilmFiles_room(void) __attribute__((weak));
int FM_FilmFiles_saveId(unsigned int id, bool as_new, bool has_file) __attribute__((weak));
enum FM_FilmFilesResult FM_FilmFiles_adopt(const char *file) __attribute__((weak));
void FM_FilmFiles_reload(void) __attribute__((weak));

static int film_taken(unsigned int id) { return FM_FilmFiles_ready() && FM_FilmFiles_saveId(id, false, false) != (int)id; }
static int film_room(void) { return !FM_FilmFiles_ready() || FM_FilmFiles_room(); }
static int film_load(const char *file)
{
    const enum FM_FilmFilesResult result = FM_FilmFiles_adopt(file);
    if (result == FM_FILM_FILES_BUSY) FM_FilmFiles_reload();
    return result == FM_FILM_FILES_FAILED ? -1 : 0;
}

static int film_result;          /* of the bundle's film on its way to the card */

static int import_document(void)
{
    const int rc = FM_Recipes_importDocument(document, document_length);
    if (rc < 0) return rc;
    if (rx_receive_queued) rx_receive_queued();
    return 0;
}

/* The film is on the card under its own file name, which the recipe has to say. */
static void film_stored(int result, const char *file)
{
    size_t length = (size_t)document_length;
    if (!result && !FM_RecipeBundle_setFilm(document, &length, sizeof document, file)) result = -22;
    document_length = (int)length;
    film_result = result ? result : import_document();
}

int recipes_receive_review(const unsigned char *payload, unsigned int length)
{
    FM_RecipeBundle_step();             /* one left behind by a closed page: also after the card has gone */
    if (FM_RecipeBundle_busy()) return -16;
    reviewed = film_result = 0;
    document_length = 0;
    FM_RecipeBundle_drop();
    if (!payload || !length) return -22;
    if (payload[0] == AM_PAYLOAD_SHARE) {
        int n = FM_RecipeShare_decode(&share_work, payload + 1, length - 1,
                                      document, sizeof document);
        if (n < 0) return -22;
        n = upgrade_share_document(n);
        if (n < 0) return -22;
        document_length = n;
        if (recipes_receive_fields_decode_document(document, n) < 0) return -22;
    } else {
        static uint8_t expanded[AM_MAX_PAYLOAD];
        const unsigned char *tlv = payload;
        unsigned int tlv_length = length;
        int n;
        if (payload[0] == AM_PAYLOAD_COMPACT) {
            int m = am_compact_expand(payload, length, expanded, sizeof expanded);
            if (m <= 0) return -22;
            tlv = expanded;
            tlv_length = (unsigned int)m;
        }
        if (recipes_receive_fields_decode(tlv, tlv_length) < 0) return -22;
        n = recipes_receive_fields_document(document, sizeof document);
        if (n < 0) return -22;
        document_length = n;
        if (recipes_receive_fields_rows_from_document(document, n) < 0) return -22;
    }
    reviewed = 1;
    return 0;
}

int recipes_receive_review_url(const char *url, unsigned int length)
{
    static const char bundle_prefix[] = FM_RECIPE_SHARE_BUNDLE_URL_PREFIX;
    char settings_id[FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY];
    int n;
    FM_RecipeBundle_step();             /* one left behind by a closed page: also after the card has gone */
    if (FM_RecipeBundle_busy()) return -16;
    reviewed = film_result = 0;
    document_length = 0;
    FM_RecipeBundle_drop();
    if (!url || !length) return -22;
    n = FM_RecipeShare_decodeUrl(&share_work, (const uint8_t *)url, length,
                                 document, sizeof document, settings_id);
    if (n < 0) return -22;
    if (settings_id[0]) return -95;
    if (length > sizeof(bundle_prefix) - 1 &&
        !memcmp(url, bundle_prefix, sizeof(bundle_prefix) - 1)) {
        const char *recipe_ptr = 0, *film_ptr = 0;
        size_t rlen = 0, flen = 0;
        if (!FM_RecipeShare_splitBundle(document, (size_t)n,
                                        &recipe_ptr, &rlen, &film_ptr, &flen))
            return -22;
        if (!rlen || rlen >= sizeof document) return -22;
        const int taken = FM_RecipeBundle_take(film_ptr, flen);
        if (taken < 0) return taken;
        memmove(document, recipe_ptr, rlen);
        document[rlen] = 0;
        n = (int)rlen;
    }
    n = upgrade_share_document(n);
    if (n < 0) {
        FM_RecipeBundle_drop();
        return -22;
    }
    document_length = n;
    if (recipes_receive_fields_decode_document(document, n) < 0) {
        FM_RecipeBundle_drop();
        return -22;
    }
    reviewed = 1;
    return 0;
}

unsigned int recipes_receive_rows(void) { return recipes_receive_fields_rows(); }

int recipes_receive_row(unsigned int index, char *label, unsigned int label_capacity,
                        char *value, unsigned int value_capacity)
{
    return recipes_receive_fields_row(index, label, label_capacity, value, value_capacity);
}

const char *recipes_receive_name(void) { return recipes_receive_fields_name(); }

int recipes_receive_import(void)
{
    if (!reviewed) return -2;
    film_result = 0;
    if (!FM_RecipeBundle_has()) return import_document();
    static const struct FM_RecipeBundleLoader loader = {film_taken, film_room, film_load};
    return FM_RecipeBundle_store(FM_FilmFiles_adopt ? &loader : 0, film_stored);
}

int recipes_receive_film_poll(int *result)
{
    FM_RecipeBundle_step();
    if (result) *result = film_result;
    return FM_RecipeBundle_busy();
}

int recipes_receive_poll(int *result)
{
    int film;
    if (recipes_receive_film_poll(&film)) return 1;
    if (!film) return FM_Recipes_importPoll(result);
    if (result) *result = film;
    return 0;
}

int recipes_receive_available(void)
{
    return FM_ReceiveBySound_available && FM_ReceiveBySound_available();
}

#else
int recipes_receive_available(void) { return 0; }
#endif
