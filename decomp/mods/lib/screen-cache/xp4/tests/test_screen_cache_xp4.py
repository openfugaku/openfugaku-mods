"""The OVERLAY RENDERING Dev Tools row of lib/screen-cache on the X-T3 (../../README.md,
"X-Processor 4"), on the host: its choices, its saved-preference hook and the settings keys."""
import ctypes
import json
import shutil
import subprocess
from pathlib import Path

import pytest

CACHE = Path(__file__).resolve().parents[2]
MODS = CACHE.parents[1]
HOST = Path(__file__).resolve().parent / 'host'
pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')

COMPOSITOR, COPY, OFF = 0, 1, 2


class Choices(ctypes.Structure):
    _fields_ = [('count', ctypes.CFUNCTYPE(ctypes.c_uint, ctypes.c_void_p)),
                ('label', ctypes.CFUNCTYPE(ctypes.c_char_p, ctypes.c_void_p, ctypes.c_uint)),
                ('current', ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p)),
                ('apply', ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint))]


class Item(ctypes.Structure):
    _fields_ = [('parent_item', ctypes.c_void_p), ('key', ctypes.c_int), ('label', ctypes.c_char_p),
                ('dynamic_choices', ctypes.POINTER(Choices)), ('choice_capacity', ctypes.c_uint)]


@pytest.fixture()
def row(tmp_path):
    target = tmp_path / 'row.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-O2', '-Wall', '-Werror', f'-I{HOST}', f'-I{CACHE / "include"}',
                    str(CACHE / 'no_retention.c'), str(CACHE / 'xp4/screen_cache_mode.c'), str(HOST / 'menu.c'),
                    '-o', str(target)], check=True)
    lib = ctypes.CDLL(str(target))
    item = Item.in_dll(lib, 'screen_overlay_rendering_item')
    lib.item, lib.choices = item, item.dynamic_choices.contents
    lib.mode = ctypes.c_uint.in_dll(lib, 'x70_screen_cache_mode')
    lib.counter = lambda name: ctypes.c_uint.in_dll(lib, name).value
    return lib


def test_the_row_is_devtools_key_4_and_offers_copy_and_off_only(row):
    item, choices = row.item, row.choices
    assert (item.label, item.key, item.choice_capacity) == (b'OVERLAY RENDERING', 4, 2)
    assert item.parent_item == ctypes.addressof(ctypes.c_char.in_dll(row, 'dev_tools_item'))
    assert choices.count(None) == 2
    assert [choices.label(None, i) for i in range(2)] == [b'COPY', b'OFF']


def test_the_default_is_copy_and_choosing_updates_mode_menu_and_saved_preference(row):
    choices = row.choices
    assert row.mode.value == COPY and choices.current(None) == 0
    choices.apply(None, 1)
    assert (row.mode.value, choices.current(None)) == (OFF, 1)
    choices.apply(None, 0)
    assert (row.mode.value, choices.current(None)) == (COPY, 0)
    assert (row.counter('preference_saves'), row.counter('redraws')) == (2, 2)
    choices.apply(None, 2)                                  # no such choice: nothing changes
    assert (row.mode.value, row.counter('preference_saves')) == (COPY, 2)


def test_a_saved_compositor_reads_back_as_copy_and_the_setter_refuses_other_modes(row):
    row.mode.value = COMPOSITOR                             # restored from SETTINGS.JSN by fujimod
    assert row.choices.current(None) == 0
    assert row.x70_screen_cache_set_mode(3) == -1
    assert row.mode.value == COMPOSITOR and row.counter('preference_saves') == 0


def test_the_settings_keys_are_the_x70_ones():
    schema = json.loads((MODS / 'lib/settings/schemas/dev_tools.schema.json').read_text())
    assert schema['properties']['overlay_rendering']['enum'] == ['compositor', 'copy', 'off']
    assert schema['properties']['overlay_rendering']['default'] == 'copy'
