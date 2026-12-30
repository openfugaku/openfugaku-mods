/* The shadow-copy filter and the row hook decide from the same preferences, so
 * a list they both act on must agree: a row the filter drops is a row the hook
 * hides, and the other way round. Checked over random preferences and films. */
#include "api.h"
#include "fm_film_rows.h"
#include "fm_menu_xp5.h"
#include "fm_stock_film_picker.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define BIT(key) (UINT32_C(1) << (key))
#define SETTINGS 2100
#define MAIN_LIST 129
#define Q_LIST 4

unsigned int FM_StockSettingsXp5FilmRows_row(unsigned int setting, unsigned int key);

static int stored_raw[SETTINGS];
static int effective[SETTINGS];
static uint32_t hidden_mask;

int menu_setting_get_raw(int setting, int index)
{
    assert(index == 0 && setting >= 0 && setting < SETTINGS);
    return stored_raw[setting];
}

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
    (void)setting;
    (void)choice_key;
    return 0;
}

uint32_t FM_StockFilmHiddenKeys(void)
{
    return hidden_mask;
}

bool FM_StockSettingsXp5FilmPickerEnabled(void)
{
    return true;
}

static const int main_keys[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 20, 7, 5};
static const int acros_keys[] = {21, 23, 22, 24};
static const int mono_keys[] = {8, 10, 9, 11};
static const int flat_keys[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 23, 22, 24, 8, 10, 9, 11, 5};
static const int leaves[] = {0, 3, 1, 14, 17, 13, 12, 15, 16, 18, 19, 21, 22, 23, 24, 8, 9, 10, 11, 5};
#define COUNT(a) ((int)(sizeof a / sizeof a[0]))

struct fixture {
    struct fm_menu_node main, acros, mono, flat, root;
    struct fm_menu_row rows[15], acros_rows[5], mono_rows[5], flat_rows[21];
    unsigned char records[15][FM_MENU_RECORD_BYTES], acros_records[5][FM_MENU_RECORD_BYTES],
        mono_records[5][FM_MENU_RECORD_BYTES], flat_records[21][FM_MENU_RECORD_BYTES];
};

static void node(struct fm_menu_node *out, int kind, int setting, struct fm_menu_node *parent,
                 struct fm_menu_row *children, unsigned char *records, const int *keys, int count)
{
    *out = (struct fm_menu_node){
        .kind = kind, .setting = setting, .parent = parent, .children = children, .records = records,
    };
    for (int i = 0; i < count; ++i) {
        children[i].key = keys[i];
        memset(records + i * FM_MENU_RECORD_BYTES, keys[i], FM_MENU_RECORD_BYTES);
    }
    children[count].key = FM_MENU_END_KEY;
    memset(records + count * FM_MENU_RECORD_BYTES, 255, FM_MENU_RECORD_BYTES);
}

static void build(struct fixture *f)
{
    memset(f, 0, sizeof *f);
    node(&f->main, 3, 1993, NULL, f->rows, f->records[0], main_keys, COUNT(main_keys));
    node(&f->acros, 3, 1994, &f->main, f->acros_rows, f->acros_records[0], acros_keys, 4);
    node(&f->mono, 3, 1995, &f->main, f->mono_rows, f->mono_records[0], mono_keys, 4);
    f->rows[11].child = &f->acros;
    f->rows[12].child = &f->mono;
    f->main.index = MAIN_LIST;
    f->root = (struct fm_menu_node){.index = Q_LIST, .kind = 2, .setting = 10};
    node(&f->flat, 2, 1993, &f->root, f->flat_rows, f->flat_records[0], flat_keys, COUNT(flat_keys));
    f->flat.index = Q_LIST;
}

static uint32_t seed = 20261203;

static uint32_t next(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

static void preferences(bool parent_selected)
{
    memset(stored_raw, 0, sizeof stored_raw);
    memset(effective, 0, sizeof effective);
    uint32_t mask = 0;
    uint32_t density = next() % 4;
    for (int i = 0; i < COUNT(main_keys); ++i)
        if (next() % 4 <= density)
            mask |= BIT(main_keys[i]);
    hidden_mask = mask;
    int film = leaves[next() % COUNT(leaves)];
    int acros = acros_keys[next() % 4], mono = mono_keys[next() % 4];
    int slots[3] = {leaves[next() % COUNT(leaves)], leaves[next() % COUNT(leaves)], leaves[next() % COUNT(leaves)]};
    stored_raw[1993] = film;
    effective[1993] = film;
    if (parent_selected && next() % 2) {
        effective[1993] = (film >= 8 && film <= 11) ? 7 : (film >= 21 && film <= 24) ? 20 : film;
        if (effective[1993] == 20)
            acros = film;
        if (effective[1993] == 7)
            mono = film;
    }
    effective[1994] = stored_raw[1994] = acros;
    effective[1995] = stored_raw[1995] = mono;
    for (int i = 0; i < 3; ++i)
        effective[2006 + 3 * i] = stored_raw[2006 + 3 * i] = slots[i];
}

static bool contains(const struct fm_menu_node *page, int key)
{
    return fm_menu_row_index(page, key) >= 0;
}

static unsigned int status(int setting, int key)
{
    return FM_StockSettingsXp5FilmRows_row((unsigned int)setting, (unsigned int)key);
}

/* A filter that acts keeps exactly the rows the hook leaves shown. A filter
 * that does not act leaves every row, so the hook must hide none of them. */
static int agree_grouped(struct fixture *f, bool *acted)
{
    struct FM_StockFilmPicker picker;
    *acted = FM_StockSettingsXp5FilmPicker(MAIN_LIST, 1993, &picker);
    int mismatches = 0;
    struct fm_menu_film_shadow *shadow = picker.shadow;
    if (*acted) {
        assert(fm_menu_film_filter(shadow, &f->main, picker.settings, picker.hidden, picker.protected,
                                   picker.family_cursor));
        struct fm_menu_node *page = &shadow->nodes[0];
        for (int i = 0; i < COUNT(main_keys); ++i) {
            bool kept = contains(page, main_keys[i]);
            mismatches += kept != (status(1993, main_keys[i]) != 3);
        }
        for (int family = 0; family < 2; ++family) {
            int parent = family ? 7 : 20;
            int row = fm_menu_row_index(page, parent);
            const int *keys = family ? mono_keys : acros_keys;
            for (int i = 0; i < 4; ++i) {
                bool kept = row >= 0 && page->children[row].child && contains(page->children[row].child, keys[i]);
                if (row >= 0)
                    mismatches += kept != (status(1994 + family, keys[i]) != 3);
            }
        }
    } else {
        for (int i = 0; i < COUNT(main_keys); ++i)
            mismatches += status(1993, main_keys[i]) == 3;
    }
    return mismatches;
}

static int agree_flat(struct fixture *f, bool *acted)
{
    struct FM_StockFilmPicker picker;
    *acted = FM_StockSettingsXp5FilmPicker(Q_LIST, 1993, &picker);
    int mismatches = 0;
    if (*acted) {
        struct fm_menu_film_shadow *shadow = picker.shadow;
        assert(fm_menu_film_filter(shadow, &f->flat, picker.settings, picker.hidden, picker.protected,
                                   picker.family_cursor));
        for (int i = 0; i < COUNT(flat_keys); ++i)
            mismatches += contains(&shadow->nodes[0], flat_keys[i]) != (status(1993, flat_keys[i]) != 3);
    } else {
        for (int i = 0; i < COUNT(flat_keys); ++i)
            mismatches += status(1993, flat_keys[i]) == 3;
    }
    return mismatches;
}

int main(void)
{
    struct fixture fixture;
    unsigned int acted_grouped = 0, acted_flat = 0, bad_grouped = 0, bad_flat = 0, bad_parent = 0, parent_runs = 0;
    build(&fixture);
    for (int round = 0; round < 20000; ++round) {
        bool parent = round >= 10000;
        preferences(parent);
        bool acted;
        int bad = agree_grouped(&fixture, &acted);
        acted_grouped += acted;
        if (parent)
            parent_runs += effective[1993] == 20 || effective[1993] == 7;
        if (bad) {
            if (parent && (effective[1993] == 20 || effective[1993] == 7))
                bad_parent += 1;
            else
                bad_grouped += 1;
        }
        bad = agree_flat(&fixture, &acted);
        acted_flat += acted;
        if (bad) {
            if (parent && (effective[1993] == 20 || effective[1993] == 7))
                bad_parent += 1;
            else
                bad_flat += 1;
        }
    }
    printf("grouped acted %u mismatched %u, flat acted %u mismatched %u, parent selected %u mismatched %u\n",
           acted_grouped, bad_grouped, acted_flat, bad_flat, parent_runs, bad_parent);
    assert(acted_grouped > 1000 && acted_flat > 1000);
    assert(bad_grouped == 0 && bad_flat == 0 && bad_parent == 0);
    puts("xp5_film_shadow ok");
    return 0;
}
