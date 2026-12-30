/* The X-Processor 5 catalog against a stand-in for stock's menu nodes
 * (stock.c). */
#include <assert.h>
#include <string.h>
#include "fm_stock_menu.h"
#include "fm_stock_menu_aim.h"
#include "fm_stock_menu_mode.h"
#include "fm_stock_menu_pages.h"
#include "fm_stock_menu_status.h"
#include "fm_stock_menu_text.h"
#include "stock.h"

int main(void)
{
    struct FM_StockMenuCapabilities capabilities = {9, 9};
    struct FM_StockMenuItem item, again;
    FM_StockMenuPage menu = 9, play = 9, tab, page;
    FM_StockMenuRow row;
    FM_StockResource text, artwork;
    FM_StockSetting setting;
    unsigned int count, index, key;

    check_stock();

    /* The menus: still and playback; no movie menu here, and SET UP is a tab. */
    assert(FM_StockMenu_capabilities(&capabilities) == 1 && !capabilities.q_layout && !capabilities.fn_layout);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &menu) == 1 && menu == 1);
    assert(FM_StockMenu_root(FM_STOCK_MENU_MOVIE, &page) == 0 && page == 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SETUP, &page) == 0 && page == 0);
    assert(FM_StockMenu_root(FM_STOCK_MENU_PLAYBACK, &play) == 1 && play == 2);
    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &page) == 1 && page == menu);
    assert(FM_StockMenu_root(FM_STOCK_MENU_ROOTS, &page) == 0 && FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, 0) == -1);
    assert(FM_StockMenu_parent(menu, &page, &index) == 0);

    /* A menu's rows are its tabs, named by their own rows' title. */
    assert(FM_StockMenu_rowCount(menu, &count) == 1 && count == 2);
    assert(FM_StockMenu_row(menu, 0, &item) == 1 && item.kind == FM_STOCK_MENU_PAGE && item.caption == 0x34e);
    assert(item.key == 287 && item.child && !item.setting && item.listed && item.status == 0 && !item.artwork);
    tab = item.child;
    /* A tab is never left out, whatever stock answers for it. */
    assert(FM_StockMenu_row(menu, 1, &item) == 1 && item.caption == 0x351 && item.child != tab);
    assert(item.status == 0 && item.listed);
    assert(FM_StockMenu_row(menu, 2, &item) == 0 && FM_StockMenu_row(menu, 0, 0) == -1);
    assert(FM_StockMenu_parent(tab, &page, &index) == 1 && page == menu && index == 0);
    assert(FM_StockMenu_pageSetting(tab, &setting) == 1 && setting == PAGE_SETTING);
    assert(FM_StockMenu_row(play, 0, &item) == 1 && item.caption == 0x353);

    /* A tab's rows: the label is the value field of the row's record, whatever
     * the label field holds. */
    assert(FM_StockMenu_rowCount(tab, &count) == 1 && count == 9);
    /* A node with value fields is a setting and its page of choices. */
    assert(FM_StockMenu_row(tab, 0, &item) == 1 && item.kind == FM_STOCK_MENU_SETTING && item.caption == 501);
    assert(item.setting == FILM && item.child && item.key == 40 && item.id == (tab << 16 | 1));
    assert(FM_StockMenu_find(item.id, &again) == 1 && !memcmp(&item, &again, sizeof item));
    assert(FM_StockMenu_rowPage(item.id, &page, &index) == 1 && page == tab && index == 0);
    assert(FM_StockMenu_parent(item.child, &page, &index) == 1 && page == tab && index == 0);
    assert(FM_StockMenu_rowHelp(item.id, &text) == 1 && text == 601);
    /* Stock's state 1 is shown as 0 is. */
    assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.kind == FM_STOCK_MENU_SETTING && item.status == 1 && item.listed);
    assert(item.setting == QUALITY && item.caption == 502);
    /* A node whose rows name neither a value nor every label: stock's own screen. */
    assert(FM_StockMenu_row(tab, 2, &item) == 1 && item.kind == FM_STOCK_MENU_SETTING && !item.child);
    assert(item.setting == GRAIN && item.caption == 503);
    /* No node, and a node without rows: commands. */
    assert(FM_StockMenu_row(tab, 3, &item) == 1 && item.kind == FM_STOCK_MENU_COMMAND && !item.child && !item.setting);
    assert(FM_StockMenu_row(tab, 8, &item) == 1 && item.kind == FM_STOCK_MENU_COMMAND && !item.child && item.caption == 508);
    /* A node whose every row has a label and none a value: a page; dimmed here. */
    assert(FM_StockMenu_row(tab, 4, &item) == 1 && item.kind == FM_STOCK_MENU_PAGE && item.status == 2 && item.listed);
    page = item.child;
    /* A second row that opens the same page: the page sits at the first. */
    assert(FM_StockMenu_row(tab, 5, &again) == 1 && again.child == page && again.id != item.id);
    assert(FM_StockMenu_parent(page, &menu, &index) == 1 && menu == tab && index == 4);
    /* A row stock leaves out. */
    assert(FM_StockMenu_row(tab, 6, &item) == 1 && item.status == 3 && !item.listed && item.setting == QUALITY);
    /* A value field that is an address is no text and no artwork, yet a value. */
    assert(FM_StockMenu_row(tab, 7, &item) == 1 && item.kind == FM_STOCK_MENU_SETTING && item.child);
    assert(FM_StockMenu_row(item.child, 0, &again) == 1 && !again.caption && !again.artwork);
    assert(FM_StockMenu_rowValue(again.id, &text, &artwork) == 1 && !text && !artwork);
    assert(FM_StockMenu_row(tab, 9, &item) == 0 && FM_StockMenu_rowCount(77, &count) == 0 && count == 0);
    assert(FM_StockMenu_rowCount(0, &count) == 0 && FM_StockMenu_rowCount(100000, &count) == 0);

    /* A page's rows: the label field, then the help field. */
    assert(FM_StockMenu_rowCount(page, &count) == 1 && count == 2);
    assert(FM_StockMenu_row(page, 0, &item) == 1 && item.caption == 741 && item.kind == FM_STOCK_MENU_COMMAND);
    assert(FM_StockMenu_row(page, 1, &item) == 1 && item.caption == 742 && item.key == 81);
    assert(FM_StockMenu_rowByKey(page, 81, &row) == 1 && row == item.id);
    assert(FM_StockMenu_rowByKey(page, 82, &row) == 0 && FM_StockMenu_rowByKey(page, 81, 0) == -1);

    /* A setting's choices: caption from the label field, else the value
     * text; the value field apart as text or artwork; status by the
     * setting's own number. */
    assert(FM_StockMenu_row(tab, 1, &item) == 1);
    row = item.id;
    page = item.child;
    assert(FM_StockMenu_pageSetting(page, &setting) == 1 && setting == QUALITY);
    assert(FM_StockMenu_rowChoice(row, &key) == 1 && key == 1);
    quality_value = 0;
    assert(FM_StockMenu_rowChoice(row, &key) == 1 && key == 0);
    /* ISO (IMAGE QUALITY stands in): a key stock calls automatic shows the
     * AUTO profile of the camera's mode, which stock answers by the record
     * mode word; any other key is the key. */
    quality_value = 5;
    check_record_mode = 0x2c;
    assert(FM_StockMenu_rowChoice(row, &key) == 1 && key == 2);
    check_record_mode = 0x2d;
    assert(FM_StockMenu_rowChoice(row, &key) == 1 && key == 0);
    check_record_mode = 0;
    quality_value = 4;
    assert(FM_StockMenu_rowChoice(row, &key) == 1 && key == 4);
    quality_value = 0;
    /* Another setting's key 5 is its key. */
    film_value = 5;
    assert(FM_StockMenu_row(tab, 0, &again) == 1 && FM_StockMenu_rowChoice(again.id, &key) == 1 && key == 5);
    film_value = 1;
    assert(FM_StockMenu_row(page, 0, &item) == 1 && item.caption == 722 && item.key == 0 && !item.artwork);
    assert(item.kind == FM_STOCK_MENU_COMMAND && item.status == 0);
    assert(FM_StockMenu_rowValue(item.id, &text, &artwork) == 1 && text == 721 && !artwork);
    assert(FM_StockMenu_rowHelp(item.id, &text) == 1 && text == 723);
    assert(FM_StockMenu_row(page, 2, &item) == 1 && item.caption == 726 && item.status == 3 && !item.listed);
    assert(FM_StockMenu_rowHelp(item.id, &text) == 1 && text == 0);

    /* Artwork values, a dimmed choice, and a choice that stands for a page
     * of choices of its own. */
    assert(FM_StockMenu_row(tab, 0, &item) == 1);
    row = item.id;
    page = item.child;
    assert(FM_StockMenu_rowChoice(row, &key) == 1 && key == 1);
    assert(FM_StockMenu_row(page, 0, &item) == 1 && item.caption == 701 && item.artwork == (ART | 0x10));
    assert(FM_StockMenu_rowValue(item.id, &text, &artwork) == 1 && !text && artwork == (ART | 0x10));
    assert(FM_StockMenu_row(page, 1, &item) == 1 && item.status == 2 && item.listed);
    assert(FM_StockMenu_row(page, 2, &item) == 1 && !item.caption && !item.artwork && item.child);
    assert(item.kind == FM_STOCK_MENU_SETTING && item.setting == ACROS && item.key == 9);
    assert(FM_StockMenu_rowChoice(item.id, &key) == 1 && key == 2);
    assert(FM_StockMenu_row(item.child, 1, &again) == 1 && again.caption == 712 && again.artwork == (ART | 0x21));
    assert(FM_StockMenu_parent(item.child, &menu, &index) == 1 && menu == page && index == 2);
    /* A mod that hooks stock's row reader's call of the test (HIDE FILMS)
     * is answered as in stock's own lists: a setting's choices are read
     * through the reader. A list inside a list (ACROS), which the reader
     * does not reach, is asked of the test directly; a page's rows too. */
    {
        struct FM_StockMenuItem inner;
        const int calls = check_reader_calls;
        check_hook_setting = FILM;
        check_hook_key = 1;
        assert(FM_StockMenu_row(page, 0, &inner) == 1 && inner.status == 3 && !inner.listed);
        assert(check_reader_calls > calls);
        assert(FM_StockMenu_row(page, 1, &inner) == 1 && inner.status == 2 && inner.listed);
        check_hook_setting = ACROS;
        assert(FM_StockMenu_row(item.child, 0, &inner) == 1 && inner.status == 0 && inner.listed);
        check_hook_setting = PAGE_SETTING;
        check_hook_key = 40;
        assert(FM_StockMenu_row(tab, 0, &inner) == 1 && inner.status == 0 && inner.listed);
        check_hook_setting = check_hook_key = -1;
        assert(FM_StockMenu_row(page, 0, &inner) == 1 && inner.status == 0 && inner.listed);
    }

    /* Rows that open no page of choices have no choice in use. */
    assert(FM_StockMenu_row(tab, 2, &item) == 1 && FM_StockMenu_rowChoice(item.id, &key) == 0);
    assert(FM_StockMenu_row(tab, 4, &item) == 1 && FM_StockMenu_rowChoice(item.id, &key) == 0);
    assert(FM_StockMenu_rowChoice(row, 0) == -1 && FM_StockMenu_rowChoice(0, &key) == 0);

    /* The text stock composes itself, by the setting of the node a row
     * opens: the two tone settings through one routine that is handed the
     * setting, the two monochromatic ones through a routine each. */
    {
        const char *composed = "";
        FM_StockMenuPage film_page;
        assert(FM_StockMenu_row(tab, 2, &item) == 1 && FM_StockMenu_rowText(item.id, &composed) == 1);
        assert(!strcmp(composed, "H+1  S-2"));
        assert(FM_StockMenu_row(tab, 7, &item) == 1 && FM_StockMenu_rowText(item.id, &composed) == 1);
        assert(!strcmp(composed, "H 0  S 0"));
        tone_absent = 1;
        assert(FM_StockMenu_rowText(item.id, &composed) == 0 && !composed);
        tone_absent = 0;
        assert(FM_StockMenu_row(tab, 0, &item) == 1 && FM_StockMenu_rowText(item.id, &composed) == 1);
        assert(!strcmp(composed, "WC  0MG  0"));
        film_page = item.child;
        assert(FM_StockMenu_row(film_page, 2, &item) == 1 && FM_StockMenu_rowText(item.id, &composed) == 1);
        assert(!strcmp(composed, "WC +3MG -1"));
        /* Any other setting, a command and no row have none. */
        composed = "";
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && FM_StockMenu_rowText(item.id, &composed) == 0 && !composed);
        assert(FM_StockMenu_row(tab, 3, &item) == 1 && FM_StockMenu_rowText(item.id, &composed) == 0);
        assert(FM_StockMenu_rowText(0, &composed) == 0 && FM_StockMenu_rowText(item.id, 0) == -1);
    }

    /* Words of the body's own for a name stock writes with pictures: by the
     * text number of the row's name, else by its artwork; none for another
     * row, for words this part has not, and for no row. */
    {
        const char *found = "";
        FM_StockMenuPage film_page, acros_page;
        assert(FM_StockMenu_row(tab, 0, &item) == 1);
        film_page = item.child;
        assert(FM_StockMenu_row(film_page, 0, &item) == 1 && FM_StockMenu_rowWords(item.id, &found) == 1);
        assert(!strcmp(found, "PROVIA/STANDARD"));
        assert(FM_StockMenu_row(film_page, 1, &item) == 1 && item.caption == 703);
        assert(FM_StockMenu_rowWords(item.id, &found) == 0 && !found);
        assert(FM_StockMenu_row(film_page, 2, &item) == 1);
        acros_page = item.child;
        assert(FM_StockMenu_rowWords(item.id, &found) == 0 && !found);
        assert(FM_StockMenu_row(acros_page, 1, &item) == 1 && FM_StockMenu_rowWords(item.id, &found) == 1);
        assert(!strcmp(found, "ACROS"));
        assert(FM_StockMenu_row(acros_page, 0, &item) == 1 && FM_StockMenu_rowWords(item.id, &found) == 0);
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && FM_StockMenu_rowWords(item.id, &found) == 0);
        assert(FM_StockMenu_rowWords(0, &found) == 0 && !found && FM_StockMenu_rowWords(item.id, 0) == -1);
        /* A choice stock names by the address of a short string of its own:
         * that string, and none for a string too long, one with a character
         * that is not printable, an empty one, one that runs past stock's
         * strings, or an address outside them. */
        assert(FM_StockMenu_row(tab, 7, &item) == 1);
        acros_page = item.child;
        assert(FM_StockMenu_row(acros_page, 0, &item) == 1 && FM_StockMenu_rowWords(item.id, &found) == 1);
        assert(!strcmp(found, "+5"));
        {
            static const uintptr_t others[] = {3, 12, 14, 16, 21, 23};
            unsigned int at;
            for (at = 0; at < sizeof others / sizeof others[0]; ++at) {
                check_pointer_label((uintptr_t)check_strings + others[at]);
                assert(FM_StockMenu_rowWords(item.id, &found) == 0 && !found);
            }
            check_pointer_label((uintptr_t)check_strings - 8);
            assert(FM_StockMenu_rowWords(item.id, &found) == 0);
            check_pointer_label((uintptr_t)check_strings);
        }
    }

    /* Words for a picture that stands for letters; none for another
     * picture, for words this part has not, and a null argument. */
    {
        const char *found = "";
        assert(FM_StockMenu_pictureWords(0xf36f, &found) == 1 && !strcmp(found, "ACROS"));
        assert(FM_StockMenu_pictureWords(0xf36e, &found) == 0 && !found);
        assert(FM_StockMenu_pictureWords(0xf2e3, &found) == 0 && FM_StockMenu_pictureWords(0xf36f, 0) == -1);
    }

    /* Ids that name nothing. */
    assert(FM_StockMenu_find(0, &item) == 0 && FM_StockMenu_find(tab << 16, &item) == 0);
    assert(FM_StockMenu_find(tab << 16 | 10, &item) == 0 && FM_StockMenu_find(999u << 16 | 1, &item) == 0);
    assert(FM_StockMenu_find(row, 0) == -1);
    assert(FM_StockMenu_rowPage(tab << 16 | 10, &page, &index) == 0 && FM_StockMenu_rowPage(row, 0, &index) == -1);
    assert(FM_StockMenu_rowValue(0, &text, &artwork) == 0 && FM_StockMenu_rowValue(row, 0, &artwork) == -1);
    assert(FM_StockMenu_rowHelp(0, &text) == 0 && FM_StockMenu_rowHelp(row, 0) == -1);
    assert(FM_StockMenu_pageSetting(999, &setting) == 0 && FM_StockMenu_pageSetting(tab, 0) == -1);
    assert(FM_StockMenu_parent(999, &page, &index) == 0 && FM_StockMenu_parent(tab, 0, &index) == -1);
    assert(FM_StockMenu_place(FM_STOCK_MENU_PLACE_ISO, &row) == 0 && row == 0);

    /* No Q or function-button layout is read here. */
    assert(FM_StockMenu_qCount() == 0 && FM_StockMenu_fnCount() == 0);
    assert(FM_StockMenu_qSetting(0, &setting) == 0 && FM_StockMenu_fnSetting(0, &setting) == 0);
    assert(FM_StockMenu_qKey(0, &key) == 0 && FM_StockMenu_qChoiceCount(0, &count) == 0);
    assert(FM_StockMenu_qChoiceKey(0, 0, &key) == 0 && FM_StockMenu_qChoiceAllowed(0, 0, &key) == 0);
    assert(FM_StockMenu_qTileRecord(0, 0, &text) == 0 && FM_StockMenu_qRecord(0, 0, 0, &text) == 0);

    /* With a mod's copy of the menu in the registry, the tab that is still
     * stock's is a tab as before: a page, never left out, named by its
     * rows, with the menu as its parent. */
    /* The camera's mode: stock's record mode word, the movie menu at the
     * movie value only. */
    {
        enum FM_StockMenuRoot mode = FM_STOCK_MENU_PLAYBACK;
        check_record_mode = 0x2c;
        assert(FM_StockMenu_modeRoot(&mode) == 1 && mode == FM_STOCK_MENU_SHOOTING);
        check_record_mode = 0x2d;
        assert(FM_StockMenu_modeRoot(&mode) == 1 && mode == FM_STOCK_MENU_MOVIE);
        check_record_mode = 0x2e;
        assert(FM_StockMenu_modeRoot(&mode) == 1 && mode == FM_STOCK_MENU_SHOOTING);
        assert(FM_StockMenu_modeRoot(0) == -1);
        check_record_mode = 0;
    }

    /* Stock's tabs by their row's key; the rows stock shows on a screen of
     * a page and the title it writes above it. */
    {
        enum FM_StockMenuTab which = FM_STOCK_MENU_TABS;
        FM_StockMenuPage still_menu = 0;
        assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &still_menu) == 1);
        assert(FM_StockMenu_row(still_menu, 0, &item) == 1 && FM_StockMenu_tab(item.id, &which) == 1);
        assert(which == FM_STOCK_MENU_TAB_IMAGE_QUALITY);
        assert(FM_StockMenu_row(still_menu, 1, &item) == 1 && FM_StockMenu_tab(item.id, &which) == 1);
        assert(which == FM_STOCK_MENU_TAB_SETUP);
        assert(FM_StockMenu_row(play, 0, &item) == 1 && FM_StockMenu_tab(item.id, &which) == 1);
        assert(which == FM_STOCK_MENU_TAB_PLAYBACK);
        /* A row that is no tab, though its key were a tab's. */
        assert(FM_StockMenu_row(tab, 0, &item) == 1 && FM_StockMenu_tab(item.id, &which) == 0);
        assert(which == FM_STOCK_MENU_TAB_NONE);
        assert(FM_StockMenu_tab(0, &which) == 0 && FM_StockMenu_tab(item.id, 0) == -1);
        /* A tab whose key the body does not name. */
        check_movie_menu = 1;
        assert(FM_StockMenu_root(FM_STOCK_MENU_MOVIE, &page) == 1);
        assert(FM_StockMenu_row(page, 0, &item) == 1 && FM_StockMenu_tab(item.id, &which) == 0);
        check_movie_menu = 0;

        assert(FM_StockMenu_pageRows(tab, &count) == 1 && count == 8);
        assert(FM_StockMenu_pageRows(still_menu, &count) == 0 && count == 0);
        assert(FM_StockMenu_pageRows(0, &count) == 0 && FM_StockMenu_pageRows(tab, 0) == -1);
        assert(FM_StockMenu_pageTitle(tab, &text) == 1 && text == 0x34e);
        assert(FM_StockMenu_row(tab, 4, &item) == 1 && FM_StockMenu_pageTitle(item.child, &text) == 1 && text == 740);
        assert(FM_StockMenu_pageTitle(999, &text) == 0 && text == 0 && FM_StockMenu_pageTitle(tab, 0) == -1);
    }

    /* Stock's menu opened at a row: stock's remembered position, written by
     * stock's own store, and put back. */
    {
        struct FM_StockMenuMark before, now;
        FM_StockMenuRow at = 9, choice;
        FM_StockMenuPage shooting = 0, setup = 0, network = 0, movie_menu = 0, a = 0, b = 0;
        const int old[7] = {0x122, 0x130, 0x124, 0x232, 0xa7, 0x157, 0x248};
        int stores = 0;
        assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &shooting) == 1);
        memcpy(check_positions, old, sizeof old);
        check_stores = 0;
        assert(FM_StockMenu_mark(&now) == 1 && now.count == 7 && now.words[0] == 0x122 && now.words[6] == 0x248);
        assert(FM_StockMenu_mark(0) == -1 && !check_stores);

        /* A row of a tab of the still menu: the tab's key and the row's. */
        assert(FM_StockMenu_row(tab, 0, &item) == 1 && FM_StockMenu_aimRow(item.id, &at) == 1 && at == item.id);
        assert(FM_StockMenu_aim(item.id, &before) == 1 && before.count == 7 && !memcmp(before.words, old, sizeof old));
        assert(check_positions[0] == 287 && check_positions[1] == 40 && check_stores == 2);
        assert(check_positions[2] == 0x124 && check_positions[4] == 0xa7 && check_positions[6] == 0x248);
        /* Again: nothing differs, nothing is stored. */
        assert(FM_StockMenu_aim(item.id, 0) == 1 && check_stores == 2);
        /* Put back, only what differs. */
        assert(FM_StockMenu_restoreMark(&before) == 1 && !memcmp(check_positions, old, sizeof old) && check_stores == 4);
        assert(FM_StockMenu_restoreMark(&before) == 1 && check_stores == 4);
        now = before;
        now.count = 6;
        assert(FM_StockMenu_restoreMark(&now) == 0 && FM_StockMenu_restoreMark(0) == -1 && check_stores == 4);

        /* The position as it is now: stock's save routine first copies its
         * table into the settings, and what it stored is what was before. */
        check_table[0] = 0x120, check_table[1] = 0x4d, check_table[2] = 0x125, check_table[6] = 0x24b;
        stores = check_stores;
        assert(FM_StockMenu_aim(item.id, &before) == 1 && check_saves == 3 && check_saved_movie == 0);
        assert(before.words[0] == 0x120 && before.words[1] == 0x4d && before.words[2] == 0x124);
        assert(before.words[6] == 0x24b && check_positions[0] == 287 && check_positions[1] == 40);
        assert(FM_StockMenu_restoreMark(&before) == 1 && check_positions[0] == 0x120 && check_positions[1] == 0x4d);
        memset(check_table, 0, sizeof check_table);
        memcpy(check_positions, old, sizeof old);
        stores = check_stores;
        assert(FM_StockMenu_aim(item.id, &before) == 1 && !memcmp(before.words, old, sizeof old));
        assert(FM_StockMenu_restoreMark(&before) == 1 && !memcmp(check_positions, old, sizeof old));
        assert(check_stores == stores + 4);
        stores = check_stores;

        /* Not at rest: nothing written, nothing put back. */
        check_screen = 3;
        assert(FM_StockMenu_aim(item.id, &before) == FM_STOCK_MENU_AIM_BUSY && check_stores == stores);
        assert(before.count == 0);
        assert(FM_StockMenu_restoreMark(&before) == 0);
        assert(FM_StockMenu_mark(&before) == 1 && FM_StockMenu_restoreMark(&before) == FM_STOCK_MENU_AIM_BUSY);
        check_screen = 9;
        assert(check_stores == stores);

        /* A row stock dims, a hidden choice, a tab, a page's own id: none. */
        assert(FM_StockMenu_row(tab, 4, &item) == 1 && item.status == 2);
        assert(FM_StockMenu_aimRow(item.id, &at) == 0 && at == 0 && FM_StockMenu_aim(item.id, 0) == 0);
        assert(FM_StockMenu_row(shooting, 0, &item) == 1 && FM_StockMenu_aimRow(item.id, &at) == 0);
        assert(FM_StockMenu_aim(item.id, &before) == 0 && before.count == 0);
        assert(FM_StockMenu_aimRow(tab << 16, &at) == 0 && FM_StockMenu_aimRow(0, &at) == 0);
        assert(FM_StockMenu_aimRow(item.id, 0) == -1 && check_stores == stores);
        /* A choice of a setting of the tab: the setting's row; its own row
         * is no place for the cursor. */
        assert(FM_StockMenu_row(tab, 0, &item) == 1 && FM_StockMenu_row(item.child, 1, &again) == 1);
        choice = again.id;
        assert(FM_StockMenu_aimRow(choice, &at) == 1 && at == item.id && FM_StockMenu_aim(choice, 0) == 0);
        /* A choice inside a choice's list: the same row, two pages up. */
        assert(FM_StockMenu_row(item.child, 2, &again) == 1 && FM_StockMenu_row(again.child, 0, &again) == 1);
        assert(FM_StockMenu_aimRow(again.id, &at) == 1 && at == item.id);
        /* A row of a page opened by a dimmed row first: none. */
        assert(FM_StockMenu_row(tab, 4, &item) == 1 && FM_StockMenu_row(item.child, 0, &again) == 1);
        assert(FM_StockMenu_aimRow(again.id, &at) == 0 && check_stores == stores);
        /* A playback menu's row. */
        assert(FM_StockMenu_row(play, 0, &item) == 1 && FM_StockMenu_row(item.child, 0, &again) == 1);
        assert(FM_StockMenu_aimRow(again.id, &at) == 0 && FM_StockMenu_aim(again.id, 0) == 0);

        /* SET UP: its rows open pages, and stock's menu opens inside one.
         * A row of a page stock's map knows: SET UP's key, the page's row
         * and the row on the page; SET UP's own row: none. */
        check_more_pages(1);
        assert(FM_StockMenu_row(shooting, 1, &item) == 1 && (setup = item.child));
        assert(FM_StockMenu_row(setup, 0, &item) == 1 && (a = item.child));
        assert(FM_StockMenu_aimRow(item.id, &at) == 0 && FM_StockMenu_aim(item.id, 0) == 0);
        stores = check_stores;
        assert(FM_StockMenu_row(a, 1, &item) == 1 && FM_StockMenu_aimRow(item.id, &at) == 1 && at == item.id);
        assert(FM_StockMenu_aim(item.id, &before) == 1 && check_stores == stores + 3);
        assert(check_positions[0] == 300 && check_positions[4] == 61 && check_positions[5] == 91);
        assert(check_positions[1] == 0x130 && check_last_store == 0xcef);
        assert(FM_StockMenu_restoreMark(&before) == 1 && !memcmp(check_positions, old, sizeof old));
        /* One the map does not know: neither the page nor its rows. */
        assert(FM_StockMenu_row(setup, 1, &item) == 1 && (b = item.child));
        assert(FM_StockMenu_aimRow(item.id, &at) == 0 && FM_StockMenu_aim(item.id, 0) == 0);
        assert(FM_StockMenu_row(b, 0, &item) == 1 && FM_StockMenu_aimRow(item.id, &at) == 0);
        stores = check_stores;

        /* While the camera records movies: a row of the still menu's tab is
         * not the mode's menu; SET UP's go to the movie menu's tab word;
         * NETWORK/USB SETTING's row is its own word. */
        check_movie_menu = 1;
        check_record_mode = 0x2d;
        assert(FM_StockMenu_row(tab, 0, &item) == 1 && FM_StockMenu_aimRow(item.id, &at) == 0);
        assert(FM_StockMenu_aim(item.id, 0) == 0 && check_stores == stores);
        assert(FM_StockMenu_row(a, 0, &item) == 1 && FM_StockMenu_aim(item.id, &before) == 1);
        assert(check_saved_movie == 1);
        assert(check_positions[2] == 300 && check_positions[0] == 0x122 && check_positions[4] == 61);
        assert(check_positions[5] == 90);
        assert(FM_StockMenu_root(FM_STOCK_MENU_MOVIE, &movie_menu) == 1);
        assert(FM_StockMenu_row(movie_menu, 1, &item) == 1 && (network = item.child));
        assert(FM_StockMenu_row(network, 1, &item) == 1 && FM_StockMenu_aim(item.id, 0) == 1);
        assert(check_positions[2] == 301 && check_positions[6] == 96 && check_positions[3] == 0x232);
        /* A tab the body does not name. */
        assert(FM_StockMenu_row(movie_menu, 0, &item) == 1 && FM_StockMenu_row(item.child, 0, &item) == 1);
        assert(FM_StockMenu_aimRow(item.id, &at) == 0);
        assert(FM_StockMenu_restoreMark(&before) == 1 && !memcmp(check_positions, old, sizeof old));
        /* The same NETWORK/USB row while the camera takes stills: the still
         * menu's tab word. */
        check_record_mode = 0;
        assert(FM_StockMenu_row(network, 0, &item) == 1 && FM_StockMenu_aim(item.id, 0) == 1);
        assert(check_positions[0] == 301 && check_positions[6] == 95 && check_positions[2] == 0x124);
        assert(FM_StockMenu_restoreMark(&before) == 1 && !memcmp(check_positions, old, sizeof old));
        check_movie_menu = 0;
        /* GRAIN EFFECT's row: stock's OFF while the roughness is off, else
         * the artwork for roughness and size; none for a page without both
         * settings or a roughness stock does not draw. */
        {
            FM_StockResource summary = 1, picture = 1;
            assert(FM_StockMenu_row(setup, 0, &item) == 1);
            assert(FM_StockMenu_rowSummary(item.id, &summary, &picture) == 0 && !summary && !picture);
            check_grain_page(1);
            assert(FM_StockMenu_rowSummary(item.id, &summary, &picture) == 1 && summary == 0x338 && !picture);
            check_grain_roughness = 1;
            check_grain_size = 0;
            assert(FM_StockMenu_rowSummary(item.id, &summary, &picture) == 1 && !summary &&
                   picture == 0xff000213u);
            check_grain_roughness = 0;
            check_grain_size = 1;
            assert(FM_StockMenu_rowSummary(item.id, &summary, &picture) == 1 && picture == 0xff000212u);
            check_grain_roughness = 5;
            assert(FM_StockMenu_rowSummary(item.id, &summary, &picture) == 0 && !summary && !picture);
            assert(FM_StockMenu_row(setup, 1, &item) == 1 &&
                   FM_StockMenu_rowSummary(item.id, &summary, &picture) == 0);
            assert(FM_StockMenu_rowSummary(item.id, 0, &picture) == -1);
            check_grain_roughness = 2;
            check_grain_size = 0;
            check_grain_page(0);
        }
        check_more_pages(0);
    }

    /* Statuses are asked of stock at every read until they are kept; kept,
     * one answer serves until the next period, and a write of the catalog's
     * own ends the period. */
    {
        FM_StockMenuPage tab;
        uint32_t asked;
        assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &menu) == 1);
        assert(FM_StockMenu_row(menu, 0, &item) == 1);
        tab = item.child;
        quality_row = 1;
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 1);
        quality_row = 2;
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 2);
        assert(FM_StockMenu_statusCounts.asked == 0 && FM_StockMenu_statusCounts.kept == 0);
        FM_StockMenu_statusNext();
        assert(FM_StockMenu_statusCounts.periods == 0);
        FM_StockMenu_statusKeep();
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 2);
        asked = FM_StockMenu_statusCounts.asked;
        assert(asked);
        quality_row = 1;
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 2);
        assert(FM_StockMenu_statusCounts.asked == asked && FM_StockMenu_statusCounts.kept);
        /* Other rows have their own answers. */
        assert(FM_StockMenu_row(tab, 4, &item) == 1 && item.status == 2);
        assert(FM_StockMenu_row(tab, 6, &item) == 1 && item.status == 3 && !item.listed);
        assert(FM_StockMenu_row(tab, 6, &item) == 1 && item.status == 3 && !item.listed);
        FM_StockMenu_statusNext();
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 1);
        assert(FM_StockMenu_statusCounts.asked > asked);
        /* The numbers of the periods begin again without an old answer. */
        quality_row = 2;
        for (index = 0; index < 70000; ++index) FM_StockMenu_statusNext();
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 2);
        quality_row = 1;
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 2);
        {
            FM_StockMenuRow at = 0;
            assert(FM_StockMenu_row(tab, 0, &again) == 1 && FM_StockMenu_aimRow(again.id, &at) == 1);
            assert(FM_StockMenu_aim(at, 0) == 1);
        }
        assert(FM_StockMenu_row(tab, 1, &item) == 1 && item.status == 1);
    }

    check_copy();
    assert(FM_StockMenu_root(FM_STOCK_MENU_SHOOTING, &menu) == 1 && menu != 1);
    assert(FM_StockMenu_rowCount(menu, &count) == 1 && count == 2);
    assert(FM_StockMenu_row(menu, 0, &item) == 1 && item.kind == FM_STOCK_MENU_PAGE && item.caption == 0x34e);
    assert(FM_StockMenu_parent(item.child, &page, &index) == 1 && page == menu && index == 0);
    assert(FM_StockMenu_row(menu, 1, &item) == 1 && item.kind == FM_STOCK_MENU_PAGE && item.caption == 0x351);
    assert(item.status == 0 && item.listed && item.child);
    assert(FM_StockMenu_parent(item.child, &page, &index) == 1 && page == menu && index == 1);
    /* Below a mod's copy of the menu its tabs are still stock's. */
    {
        enum FM_StockMenuTab which = FM_STOCK_MENU_TABS;
        assert(FM_StockMenu_row(menu, 0, &item) == 1 && FM_StockMenu_tab(item.id, &which) == 1);
        assert(which == FM_STOCK_MENU_TAB_IMAGE_QUALITY);
    }
    /* A row of a tab that is a copy is of the still menu as stock's is. */
    {
        FM_StockMenuRow at = 0;
        assert(FM_StockMenu_row(menu, 0, &item) == 1 && FM_StockMenu_row(item.child, 0, &item) == 1);
        assert(FM_StockMenu_aimRow(item.id, &at) == 1 && at == item.id && FM_StockMenu_aim(item.id, 0) == 1);
        assert(check_positions[0] == 287 && check_positions[1] == 40);
    }
    return 0;
}
