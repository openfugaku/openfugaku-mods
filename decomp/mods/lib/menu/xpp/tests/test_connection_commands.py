"""Connection-list commands use the engine's visibility policy without recording a stock setting."""
import re
import subprocess
from pathlib import Path

from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

XPP = Path(__file__).resolve().parents[1]
ROOT = XPP.parents[4]


def test_connection_commands_keep_visibility_and_stock_dependency_policy(tmp_path):
    source = (XPP / 'menu_entries.c').read_text()
    names = ('opens_choices', 'action_row', 'item_property', 'entry_request', 'connection_command',
             'page_filled', 'menucom_request_hook', 'setp_check_dependencies_hook')
    functions = []
    for name in names:
        match = re.search(rf'^(?:static )?int {name}\([^;{{]*\)\n\{{\n.*?\n\}}\n', source, re.S | re.M)
        assert match, name
        functions.append(match[0])
    check = r'''
#include <assert.h>
#include "xpp_menu_hidden.h"
enum { ENTRY_ITEM = 0x7f10, MENUCOM_PROPERTY = 9, XPP_MENU_SETUP_CONNECTION = 10 };
static unsigned int entries = 3, xpp_entries, page_count = 1, page_rows_of[1], available_rows;
static void refresh_page(unsigned int p) { assert(p == 0); page_rows_of[p] = available_rows; }
static int active = 1, visible = 1;
static struct xpp_menu_item rows[3];
static unsigned int homes[] = {XPP_MENU_SETUP_CONNECTION, XPP_MENU_SETUP_CONNECTION, XPP_MENU_SETUP_IMAGE};
static int activate(const struct xpp_menu_item *owned, int key) { (void)owned; (void)key; return 0; }
static int menu_mode(void) { return active; }
static void note_open(void) {}
static int is_item(unsigned int e) { return e >= xpp_entries; }
static const struct xpp_menu_item *item(unsigned int e) { return &rows[e]; }
static unsigned int setup_of(unsigned int e) { return homes[e]; }
static int page_of(unsigned int e) { (void)e; return -1; }
static int custom_save_after_key_of(unsigned int e) { (void)e; return 0; }
static int entry_by_property(unsigned int property) { (void)property; return -1; }
static int entry_by_key(unsigned int key) { (void)key; return -1; }
static int func_property(unsigned int property) { (void)property; return 0; }
static int quick_property(unsigned int property) { (void)property; return 0; }
static int entry_hidden(unsigned int e) { (void)e; return 0; }
static int item_visible(const struct xpp_menu_item *owned) { (void)owned; return visible; }
static unsigned int count_of(unsigned int e) { (void)e; return 2; }
static void (*xpp_menu_stock_like)(unsigned int, unsigned int *);
#include "engine_functions.h"
static unsigned int state(unsigned int key)
{
    unsigned int args[] = {XPP_STOCK_SECTION_CONNECTION_PROPERTY, key};
    assert(menucom_request_hook(args) == 1);
    return args[0];
}
int main(void)
{
    unsigned int args[3];
    rows[0].activate = rows[2].activate = activate;
    /* Only the generic menu property owns a page key, even after its rows arrive. */
    args[0] = MENUCOM_PROPERTY; args[1] = PAGE_ITEM;
    assert(menucom_request_hook(args) == 1 && args[0] == XPP_MENU_ROW_HIDDEN);
    available_rows = 1;
    args[0] = MENUCOM_PROPERTY;
    assert(menucom_request_hook(args) == 1 && args[0] == XPP_MENU_ROW_ENABLED);
    args[0] = XPP_STOCK_SECTION_CONNECTION_PROPERTY;
    assert(menucom_request_hook(args) == 0 && args[0] == XPP_STOCK_SECTION_CONNECTION_PROPERTY);
    assert(state(ENTRY_ITEM) == XPP_MENU_ROW_ENABLED);
    visible = 0;
    assert(state(ENTRY_ITEM) == XPP_MENU_ROW_HIDDEN);
    visible = 1;
    rows[0].heading = 1;
    assert(state(ENTRY_ITEM) == XPP_MENU_ROW_DISABLED);
    rows[0].heading = 0;
    args[0] = 7; args[1] = XPP_STOCK_SECTION_CONNECTION_PROPERTY; args[2] = ENTRY_ITEM;
    assert(setp_check_dependencies_hook(args) == 1 && args[0] == 0);
    args[0] = 7; args[2] = ENTRY_ITEM + 1;
    assert(setp_check_dependencies_hook(args) == 1 && args[0] == 1);
    /* A stock row, or an action belonging to a different list, is still stock's query. */
    for (unsigned int key = 0; key < 2; ++key) {
        unsigned int row = key ? ENTRY_ITEM + 2 : 0x20;
        args[0] = XPP_STOCK_SECTION_CONNECTION_PROPERTY; args[1] = row;
        assert(menucom_request_hook(args) == 0 && args[0] == XPP_STOCK_SECTION_CONNECTION_PROPERTY);
        args[0] = 7; args[1] = XPP_STOCK_SECTION_CONNECTION_PROPERTY; args[2] = row;
        assert(setp_check_dependencies_hook(args) == 0 && args[0] == 7);
    }
    active = 0;
    args[0] = XPP_STOCK_SECTION_CONNECTION_PROPERTY; args[1] = ENTRY_ITEM;
    assert(menucom_request_hook(args) == 0 && args[0] == XPP_STOCK_SECTION_CONNECTION_PROPERTY);
    return 0;
}
'''
    # PAGE_ITEM is outside the entry keys, just as it is in the engine.
    flags = ('-std=gnu11', '-Wall', '-Wextra', '-Werror', '-DPAGE_ITEM=0x7f30',
             '-DXPP_STOCK_SECTION_CONNECTION_PROPERTY=0x1b8')
    source_path = tmp_path / 'connection_check.c'
    source_path.write_text(check)
    headers = (HostHeader('xpp_menu_header.h', ''), HostHeader('engine_functions.h', '\n'.join(functions)),
               XPP / 'include')
    obj = HostObject(source_path, flags, headers, optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink('xpp-connection-commands', (obj,)))
    subprocess.run([executable], check=True, timeout=10)
