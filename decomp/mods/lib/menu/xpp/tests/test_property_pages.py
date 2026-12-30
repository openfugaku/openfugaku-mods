"""The engine's built pages as a front end reads them (xpp_menu_property.h), checked from the source.

lib/menu-provider-stock/xp4 draws mod pages from the engine's page tables, so these accessors
decide which tables it accepts and which it refuses. The provider's own behavior over them is
checked by its host test (provider_check.c); the camera side by the X-T3 walkthrough
x100vi_mod_pages. Here: the accessors exist in the XP4 block of the engine, a table is a page
only while it lists a row, and every target that builds page tables can refresh them."""
import re
from pathlib import Path

LIB = Path(__file__).resolve().parents[1]
SOURCE = (LIB / 'menu_entries.c').read_text()
HEADER = (LIB / 'include/xpp_menu_property.h').read_text()


def body(name, last=False):
    matches = list(re.finditer(rf'^[a-z][^\n(]*\b{name}\([^)]*\)\n\{{\n(.*?)\n\}}\n', SOURCE, re.S | re.M))
    assert matches, name
    return matches[-1 if last else 0].group(1)


def test_accessors_are_declared_for_front_ends():
    for declaration in ('int xpp_menu_property_page_index(const struct menu_table *table);',
                        'const struct menu_table *xpp_menu_property_page_at(unsigned int index);',
                        'int xpp_menu_property_heading(unsigned int key);',
                        'int xpp_menu_property_activates(unsigned int key);',
                        'int xpp_menu_pages_refresh(void);'):
        assert declaration in HEADER


def test_page_accessors_sit_in_the_xp4_block():
    start = SOURCE.index('#ifdef XP4_TARGET\n/* A mod-owned row for pages other than the stock menu')
    end = SOURCE.index('#ifndef XP4_TARGET', start)
    block = SOURCE[start:end]
    for name in ('xpp_menu_property_page_index', 'xpp_menu_property_page_at', 'xpp_menu_property_heading'):
        assert re.search(rf'\b{name}\(', block), name


def test_a_table_is_a_page_only_while_it_lists_a_row():
    index, at = body('xpp_menu_property_page_index'), body('xpp_menu_property_page_at')
    assert 'table_index((unsigned int)table, xpp_menu_pages, page_count)' in index
    assert 'page_rows_of[p]' in index and 'refused' in index
    assert 'index >= page_count' in at and '!page_rows_of[index]' in at and 'refused' in at


def test_a_heading_is_the_declarations_own():
    assert 'xpp_menu_item_of_row_key(key)' in body('xpp_menu_property_heading')
    assert 'owned->heading' in body('xpp_menu_property_heading')


def test_page_tables_refresh_with_and_without_iq_pages():
    refresh = body('xpp_menu_pages_refresh', last=True)
    assert 'menu_open' in refresh and 'refresh_page(p)' in refresh
    definitions = [m.start() for m in re.finditer(r'^int xpp_menu_pages_refresh\(void\)', SOURCE, re.M)]
    assert len(definitions) == 2
    # The second sits under #ifndef XPP_MENU_IQ_PAGES: the first is build_pages' own.
    assert SOURCE.rfind('#ifndef XPP_MENU_IQ_PAGES', 0, definitions[1]) > definitions[0]


def test_an_activating_row_is_the_declarations_own():
    assert 'owned->activate' in body('xpp_menu_property_activates')
    assert 'xpp_menu_item_of_row_key(key)' in body('xpp_menu_property_activates')
