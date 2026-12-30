"""BUTTON/DIAL SETTING > DIAL SETTING, the page X-Processor Pro bodies draw for the dials and levers.

The page is one drawing with its own focus (focalized-ui/xpp/dial_setting.c), so a guide reads its state from
`Focalized_dialSetting` and moves by native keys. The action sheet lists the control's stock function, then the actions this
build offers the control, by name."""
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files

OPENER = 'controls_item'
STATE = 'Focalized_dialSetting'
FIELDS = ('open', 'screen', 'row', 'place', 'position', 'focus', 'slot', 'sheet', 'choices', 'choice')
OVERVIEW, EDITOR, COMMAND = range(3)
SHEET_GONE, SHEET_SHOWN = 0, 1
FRONT_TURN = 0      # the first slot of the COMMAND DIALS page


def state(camera):
    raw = bytes(camera.board.read_memory(camera.symbols[STATE], 4 + len(FIELDS), 0))
    return dict(zip(('passes', *FIELDS), struct.unpack(f'<I{len(FIELDS)}B', raw)))


def wait(camera, description, **wanted):
    def reached():
        current = state(camera)
        return current if all(current[name] == value for name, value in wanted.items()) else None
    return camera.wait_until(reached, f'DIAL SETTING: {description}', seconds=5)


def press(camera, key, description, **wanted):
    camera.press(key, navigation=True, capture=False)
    return wait(camera, description, **wanted)


def sheet_labels(camera, title):
    """The action names the open sheet lists from its first row, as far as it shows them."""
    texts = [text for text in drawn_texts(camera.board, camera.symbols) if text and not _icon(text)]
    # The page beneath names the control as well: the sheet's own title is the last.
    listed = texts[len(texts) - texts[::-1].index(title):]
    # The camera's own function comes first by its name, with STOCK as the row's value.
    return [text for text in listed if text != 'STOCK']


def _icon(text):
    return '\uf000' <= text[0] <= '\uf8ff'


def slot_value(camera, title):
    """What the COMMAND DIALS page shows beside a control: words, or the action's icon."""
    texts = drawn_texts(camera.board, camera.symbols)
    # The strip follows the marked control's name in full: "F TURN: APERTURE".
    line = next(at for at, text in enumerate(texts) if text.startswith(title + ': '))
    return texts[texts.index(title, line) + 1]


def open_command_dials(camera, guide):
    with guide.step(t'Choose {ref(menu=OPENER).path()}'):
        camera.select_menu_item(ref(menu=OPENER))
    camera.press('ok', navigation=True, capture=False)
    current = wait(camera, 'the overview', open=1, screen=OVERVIEW)
    with guide.step('Move to CMD DIALS'):
        while 'FRONT AND REAR COMMAND DIALS' not in drawn_texts(camera.board, camera.symbols):
            current = press(camera, 'down', 'the next control', row=current['row'] + 1)
    with guide.step('Press MENU/OK to open COMMAND DIALS'):
        press(camera, 'ok', 'COMMAND DIALS', screen=COMMAND, slot=FRONT_TURN)


@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@needs_linked(OPENER, STATE)
@walkthrough('Assign DYNAMIC RANGE to the front command dial in DIAL SETTING', role='test',
             feature='unlocked_controls')
def front_drange(camera, guide):
    """The page shows the new action and it stays saved. Turning the dial is not covered: no
    X-Processor Pro catalog locates a command dial's decoder, so the emulator cannot turn one."""
    camera.set_focus_mode('mf')
    open_command_dials(camera, guide)
    current = press(camera, 'ok', 'the action sheet', sheet=SHEET_SHOWN)
    target = sheet_labels(camera, 'F TURN').index('D RANGE')
    texts = drawn_texts(camera.board, camera.symbols)
    icon = texts[texts.index('D RANGE') + 1]
    assert _icon(icon) and slot_value(camera, 'F TURN') == 'APERTURE', texts
    with guide.step('Choose D RANGE for the front command dial'):
        while current['choice'] < target:
            current = press(camera, 'down', 'the next action', choice=current['choice'] + 1)
        assert current['choice'] == target, current
    with guide.step('Press MENU/OK to set it'):
        press(camera, 'ok', 'the sheet closed', sheet=SHEET_GONE)
        assert slot_value(camera, 'F TURN') == icon, drawn_texts(camera.board, camera.symbols)
    camera.return_to_shooting()

    def saved():
        document = saved_settings.saved(camera)
        dial = document.get('controls', {}).get('dial', {}) if isinstance(document, dict) else {}
        return dial.get('command_control', {}).get('action') == 'drange'
    camera.wait_until(saved, 'D RANGE saved for the front command dial', seconds=15)
