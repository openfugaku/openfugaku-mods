"""The XPP root's menu and the menu tabs' rail are selected per body by mod.json sources, not by
a body flag in the shared sources: every source list that builds the XPP root names one menu
variant (root_menu_tree.c or root_menu_page.c), and every list that builds MenuTabsPage.c names
one rail (menu_tabs_stock_rail.c with the tree, menu_tabs_marks.c elsewhere).
"""
import json
import re
from pathlib import Path

MOD = Path(__file__).resolve().parents[1]
SPEC = json.loads((MOD / 'mod.json').read_text())


def source_lists():
    lists = {'x70': SPEC['sources'], 'aarch64': SPEC['aarch64']['sources'], 'xpp': SPEC['xpp']['sources']}
    for body, section in SPEC['xpp_targets'].items():
        if 'sources' in section:
            lists[body] = section['sources']
    return lists


def test_each_source_list_names_one_menu_variant_and_one_rail():
    for name, sources in source_lists().items():
        roots = [source for source in sources if source in ('xpp/root_menu_tree.c', 'xpp/root_menu_page.c')]
        rails = [source for source in sources if source in ('menu_tabs_stock_rail.c', 'menu_tabs_marks.c')]
        assert len(roots) == ('xpp/root.c' in sources), (name, roots)
        assert len(rails) == ('MenuTabsPage.c' in sources), (name, rails)
        if roots == ['xpp/root_menu_tree.c']:
            assert rails == ['menu_tabs_stock_rail.c'], name
        elif rails:
            assert rails == ['menu_tabs_marks.c'], name


def test_the_tree_bodies():
    bodies = sorted(name for name, sources in source_lists().items() if 'xpp/root_menu_tree.c' in sources)
    assert bodies == ['xe3-132', 'xt2-441', 'xt20-211']


def test_shared_sources_name_no_body_flag():
    shared = [MOD / 'xpp/root.c', MOD / 'xpp/root_menu.h', MOD / 'MenuTabsPage.c', MOD / 'menu_tabs.h',
              MOD / 'menu_tabs_page.h']
    flag = re.compile(r'\bFM_XPP_NATIVE_FOCAL_MENU\b')
    assert [path.name for path in shared if flag.search(path.read_text(encoding='utf-8'))] == []
