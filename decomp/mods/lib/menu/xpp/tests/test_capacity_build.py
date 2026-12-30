"""Large linked declarations fail the build before the engine can truncate them."""
import json
import subprocess

import pytest

from decomp.tools import mod_ninja_xpp
from tools.sd_boot.xpp_mods import load_target


MENU_LAYOUT = load_target("xt20-211")["menu_layout"]
ENTRY_LIMIT = MENU_LAYOUT["declaration_bounds"]["entries"]
PAGE_LIMIT = MENU_LAYOUT["capacity"]["pages"]


@pytest.mark.parametrize('count,pages,error', [
    (100, 6, None),
    (ENTRY_LIMIT + 1, 0, 'items exceed compiled capacity'),
    (2, PAGE_LIMIT + 1, 'pages exceed compiled capacity'),
])
def test_large_linked_menu_capacity(tmp_path, count, pages, error):
    # Included headers select a mod's libraries, so each menu's own header links its node.
    source = ['#include "x70_menu.h"', '#include "x70_settings.h"',
              '#include "fm_menu_shooting.h"', '#include "x70_menu_setup.h"',
              'extern struct x70_menu_node ui_shooting_menu_node, ui_setup_menu_node;',
              'static const struct x70_setting_choice choices[] = {{"off",0},{"on",1},{0,0}};',
              'static const char *const labels[] = {"OFF", "ON"};', 'static int value;']
    if pages:
        source.append('static const struct x70_menu_page page = {.title="PAGE"};')
    for index in range(count):
        source.append(f'X70_MENU_ITEM(row{index}, VALUE) = {{.parent=&ui_shooting_menu_node, .key={index}, '
                      '.label="ROW", .value=&value, .choices=choices, .choice_labels=labels};')
    for index in range(pages):
        source.append(f'X70_MENU_ITEM(page{index}, PAGE) = {{.parent=&ui_setup_menu_node, .key={index}, '
                      '.label="PAGE", .page=&page};')
    directory = tmp_path / f'capacity-{count}-{pages}'
    directory.mkdir()
    (directory / 'rows.c').write_text('\n'.join(source))
    (directory / 'mod.json').write_text(json.dumps(dict(
        name='menu-capacity-test')))
    request = mod_ninja_xpp.Request((directory,), target='xt20-211', region='located-0')
    if error:
        with pytest.raises(subprocess.CalledProcessError) as refused:
            mod_ninja_xpp.build(request)
        assert error in (refused.value.stdout or '') + (refused.value.stderr or '')
    else:
        build = mod_ninja_xpp.build(request)
        document = json.loads((build / 'menu-manifest.json').read_text())
        assert len(document['items']) >= count + pages
