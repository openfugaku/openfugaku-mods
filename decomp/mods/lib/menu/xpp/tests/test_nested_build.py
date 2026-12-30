"""The image verifier enforces the declared page-tree bound before publication."""
import json
import subprocess

import pytest

from decomp.tools import mod_ninja_xpp


def source(depth, cycle=False, alias_cycle=False):
    declarations = ['#include "x70_menu.h"',
                    'extern struct x70_menu_node ui_setup_menu_node;',
                    'static const struct x70_menu_page body = {.title = "TEST"};']
    declarations += [f'extern const struct x70_menu_item page{i};' for i in range(depth)]
    for i in range(depth):
        parent = (f'.parent_item = &page{depth - 1}' if cycle else '.parent = &ui_setup_menu_node') if i == 0 \
            else f'.parent_item = &page{i - 1}'
        if alias_cycle and i == 0:
            parent = '.parent = 0'
        declarations.append(f'X70_MENU_ITEM(page{i}) = {{{parent}, .key = {100 + i}, .label = "PAGE", .page = &body}};')
    declarations.append(f'X70_MENU_ITEM(leaf) = {{.parent_item = &page{depth - 1}, .key = 1, .label = "LEAF", .heading = 1}};')
    if alias_cycle:
        declarations += [
            'X70_MENU_ITEM(opener) = {.parent = &ui_setup_menu_node, .key = 2, .label = "OPEN", .open_page = &page0};',
            'X70_MENU_ITEM(alias) = {.parent_item = &page0, .key = 2, .label = "AGAIN", .open_page = &page0};',
        ]
    return '\n'.join(declarations)


@pytest.mark.parametrize('depth,cycle,alias_cycle,error', [
    (4, False, False, None), (5, False, False, 'depth 5'),
    (3, True, False, 'page cycle'), (1, False, True, 'page cycle'),
])
def test_linked_page_tree_is_checked(tmp_path, depth, cycle, alias_cycle, error):
    directory = tmp_path / f'tree-{depth}-{int(cycle)}-{int(alias_cycle)}'
    directory.mkdir()
    (directory / 'tree.c').write_text(source(depth, cycle, alias_cycle))
    (directory / 'mod.json').write_text(json.dumps(dict(
        name='nested-build-test', targets=['xt20-211'], sources=['tree.c'],
        libs=['menu-setup', 'menu/card-pages'])))
    request = mod_ninja_xpp.Request((directory,), target='xt20-211', region='located-0')
    if error:
        with pytest.raises(subprocess.CalledProcessError) as refused:
            mod_ninja_xpp.build(request)
        assert error in (refused.value.stdout or "") + (refused.value.stderr or "")
    else:
        build = mod_ninja_xpp.build(request)
        document = json.loads((build / 'menu-manifest.json').read_text())
        assert sum(bool(item['page']) for item in document['items']) == depth
