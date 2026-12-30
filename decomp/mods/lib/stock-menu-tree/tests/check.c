/* Stock's catalog as a menu tree and as actions, over the X-Processor 5
 * catalog and its stand-in for stock's menu nodes (lib/stock-menu/xp5/tests)
 * and texts of the check's own. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fm_menu_events.h"
#include "fm_stock_menu_aim.h"
#include "fm_stock_menu_pages.h"
#include "fm_stock_menu_tree.h"
#include "tree.h"
#include "fm_stock_resources.h"
#include "fm_stock_settings_native.h"
#include "stock.h"

#define ROOT FM_Id_make(FM_ID_STOCK_MENU_LAST, 0)
#define GLYPH "\xef\x8b\xa3"   /* U+F2E3, a picture of stock's font */

static const struct FM_ActionProvider *actions_registered;
static FM_ActionId actions_first, actions_last;
static unsigned int texts_read;


/* The change call as the body's stock settings part answers it, and the
 * menu's revision, answered and counted by the check. */
static int native_answer = FM_STOCK_SETTINGS_NATIVE_ACCEPTED, native_outcome = FM_STOCK_SETTINGS_NATIVE_PENDING;
static unsigned int native_calls, native_setting, native_key, native_tokens, native_revision, native_asked;
static unsigned int not_plain;
static unsigned int emitted, advanced;

int FM_StockSettingsNative_changes(unsigned int setting) { return setting && setting != not_plain; }

int FM_StockSettingsNative_apply(unsigned int setting, unsigned int key, unsigned int *token)
{
    ++native_calls;
    native_setting = setting;
    native_key = key;
    *token = native_answer == FM_STOCK_SETTINGS_NATIVE_ACCEPTED ? ++native_tokens + 40 : 0;
    return native_answer;
}

int FM_StockSettingsNative_outcome(unsigned int token)
{
    ++native_asked;
    return token == native_tokens + 40 ? native_outcome : FM_STOCK_SETTINGS_NATIVE_UNKNOWN;
}

unsigned int FM_StockSettingsNative_revision(void) { return native_revision; }
void FM_MenuChanged_emit(void) { ++emitted; }
void FM_Menu_advanceRevision(void) { ++advanced; }

enum FM_Result FM_Action_registerProvider(const struct FM_ActionProvider *provider, uint16_t first, uint16_t last)
{
    actions_registered = provider;
    actions_first = first;
    actions_last = last;
    return FM_Result_DONE;
}

/* Text n reads "Tn", but for: a tab's title with pictures and a run of
 * spaces, a text longer than a label, a number that is no text, a text that
 * is one picture, and one with a character past the private use area. */
int FM_StockResources_text(FM_StockResource handle, char *utf8, unsigned int capacity, unsigned int *bytes)
{
    char text[128];
    ++texts_read;
    if (handle == 506 || handle == 703) return 0;
    if (handle == 0x34e) strcpy(text, GLYPH "IMAGE  QUALITY" "\xee\x84\x80" "SETTING ");
    else if (handle == 504) memset(text, 'A', 60), text[60] = 0;
    else if (handle == 508 || handle == 726) strcpy(text, GLYPH);
    else if (handle == 724) strcpy(text, GLYPH " ");
    else if (handle == 507) strcpy(text, " \xef\xbc\xa1" "B");
    else if (handle == 777) strcpy(text, "WITH" "\xef\x8d\xaf" "ONLY " GLYPH "\xef\x8d\xaf");
    else snprintf(text, sizeof text, "T%u", handle);
    if (strlen(text) >= capacity) return -1;
    strcpy(utf8, text);
    *bytes = (unsigned int)strlen(text);
    return 1;
}

static const struct FM_ActionProvider *actions;

static struct FM_MenuNode node(FM_MenuId id)
{
    struct FM_MenuNode out;
    memset(&out, 0x5a, sizeof out);
    assert(FM_StockMenuTree_getNode(id, &out) == FM_Result_DONE && out.id == id);
    return out;
}

static FM_MenuId child(FM_MenuId parent, int index)
{
    FM_MenuId id = FM_StockMenuTree_getChildId(parent, index);
    assert(id == FM_MENU_NONE || FM_StockMenuTree_getParentId(id) == parent);
    return id;
}

static struct FM_ActionOption option(FM_ActionId id, int index)
{
    struct FM_ActionOption out;
    memset(&out, 0x5a, sizeof out);
    assert(actions->getOption(0, id, index, &out) == FM_Result_DONE);
    return out;
}

int main(void)
{
    struct FM_MenuNode read, other;
    struct FM_Action action;
    struct FM_ActionOption choice;
    FM_MenuId still, playback, tab, row, page;
    unsigned int before;

    check_stock();
    FM_StockMenuTree_boot();
    /* Where the check changes a setting behind the tree it says so
     * (FM_StockMenuTree_forget), as a state of the body does on the camera:
     * the tree keeps what stock answered until then. */
    actions = FM_StockMenuTree_actions();
    assert(actions_registered == actions);
    assert(actions_first == FM_ID_STOCK_MENU_FIRST && actions_last == FM_ID_STOCK_MENU_LAST);

    /* The root lists the menus the body has. */
    assert(FM_StockMenuTree_getRootId() == ROOT && FM_StockMenuTree_getParentId(ROOT) == FM_MENU_NONE);
    read = node(ROOT);
    assert(read.kind == FM_MenuKind_PAGE && read.child_count == 2);
    still = child(ROOT, 0);
    playback = child(ROOT, 1);
    assert(still != FM_MENU_NONE && playback != FM_MENU_NONE && still != playback);
    assert(child(ROOT, 2) == FM_MENU_NONE && child(ROOT, -1) == FM_MENU_NONE);
    assert(FM_Id_number(still) == FM_ID_STOCK_MENU_FIRST && !FM_Id_item(still));
    read = node(still);
    assert(read.kind == FM_MenuKind_PAGE && read.child_count == 2 && !read.label.utf8[0] && !read.label.resource);
    assert(read.action == FM_ACTION_NONE && read.target == FM_MENU_NONE && read.status == FM_MenuStatus_ENABLED);

    /* A tab: stock's title without the pictures of stock's font, the first
     * of them its icon, runs of spaces as one. */
    tab = child(still, 0);
    read = node(tab);
    assert(read.kind == FM_MenuKind_PAGE && read.child_count == 9 && !FM_Id_item(tab));
    assert(!strcmp(read.label.utf8, "IMAGE QUALITY SETTING") && read.label.resource == 0x34e);
    assert(read.icon.kind == FM_IconKind_GLYPH && read.icon.value == 0xf2e3);
    assert(child(still, 2) == FM_MENU_NONE && child(tab, 9) == FM_MENU_NONE);
    read = node(child(playback, 0));
    assert(!strcmp(read.label.utf8, "T851") && read.icon.kind == FM_IconKind_NONE);

    /* A setting whose value is an artwork; the choice in use decides it, and
     * its name is the value in words: here the body's own words for a name
     * stock writes with pictures (the stand-in's words for text 701). */
    row = child(tab, 0);
    assert(FM_Id_number(row) == FM_Id_number(tab) && FM_Id_item(row) == 1);
    read = node(row);
    assert(read.kind == FM_MenuKind_VALUE && read.action == row && !strcmp(read.label.utf8, "T501"));
    assert(!strcmp(read.value.utf8, "PROVIA/STANDARD") && read.value.resource == 0 && !read.opens);
    assert(read.value_icon.kind == FM_IconKind_ARTWORK && read.value_icon.value == (ART | 0x10));
    /* A choice that stands for choices of its own shows the inner choice:
     * the words for its artwork. */
    film_value = 9; FM_StockMenuTree_forget();
    read = node(row);
    assert(!strcmp(read.value.utf8, "ACROS") && read.value_icon.value == (ART | 0x21));
    /* A choice without any name keeps stock's picture. */
    film_value = 2; FM_StockMenuTree_forget();
    read = node(row);
    assert(read.value_icon.kind == FM_IconKind_ARTWORK && read.value_icon.value == (ART | 0x11));
    assert(read.value.resource == FM_TEXT_EMPTY && !read.value.utf8[0]);
    /* A key no choice has: no value is known. */
    film_value = 77; FM_StockMenuTree_forget();
    read = node(row);
    assert(read.value_icon.kind == FM_IconKind_NONE && read.value.resource == FM_TEXT_EMPTY && !read.value.utf8[0]);
    film_value = 1; FM_StockMenuTree_forget();

    /* The action of that row: its choices, the inner ones in the place of
     * the choice that stands for them. */
    memset(&action, 0x5a, sizeof action);
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.kind == FM_ActionKind_CHOICE);
    assert(action.count == 5 && action.current == 1 && action.enabled && !strcmp(action.label.utf8, "T501"));
    choice = option(row, 0);
    assert(choice.key == 1 && choice.allowed && !strcmp(choice.caption.utf8, "PROVIA/STANDARD") && !choice.caption.resource);
    assert(choice.artwork.kind == FM_IconKind_ARTWORK && choice.artwork.value == (ART | 0x10));
    assert(choice.description.resource == 702 && !strcmp(choice.description.utf8, "T702"));
    choice = option(row, 1);
    assert(choice.key == 2 && !choice.allowed && !choice.description.resource && !choice.description.utf8);
    choice = option(row, 2);
    assert(choice.key == FM_STOCK_MENU_TREE_NESTED_KEY(9, 1) && choice.allowed && !strcmp(choice.caption.utf8, "T711"));
    choice = option(row, 3);
    assert(choice.key == FM_STOCK_MENU_TREE_NESTED_KEY(9, 2) && choice.artwork.value == (ART | 0x21));
    assert(!strcmp(choice.caption.utf8, "ACROS"));
    assert(option(row, 4).key == FM_STOCK_MENU_TREE_NESTED_KEY(9, 23));
    assert(actions->getOption(0, row, 5, &choice) == FM_Result_REJECTED);
    assert(actions->getOption(0, row, -1, &choice) == FM_Result_REJECTED);
    film_value = 9; FM_StockMenuTree_forget();
    acros_value = 1; FM_StockMenuTree_forget();
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.current == FM_STOCK_MENU_TREE_NESTED_KEY(9, 1));
    /* Stock answers the inner choice's own key for the setting while it is
     * in use: the inner choice's option, and the row's value is its own. */
    film_value = 23; FM_StockMenuTree_forget();
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.current == FM_STOCK_MENU_TREE_NESTED_KEY(9, 23));
    read = node(row);
    assert(!strcmp(read.value.utf8, "T713") && read.value_icon.value == (ART | 0x22));
    film_value = 77; FM_StockMenuTree_forget();
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.current == FM_ACTION_NONE);
    film_value = 1; FM_StockMenuTree_forget();

    /* A setting whose value is a text; a choice stock leaves out is no option. */
    row = child(tab, 1);
    quality_value = 0; FM_StockMenuTree_forget();
    read = node(row);
    assert(read.kind == FM_MenuKind_VALUE && !strcmp(read.value.utf8, "T721") && read.value.resource == 721);
    assert(read.value_icon.kind == FM_IconKind_NONE);
    /* A value that is a picture of stock's font only: the choice's own name
     * in its place (IS MODE). */
    quality_value = 1; FM_StockMenuTree_forget();
    read = node(row);
    assert(!strcmp(read.value.utf8, "T725") && read.value.resource == 0 && read.status == FM_MenuStatus_ENABLED);
    assert(read.value_icon.kind == FM_IconKind_GLYPH && read.value_icon.value == 0xf2e3);
    /* A value that is one picture of stock's font, of a choice without a
     * name, is the value's icon. */
    quality_value = 2; FM_StockMenuTree_forget();
    read = node(row);
    assert(!read.value.utf8[0] && read.value.resource == FM_TEXT_EMPTY);
    assert(read.value_icon.kind == FM_IconKind_GLYPH && read.value_icon.value == 0xf2e3);
    quality_value = 0; FM_StockMenuTree_forget();
    /* A choice with a name is an option itself, whatever it opens. */
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.count == 2 && action.current == 0);
    choice = option(row, 1);
    assert(choice.key == 1 && !strcmp(choice.caption.utf8, "T725") && choice.artwork.kind == FM_IconKind_NONE);
    assert(actions->getOption(0, row, 2, &choice) == FM_Result_REJECTED);

    /* A screen stock draws itself: a value that opens, without options. */
    row = child(tab, 2);
    read = node(row);
    assert(read.kind == FM_MenuKind_VALUE && read.opens && read.action == row && !read.value.resource);
    /* Its value is the text stock composes itself, as stock spaces it. */
    assert(!strcmp(read.value.utf8, "H+1  S-2"));
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.kind == FM_ActionKind_CHOICE);
    assert(action.count == 0 && action.current == FM_ACTION_NONE);
    assert(actions->getOption(0, row, 0, &choice) == FM_Result_REJECTED);

    /* A command, and a label longer than a label holds: cut, with its end. */
    row = child(tab, 3);
    read = node(row);
    assert(read.kind == FM_MenuKind_COMMAND && read.action == row && strlen(read.label.utf8) == 47);
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.kind == FM_ActionKind_COMMAND && !action.count);

    /* A page sits at the first row that opens it; stock dims it here. The
     * second row is a link to it. */
    page = child(tab, 4);
    assert(!FM_Id_item(page) && page != tab);
    read = node(page);
    assert(read.kind == FM_MenuKind_PAGE && read.child_count == 2 && read.status == FM_MenuStatus_DISABLED);
    assert(!strcmp(read.label.utf8, "T505"));
    assert(FM_StockMenuTree_getNode(FM_Id_make(FM_Id_number(tab), 5), &other) == FM_Result_REJECTED);
    assert(FM_StockMenuTree_getParentId(FM_Id_make(FM_Id_number(tab), 5)) == FM_MENU_NONE);
    row = child(tab, 5);
    read = node(row);
    assert(FM_Id_item(row) == 6 && read.kind == FM_MenuKind_LINK && read.target == page && read.action == FM_ACTION_NONE);
    assert(actions->get(0, row, &action) == FM_Result_REJECTED && actions->get(0, page, &action) == FM_Result_REJECTED);
    assert(!actions->isEnabled(0, row) && actions->preview(0, row, FM_ACTION_NONE) == FM_Result_REJECTED);
    read = node(child(page, 1));
    assert(read.kind == FM_MenuKind_COMMAND && !strcmp(read.label.utf8, "T742"));

    /* A row stock leaves out; a number that is no text leaves the label empty. */
    row = child(tab, 6);
    read = node(row);
    assert(read.status == FM_MenuStatus_HIDDEN && !read.label.utf8[0] && !read.label.resource);
    assert(!actions->isEnabled(0, row) && actions->isEnabled(0, child(tab, 1)));
    /* A value that is neither text nor artwork reads empty; characters past
     * the private use area stay, and a space before the text does not. */
    read = node(child(tab, 7));
    assert(read.kind == FM_MenuKind_VALUE && read.value.resource == FM_TEXT_EMPTY && !read.value.utf8[0]);
    assert(!strcmp(read.label.utf8, "\xef\xbc\xa1" "B") && read.icon.kind == FM_IconKind_NONE);
    /* Its choice is named by the address of stock's own string, as a
     * slider's are: that string is the option's caption. */
    choice = option(child(tab, 7), 0);
    assert(!strcmp(choice.caption.utf8, "+5") && !choice.caption.resource);
    /* A label that is one picture: the icon alone. */
    read = node(child(tab, 8));
    assert(!read.label.utf8[0] && read.icon.kind == FM_IconKind_GLYPH && read.icon.value == 0xf2e3);

    /* A preview moves nothing: only its end is taken. */
    row = child(tab, 1);
    assert(actions->preview(0, row, FM_ACTION_NONE) == FM_Result_DONE);
    assert(actions->preview(0, row, 1) == FM_Result_REJECTED && quality_value == 0);

    /* Changes. A choice is handed to stock by the list's setting and the
     * choice's key; accepted with stock's token, the rows read again, and
     * the row reads busy while stock works on it. */
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.enabled && !action.busy && action.current == 0);
    assert(option(row, 0).allowed && option(row, 1).allowed);
    assert(actions->apply(0, row, 1) == FM_Result_DONE);
    assert(native_calls == 1 && native_setting == QUALITY && native_key == 1 && emitted == 1);
    assert(FM_StockMenuTree_state.applied == 1);
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.busy);
    /* Stock's setter stored the value with the step. */
    quality_value = 1; FM_StockMenuTree_forget();
    /* Stock busy: rejected, nothing else. */
    native_answer = FM_STOCK_SETTINGS_NATIVE_BUSY;
    assert(actions->apply(0, row, 0) == FM_Result_REJECTED && native_calls == 2 && native_key == 0);
    assert(FM_StockMenuTree_state.apply_busy == 1 && FM_StockMenuTree_state.applied == 1 && emitted == 1);
    /* The outcome is asked at stock's own messages: nothing is published
     * while stock works, once when it decided. */
    FM_StockMenuTree_serve(0);
    assert(emitted == 1 && !FM_StockMenuTree_state.committed && !FM_StockMenuTree_state.decided);
    native_outcome = FM_STOCK_SETTINGS_NATIVE_COMMITTED;
    native_revision = 1;
    FM_StockMenuTree_serve(0);
    assert(emitted == 2 && FM_StockMenuTree_state.committed == 1 && FM_StockMenuTree_state.decided == 1);
    assert(actions->get(0, row, &action) == FM_Result_DONE && !action.busy && action.current == 1);
    FM_StockMenuTree_serve(0);
    assert(emitted == 2 && FM_StockMenuTree_state.decided == 1);
    /* The choice stock already shows: taken, nothing handed to stock. */
    native_answer = FM_STOCK_SETTINGS_NATIVE_ACCEPTED;
    assert(actions->apply(0, row, 1) == FM_Result_DONE && native_calls == 2);
    /* Refused by stock: rejected. */
    native_answer = FM_STOCK_SETTINGS_NATIVE_REFUSED;
    assert(actions->apply(0, row, 0) == FM_Result_REJECTED && native_calls == 3);
    assert(FM_StockMenuTree_state.apply_refused == 1);
    native_answer = FM_STOCK_SETTINGS_NATIVE_ACCEPTED;
    /* A failed change is counted when decided, and the rows read again. */
    native_outcome = FM_STOCK_SETTINGS_NATIVE_PENDING;
    assert(actions->apply(0, row, 0) == FM_Result_DONE && native_calls == 4 && emitted == 3);
    native_outcome = FM_STOCK_SETTINGS_NATIVE_FAILED;
    native_revision = 2;
    FM_StockMenuTree_serve(0);
    assert(FM_StockMenuTree_state.failed == 1 && emitted == 4);
    /* No key of an option, and a choice stock leaves out: no option. */
    assert(actions->apply(0, row, 2) == FM_Result_REJECTED && actions->apply(0, row, 7) == FM_Result_REJECTED);
    assert(native_calls == 4);

    /* A nested choice: the inner list's setting and the inner key. A
     * choice stock dims is refused. A setting the body does not change
     * this way shows its choices as not allowed and is refused; here that
     * is the outer list, so the nested choices stay open to change. */
    row = child(tab, 0);
    not_plain = FILM;
    assert(actions->apply(0, row, FM_STOCK_MENU_TREE_NESTED_KEY(9, 2)) == FM_Result_DONE);
    assert(native_calls == 5 && native_setting == ACROS && native_key == 2);
    assert(!option(row, 0).allowed && !option(row, 1).allowed);
    assert(option(row, 2).allowed && option(row, 3).allowed);
    before = FM_StockMenuTree_state.apply_kind;
    assert(actions->apply(0, row, 1) == FM_Result_REJECTED && FM_StockMenuTree_state.apply_kind == before + 1);
    before = FM_StockMenuTree_state.apply_dimmed;
    not_plain = 0;
    assert(actions->apply(0, row, 2) == FM_Result_REJECTED && FM_StockMenuTree_state.apply_dimmed == before + 1);
    assert(native_calls == 5);
    not_plain = ACROS;
    assert(!option(row, 3).allowed && option(row, 0).allowed);
    assert(actions->apply(0, row, FM_STOCK_MENU_TREE_NESTED_KEY(9, 1)) == FM_Result_REJECTED && native_calls == 5);
    not_plain = 0;

    /* A row stock dims: disabled, its choices not allowed, refused. */
    row = child(tab, 1);
    quality_row = 2;
    FM_StockMenuTree_forget(); /* stock answers otherwise from here */
    assert(actions->get(0, row, &action) == FM_Result_DONE && !action.enabled && !actions->isEnabled(0, row));
    assert(!option(row, 0).allowed);
    before = FM_StockMenuTree_state.apply_dimmed;
    assert(actions->apply(0, row, 0) == FM_Result_REJECTED && FM_StockMenuTree_state.apply_dimmed == before + 1);
    assert(native_calls == 5);
    quality_row = 1;
    FM_StockMenuTree_forget(); /* stock answers otherwise from here */
    /* A status is kept for the layouts of one generation: dimmed behind
     * the tree, the row reads as it did, and its change is still refused,
     * as apply asks stock itself. */
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.enabled);
    quality_row = 2;
    assert(actions->get(0, row, &action) == FM_Result_DONE && action.enabled);
    before = FM_StockMenuTree_state.apply_dimmed;
    assert(actions->apply(0, row, 0) == FM_Result_REJECTED && FM_StockMenuTree_state.apply_dimmed == before + 1);
    assert(actions->get(0, row, &action) == FM_Result_DONE && !action.enabled);
    quality_row = 1;
    FM_StockMenuTree_forget();

    /* The camera's mode. With the camera set to movies, a still menu row
     * is shown and its choices are not allowed, and it is refused; the
     * movie menu's row of the same setting is taken. While it takes stills
     * the movie menu's row is the one refused. */
    check_movie_menu = 1;
    check_record_mode = 0x2d;
    assert(!option(row, 0).allowed && actions->get(0, row, &action) == FM_Result_DONE && action.enabled);
    before = FM_StockMenuTree_state.apply_mode;
    assert(actions->apply(0, row, 0) == FM_Result_REJECTED && FM_StockMenuTree_state.apply_mode == before + 1);
    assert(native_calls == 5);
    /* The root lists the movie menu second now. */
    assert(node(ROOT).child_count == 3 && child(ROOT, 2) == playback);
    other = node(child(child(child(ROOT, 1), 0), 0));
    assert(other.kind == FM_MenuKind_VALUE && other.action != row);
    assert(option(other.action, 0).allowed);
    assert(actions->apply(0, other.action, 0) == FM_Result_DONE && native_calls == 6 && native_setting == QUALITY);
    check_record_mode = 0;
    assert(!option(other.action, 1).allowed && option(row, 1).allowed);
    before = FM_StockMenuTree_state.apply_mode;
    assert(actions->apply(0, other.action, 1) == FM_Result_REJECTED && FM_StockMenuTree_state.apply_mode == before + 1);
    assert(native_calls == 6);
    check_movie_menu = 0;

    /* Commands and screens stock draws itself are stock's: disabled. */
    assert(actions->get(0, child(tab, 3), &action) == FM_Result_DONE && !action.enabled);
    assert(!actions->isEnabled(0, child(tab, 3)) && !actions->isEnabled(0, child(tab, 2)));
    assert(actions->get(0, child(tab, 2), &action) == FM_Result_DONE && !action.enabled);
    assert(actions->apply(0, child(tab, 3), FM_ACTION_NONE) == FM_Result_REJECTED);
    assert(actions->apply(0, child(tab, 2), 0) == FM_Result_REJECTED && native_calls == 6);

    /* An opening reads the rows afresh: a new revision without an event. */
    before = emitted;
    FM_StockMenuTree_serve(1);
    assert(advanced == 1 && emitted == before && FM_StockMenuTree_state.openings == 1);

    /* Ids that name nothing. */
    before = FM_StockMenuTree_state.refused;
    assert(FM_StockMenuTree_getNode(FM_Id_make(FM_Id_number(tab), 10), &other) == FM_Result_REJECTED);
    assert(FM_StockMenuTree_getNode(FM_Id_make(FM_ID_STOCK_MENU_FIRST + 900, 0), &other) == FM_Result_REJECTED);
    assert(FM_StockMenuTree_getNode(FM_Id_make(0x200, 0), &other) == FM_Result_REJECTED);
    assert(FM_StockMenuTree_state.refused == before + 3);
    assert(FM_StockMenuTree_getChildId(row, 0) == FM_MENU_NONE && FM_StockMenuTree_getChildId(FM_Id_make(0x200, 0), 0) == FM_MENU_NONE);
    assert(FM_StockMenuTree_getParentId(FM_Id_make(FM_ID_STOCK_MENU_FIRST + 900, 0)) == FM_MENU_NONE);
    assert(actions->get(0, FM_Id_make(0x200, 1), &action) == FM_Result_REJECTED);
    assert(FM_StockMenuTree_state.nodes && FM_StockMenuTree_state.options && FM_StockMenuTree_state.texts == texts_read);

    /* A tab as stock presents it: which tab, its title, the rows stock
     * lists (not the one it leaves out) and the screens they fill. */
    {
        struct FM_StockMenuTreeTab about;
        uint32_t screen = 9, screens = 9;
        FM_MenuId sub;
        assert(FM_StockMenuTree_tab(tab, &about) == 1);
        assert(about.identity == FM_STOCK_MENU_TAB_IMAGE_QUALITY && about.menu == FM_STOCK_MENU_SHOOTING);
        assert(!about.dimmed && about.rows == 8 && about.page_rows == 8 && about.pages == 1);
        assert(!strcmp(about.title.utf8, "IMAGE QUALITY SETTING") && about.glyph == 0xf2e3);
        assert(FM_StockMenuTree_tab(child(playback, 0), &about) == 1 && about.identity == FM_STOCK_MENU_TAB_PLAYBACK);
        assert(about.menu == FM_STOCK_MENU_PLAYBACK && !strcmp(about.title.utf8, "T851") && !about.glyph);
        check_tab_rows(3);
        assert(FM_StockMenuTree_tab(tab, &about) == 1 && about.page_rows == 3 && about.pages == 3);
        assert(FM_StockMenuTree_rowScreen(child(tab, 0), &screen, &screens) == 1 && screen == 0 && screens == 3);
        assert(FM_StockMenuTree_rowScreen(child(tab, 3), &screen, &screens) == 1 && screen == 1);
        /* Past the row stock leaves out, one place earlier. */
        assert(FM_StockMenuTree_rowScreen(child(tab, 7), &screen, &screens) == 1 && screen == 2);
        assert(FM_StockMenuTree_rowScreen(child(tab, 8), &screen, &screens) == 1 && screen == 2);
        assert(FM_StockMenuTree_rowScreen(child(tab, 6), &screen, &screens) == 0 && !screen && !screens);
        /* A page's id: the screen of the row that opens it. */
        assert(FM_StockMenuTree_rowScreen(tab, &screen, &screens) == 0);
        sub = node(child(tab, 5)).target;
        assert(FM_StockMenuTree_rowScreen(sub, &screen, &screens) == 1 && screen == 1 && screens == 3);
        check_tab_rows(8);
        /* A page below a tab: no tab, stock's own title where it is not
         * the row's name, and that title on the page's node. */
        assert(FM_StockMenuTree_tab(sub, &about) == 1 && about.identity == FM_STOCK_MENU_TAB_NONE);
        assert(about.menu == FM_STOCK_MENU_ROOTS && about.rows == 2 && about.page_rows == 1 && about.pages == 2);
        assert(!strcmp(about.title.utf8, "T740"));
        read = node(sub);
        assert(!strcmp(read.label.utf8, "T505") && !strcmp(read.title.utf8, "T740"));
        assert(!node(tab).title.utf8[0]);
        assert(FM_StockMenuTree_tab(child(tab, 0), &about) == 0 && FM_StockMenuTree_tab(tab, 0) == -1);
        assert(FM_StockMenuTree_rowScreen(tab, 0, &screens) == -1);

        /* A picture the body has letters for is a word of its own (the
         * stand-in's 0xf36f: ACROS); others are left out, the first kept
         * apart. */
        {
            char words[64];
            uint32_t picture = 0;
            assert(FM_StockMenuTree_text(777, words, sizeof words, &picture) == 21);
            assert(!strcmp(words, "WITH ACROS ONLY ACROS") && picture == 0xf2e3);
            assert(FM_StockMenuTree_text(777, words, 16, &picture) == 15 && !strcmp(words, "WITH ACROS ONLY"));
        }

        /* Stock's help text for a row, as the row's action's description;
         * none for a row without one. */
        assert(actions->get(0, child(tab, 0), &action) == FM_Result_DONE && action.description.resource == 601);
        assert(!strcmp(action.description.utf8, "T601"));
        assert(actions->get(0, child(tab, 2), &action) == FM_Result_DONE && !action.description.resource);
        assert(!action.description.utf8);
    }
    /* Stock's own menu at a row of the tree: stock's remembered position
     * written for the row, or for the row above it that opens its page. */
    {
        struct FM_StockMenuMark before;
        FM_MenuId at = 0, page = node(child(tab, 5)).target;
        memset(check_positions, 0, sizeof check_positions);
        assert(FM_StockMenuTree_openStockAt(child(tab, 0), &at, &before) == 1 && at == child(tab, 0));
        assert(before.count == 7 && !before.words[0] && check_positions[0] == 287 && check_positions[1] == 40);
        /* A row of a page opened by a row stock dims: none. */
        assert(FM_StockMenuTree_openStockAt(child(page, 1), &at, 0) == 0 && FM_StockMenuTree_openStockAt(page, 0, 0) == 0);
        /* A row of a page of SET UP's: SET UP, the page and the row; the
         * page's own row (SET UP's row): none. */
        check_more_pages(1);
        {
            FM_MenuId setup = child(still, 1), first = child(setup, 0);
            assert(FM_StockMenuTree_openStockAt(child(first, 1), &at, 0) == 1 && at == child(first, 1));
            assert(check_positions[0] == 300 && check_positions[4] == 61 && check_positions[5] == 91);
            assert(FM_StockMenuTree_openStockAt(first, &at, 0) == 0 && at == FM_MENU_NONE);
        }
        check_more_pages(0);
        /* A tab, the root, no id, a row stock dims: none. */
        assert(FM_StockMenuTree_openStockAt(tab, &at, &before) == 0 && at == FM_MENU_NONE && !before.count);
        assert(FM_StockMenuTree_openStockAt(ROOT, 0, 0) == 0 && FM_StockMenuTree_openStockAt(FM_MENU_NONE, 0, 0) == 0);
        assert(FM_StockMenuTree_openStockAt(child(tab, 4), &at, 0) == 0);
        /* Not at rest. */
        check_screen = 3;
        assert(FM_StockMenuTree_openStockAt(child(tab, 0), &at, &before) == FM_STOCK_MENU_AIM_BUSY && at == FM_MENU_NONE);
        check_screen = 9;
        assert(FM_StockMenuTree_openStockAt(child(tab, 0), 0, &before) == 1 && before.words[0] == 300);
        before.words[1] = 0;
        assert(FM_StockMenu_restoreMark(&before) == 1 && check_positions[1] == 0 && check_positions[0] == 300);
    }
    /* A list shown is read many times: its number at each read of its row,
     * an option at each layout of a cell, all of them to find the one in
     * use. Its options are read from stock once, and again only after
     * something may have changed what stock answers: a state of the body
     * (forget), an opening, an outcome stock decided, a change handed to
     * it. IMAGE SIZE's 15 choices read afresh each time kept the camera's
     * UI task 5 to 10 s. */
    {
        FM_MenuId shown = child(tab, 0);
        unsigned int reads, walks, pass;
        int index;
        FM_StockMenuTree_forget();
        reads = (unsigned int)check_reader_calls;
        walks = FM_StockMenuTree_state.walks;
        for (pass = 0; pass < 3; ++pass) {
            assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 5);
            for (index = 0; index < action.count; ++index) (void)option(shown, index);
            for (index = 0; index < action.count; ++index) assert(option(shown, index).key != FM_ACTION_NONE);
            if (pass == 1) {
                /* One walk for the number, one for the list, and the
                 * choice in use read twice (before and after the list
                 * was kept). A walk reads FILM's three rows and ACROS's
                 * three; stock's row reader is asked once for each, as
                 * the catalog keeps a generation's statuses. */
                assert(FM_StockMenuTree_state.walks == walks + 2);
                reads = (unsigned int)check_reader_calls - reads;
                walks = FM_StockMenuTree_state.walks;
                before = (unsigned int)check_reader_calls;
            }
        }
        /* The third reading of the whole list asks stock nothing. */
        assert((unsigned int)check_reader_calls == before && FM_StockMenuTree_state.walks == walks);
        assert(reads == 6u);
        /* What stock answers changed behind the tree: kept until a state of
         * the body says so, then read afresh. */
        check_hook_setting = FILM;
        check_hook_key = 2;
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 5);
        FM_StockMenuTree_forget();
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 4);
        assert(option(shown, 1).key == FM_STOCK_MENU_TREE_NESTED_KEY(9, 1));
        /* An opening reads afresh too. */
        check_hook_setting = -1;
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 4);
        FM_StockMenuTree_serve(1);
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 5);
        assert(option(shown, 1).key == 2);
        /* So does an outcome stock decided. */
        check_hook_setting = FILM;
        native_revision = 7;
        FM_StockMenuTree_serve(0);
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 4);
        check_hook_setting = -1;
        /* A change handed to stock: the list is read afresh after it. */
        not_plain = 0;
        film_value = 1;
        FM_StockMenuTree_forget();
        native_outcome = FM_STOCK_SETTINGS_NATIVE_PENDING;
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 5);
        assert(option(shown, 1).key == 2);
        assert(actions->apply(0, shown, FM_STOCK_MENU_TREE_NESTED_KEY(9, 1)) == FM_Result_DONE);
        check_hook_setting = FILM;
        assert(actions->get(0, shown, &action) == FM_Result_DONE && action.count == 4);
        check_hook_setting = -1;
    }
    return 0;
}
