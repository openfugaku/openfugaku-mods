"""Save and recall contrasting MATTE configurations through C1 and C2."""
from tools.walkthroughs.card_json import card_json
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
from decomp.mods.recipes.walkthroughs._fixtures import files, filename
from decomp.mods.recipes.walkthroughs._helpers import (action, assigned_file, current_file, mapping,
                                                        open_favorite, open_root, status, wait_card)

from .basic import (MATTE_BORDER_10_PERCENT, _check_matte, _scene, _shot)


def _matte_card():
    card = files(7, legacy_count=1)
    for slot in (1, 2):
        path = 'FUJIMOD/CSETTING/' + filename(slot - 1)
        document = json.loads(card[path])
        document['matte'] = {'enabled': 'off'}
        card[path] = json.dumps(document).encode('ascii')
    settings = card_json(card['FUJIMOD/SETTINGS.JSN'])
    settings['recipes']['c3'] = filename(0, legacy=True)
    card['FUJIMOD/SETTINGS.JSN'] = json.dumps(settings, separators=(',', ':')).encode('ascii')
    return card


CARD = _matte_card()
CONFIGURATIONS = (
    dict(name='C1', slot=1, color='BLACK', color_choice=1, color_key='black',
         border='10%', border_choice=4, border_key='10_percent', border_value=MATTE_BORDER_10_PERCENT,
         shrink=True, ratio=(16, 9), ratio_choice=4),
    dict(name='C2', slot=2, color='50% GRAY', color_choice=2, color_key='gray_50',
         border='64 PX', border_choice=1, border_key='64_px', border_value=64,
         shrink=False, ratio=(4, 3), ratio_choice=6),
)
MATTE_SWITCH = 'matte_enabled'
MATTE_SHRINK = 'matte_shrink'


def _ratio(camera):
    return (camera.word('Matte_ratioWidth') & 0xffff, camera.word('Matte_ratioHeight') & 0xffff)


def _live(camera):
    return (camera.word('Matte_enabled'), camera.word('Matte_colorSetting'),
            camera.word('Matte_borderSetting'), camera.word('Matte_shrinkSetting'), _ratio(camera))


def _wanted(config):
    return (1, config['color_choice'], config['border_value'], int(config['shrink']), config['ratio'])


def _select(camera, guide, slot):
    open_root(camera, guide)
    if status(camera)['current'] >= 0:
        action(camera, guide, 'recipes_root_unselect')
        camera.wait_until(lambda: status(camera)['current'] == -1,
                          'CURRENT cleared before changing custom setting', seconds=10)
    open_favorite(camera, guide, slot)
    action(camera, guide, 'recipes_setting_select')
    expected = assigned_file(camera, slot)
    camera.wait_until(lambda: current_file(camera) == expected,
                      f'C{slot} applied', seconds=30)
    wait_card(camera, count=8)
    camera.return_to_shooting()


def _set_matte(camera, guide, config):
    shrink = int(config['shrink'])
    choices = (
        (MATTE_SWITCH, 1, 1, 'ON', 0),
        ('matte_color', config['color_choice'], config['color_choice'], config['color'], 1),
        (MATTE_SHRINK, shrink, shrink, 'ON' if shrink else 'OFF', 3),
        ('matte_border', config['border_value'], config['border_choice'], config['border'], 2),
        ('matte_ratio', config['ratio_choice'], config['ratio_choice'], '{}:{}'.format(*config['ratio']), 4),
    )
    for item, key, option, label, index in choices:
        apply_menu_choice(camera, guide, item, key, label, row_step=False, capture_commit=False)

        def verify(camera, guide, index=index, label=label):
            with guide.step(f'{label} is applied'):
                assert _live(camera)[index] == _wanted(config)[index]

        camera.verify_option(item + '_item', option, verify)

    with guide.step(f"Select all five MATTE controls for {config['name']}"):
        assert _live(camera) == _wanted(config)


def _save_changes(camera, guide, config):
    camera.return_to_shooting()
    open_root(camera, guide)
    open_favorite(camera, guide, config['slot'])
    action(camera, guide, 'recipes_setting_save_changes')
    wait_card(camera, count=8)
    path = 'FUJIMOD/CSETTING/' + filename(config['slot'] - 1)
    width, height = config['ratio']
    expected = dict(enabled='on', color=config['color_key'], border=config['border_key'],
                    shrink=config['shrink'], ratio=dict(width=width, height=height))
    camera.wait_until(lambda: json.loads(camera.card_file(path)).get('matte', {}).get('enabled') == 'on',
                      'MATTE saved to the custom setting file', seconds=15)
    saved = json.loads(camera.card_file(path))['matte']
    saved.setdefault('shrink', False)  # The recipe writer omits defaults.
    with guide.step(f"SAVE THE CHANGES stores all five {config['name']} controls"):
        assert {key: saved[key] for key in expected} == expected, saved


def _verify(camera, guide, config):
    slot = config['slot']
    color, border, shrink, ratio = (config['color'], config['border'],
                                   config['shrink'], config['ratio'])
    with guide.step(f"{config['name']} recalls all five MATTE settings"):
        assert current_file(camera) == filename(slot - 1)
        assert _live(camera) == _wanted(config)
    shot = _shot(camera, guide, f'Capture a photograph with {config["name"]} MATTE')
    geometry = _check_matte(shot, color, border, ratio=ratio, shrink=shrink)
    with guide.step(f"{config['name']} capture has the recalled border, color, fit and ratio"):
        assert shot['state']['enabled'] == 1
        assert shot['state']['colorSetting'] == config['color_choice']
        assert shot['state']['borderSetting'] == config['border_value']
        assert shot['state']['shrinkSetting'] == int(shrink)
        assert geometry['width'] >= geometry['content_width']


@needs_built('matte', 'recipes')
@still_capture_inputs
@card_files(CARD)
@walkthrough('Save the five MATTE controls in C1', role='test', feature='matte')
def matte_save_c1(camera, guide):
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    manual_focus(camera, guide)
    _scene(camera, guide)
    wait_card(camera, count=8)
    control_index = 10  # MATTE follows the ten existing SETTING CONTROL rows.
    with guide.step('MATTE defaults to FROM CUSTOM SETTING without a stored override'):
        assert camera.word(camera.symbols['FM_CustomSetting_global'] + 4 * control_index) == 0
        assert mapping(camera).get('setting_control', {}).get('matte', 'from_custom_setting') == \
            'from_custom_setting'
    _set_matte(camera, guide, CONFIGURATIONS[0])
    _save_changes(camera, guide, CONFIGURATIONS[0])


@walkthrough('Save the five MATTE controls in C2', start_from=matte_save_c1,
             role='test', feature='matte')
def matte_save_c2(camera, guide):
    config = CONFIGURATIONS[1]
    _select(camera, guide, config['slot'])
    apply_menu_choice(camera, guide, MATTE_SHRINK, 1, 'ON', row_step=False)
    _set_matte(camera, guide, config)
    _save_changes(camera, guide, config)


def _recall_and_capture(camera, guide, config):
    apply_menu_choice(camera, guide, MATTE_SWITCH, 0, 'OFF', row_step=False)
    other_shrink = int(not config['shrink'])
    apply_menu_choice(camera, guide, MATTE_SHRINK, other_shrink, 'ON' if other_shrink else 'OFF',
                      row_step=False)
    assert _live(camera)[0] == 0 and _live(camera)[3] == other_shrink
    _select(camera, guide, config['slot'])
    _verify(camera, guide, config)


@walkthrough('Recall C1 and capture with its MATTE', start_from=matte_save_c2,
             role='test', feature='matte')
def matte_recall_c1(camera, guide):
    _recall_and_capture(camera, guide, CONFIGURATIONS[0])


@walkthrough('Recall C2, capture with its MATTE, and recall a legacy file',
             start_from=matte_recall_c1, role='test', feature='matte')
def matte_custom_settings(camera, guide):
    _recall_and_capture(camera, guide, CONFIGURATIONS[1])
    _select(camera, guide, 3)
    legacy = card_json(camera.card_file('FUJIMOD/RECIPES/' + filename(0, legacy=True)))
    with guide.step('The legacy C3 file has no MATTE fields and recall preserves the five live values'):
        assert 'matte' not in legacy
        assert _live(camera) == _wanted(CONFIGURATIONS[-1])
    camera.return_to_shooting()
