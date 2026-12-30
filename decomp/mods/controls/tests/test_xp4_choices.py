"""The CONTROLS rows of the X-Processor 4 bodies with two controls reserve room for every choice their cards can offer.

lib/menu/xpp refuses its whole table when one row's live count is above that row's .choice_capacity
(menu_entries.c choices_count, xpp_menu_status), so one more action on the card would take every mod row out of the
menu, with a build that still succeeds. lib/bindings/xp4/bindings_xp4.c offers DEFAULT and each entry of its actions[]
whose menu row a mod of the card declares and whose name the card's vocabulary holds; the button also lists every
command a mod declares for a control. menu.c reserves FM_CONTROL_OPTIONS for each row."""
import json
import re
from pathlib import Path

import pytest

from decomp.tools import mod, mod_ninja_xpp, mod_xp4
from tools import build_fujimod

CONTROLS = Path(__file__).resolve().parents[1]
MODS = CONTROLS.parent
BINDINGS = MODS / 'lib/bindings'
FIRMWARES = sorted(set(json.loads((BINDINGS / 'lib.json').read_text())['xp4_targets']) &
                   set(json.loads((MODS / 'fujimod.json').read_text())['required']))
ENROLLS = re.compile(r'\bFM_READ_LEGACY_BINDING\(\s*(\w+)\s*\)')
DECLARED = re.compile(r'\bFM_ACTION\(\s*(\w+)\s*,(.*?)\);', re.S)
SAVED = re.compile(r'\.name\s*=\s*"(\w+)"')
ASSIGNED = re.compile(r'\.assign\s*=\s*([\w\s|]+)')
CHOICE = re.compile(r'\{"(\w+)",\s*KIND_\w+,\s*&(\w+)_item,')
ENGINE = (BINDINGS / 'xp4/bindings_xp4.c').read_text()


def card_text(firmware):
    """The sources the build takes for every mod of the body's full card, and for this mod where the body's
    release leaves it out."""
    paths = {path for name in dict.fromkeys([*build_fujimod.read_selection(firmware)['mods'], 'controls'])
             for _, path in mod_ninja_xpp.mod_unit(name, mod, mod_xp4.BODY, runtime=False,
                                                   target_name=firmware).sources}
    assert CONTROLS / 'menu.c' in paths
    return '\n'.join(path.read_text() for path in sorted(paths))


def takes_control(text, places):
    """Whether an action's .assign names a control, itself or through a macro of its mod."""
    return any(word == 'FM_ASSIGN_CONTROL' or
               re.search(rf'#define {word} [^\n]*FM_ASSIGN_CONTROL', text) for word in re.findall(r'\w+', places))


def most_choices(text, button=True):
    """The most choices the button's row, or COMMAND CONTROL's, can list on a card built from `text`."""
    table = ENGINE[ENGINE.index('} actions[] = {'):ENGINE.index('enum { ACTIONS')]
    actions = CHOICE.findall(table)
    assert len(actions) == table.count('KIND_')
    vocabulary = {name.lower() for name in ENROLLS.findall(ENGINE + text)}
    rows, commands = set(), set()
    for action, fields in DECLARED.findall(text):
        rows.add(action)
        assigned, saved = ASSIGNED.search(fields), SAVED.search(fields)
        if assigned is None:
            continue
        name = saved[1] if saved else action
        vocabulary.add(name)
        if '.run' in fields and takes_control(text, assigned[1]):
            commands.add(name)
    return 1 + sum(name in vocabulary and row in rows for name, row in actions) + (
        len(commands - {name for name, _ in actions}) if button else 0)


def room():
    """What menu.c reserves for each row on these bodies."""
    limits = (BINDINGS / 'xp4/include/fm_control_limits.h').read_text()
    return int(re.search(r'^#define FM_CONTROL_OPTIONS (\d+)$', limits, re.M)[1])


@pytest.mark.parametrize('firmware', FIRMWARES)
def test_every_choice_of_the_full_card_has_room(firmware):
    text = card_text(firmware)
    assert most_choices(text, button=False) <= most_choices(text) <= room()


def test_the_xs10_card_offers_its_located_counts():
    """X-S10 3.11: seven choices on COMMAND CONTROL and ten on REC BUTTON."""
    facts = json.loads((MODS / 'targets/xs10-311.json').read_text())['defines']
    text = card_text('xs10-311')
    assert most_choices(text, button=False) == int(facts['CONTROLS_COMMAND_CONTROL_CAPACITY'], 0) == 7
    assert most_choices(text) == int(facts['CONTROLS_FN1_BUTTON_CAPACITY'], 0) == 10


def test_one_more_declared_action_counts():
    size = 'FM_ACTION(halation_size, .label = "HALATION SIZE", .value = &size);'
    aspect = 'FM_ACTION(shape_aspect, .name = "aspect_ratio", .read = r, .assign = FM_ASSIGN_Q | FM_ASSIGN_CONTROL);'
    snap = '#define PLACES FM_ASSIGN_CONTROL\nFM_ACTION(snap_focus, .run = snap, .assign = PLACES);'
    assert most_choices('') == 1
    assert most_choices(size) == 2
    assert most_choices(size + aspect) == 3
    assert most_choices(aspect.replace(', .assign = FM_ASSIGN_Q | FM_ASSIGN_CONTROL', '')) == 1
    assert most_choices(size + snap) == 3
    assert most_choices(size + snap, button=False) == 2
    assert most_choices(size + snap.replace('FM_ASSIGN_CONTROL', 'FM_ASSIGN_FN')) == 2
