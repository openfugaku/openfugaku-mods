/* The film row hook end to end on the host: the XP5 runtime reads, the hook and
 * the row status run against fake stock calls. No firmware, no mod build. */
#include "api.h"
#include "fm_film_rows.h"
#include "fm_stock_row_status.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

#define BIT(key) (UINT32_C(1) << (key))
#define SETTINGS 2100

unsigned int FM_StockSettingsXp5FilmRows_row(unsigned int setting, unsigned int key);
unsigned int FM_StockSettingsXp5FilmRows_describe(unsigned int setting, unsigned int key);
unsigned int FM_StockSettingsXp5FilmRows_nodeRow(unsigned int setting, unsigned int key);
unsigned int FM_StockSettingsXp5FilmRows_childRow(unsigned int setting, unsigned int key);
unsigned int FM_StockSettingsXp5FilmRows_subRow(unsigned int setting, unsigned int key);

static int stored_raw[SETTINGS];
static int effective[SETTINGS];
static uint32_t hidden_mask;
static unsigned int stock_setting, stock_key, stock_result;
static unsigned int stock_calls;

int menu_setting_get_raw(int setting, int index)
{
    assert(index == 0 && setting >= 0 && setting < SETTINGS);
    return stored_raw[setting];
}

/* One key space on the host: storage and UI keys are the same numbers. */
int menu_setting_value_map(unsigned int setting, int value, int mode, int kind)
{
    assert(setting < SETTINGS && mode >= 0 && kind >= 0);
    return value;
}

int menu_setting_value_get(int setting)
{
    assert(setting >= 0 && setting < SETTINGS);
    return effective[setting];
}

uint32_t menu_choice_availability(uint32_t setting, uint32_t choice_key)
{
    ++stock_calls;
    return setting == stock_setting && choice_key == stock_key ? stock_result : 0;
}

uint32_t FM_StockFilmHiddenKeys(void)
{
    return hidden_mask;
}

/* The runtime links the picker gate weakly; the host linker wants a definition. */
bool FM_StockSettingsXp5FilmPickerEnabled(void)
{
    return false;
}

/* A second subscriber: it hides one row of a setting the film rows leave to stock. */
static void other_rows(const struct FM_StockRowStatus *row)
{
    if (row->setting == 1955 && row->key == 2)
        *row->status = FM_STOCK_ROW_HIDDEN;
}
FM_ON(FM_StockRowStatus, other_rows);

static void camera(uint32_t hidden, int main_film, int fs1, int fs2, int fs3)
{
    for (int i = 0; i < SETTINGS; ++i)
        stored_raw[i] = effective[i] = 0;
    hidden_mask = hidden;
    stock_setting = stock_key = stock_result = 0;
    stored_raw[1993] = effective[1993] = main_film;
    stored_raw[2006] = effective[2006] = fs1;
    stored_raw[2009] = effective[2009] = fs2;
    stored_raw[2012] = effective[2012] = fs3;
    stored_raw[1996] = effective[1996] = main_film;
    stored_raw[1994] = effective[1994] = 21;
    stored_raw[1995] = effective[1995] = 8;
    stored_raw[1999] = effective[1999] = 21;
    stored_raw[2001] = effective[2001] = 8;
}

static unsigned int row(unsigned int setting, unsigned int key)
{
    return FM_StockSettingsXp5FilmRows_row(setting, key);
}

static void hidden_leaf(void)
{
    camera(BIT(14) | BIT(19), 15, 0, 3, 1);
    assert(row(1993, 14) == 3);
    assert(row(1993, 19) == 3);
    assert(row(1993, 0) == 0);
    assert(row(1993, 15) == 0);
    /* The movie list answers from the same preferences. */
    assert(row(1996, 14) == 3);
    assert(row(1996, 0) == 0);
}

static void protected_films(void)
{
    /* The effective film. */
    camera(BIT(14) | BIT(15), 15, 0, 3, 1);
    assert(row(1993, 15) == 0);
    assert(row(1993, 14) == 3);
    /* An FS slot film, and the stored film of the list. */
    camera(BIT(14) | BIT(18), 15, 14, 3, 1);
    assert(row(1993, 14) == 0);
    camera(BIT(14) | BIT(18), 15, 0, 3, 18);
    assert(row(1993, 18) == 0);
    camera(BIT(14), 15, 0, 3, 1);
    stored_raw[1993] = 14;
    assert(row(1993, 14) == 0);
    /* The effective film differs from the stored one: both stay. */
    camera(BIT(14) | BIT(18), 14, 0, 3, 1);
    stored_raw[1993] = 18;
    assert(row(1993, 14) == 0 && row(1993, 18) == 0);
}

static void families(void)
{
    /* Every variant hidden: the parent and the variants go from the main and Q lists. */
    camera(BIT(20) | BIT(7), 15, 0, 3, 1);
    assert(row(1993, 20) == 3 && row(1993, 7) == 3);
    assert(row(1993, 21) == 3 && row(1993, 22) == 3 && row(1993, 8) == 3 && row(1993, 11) == 3);
    assert(row(1993, 0) == 0);
    /* One variant protected: the parent and that variant stay. */
    camera(BIT(20) | BIT(7), 22, 0, 3, 1);
    assert(row(1993, 20) == 0);
    assert(row(1993, 22) == 0);
    assert(row(1993, 21) == 3 && row(1993, 23) == 3 && row(1993, 24) == 3);
    assert(row(1993, 7) == 3);
    /* The stored ACROS filter of an FS slot protects that variant too. */
    camera(BIT(20), 15, 24, 3, 1);
    assert(row(1993, 24) == 0 && row(1993, 20) == 0 && row(1993, 21) == 3);
    /* The parent is the effective film: its remembered variant stays. */
    camera(BIT(20), 20, 0, 3, 1);
    effective[1994] = 23;
    assert(row(1993, 23) == 0);
    assert(row(1993, 21) == 3);
    /* The ACROS list keeps the variant its own setting holds, and hides the rest. */
    camera(BIT(20), 15, 0, 3, 1);
    assert(row(1994, 21) == 0 && row(1994, 24) == 3 && row(1994, 22) == 3);
    /* A list with no variant left to offer keeps stock's rows. */
    effective[1994] = stored_raw[1994] = 0;
    assert(row(1994, 21) == 0 && row(1994, 24) == 0);
}

static void passthrough(void)
{
    /* Stock's own answers stand. */
    camera(BIT(14), 15, 0, 3, 1);
    stock_setting = 1993;
    stock_key = 14;
    stock_result = 2;
    assert(row(1993, 14) == 2);
    stock_result = 3;
    assert(row(1993, 14) == 3);
    stock_result = 1;
    assert(row(1993, 14) == 3);
    stock_result = 0;
    stock_setting = stock_key = 0;

    /* Another setting, even with a film key, is stock's alone. */
    stock_setting = 4177;
    stock_key = 14;
    stock_result = 3;
    assert(row(4177, 14) == 3);
    stock_result = 1;
    assert(row(4177, 14) == 1);
    assert(row(2006, 14) == 0);
    assert(row(2009, 14) == 0);
    assert(row(1997, 14) == 0);
    assert(row(0x1053, 14) == 0);

    /* The whole-setting query. */
    camera(BIT(14) | BIT(20) | BIT(7), 15, 0, 3, 1);
    assert(row(1993, 0x1a) == 0);
    assert(row(1996, 0x1a) == 0);
    stock_setting = 1993;
    stock_key = 0x1a;
    stock_result = 2;
    assert(row(1993, 0x1a) == 2);
}

static void empty_and_unresolved(void)
{
    camera(0, 15, 0, 3, 1);
    for (unsigned int key = 0; key < 25; ++key)
        assert(row(1993, key) == 0);

    /* A selection that does not read keeps stock's rows. */
    camera(BIT(14), 15, 0, 3, 1);
    effective[1993] = -1;
    assert(row(1993, 14) == 0);
    camera(BIT(14), 15, 0, 3, 99);
    assert(row(1993, 14) == 0);
}

static unsigned int shown_rows(unsigned int setting, const unsigned int *keys, unsigned int count)
{
    unsigned int shown = 0;
    for (unsigned int i = 0; i < count; ++i)
        shown += row(setting, keys[i]) != 3;
    return shown;
}

static void all_hidden_but_protected(void)
{
    static const unsigned int main_rows[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5};
    static const unsigned int flat_rows[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 8, 10, 9, 11, 5};
    uint32_t every = BIT(25) - 1;

    camera(every, 15, 15, 15, 15);
    assert(shown_rows(1993, main_rows, 14) == 1);
    assert(row(1993, 15) == 0);
    assert(shown_rows(1993, flat_rows, 20) == 1);
    assert(shown_rows(1996, main_rows, 14) == 1);

    /* Different protected films in every picker: all of them stay. */
    camera(every, 15, 0, 3, 22);
    unsigned int shown = shown_rows(1993, main_rows, 14);
    assert(shown == 4);
    assert(row(1993, 0) == 0 && row(1993, 3) == 0 && row(1993, 15) == 0 && row(1993, 20) == 0);
    assert(row(1993, 22) == 0 && row(1993, 23) == 3);
    assert(shown_rows(1993, flat_rows, 20) == 4);

    /* Nothing is protected when the film cannot be read: stock's list. */
    camera(every, 15, 0, 3, 1);
    effective[1993] = -1;
    assert(shown_rows(1993, main_rows, 14) == 14);
    assert(shown_rows(1993, flat_rows, 20) == 20);
}

/* Every call site of stock's row test answers alike. */
static void call_sites(void)
{
    unsigned int (*const sites[5])(unsigned int, unsigned int) = {
        FM_StockSettingsXp5FilmRows_row,      FM_StockSettingsXp5FilmRows_describe,
        FM_StockSettingsXp5FilmRows_nodeRow,  FM_StockSettingsXp5FilmRows_childRow,
        FM_StockSettingsXp5FilmRows_subRow,
    };
    camera(BIT(14) | BIT(20) | BIT(7), 15, 0, 3, 1);
    for (unsigned int site = 0; site < 5; ++site) {
        assert(sites[site](1993, 14) == 3);
        assert(sites[site](1993, 0) == 0);
        assert(sites[site](1993, 0x1a) == 0);
        assert(sites[site](1993, 20) == 3);
        assert(sites[site](4177, 14) == 0);
        assert(sites[site](1996, 7) == 3);
        stock_setting = 1993;
        stock_key = 14;
        stock_result = 2;
        assert(sites[site](1993, 14) == 2);
        stock_setting = stock_key = stock_result = 0;
    }
}

int main(void)
{
    hidden_leaf();
    protected_films();
    families();
    passthrough();
    empty_and_unresolved();
    all_hidden_but_protected();
    call_sites();
    camera(0, 15, 0, 3, 1);
    assert(row(1955, 2) == 3 && row(1955, 1) == 0 && row(1993, 2) == 0);
    assert(stock_calls > 0);
    puts("xp5_film_rows_chain ok");
    return 0;
}
