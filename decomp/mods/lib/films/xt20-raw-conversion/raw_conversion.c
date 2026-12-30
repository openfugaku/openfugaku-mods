/* The film picker of RAW CONVERSION. The converter keeps stock settings; the
 * session's added film is lib/film-engine's, by film id, and is resolved
 * against the current catalog. Shared by X-T20 2.11, X-E3 1.32, and X-T3 5.11. */
#include "fm_film_xpp_choices.h"
#include "x70mod.h"

#include <target/fm_film_table.h>
#include "film_raw_conversion_queries.h"
#include "fm_film_raw_state.h"
#include "fm_film_queries.h"
#include "fm_film_engine.h"
#include "fm_film_raw_conversion.h"
#ifdef XPP_STILL_RAW_CONVERSION
#include "fm_camera_state.h"
#include "fm_film_xpp.h"
#include "fm_xpp_still_events.h"
#endif
#ifdef XPP_FILM_RAW_XE3
#include "x70_mod_settings.h"
#endif

#ifndef XPP_SETP_RAW_FILM
#define XPP_SETP_RAW_FILM 0x346u
#endif
#ifndef XPP_FILM_RAW_STOCK_ROWS
#define XPP_FILM_RAW_STOCK_ROWS 15u
#define XPP_FILM_RAW_STOCK_ROW_INIT \
    {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {8, 0}, \
    {7, 0}, {9, 0}, {10, 0}, {12, 0}, {11, 0}, {13, 0}, {14, 0}
#define XPP_FILM_RAW_SHOOTING_KEYS \
    0u, 3u, 1u, 14u, 13u, 12u, 16u, 17u, 18u, 19u, 8u, 9u, 10u, 11u, 5u
#endif

FM_EVENT_DEFINE(FM_LutConversionFilmAsked);

#define PLAY 4
enum { RAW_FILM = XPP_SETP_RAW_FILM, PROVIA = 0, STOCK_ROWS = XPP_FILM_RAW_STOCK_ROWS };

/* Keep all registers used by the stock callees and perform no extra stores
 * outside PLAY. These are verified native BL sites with caller-saved ip. */
#define RAW_PLAY_CALL(site, hook, stock)                                        \
    FM_ARM32_THUNK static void hook##_gate(void)                         \
    {                                                                           \
        __asm__ volatile ("movw ip, #:lower16:ui_mode\n"                       \
                          "movt ip, #:upper16:ui_mode\n"                       \
                          "ldrb ip, [ip]\n"                                    \
                          "cmp ip, #" FM_HOOK_STRINGIFY(PLAY) "\n"                   \
                          "beq " #hook "\n"                                    \
                          "b " #stock);                                        \
    }                                                                           \
    FM_HOOK_BL(site, hook##_gate)

extern const char raw_film_table[];
extern const struct xpp_stock_row raw_film_rows[];
extern const struct xpp_stock_record raw_film_records[];
extern char raw_film_apply_call[], raw_film_layout_call[];
#if defined(XPP_FILM_RAW_XE3) || defined(XPP_FILM_RAW_INIT_RESET)
extern char raw_conversion_init_call[];
extern const volatile unsigned char raw_conversion_keep_settings;
extern void raw_conversion_init(unsigned int force);
#endif
extern const char *volatile menu_node[];
extern const volatile unsigned char ui_mode;
#ifndef XPP_FILM_RAW_NO_CARDS
extern volatile unsigned int film_cards_enabled;
#endif

extern void raw_film_apply(unsigned int setting, unsigned int key, unsigned int r2, unsigned int r3);
extern unsigned int setp_effective_get(unsigned int setting);
extern unsigned int raw_film_row_count(unsigned int kind);
extern int FM_filmChoiceHidden(unsigned int key, unsigned int current) __attribute__((weak));

struct xpp_stock_row fm_raw_film_rows[STOCK_ROWS + FILM_CHOICE_COUNT + 1] = {
    XPP_FILM_RAW_STOCK_ROW_INIT, {XPP_STOCK_ROW_END, 0}
};
struct xpp_stock_record fm_raw_film_records[STOCK_ROWS + FILM_CHOICE_COUNT]
    X70_DATA_REGION_ZERO(raw_film_records);

static const char *const headers[] = {raw_film_table, 0};
static const struct xpp_stock_list lists[] = {{
    raw_film_rows, raw_film_records, STOCK_ROWS, FILM_CHOICE_COUNT,
    fm_raw_film_rows, fm_raw_film_records, headers,
    .text_word = 3, .second_word = -1, .icon_word = -1, .tile_word = -1, .badge_word = 1
}};
XPP_STOCK_BINDING(raw_conversion_film, RAW_FILM, lists);
static const struct xpp_menu_stock_rows choices = {
    &xpp_stock_list_raw_conversion_film, FILM_BODY_FIRST, FILM_CHOICE_COUNT,
    film_choice_likes, film_labels, 0
};

FM_HOOK_WORD((unsigned int)raw_film_table + XPP_MENU_ROWS_OFFSET,
              fm_raw_film_rows, raw_film_rows, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)raw_film_table + XPP_MENU_RESOURCES_OFFSET,
              fm_raw_film_records, raw_film_records, FM_PHASE_STARTUP);

#ifdef XPP_FILM_RAW_XE3
extern unsigned int FM_filmCardCount(void) __attribute__((weak));
#endif
#ifdef XPP_STILL_RAW_CONVERSION
/* The prepared LUT the RAF was shot with, by fingerprint; 0 for none. */
X70_SHARED static volatile unsigned int selected_lut;

static bool lut_film(FM_FilmId *film)
{
    bool answered = false;
    if (!selected_lut) return false;
    const struct FM_LutConversionFilmAsked asked = { selected_lut, film, &answered };
    FM_LutConversionFilmAsked_emit(&asked);
    return answered;
}

static void answer_film(const struct FM_FilmConversionAsked *asked)
{
    if (lut_film(asked->film)) *asked->answered = true;
}
FM_ON(FM_FilmConversionAsked, answer_film);
#endif

/* The picker key of the session's film, or 0. Card publication can change it. */
static unsigned int selected_key(void)
{
    FM_FilmId film;
    int key;
    if (!FM_FilmConversion_film(&film)) return 0;
    key = FM_filmKeyForId(film);
    if (key < 0) key = FM_filmCardKeyForId(film);
    return key >= 0 && FM_filmRecipeForKey((unsigned int)key) ? (unsigned int)key : 0;
}

/* Conversion keys use a different stock numbering from the I.Q. picker.
 * The added keys have the same identity on both routes. */
static unsigned int shooting_key(unsigned int key)
{
    static const unsigned char keys[STOCK_ROWS] = { XPP_FILM_RAW_SHOOTING_KEYS };
    return key < STOCK_ROWS ? keys[key] : key;
}

static int hidden(unsigned int key, unsigned int current)
{
    if (key >= FILM_BODY_FIRST && !FM_filmRecipeForKey(key)) return 1;
    return FM_filmChoiceHidden && FM_filmChoiceHidden(shooting_key(key), shooting_key(current));
}

int xpp_menu_stock_transient_shown(unsigned int setting, unsigned int *key)
{
    if (setting != RAW_FILM) return 0;
    unsigned int selected = selected_key();
    if (!selected || !FM_filmRecipeForKey(selected)) return 0;
    *key = selected;
    return 1;
}

void xpp_menu_stock_transient_like(unsigned int setting, unsigned int *key)
{
    if (setting == RAW_FILM && *key - FILM_BODY_FIRST < FILM_CHOICE_COUNT)
        *key = PROVIA;
}

__attribute__((used)) static unsigned int FM_rawFilmRowCount(unsigned int kind)
{
    if (menu_node[0] == raw_film_table) {
        unsigned int current;
        if (!xpp_menu_stock_transient_shown(RAW_FILM, &current))
            current = setp_effective_get(RAW_FILM);
#ifdef XPP_FILM_RAW_XE3
        unsigned int shown = FILM_BODY_COUNT + (FM_filmCardCount ? FM_filmCardCount() : 0);
#elif defined(XPP_FILM_RAW_NO_CARDS)
        unsigned int shown = FILM_BODY_COUNT;
#else
        unsigned int shown = FILM_BODY_COUNT + (film_cards_enabled ? film_card_count : 0);
#endif
        xpp_menu_stock_layout_transient(&choices, shown, hidden, current);
#ifndef XPP_FILM_RAW_NO_CARDS
        /* SD card films have a name but no compiled badge. Use that name in
         * the native badge field as well, where stock draws the chosen value. */
        for (unsigned int i = 0; i < STOCK_ROWS + FILM_CHOICE_COUNT; ++i) {
            unsigned int key = fm_raw_film_rows[i].key;
            if (key == XPP_STOCK_ROW_END) break;
            if (key - FILM_CHOICE_CARD_FIRST < FILM_BODY_CARDS)
                fm_raw_film_records[i].word[1] = fm_raw_film_records[i].word[3];
        }
#endif
    }
    return raw_film_row_count(kind);
}
RAW_PLAY_CALL(raw_film_layout_call, FM_rawFilmRowCount, raw_film_row_count);

__attribute__((used)) static void FM_rawFilmApply(unsigned int setting, unsigned int key,
                                                  unsigned int r2, unsigned int r3)
{
    if (setting == RAW_FILM) {
        int film = key >= FILM_BODY_FIRST ? FM_filmIdForKey(key) : -1;
        if (film < 0 && key >= FILM_BODY_FIRST) film = FM_filmCardIdForKey(key);
#ifdef XPP_FILM_RAW_XE3
        if (key >= FILM_BODY_FIRST && (film < 0 || !FM_filmRecipeForKey(key))) {
            FM_FilmConversion_clear();
            return;
        }
#endif
#ifdef XPP_STILL_RAW_CONVERSION
        selected_lut = 0;
#endif
        if (film >= 0 && FM_filmRecipeForKey(key)) (void)FM_FilmConversion_set((FM_FilmId)film);
        else FM_FilmConversion_clear();
        if (key >= FILM_BODY_FIRST) key = PROVIA;
    }
    raw_film_apply(setting, key, r2, r3);
}
RAW_PLAY_CALL(raw_film_apply_call, FM_rawFilmApply, raw_film_apply);

void FM_filmRawApply(unsigned int setting, unsigned int key)
{
    FM_rawFilmApply(setting, key, 0, 0);
}

#ifdef XPP_FILM_RAW_MAKERNOTE_READ
/* The added film the RAF of the converter was shot with, by picker key; 0 for none. */
X70_SHARED static struct FM_FilmRawState as_shot;
#endif

#if defined(XPP_FILM_RAW_XE3) || defined(XPP_FILM_RAW_INIT_RESET)
#ifdef XPP_FILM_RAW_MAKERNOTE_READ
static int as_shot_film(void) { return as_shot.as_shot ? FM_filmIdForKey(as_shot.as_shot) : -1; }
#else
static int as_shot_film(void) { return -1; }
#endif
__attribute__((used)) static void FM_rawConversionInit(unsigned int force)
{
    if (force || raw_conversion_keep_settings != 1) {
        const int film = as_shot_film();
        if (film >= 0) (void)FM_FilmConversion_set((FM_FilmId)film);
        else FM_FilmConversion_clear();
    }
    raw_conversion_init(force);
}
RAW_PLAY_CALL(raw_conversion_init_call, FM_rawConversionInit, raw_conversion_init);
#endif

#ifdef XPP_STILL_RAW_CONVERSION
void FM_filmRawRestore(unsigned int id)
{
    if (id && (FM_filmKeyForId(id) >= 0 || id - FILM_USER_FIRST <= FILM_USER_LAST - FILM_USER_FIRST))
        (void)FM_FilmConversion_set(id);
    else FM_FilmConversion_clear();
}

void FM_filmRawRestoreLut(unsigned int fingerprint) { selected_lut = fingerprint; }

static void on_raw_conversion_restore(const struct FM_RawConversionRestore *event)
{
    FM_filmRawRestoreLut(event->fingerprint);
}
FM_ON(FM_RawConversionRestore, on_raw_conversion_restore);

static void mode_changed(void)
{
    if (ui_mode != PLAY) FM_FilmXpp_setConversionGrade(0);
}
FM_ON(FM_CameraStateChanged, mode_changed);

/* The converter's film for a page that draws its own list (lib/raw-develop). */
unsigned int FM_filmRawLut(void) { return selected_lut; }

unsigned int FM_filmRawChoices(unsigned short *keys, unsigned int capacity)
{
    unsigned int count = 0, current;
    if (!xpp_menu_stock_transient_shown(RAW_FILM, &current))
        current = setp_effective_get(RAW_FILM);
    for (unsigned int i = 0; i < STOCK_ROWS + FILM_CHOICE_COUNT && count < capacity; ++i) {
        const unsigned int key = i < STOCK_ROWS ? i : FILM_BODY_FIRST + i - STOCK_ROWS;
        if (key >= FILM_BODY_FIRST && FM_filmPublishedKey(key) != key) continue;
        if (!hidden(key, current)) keys[count++] = (unsigned short)key;
    }
    return count;
}

const char *FM_filmRawName(unsigned int key)
{
    if (key - FILM_BODY_FIRST >= FILM_CHOICE_COUNT || !FM_filmRecipeForKey(key)) return 0;
    const struct xpp_menu_text *text = film_labels[key - FILM_BODY_FIRST].text;
    return text ? text->text : 0;
}

extern const volatile unsigned char playback_raw_film;

int FM_filmConversionId(void)
{
    FM_FilmId film;
    unsigned int key;
    if (ui_mode != PLAY || playback_raw_film != PROVIA) return -1;
    if (lut_film(&film)) return (int)film;
    key = selected_key();
    if (!key) return -1;
    int id = FM_filmIdForKey(key);
    return id >= 0 ? id : FM_filmCardIdForKey(key);
}

void FM_filmRawSetGrade(const struct FM_FilmGrade *grade) { FM_FilmXpp_setConversionGrade(grade); }
#endif

#ifdef XPP_FILM_RAW_MAKERNOTE_READ
/* X-T3 5.11: restore private MakerNote tag 0x1f05 when opening a RAF whose
 * native FilmMode (0x1401) is PROVIA (0). Writing 0x1f05 on capture is not
 * wired on X-T3 yet, so captured RAFs with added films still open as PROVIA. */
enum {
    MAKER_KIND = 2,
    PARSER_STATE_PTR = 0x14u,
    STATE_LENGTH = 0x3cu,
    STATE_BASE = 0x5cu,
    STATE_BIG_ENDIAN = 0x64u,
};

extern char exif_parse_makernote_call[];
extern int exif_parse_tiff_directory(int kind, unsigned char *input,
                                     unsigned char *tiff, void *parser);

static uint32_t maker_span(const unsigned char *directory, const unsigned char *maker,
                           const unsigned char *parser, int result)
{
    const unsigned char *state = *(const unsigned char *const *)(parser + PARSER_STATE_PTR);
    uint32_t base, bytes, start;
    if (!state || state[STATE_BIG_ENDIAN])
        return 0u;
    base = *(const uint32_t *)(state + STATE_BASE);
    bytes = *(const uint32_t *)(state + STATE_LENGTH);
    start = (uint32_t)(uintptr_t)maker;
    if (start < base || start - base > bytes || bytes - (start - base) < 14u ||
        (uint32_t)(uintptr_t)directory - start != 12u || result < 2 ||
        (uint32_t)result > bytes - (start - base) - 12u)
        return 0u;
    return (uint32_t)result;
}

__attribute__((used)) static int fm_xp4_parse_makernote(int kind, unsigned char *input,
                                                        unsigned char *tiff, void *parser)
{
    int result = exif_parse_tiff_directory(kind, input, tiff, parser);
    if (result > 0 && kind == MAKER_KIND && ui_mode == PLAY) {
        uint32_t span = maker_span(input, tiff, (const unsigned char *)parser, result);
        if (span) {
            uint32_t key = FM_FilmRawState_decodeMakerNote(
                input, span, FILM_BODY_FIRST, FILM_BODY_COUNT);
            FM_FilmRawState_setAsShot(&as_shot, key);
        }
    }
    return result;
}
FM_HOOK_BL(exif_parse_makernote_call, fm_xp4_parse_makernote);
#endif
