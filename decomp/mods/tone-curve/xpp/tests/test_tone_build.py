"""The three tone mods' X-T20 build: the stock words they hook, the library exports they need and
the declared rows (no emulator; the row order itself is checked on the graph board).

Run: pytest decomp/mods/tone-curve/xpp/tests/test_tone_build.py
"""
import json
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]

from decomp.tools import mod_ninja_xpp  # noqa: E402

MODS = tuple(ROOT / 'mods' / name for name in ('d-range-priority', 'tone-curve', 'tone-steps'))
BUILD = mod_ninja_xpp.Request(MODS, target='xt20-211', region='located-0')
pytestmark = pytest.mark.ninja_build(BUILD)


@pytest.fixture(scope='module')
def manifest():
    build = mod_ninja_xpp.build(BUILD)
    return json.loads((build / 'manifest.json').read_text())


def test_every_mod_is_on_the_card(manifest):
    assert {row['name'] for row in manifest['mods'] if not row['name'].startswith('lib-')} == \
        {'d-range-priority', 'tone-curve', 'tone-steps'}
    assert all(row['available'] for row in manifest['availability']), \
        [row for row in manifest['availability'] if not row['available']]


def test_the_imaging_hook_is_the_normal_path_merge(manifest):
    words = {word['name']: word for word in manifest['words']}
    entry = words['tone_steps_merge_hook_entry']
    assert entry['address'] == '0x15145b4' and entry['old'] == '0xe92d48f0'
    # The menu hooks the two mods use.
    for name, address in (('menucom_request_hook_entry', '0x1502908'),
                          ('setp_apply_row_hook_entry', '0x14f75d8'),
                          ('setp_effective_get_hook_entry', '0x14fcfec'),
                          ('conv_lookup_hook_entry', '0xbee8e8')):
        assert words[name]['address'] == address, name


def test_the_library_exports_the_mods_use(manifest):
    symbols = manifest['symbols']
    for name in ('tone_curve_item', 'd_range_priority_item',          # the declared rows
                 'xpp_menu_item_row_key', 'xpp_menu_row_greyed',      # the row rules
                 'xpp_menu_relabel',    # the engine additions
                 'session_ui_post_batch_coalesced',                   # the ui-task batch
                 'tone_steps_xpp_select', 'tone_steps_xpp_current',   # tone-curve's half steps
                 'd_range_priority_settings', 'tone_steps_settings',  # the card sections
                 'tone_curve_key', 'tone_curve_flush'):
        assert name in symbols, name


def test_only_the_stock_bank_snapshot_ranges_are_declared(manifest):
    # The mods' own settings live in FUJIMOD/SETTINGS.JSN. They change stock HIGHLIGHT/SHADOW only through the
    # stock apply path, which reaches bank_snapshot (bank 0 and its slots), as on the X100F; nothing else.
    mods = {row['name']: row for row in manifest['audit']['mods']}
    for name in ('tone-curve', 'tone-steps'):
        assert sorted(w['name'] if isinstance(w, dict) else w for w in mods[name]['persistent_writes']) == ['settings_bank0', 'settings_bank_slots'], mods[name]
