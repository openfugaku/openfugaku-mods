"""X-T3 5.11: MOVIE SETTING > NO LIMIT in the Focal menu, both values through the keypad.

The row sits below MOVIE MODE. Each choice is applied with MENU/OK, the row shows it, the mod's own state
(no_limit_on) follows it, and the value reaches FUJIMOD/SETTINGS.JSN:
ON saves `"no_limit": {"on": true}` and OFF saves the section empty."""
import json

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

TAB = 'MOVIE SETTING'
VALUES = ('OFF', 'ON')


def _saved(camera):
    """The saved no_limit state: 1 or 0, or None while the file is not readable yet."""
    from tools.emulator.prepare.card import CardBusy, InvalidFile
    try:
        section = json.loads(camera.card_file('FUJIMOD/SETTINGS.JSN')).get('no_limit', {})
    except (CardBusy, InvalidFile, FileNotFoundError, json.JSONDecodeError):
        return None
    return int(bool(section.get('on', False)))


def _applied(camera):
    """The mod's state once its saved copy agrees: the setting is applied and persisted."""
    camera.wait_until(lambda: _saved(camera) == nav.mod_int(camera, 'no_limit_on'),
                      'NO LIMIT saved to SETTINGS.JSN', instruction_limit=2_400_000_000)
    return nav.mod_int(camera, 'no_limit_on')


@walkthrough('Choose NO LIMIT on the X-T3', role='test')
def no_limit_row(camera, guide):
    nav.open_page(camera)
    titles = nav.tab_titles(camera)
    assert TAB in titles, titles
    nav.rail_to(camera, titles.index(TAB))
    labels = [name for name, _ in nav.window(camera)]
    assert 'MOVIE MODE' in labels and 'NO LIMIT' in labels, labels
    assert nav.state(camera).top == 0 and labels.index('NO LIMIT') == labels.index('MOVIE MODE') + 1, labels
    choices = nav.walk_picker(camera, guide, 'NO LIMIT', lambda: _applied(camera), lambda index: index)
    assert tuple(choices) == VALUES, choices
    assert nav.mod_int(camera, 'no_limit_on') == 0 and _saved(camera) == 0
    nav.close_page(camera)
    assert camera.focal_health().error == 0
