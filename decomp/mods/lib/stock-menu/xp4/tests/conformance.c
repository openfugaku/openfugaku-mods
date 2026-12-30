#include <assert.h>
#include <stddef.h>

#include "fm_stock_menu_xp4_provider.h"
#include "fm_stock_menu.h"

unsigned int fixture_mode = FM_STOCK_MENU_XP4_MODE_REC;
static int fixture_status_override = -1;
static const struct FM_StockMenuXp4KeyEntry *active_keys;

const struct FM_StockMenuXp4KeyEntry *fixture_key_entries(void)
{
    return active_keys;
}

int fixture_menucom_request(unsigned int property, unsigned int key)
{
    (void)property;
    if (fixture_status_override >= 0) return fixture_status_override;
    if (key == 0x201u) return 2; /* disabled */
    if (key == 0x202u) return 3; /* hidden */
    return 0;
}

static int never_visit(void *context, unsigned int key, unsigned int allowed)
{
    (void)context;
    (void)key;
    (void)allowed;
    assert(0 && "qVisitChoices must not invoke visitor when qCount == 0");
    return 0;
}

/* Leaf choice table for settings (kind 0, rows have NULL child). */
static const struct FM_StockMenuXp4Row choice_rows[] = {
    {0u, 0},
    {1u, 0},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table choice_setting_table = {
    .id = 30u, .kind = 0u, .property = 0x101u, .rows = choice_rows,
};

/* Picker table of kind 7 whose rows have NO grandchildren -> must read as SETTING, not PAGE. */
static const struct FM_StockMenuXp4Table kind7_picker_table = {
    .id = 31u, .kind = 7u, .property = 0x102u, .rows = choice_rows,
};

/* Empty child table -> COMMAND. */
static const struct FM_StockMenuXp4Row empty_rows[] = {
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table empty_command_table = {
    .id = 32u, .kind = 0u, .property = 0x103u, .rows = empty_rows,
};

/* Unterminated table for corrupt-table safety check. */
static const struct FM_StockMenuXp4Row bad_rows[FM_STOCK_MENU_XP4_ROW_LIMIT] = {
    {1u, 0},
};
static const struct FM_StockMenuXp4Table bad_table = {
    .id = 99u, .kind = 0u, .property = 0x99u, .rows = bad_rows,
};

/* Nested depth-3 chain under SHOOTING: DRIVE SETTING -> BKT SETTING -> FILM SIMULATION BKT. */
static const struct FM_StockMenuXp4Table bkt_setting_table;
static const struct FM_StockMenuXp4Row bkt_setting_rows[] = {
    {0x62u, &choice_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table drive_setting_table;
static const struct FM_StockMenuXp4Table bkt_setting_table = {
    .id = 42u, .kind = 7u, .property = 9u, .parent = &drive_setting_table, .rows = bkt_setting_rows,
};
static const struct FM_StockMenuXp4Row drive_setting_rows[] = {
    {0x61u, &bkt_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table shooting_tab_separate;
static const struct FM_StockMenuXp4Table drive_setting_table = {
    .id = 41u, .kind = 7u, .property = 9u, .parent = &shooting_tab_separate, .rows = drive_setting_rows,
};

/* Depth-2 chain under SET UP: BUTTON/DIAL SETTING -> AE/AF-LOCK MODE. */
static const struct FM_StockMenuXp4Table setup_tab;
static const struct FM_StockMenuXp4Row button_dial_rows[] = {
    {0x15eu, &kind7_picker_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table button_dial_page = {
    .id = 51u, .kind = 7u, .property = 9u, .parent = &setup_tab, .rows = button_dial_rows,
};
static const struct FM_StockMenuXp4Row screen_setup_rows[] = {
    {0x201u, &choice_setting_table},
    {0x202u, &choice_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table screen_setup_page = {
    .id = 52u, .kind = 3u, .property = 0x200u, .parent = &setup_tab, .rows = screen_setup_rows,
};

/* Resource records for tabs and pages (word 0 title, word 1 caption, word 2 help). */
static const struct FM_StockMenuXp4Record iq_records[] = {
    {{0x1000u, 0x2000u, 0x3000u}},
    {{0x1000u, 0x2001u, 0u}},
    {{0x1000u, 0x2002u, 0u}},
    {{0x1000u, 0x2003u, 0x3003u}},
};
static const struct FM_StockMenuXp4Record shooting_records[] = {
    {{0x1100u, 0x2100u, 0u}},
};
static const struct FM_StockMenuXp4Record setup_records[] = {
    {{0x1200u, 0x2200u, 0u}},
    {{0x1200u, 0x2201u, 0u}},
};
static const struct FM_StockMenuXp4Record playback_records[] = {
    {{0x1300u, 0x2300u, 0u}},
};
static const struct FM_StockMenuXp4Record movie_records[] = {
    {{0x1400u, 0x2400u, 0u}},
};
static const struct FM_StockMenuXp4Record tab_table_records[] = {
    {{0u, 0u, 0u}},
    {{0u, 0u, 0u}},
    {{0u, 0u, 0u}},
    {{0u, 0u, 0u}},
};

/* Separate-movie topology (X-T4 style): MOVIE tab belongs to its own root table. */
static const struct FM_StockMenuXp4Table rec_root_separate;
static const struct FM_StockMenuXp4Table movie_root_separate;
static const struct FM_StockMenuXp4Table playback_root;

static const struct FM_StockMenuXp4Row iq_rows[] = {
    {0x10u, &choice_setting_table},
    {0x11u, &empty_command_table},
    {0x12u, 0},
    {0x13u, &bad_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table iq_tab_separate = {
    .id = 10u, .kind = 0u, .property = 9u, .parent = &rec_root_separate,
    .rows = iq_rows, .resources = iq_records,
};
static const struct FM_StockMenuXp4Row shooting_rows[] = {
    {0x60u, &drive_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table shooting_tab_separate = {
    .id = 11u, .kind = 0u, .property = 9u, .parent = &rec_root_separate,
    .rows = shooting_rows, .resources = shooting_records,
};
static const struct FM_StockMenuXp4Row setup_rows[] = {
    {0x98u, &screen_setup_page},
    {0x7du, &button_dial_page},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table setup_tab = {
    .id = 12u, .kind = 0u, .property = 9u, .parent = &rec_root_separate,
    .rows = setup_rows, .resources = setup_records,
};
static const struct FM_StockMenuXp4Row playback_rows[] = {
    {0x80u, &choice_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table playback_tab = {
    .id = 13u, .kind = 0u, .property = 9u, .parent = &playback_root,
    .rows = playback_rows, .resources = playback_records,
};
static const struct FM_StockMenuXp4Row movie_rows[] = {
    {0x90u, &choice_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table movie_tab_separate = {
    .id = 14u, .kind = 0u, .property = 9u, .parent = &movie_root_separate,
    .rows = movie_rows, .resources = movie_records,
};

static const struct FM_StockMenuXp4Row rec_root_separate_rows[] = {
    {0xeau, &iq_tab_separate},
    {0xebu, &shooting_tab_separate},
    {0xecu, &setup_tab},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table rec_root_separate = {
    .id = 0u, .kind = 0u, .property = 9u, .parent = 0,
    .rows = rec_root_separate_rows, .resources = tab_table_records,
};
static const struct FM_StockMenuXp4Row movie_root_separate_rows[] = {
    {0xf0u, &movie_tab_separate},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table movie_root_separate = {
    .id = 1u, .kind = 0u, .property = 9u, .parent = 0,
    .rows = movie_root_separate_rows, .resources = tab_table_records,
};
static const struct FM_StockMenuXp4Row playback_root_rows[] = {
    {0xf1u, &playback_tab},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table playback_root = {
    .id = 2u, .kind = 0u, .property = 9u, .parent = 0,
    .rows = playback_root_rows, .resources = tab_table_records,
};

static const struct FM_StockMenuXp4KeyEntry separate_keys[] = {
    {FM_STOCK_MENU_XP4_REC_TAB_KEY, 0u, &iq_tab_separate},
    {0x5au, 0u, &shooting_tab_separate},
    {FM_STOCK_MENU_XP4_SETUP_TAB_KEY, 0u, &setup_tab},
    {FM_STOCK_MENU_XP4_PLAYBACK_TAB_KEY, 0u, &playback_tab},
    {FM_STOCK_MENU_XP4_MOVIE_TAB_KEY, 0u, &movie_tab_separate},
    {0u, 0u, 0},
};

/* Shared-movie topology (X-T3 style): MOVIE tab shares the REC root table. */
static const struct FM_StockMenuXp4Table rec_root_shared;
static const struct FM_StockMenuXp4Table iq_tab_shared = {
    .id = 20u, .kind = 0u, .property = 9u, .parent = &rec_root_shared,
    .rows = iq_rows, .resources = iq_records,
};
static const struct FM_StockMenuXp4Table movie_tab_shared = {
    .id = 24u, .kind = 0u, .property = 9u, .parent = &rec_root_shared,
    .rows = movie_rows, .resources = movie_records,
};
static const struct FM_StockMenuXp4Row rec_root_shared_rows[] = {
    {0xeau, &iq_tab_shared},
    {0xedu, &movie_tab_shared},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table rec_root_shared = {
    .id = 0u, .kind = 0u, .property = 9u, .parent = 0,
    .rows = rec_root_shared_rows, .resources = tab_table_records,
};
static const struct FM_StockMenuXp4KeyEntry shared_keys[] = {
    {FM_STOCK_MENU_XP4_REC_TAB_KEY, 0u, &iq_tab_shared},
    {FM_STOCK_MENU_XP4_MOVIE_TAB_KEY, 0u, &movie_tab_shared},
    {0u, 0u, 0},
};

static void test_separate_movie_topology(void)
{
    struct FM_StockMenuCapabilities caps;
    struct FM_StockMenuItem item;
    FM_StockMenuPage rec_root, setup_root, play_root, movie_root;
    FM_StockMenuPage iq_page, page, parent;
    FM_StockMenuRow row;
    FM_StockSetting setting;
    FM_StockResource text, artwork;
    unsigned int count, index, key, allowed;

    FM_StockMenuXp4_reset();
    active_keys = separate_keys;
    fixture_mode = FM_STOCK_MENU_XP4_MODE_REC;
    fixture_status_override = -1;

    assert(FM_StockMenu_capabilities(&caps) == 1 && !caps.q_layout && !caps.fn_layout);
    assert(FM_StockMenu_capabilities(0) == -1);

    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &rec_root) == 1 && rec_root != 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SETUP, &setup_root) == 1 && setup_root != 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_PLAYBACK, &play_root) == 1 && play_root != 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_MOVIE, &movie_root) == 1 && movie_root != 0);
    assert(movie_root != rec_root && play_root != rec_root);
    assert(FM_StockMenu_root(FM_STOCK_MENU_ROOTS, &page) == 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, 0) == -1);

    /* Tab table rows fall back to child's row-0 word-0 title when caption is 0. */
    assert(FM_StockMenu_rowCount(rec_root, &count) == 1 && count == 3);
    assert(FM_StockMenu_row(rec_root, 0, &item) == 1);
    assert(item.kind == FM_STOCK_MENU_PAGE && item.caption == 0x1000u && item.artwork == 0);
    assert(item.listed == 1 && item.key == 0xeau && item.child != 0);
    iq_page = item.child;

    assert(FM_StockMenu_parent(iq_page, &parent, &index) == 1 && parent == rec_root && index == 0);
    assert(FM_StockMenu_parent(rec_root, &parent, &index) == 0);
    assert(FM_StockMenu_parent(iq_page, 0, &index) == -1);
    assert(FM_StockMenu_pageSetting(iq_page, &setting) == 1 && setting == 9u);
    assert(FM_StockMenu_pageSetting(999u, &setting) == 0);
    assert(FM_StockMenu_pageSetting(iq_page, 0) == -1);

    /* Setting, empty command, NULL command, and corrupt child safety. */
    assert(FM_StockMenu_rowCount(iq_page, &count) == 1 && count == 4);
    assert(FM_StockMenu_row(iq_page, 0, &item) == 1);
    assert(item.kind == FM_STOCK_MENU_SETTING && item.setting == 0x101u && item.caption == 0x2000u);
    assert(FM_StockMenu_rowHelp(item.id, &text) == 1 && text == 0x3000u);
    assert(FM_StockMenu_rowHelp(item.id, 0) == -1);

    assert(FM_StockMenu_row(iq_page, 1, &item) == 1 && item.kind == FM_STOCK_MENU_COMMAND);
    assert(FM_StockMenu_rowHelp(item.id, &text) == 0);
    assert(FM_StockMenu_row(iq_page, 2, &item) == 1 && item.kind == FM_STOCK_MENU_COMMAND);
    assert(FM_StockMenu_row(iq_page, 3, &item) == -1);
    assert(FM_StockMenu_row(iq_page, 4, &item) == 0);
    assert(FM_StockMenu_row(iq_page, 0, 0) == -1);

    /* Named places: depth 0 (tab), depth 1 (page), depth 2 (kind-7 picker), depth 3 (nested). */
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_SHOOTING, &row) == 1);
    assert(FM_StockMenu_find(row, &item) == 1 && item.kind == FM_STOCK_MENU_PAGE && item.key == 0xebu);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_SETUP, &row) == 1);
    assert(FM_StockMenu_find(row, &item) == 1 && item.child == setup_root);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_SCREEN_SETUP, &row) == 1);
    assert(FM_StockMenu_find(row, &item) == 1 && item.kind == FM_STOCK_MENU_PAGE && item.key == 0x98u);
    page = item.child;

    /* Disabled & hidden statuses inside SCREEN SET-UP. */
    assert(FM_StockMenu_row(page, 0, &item) == 1 && item.status == 2u && item.listed == 1u);
    assert(FM_StockMenu_row(page, 1, &item) == 1 && item.status == 3u && item.listed == 0u);
    assert(FM_StockMenu_rowPage(item.id, &parent, &index) == 1 && parent == page && index == 1u);
    assert(FM_StockMenu_rowPage(0, &parent, &index) == 0);
    assert(FM_StockMenu_rowPage(item.id, 0, &index) == -1);
    assert(FM_StockMenu_rowByKey(page, 0x202u, &row) == 1 && row == item.id);
    assert(FM_StockMenu_rowByKey(page, 0x999u, &row) == 0);
    assert(FM_StockMenu_rowByKey(page, 0x201u, 0) == -1);

    /* Depth-2 kind-7 table with NO grandchildren reads as SETTING, not PAGE. */
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_AE_AF_LOCK_MODE, &row) == 1);
    assert(FM_StockMenu_find(row, &item) == 1);
    assert(item.kind == FM_STOCK_MENU_SETTING && item.setting == 0x102u && item.key == 0x15eu);

    /* Depth-3 nested setting row. */
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_FILM_SIMULATION_BKT, &row) == 1);
    assert(FM_StockMenu_find(row, &item) == 1);
    assert(item.kind == FM_STOCK_MENU_SETTING && item.setting == 0x101u && item.key == 0x62u);

    /* Unmapped place & null pointer. */
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_HIGHLIGHT_TONE, &row) == 0);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_SHOOTING, 0) == -1);

    /* Mode visibility: REC vs PLAY vs SETUP_REC vs SETUP_PLAY. */
    assert(FM_StockMenu_row(play_root, 0, &item) == 1 && item.listed == 0u);
    assert(FM_StockMenu_row(movie_root, 0, &item) == 1 && item.listed == 1u);
    assert(FM_StockMenu_row(setup_root, 0, &item) == 1 && item.listed == 1u);

    fixture_mode = FM_STOCK_MENU_XP4_MODE_PLAY;
    assert(FM_StockMenu_row(play_root, 0, &item) == 1 && item.listed == 1u);
    assert(FM_StockMenu_row(rec_root, 0, &item) == 1 && item.listed == 0u);
    assert(FM_StockMenu_row(movie_root, 0, &item) == 1 && item.listed == 0u);
    assert(FM_StockMenu_row(setup_root, 0, &item) == 1 && item.listed == 1u);

    fixture_mode = FM_STOCK_MENU_XP4_MODE_SETUP_PLAY;
    assert(FM_StockMenu_row(play_root, 0, &item) == 1 && item.listed == 1u);
    assert(FM_StockMenu_row(rec_root, 0, &item) == 1 && item.listed == 0u);

    fixture_mode = FM_STOCK_MENU_XP4_MODE_SETUP_REC;
    assert(FM_StockMenu_row(rec_root, 0, &item) == 1 && item.listed == 1u);
    assert(FM_StockMenu_row(play_root, 0, &item) == 1 && item.listed == 0u);

    /* Out-of-range availability returns -1. */
    fixture_status_override = 9;
    assert(FM_StockMenu_row(rec_root, 0, &item) == -1);
    fixture_status_override = -1;

    /* Unsupported read-only value/choice/Q/Fn surfaces. */
    assert(FM_StockMenu_rowChoice(row, &key) == 0 && FM_StockMenu_rowChoice(row, 0) == -1);
    assert(FM_StockMenu_rowValue(row, &text, &artwork) == 0);
    assert(FM_StockMenu_rowValue(row, 0, &artwork) == -1);
    assert(FM_StockMenu_rowValue(row, &text, 0) == -1);
    assert(FM_StockMenu_qCount() == 0);
    assert(FM_StockMenu_qSetting(0, &setting) == 0 && FM_StockMenu_qSetting(0, 0) == -1);
    assert(FM_StockMenu_qKey(0, &key) == 0 && FM_StockMenu_qKey(0, 0) == -1);
    assert(FM_StockMenu_qVisitChoices(0, never_visit, 0) == 0);
    assert(FM_StockMenu_qVisitChoices(0, 0, 0) == -1);
    assert(FM_StockMenu_qChoiceCount(0, &count) == 0 && FM_StockMenu_qChoiceCount(0, 0) == -1);
    assert(FM_StockMenu_qChoiceKey(0, 0, &key) == 0 && FM_StockMenu_qChoiceKey(0, 0, 0) == -1);
    assert(FM_StockMenu_qChoiceAllowed(0, 0, &allowed) == 0 && FM_StockMenu_qChoiceAllowed(0, 0, 0) == -1);
    assert(FM_StockMenu_qTileRecord(0, 0, &text) == 0 && FM_StockMenu_qTileRecord(0, 0, 0) == -1);
    assert(FM_StockMenu_qRecord(1u, 0u, 0u, &text) == 0 && FM_StockMenu_qRecord(1u, 0u, 0u, 0) == -1);
    assert(FM_StockMenu_fnCount() == 0);
    assert(FM_StockMenu_fnSetting(0, &setting) == 0 && FM_StockMenu_fnSetting(0, 0) == -1);
}

static void test_shared_movie_topology(void)
{
    FM_StockMenuPage rec_root, movie_root;
    FM_StockMenuXp4_reset();
    active_keys = shared_keys;
    fixture_mode = FM_STOCK_MENU_XP4_MODE_REC;

    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &rec_root) == 1 && rec_root != 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_MOVIE, &movie_root) == 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SETUP, &movie_root) == 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_PLAYBACK, &movie_root) == 0);
}

/* Fixtures for test_stock_only_list_classification (file scope for C99 tentative decls). */
static const struct FM_StockMenuXp4Record so_leaf_records[] = {
    {{0u, 0u, 0x38fu}},
    {{0u, 0u, 0x390u}},
    {{0u, 0u, 0x391u}},
};
static const struct FM_StockMenuXp4Row so_leaf3_rows[] = {
    {0u, 0},
    {1u, 0},
    {2u, 0},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Record so_badge_records[] = {
    {{0x67fu, 0u, 0xb54u}},
    {{0x67fu, 0xb53u, 0xb55u}},
    {{0x67fu, 0xb56u, 0xb57u}},
    {{0x67fu, 0xb58u, 0xb59u}},
};
static const struct FM_StockMenuXp4Record so_submenu_records[] = {
    {{0x35cu, 0u, 0x511u}},
    {{0x35cu, 0u, 0x56fu}},
};
/* FORMAT-like and RESET-like leaf lists in STOCK_ONLY_PROPERTIES. */
static const struct FM_StockMenuXp4Table so_format_table = {
    .id = 60u, .kind = 7u, .property = 0x301u, .rows = choice_rows, .resources = so_leaf_records,
};
static const struct FM_StockMenuXp4Table so_reset_table = {
    .id = 61u, .kind = 7u, .property = 0x302u, .rows = so_leaf3_rows, .resources = so_leaf_records,
};
/* Control leaf picker with identical table layout and w1=0, w2!=0 records. */
static const struct FM_StockMenuXp4Table so_control_picker = {
    .id = 62u, .kind = 7u, .property = 0x102u, .rows = choice_rows, .resources = so_leaf_records,
};
/* FACE DETECTION-like mixed list in STOCK_ONLY_PROPERTIES (even with resources = 0). */
static const struct FM_StockMenuXp4Row so_mixed_two_rows[] = {
    {0u, &choice_setting_table},
    {1u, 0},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table so_face_detection_table = {
    .id = 63u, .kind = 7u, .property = 0x303u, .rows = so_mixed_two_rows, .resources = 0,
};
/* AF RANGE LIMITER-like mixed list in STOCK_ONLY_PROPERTIES with w1!=0 resources. */
static const struct FM_StockMenuXp4Row so_mixed_four_rows[] = {
    {0u, 0},
    {1u, &choice_setting_table},
    {2u, &choice_setting_table},
    {3u, &choice_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table so_af_range_limiter_table = {
    .id = 64u, .kind = 7u, .property = 0x304u, .rows = so_mixed_four_rows, .resources = so_badge_records,
};
/* Structural row-choice list NOT in STOCK_ONLY_PROPERTIES (w1!=0). */
static const struct FM_StockMenuXp4Table so_structural_row_choice_table = {
    .id = 65u, .kind = 7u, .property = 0x305u, .rows = so_mixed_two_rows, .resources = so_badge_records,
};
/* Normal submenu page with resources (w1==0, w2!=0). */
static const struct FM_StockMenuXp4Row so_normal_submenu_rows[] = {
    {0u, &choice_setting_table},
    {1u, &choice_setting_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table so_normal_submenu_table = {
    .id = 66u, .kind = 7u, .property = 9u, .rows = so_normal_submenu_rows, .resources = so_submenu_records,
};
/* WHITE BALANCE-like kind-2 table (children + w1!=0) stays SETTING. */
static const struct FM_StockMenuXp4Table so_white_balance_table = {
    .id = 67u, .kind = 2u, .property = 0x306u, .rows = so_normal_submenu_rows, .resources = so_badge_records,
};
/* Corrupt unterminated table with a stock-only property must still return -1. */
static const struct FM_StockMenuXp4Table so_corrupt_stock_only_table = {
    .id = 68u, .kind = 7u, .property = 0x301u, .rows = bad_rows,
};
static const struct FM_StockMenuXp4Table so_root_table;
static const struct FM_StockMenuXp4Row so_tab_rows[] = {
    {0x10u, &so_format_table},
    {0x11u, &so_reset_table},
    {0x12u, &so_control_picker},
    {0x13u, &so_face_detection_table},
    {0x14u, &so_af_range_limiter_table},
    {0x15u, &so_structural_row_choice_table},
    {0x16u, &so_normal_submenu_table},
    {0x17u, &so_white_balance_table},
    {0x18u, &so_corrupt_stock_only_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table so_tab_table = {
    .id = 69u, .kind = 0u, .property = 9u, .parent = &so_root_table, .rows = so_tab_rows,
};
static const struct FM_StockMenuXp4Row so_root_rows[] = {
    {0xeau, &so_tab_table},
    {FM_STOCK_MENU_XP4_ROW_END, 0},
};
static const struct FM_StockMenuXp4Table so_root_table = {
    .id = 70u, .kind = 0u, .property = 9u, .parent = 0, .rows = so_root_rows,
};
static const struct FM_StockMenuXp4KeyEntry so_keys[] = {
    {FM_STOCK_MENU_XP4_REC_TAB_KEY, 0u, &so_tab_table},
    {0u, 0u, 0},
};

static void test_stock_only_list_classification(void)
{
    struct FM_StockMenuItem item;
    FM_StockMenuPage root, tab;

    FM_StockMenuXp4_reset();
    active_keys = so_keys;
    fixture_mode = FM_STOCK_MENU_XP4_MODE_REC;
    fixture_status_override = -1;

    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &root) == 1);
    assert(FM_StockMenu_row(root, 0, &item) == 1);
    tab = item.child;

    /* 0: FORMAT-like leaf list -> COMMAND */
    assert(FM_StockMenu_row(tab, 0, &item) == 1 &&
           item.kind == FM_STOCK_MENU_COMMAND && item.child == 0 && item.setting == 0);
    /* 1: RESET-like leaf list -> COMMAND */
    assert(FM_StockMenu_row(tab, 1, &item) == 1 &&
           item.kind == FM_STOCK_MENU_COMMAND && item.child == 0 && item.setting == 0);
    /* 2: Control leaf picker -> SETTING */
    assert(FM_StockMenu_row(tab, 2, &item) == 1 &&
           item.kind == FM_STOCK_MENU_SETTING && item.child == 0 && item.setting == 0x102u);
    /* 3: FACE DETECTION-like mixed list -> COMMAND */
    assert(FM_StockMenu_row(tab, 3, &item) == 1 &&
           item.kind == FM_STOCK_MENU_COMMAND && item.child == 0 && item.setting == 0);
    /* 4: AF RANGE LIMITER-like mixed list -> COMMAND */
    assert(FM_StockMenu_row(tab, 4, &item) == 1 &&
           item.kind == FM_STOCK_MENU_COMMAND && item.child == 0 && item.setting == 0);
    /* 5: Structural row-choice list (not in STOCK_ONLY_PROPERTIES) -> COMMAND */
    assert(FM_StockMenu_row(tab, 5, &item) == 1 &&
           item.kind == FM_STOCK_MENU_COMMAND && item.child == 0 && item.setting == 0);
    /* 6: Normal submenu page (w1==0, w2!=0) -> PAGE */
    assert(FM_StockMenu_row(tab, 6, &item) == 1 &&
           item.kind == FM_STOCK_MENU_PAGE && item.child != 0 && item.setting == 0);
    /* 7: WHITE BALANCE-like kind-2 table (children + w1!=0) -> SETTING */
    assert(FM_StockMenu_row(tab, 7, &item) == 1 &&
           item.kind == FM_STOCK_MENU_SETTING && item.child == 0 && item.setting == 0x306u);
    /* 8: Corrupt unterminated stock-only table -> -1 */
    assert(FM_StockMenu_row(tab, 8, &item) == -1);
}

int main(void)
{
    test_separate_movie_topology();
    test_shared_movie_topology();
    test_stock_only_list_classification();
    return 0;
}
