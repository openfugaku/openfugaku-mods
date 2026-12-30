"""An image may link lib/bindings with no mod that declares an action for a control: the control ring's generated
slot numbers (gen_catalog.py) and its text resources (core/ring.c) compile with none, and with one."""
from pathlib import Path
import re

import pytest

from decomp.mods.lib.bindings.gen_catalog import generate
from tools.ctest.ninja import HostBuilder, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
OUT = LIB / 'out/tests/no-control-actions'
RESOURCES = '''
struct x70_text_resource { unsigned int magic; const char *(*text_fn)(const struct x70_text_resource *); };
enum { X70_TEXT_RESOURCE_MAGIC = 1 };
static const char *wheel_text(const struct x70_text_resource *resource) { (void)resource; return ""; }
static const char *caption_text(const struct x70_text_resource *resource) { (void)resource; return ""; }
'''


def ring_source(actions):
    """The slot numbers and the text resources with these declared control actions."""
    generate(OUT / 'catalog', 'x70-110')
    header = (OUT / 'catalog/bindings_catalog.h').read_text()
    catalog = (OUT / 'catalog/bindings_catalog.c').read_text()
    ring = (LIB / 'core/ring.c').read_text()
    count = re.search(r'^#define FUJIMOD_RING_MOD_ACTIONS .*$', header, re.M)
    slots = re.search(r'^#define FUJIMOD_RING_ACTION_SLOT\(.*?^#undef FUJIMOD_RING_ACTION_SLOT$', catalog, re.M | re.S)
    texts = re.search(r'^#define RING_TEXTS .*$', ring, re.M)
    arrays = re.findall(r'^const struct x70_text_resource bindings_ring_\w+\[.*?^};$', ring, re.M | re.S)
    assert len(arrays) == 2
    return '\n'.join([f'#define FM_MOD_CONTROL_ACTION_COUNT {len(actions)}u',
                      '#define FM_MOD_CONTROL_ACTIONS(X) ' + ' '.join(f'X({name}, "{name}")' for name in actions),
                      count[0], slots[0], RESOURCES, texts[0], *arrays, ''])


@pytest.mark.parametrize('actions', [(), ('raw_view',)])
def test_the_ring_compiles_with_no_declared_control_action(actions):
    path = OUT / f'ring_{len(actions)}.c'
    source = ring_source(actions)
    path.write_text(source)
    HostBuilder(ROOT).check_syntax(HostObject(path, ('-std=gnu11', '-Wall', '-Wextra', '-Werror'), (),
                                              optional_warnings=False))
