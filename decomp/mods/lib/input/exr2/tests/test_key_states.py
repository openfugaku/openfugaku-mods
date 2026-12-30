"""Every EXR II body's stock key names are sorted into states and keys.

A state taken for a key is kept from stock under an open menu: the focus
switch and the SD card then change with nothing in stock knowing.
"""
import json
from pathlib import Path

import pytest

from decomp.mods.lib.input.exr2.gen_key_states import BUTTON_NAMES, PRESSED_NAMES, ROLE_NAMES, STATE_NAMES, role_codes, state_codes
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError

ROOT = Path(__file__).resolve().parents[6]
CATALOG = ROOT / 'fujimod/catalog/firmware'
BODIES = ('x100t', 'x30', 'x70', 'xe2', 'xe2s', 'xt1', 'xt10')
DOCUMENTS = [path for body in BODIES for path in sorted((CATALOG / body).glob('*/control-ids.generated.json'))]


def rows(path):
    return json.loads(path.read_text()).get('native_key_names', {}).get('rows', [])


@pytest.mark.parametrize('path', DOCUMENTS, ids=lambda path: '-'.join(path.parts[-3:-1]))
def test_the_focus_switch_and_the_sd_card_are_states_and_the_shutter_is_a_key(path):
    names = {row['name']: row['event'] for row in rows(path)}
    assert names
    states = state_codes(rows(path))
    detected = [name for name in ('KEY_CARD_DET', 'KEY_CRD_DET') if name in names]
    assert detected
    for name in (*detected, 'KEY_FOCUS_AF', 'KEY_FOCUS_CAF', 'KEY_FOCUS_MF'):
        assert names[name] in states, name
    for name in ('KEY_S1', 'KEY_S2', 'KEY_R1_S1', 'KEY_R1_S2', 'KEY_PLAY', 'KEY_OK', 'KEY_POWER'):
        assert names[name] not in states, name


@pytest.mark.parametrize('path', DOCUMENTS, ids=lambda path: '-'.join(path.parts[-3:-1]))
def test_every_role_has_a_pressed_key_of_its_own(path):
    roles = role_codes(rows(path))
    assert roles.keys() == ROLE_NAMES.keys() and len(set(roles.values())) == len(roles)
    assert not set(roles.values()) & set(state_codes(rows(path)))
    assert (roles['PLAY'], roles['SHUTTER_FULL']) == (11, 8)
    # 43 and 44, but 44 and 45 on the X-T1.
    assert roles['REAR_DIAL_RIGHT'] == roles['REAR_DIAL_LEFT'] + 1


@pytest.mark.parametrize('path', DOCUMENTS, ids=lambda path: '-'.join(path.parts[-3:-1]))
def test_the_power_switch_and_the_eye_sensor_are_named(path):
    names = {row['name']: row['event'] for row in rows(path)}
    buttons = role_codes(rows(path), BUTTON_NAMES)
    assert buttons['POWER'] == names['KEY_POWER']
    assert buttons.get('EYE_SENSOR') == names.get('KEY_EYE_SENSOR')


def test_a_role_without_a_key_has_no_code():
    assert role_codes([dict(event=11, name='KEY_PLAY'), dict(event=0x700, name='KEY_Q')]) == {'PLAY': 11}


def test_a_name_in_neither_set_stops_the_build():
    with pytest.raises(StockInputError, match='KEY_NEW_SWITCH'):
        state_codes([dict(event=0x40, name='KEY_NEW_SWITCH')])


def test_no_name_is_in_both_sets():
    assert not STATE_NAMES & PRESSED_NAMES
