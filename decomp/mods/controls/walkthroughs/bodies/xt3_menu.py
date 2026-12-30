"""X-T3 5.11: SET UP > BUTTON/DIAL SETTING > one row per body control in the Focal menu, and what each binding does.

The rows are the catalog's controls (lib/bindings/xpp/xt3-511.json). Every FUNCTION choice (DEFAULT, the checked stock
pickers, the mod actions) is applied through the keypad once, on some row; each commit checks the row and the
controls.dial section of FUJIMOD/SETTINGS.JSN. Behavior is asserted on the shooting screen: the front and rear dials and
each drivable button bound to ISO change the stock ISO value, DEFAULT hands a control
back to stock, SHUTTER posts the stock S1/S2 key events, MOVIE REC starts and stops a recording that saves a movie,
and a button bound to ASPECT RATIO, SURROUND VIEW or NEXT FRAMING GUIDELINE steps that setting.

The position controls (EV, ISO, shutter and metering dials, focus mode selector, drive dial) open a page of FUNCTION
and one value row per notch, captioned with the catalog's notch labels; their notch rows show once a FUNCTION with
values is chosen. Per control, one guide binds the dial and checks the page: the notch labels, the default value of
every notch, a changed notch value (row and SETTINGS.JSN controls.dial positions) and the same page reopened. A second
guide turns the dial with `camera.set_position`: bound to its own action (EV compensation, ISO, shutter speed,
metering) the stock value follows the notch's changed value; reassigned to another action the notch applies that
action's changed value while stock's own setting stays where it was (EV reads zero); DEFAULT hands the dial back, so
the stock setting follows the notch natively and the other action stays put. EXPOSURE COMP. and SHUTTER SPEED,
bound to buttons and the rear dial, change nothing while their dials rest on a number (off C and T), and the dials
still set stock afterwards; at T one press moves one shutter speed. Every other row is one picker.
The X-T3 menus have no ISO, EXPOSURE COMP., SHUTTER SPEED or PHOTOMETRY row, so the stock values are read from RAM as
stock keys: the INPUT bytes of ui_input_settings (input-setting-fields.json), converted as
setp_effective_get converts them; a notch value's key is the one SETTINGS.JSN saves for it.
SHUTTER is checked at the key-event level only: the emulator has no still-capture model yet.
MOVIE REC runs on the declared movie recording bench (XT3_MOVIE_RECORDING=1)."""
import json
import struct
from pathlib import Path

from fujimod.walkthroughs import walkthrough

from decomp.mods.lib.bindings.xpp.catalog import STOCK_ACTION_LABELS
from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs import stock_settings
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.framing.outcomes import ASPECTS
from tools.walkthroughs.saved_settings import section

LIB = Path(__file__).resolve().parents[3] / 'lib/bindings/xpp'
CONTROLS = json.loads((LIB / 'xt3-511.json').read_text())['controls']
STOCK_ACTIONS = {action['id']: action
                 for action in json.loads((LIB / 'xt3-511-actions.generated.json').read_text())['stock_actions']}
STOCK_IDS = list(STOCK_ACTIONS)
LABEL = {control['id']: control['label'] for control in CONTROLS}
INDEX = {control['id']: index for index, control in enumerate(CONTROLS)}

SET_UP = 5
GROUP = 'BUTTON/DIAL SETTING'
HEADING = 'UNLOCKED CONTROLS'
QUICK_ROW = LABEL['quick_menu_button']
QUICK_DEFAULT = 'QUICK MENU'        # the Q BUTTON row names its stock function; every other row says DEFAULT
STOCK_NAME = {STOCK_ACTION_LABELS[identifier]: identifier for identifier in STOCK_IDS}
MOD_NAME = {'SHUTTER': 'shutter', 'MOVIE REC': 'movie_rec', 'ASPECT RATIO': 'aspect_ratio',
            'SURROUND VIEW': 'surround_view', 'NEXT FRAMING GUIDELINE': 'next_framing_guideline',
            'NEXT PHOTOMETRY': 'next_photometry', 'RAW VIEW ASSIST': 'raw_view', 'SNAP FOCUS': 'snap_focus'}
REQUIRED_MOD_ACTIONS = ('SHUTTER', 'MOVIE REC')
SAVED_NAME = {'DEFAULT': 'stock', **STOCK_NAME, **MOD_NAME}    # the saved controls.dial action of a FUNCTION choice

# The walkthrough input of each drivable control (firmware/xt3/5.11/walkthrough.json inputs.bindings) and the
# command dials' declared names. The dial presses use their walkthrough input names.
BUTTON_INPUT = {'fn1_button': 'fn1', 'fn2_button': 'fn2', 'ae_lock_button': 'ae_lock', 'af_lock_button': 'af_lock',
                'quick_menu_button': 'quick', 'selector_up_button': 'up', 'selector_right_button': 'right',
                'selector_down_button': 'down', 'selector_left_button': 'left', 'focus_stick_press': 'focus_press'}
DIAL_INPUT = {'command_control': 'front_command_dial', 'command_dial': 'rear_command_dial'}
PRESS_INPUT = {'command_control_press': 'front_dial_press', 'command_dial_press': 'rear_dial_press'}
POSITION_DEFAULTS = json.loads((LIB / 'xt3-511.json').read_text())['position_defaults']
POSITIONS = [control['id'] for control in CONTROLS if control['kind'] == 'position']
OWN_ACTION = {control: POSITION_DEFAULTS[control]['action'] for control in POSITIONS if control in POSITION_DEFAULTS}
# The action each position control is reassigned to; the ISO dial moves to EV compensation, every other one to ISO.
OTHER_ACTION = {control: 'exposure_compensation' if OWN_ACTION.get(control) == 'iso' else 'iso' for control in POSITIONS}
FUNCTION_ROW = 'FUNCTION'
assert set(BUTTON_INPUT) | set(DIAL_INPUT) | set(PRESS_INPUT) | set(POSITIONS) == set(LABEL)

STOCK_ACTION = 'iso'                # the stock value the bound controls step
STOCK_ROW = STOCK_ACTION_LABELS[STOCK_ACTION]
# The ui_input_settings field holding each stock value the guides read. ISO, EXPOSURE COMP. and PHOTOMETRY hold INPUT
# codes, which setp_effective_get converts to the setting's key; the INPUT shutter's low byte is the shutter code stock
# shoots and shows, the key itself.
STOCK_FIELDS = {'iso': 'iso', 'exposure_compensation': 'exposure', 'photometrymode': 'photometry',
                'shutter_speed': 'shutter_speed'}
CODED = ('iso', 'exposure_compensation', 'photometrymode')
CONVERSION_END = (0xffff,) * 4      # the conversion table's end row (0xff8288)
ROW_STOCK_ACTIONS = len(CONTROLS) - len(POSITIONS)   # the row guide binds this many stock actions, one per row
BATCH = 4                           # stock FUNCTION choices per guide
PICKER_QUIET = 60_000_000           # the picker slides in after it opens
HOLD_TICKS = 54_000_000             # one camera second
MOVIE_SECONDS = 1.0
MOVIE_LIMIT = 20_000_000_000        # the firmware takes seconds to close the movie file
SHUTTER_COUNTS = 'bindings_stock_key_action_counts'     # SHUTTER presses begun, full presses refused, MOVIE REC presses
STOCK_KEY_COUNTS = 'xpp_stock_key_counts'               # the stock key injector's posts (lib/menu/xpp/post.c)


def _saved(camera):
    """The controls.dial section SETTINGS.JSN holds; empty until the first save."""
    return (section(camera, 'controls', {}) or {}).get('dial', {})


def _saved_action(camera, control):
    return _saved(camera).get(control, {}).get('action', 'stock')


def _action_keys(action):
    """The keys of a stock action's values in the order its pickers list them (lib/bindings/xpp/xt3.py): an ISO-like
    action's numbered keys, then its captioned picker rows (their conversion keys); every other action's row keys.
    A key is word 0 of a conversion row, as stock stores it, never the row's index."""
    entry = STOCK_ACTIONS[action]
    groups = set(entry.get('group_row_keys', ()))
    return entry.get('number_keys', []) + entry.get(
        'auto_keys', [key for key in entry['row_keys'] if key not in groups])


def _conversion(camera, setting):
    """Stock's conversion rows of `setting` (setp_conv_tables, four signed words a row), as 0xff8288 walks them."""
    table = camera.u32(camera.symbols['setp_conv_tables'] + 4 * setting)
    assert table, ('no conversion table', setting)
    rows = []
    while (row := struct.unpack('<4i', camera.read(table + 16 * len(rows), 16))) != CONVERSION_END:
        rows.append(row)
    return rows


class Rows:
    """The BUTTON/DIAL SETTING rows of one guide: opens the page, applies FUNCTION choices, reads the stock value."""

    def __init__(self, camera, guide):
        self.camera, self.guide = camera, guide
        self.choices = {}           # the FUNCTION list of a picker row and of a position page, read once per guide
        self.keys = {}              # each stock action's {value caption: key}, from the pickers this guide opened

    # Navigation

    def group(self):
        """REC to SET UP > BUTTON/DIAL SETTING."""
        nav.open_page(self.camera)
        nav.rail_to(self.camera, SET_UP)
        nav.enter_group(self.camera, GROUP)

    def read_choices(self, page):
        """The FUNCTION list of the open picker, with its stock function named DEFAULT (the Q BUTTON row says
        QUICK MENU); asserts it holds every action this guide set promises. A position page lists the actions its
        dials use; the mod actions are the buttons'."""
        labels = nav.picker_choices(self.camera)
        assert labels[0] in ('DEFAULT', QUICK_DEFAULT), labels
        labels[0] = 'DEFAULT'
        assert len(set(labels)) == len(labels), labels
        if page:
            used = {STOCK_ACTION_LABELS[action] for action in [*OWN_ACTION.values(), *OTHER_ACTION.values()]}
            assert used <= set(labels), labels
        else:
            assert set(STOCK_NAME) <= set(labels) and set(REQUIRED_MOD_ACTIONS) <= set(labels), labels
        unknown = set(labels) - set(SAVED_NAME)
        assert not unknown, ('a FUNCTION choice has no saved action name', unknown)
        return labels

    # Applying a choice

    def pick(self, index, captions, step, wait_for):
        """Apply choice `index` of the open picker (captioned one of `captions`); `wait_for` holds once it took effect."""
        camera = self.camera
        nav.move_choice(camera, index)
        item, key = nav.picker_item(camera), nav.state(camera).choice_key
        with self.guide.step(f'Choose {step}'):
            camera.settle(PICKER_QUIET)
            assert nav.choice_label(camera) in captions, (step, captions, nav.choice_label(camera))
        nav.apply_choice(camera, index)

        def verify(camera, guide):
            with guide.step(f'View {step}'):
                wait_for()
        if item is None:
            verify(camera, self.guide)
        else:
            camera.verify_option(item, key, verify)

    def commit(self, control, choice):
        """Apply `choice` on the row of `control` from the open group (a position control: on its page's FUNCTION
        row); checks the row and the saved action."""
        row, camera = LABEL[control], self.camera
        page = control in POSITIONS
        target = FUNCTION_ROW if page else row
        if page:
            nav.enter_group(camera, row)
        nav.open_picker(camera, target)
        if page not in self.choices:
            self.choices[page] = self.read_choices(page)
        index = self.choices[page].index(choice)
        shown = QUICK_DEFAULT if choice == 'DEFAULT' and row == QUICK_ROW else choice

        def took_effect():
            nav.wait_row_shows(camera, target, shown)
            camera.wait_until(lambda: _saved_action(camera, control) == SAVED_NAME[choice],
                              f'SETTINGS.JSN to save {row} as {choice}')
        self.pick(index, (choice, shown), f'{row} > {shown}', took_effect)
        if page:
            nav.leave_group(camera)
            nav.wait_row_shows(camera, row, shown)

    def bind(self, assignments):
        """From REC: apply each (control, choice) in one visit of the page, then return to REC."""
        self.group()
        for control, choice in assignments:
            self.commit(control, choice)
        nav.close_page(self.camera)
        assert self.camera.focal_health().error == 0

    # Stock value

    def stock_value(self, action=STOCK_ACTION):
        """The key stock holds for `action` (ISO by default), read from its ui_input_settings byte the way
        setp_effective_get reads it: an INPUT code is the row whose third column holds it."""
        camera = self.camera
        value = stock_settings.value(camera, STOCK_FIELDS[action])
        if action not in CODED:
            return value
        keys = [row[0] for row in _conversion(camera, STOCK_ACTIONS[action]['setting']) if row[2] == value]
        assert keys, (action, value)
        return keys[0]

    def steady_value(self, action=STOCK_ACTION):
        """The stock value after a quiet period, for checks that it stayed."""
        self.camera.settle(PICKER_QUIET)
        return self.stock_value(action)

    def await_change(self, before, what):
        """The stock value once it differs from `before` after `what`."""
        self.camera.wait_until(lambda: self.stock_value() != before, f'{what} to change {STOCK_ROW} from {before}')
        return self.stock_value()

    def await_value(self, action, expected, what):
        """Run until stock holds key `expected` for `action` (stock applies a dial position in idle REC)."""
        self.camera.wait_until(lambda: self.stock_value(action) == expected,
                               f'{what} to set {STOCK_ACTION_LABELS[action]} to key {expected}')

    def binding(self, control):
        """The binding of `control` in RAM (0 is stock)."""
        return self.camera.u32(self.camera.mod_address('fujimod_bindings') + 4 * INDEX[control])


def _press_steps(rows, controls, title):
    """Press each control (all bound to ISO) on the shooting screen; every press steps the stock value."""
    camera = rows.camera
    for control in controls:
        before = rows.stock_value()
        with rows.guide.step(f'{title} {LABEL[control]}'):
            camera.press(BUTTON_INPUT[control], until=False, description=f'{LABEL[control]} to step {STOCK_ROW}')
            after = rows.await_change(before, LABEL[control])
            assert not nav.page_open(camera) and camera.menu_open() == 0, (control, camera.state())
        assert after != before


def _stored_by_stock(rows, action):
    """Turn the dial that sets `action` natively to its declared stock_position (xt3-511.json position_defaults),
    the notch where the catalog says stock uses the value the action stores: on a value notch stock takes the dial's
    value, so an applied value reads back as the dial's and is rolled back."""
    for control, defaults in POSITION_DEFAULTS.items():
        if defaults['action'] == action and 'stock_position' in defaults:
            if rows.camera.control_position(control) != defaults['stock_position']:
                with rows.guide.step(f'Turn {LABEL[control]} to {defaults["stock_position"]}'):
                    rows.camera.set_position(control, defaults['stock_position'],
                                             description=f'{LABEL[control]} to {defaults["stock_position"]}')


def _compensation_applies(rows, control):
    """Stock ignores exposure compensation in manual exposure unless ISO is AUTO (0x1029f14 takes the default for
    program 0x24 with a fixed INPUT ISO), and the boot program is manual. Turn SHUTTER DIAL to A, aperture priority,
    unless it is `control`, the dial the guide turns."""
    dial = 'shutter_speed_dial'
    if control != dial and rows.camera.control_position(dial) != 'A':
        with rows.guide.step(f'Turn {LABEL[dial]} to A'):
            rows.camera.set_position(dial, 'A', description=f'{LABEL[dial]} to A')


ISO_ROOM = 6


def _bind_iso(rows, controls):
    """Bind `controls` and FRONT DIAL to ISO, then turn FRONT DIAL ISO_ROOM steps away from the boot ISO, AUTO3,
    the last ISO value, where a further step up is refused; every bound step and press then has a value to reach."""
    _stored_by_stock(rows, 'iso')
    rows.bind([(control, STOCK_ACTION_LABELS['iso']) for control in dict.fromkeys([*controls, 'command_control'])])
    for control in controls:
        assert rows.binding(control) != 0, control
    for _ in range(ISO_ROOM):
        before = rows.stock_value()
        with rows.guide.step(f'Turn {LABEL["command_control"]} away from the last {STOCK_ROW}'):
            rows.camera.turn_dial(DIAL_INPUT['command_control'], 1, description=f'{LABEL["command_control"]} to step {STOCK_ROW}')
            rows.await_change(before, LABEL['command_control'])


# Rows and FUNCTION choices

@walkthrough('Open every X-T3 control row and bind each to a stock action', role='test')
def control_rows(camera, guide):
    rows = Rows(camera, guide)
    rows.group()
    labels = nav.row_labels(camera)
    assert labels[-len(CONTROLS) - 1:] == [HEADING, *LABEL.values()], labels
    values = nav.row_values(camera, list(LABEL.values()))
    assert values == {label: QUICK_DEFAULT if label == QUICK_ROW else 'DEFAULT' for label in LABEL.values()}, values
    pickers = [control for control in LABEL if control not in POSITIONS]
    for control, identifier in zip(pickers, STOCK_IDS[:ROW_STOCK_ACTIONS]):
        rows.commit(control, STOCK_ACTION_LABELS[identifier])
    nav.close_page(camera)
    saved = {control: _saved_action(camera, control) for control in pickers}
    assert saved == dict(zip(pickers, STOCK_IDS[:ROW_STOCK_ACTIONS])), saved
    assert not any(_saved_action(camera, control) != 'stock' for control in POSITIONS)


def _functions(first, stop):
    """FUNCTION choices of the stock actions not bound by `control_rows`, `first` to `stop`, on the Fn1 BUTTON row."""
    @walkthrough(f'Bind Fn1 BUTTON to stock actions {first + 1}-{stop}', role='test')
    def choices(camera, guide):
        rows = Rows(camera, guide)
        rows.group()
        for identifier in STOCK_IDS[first:stop]:
            rows.commit('fn1_button', STOCK_ACTION_LABELS[identifier])
        nav.close_page(camera)
    choices.walkthrough_factory = True
    return choices


for _first in range(ROW_STOCK_ACTIONS, len(STOCK_IDS), BATCH):
    _stop = min(_first + BATCH, len(STOCK_IDS))
    globals()[f'stock_functions_{_first + 1:02d}_{_stop:02d}'] = _functions(_first, _stop)
del _first, _stop


@walkthrough('Bind Fn1 BUTTON to every mod action, then back to DEFAULT', role='test')
def mod_functions(camera, guide):
    rows = Rows(camera, guide)
    rows.group()
    nav.open_picker(camera, LABEL['fn1_button'])
    rows.choices[False] = rows.read_choices(False)
    nav.close_page(camera)
    mods = [label for label in rows.choices[False] if label not in STOCK_NAME and label != 'DEFAULT']
    assert set(REQUIRED_MOD_ACTIONS) <= set(mods), mods
    rows.bind([('fn1_button', label) for label in mods] + [('fn1_button', 'DEFAULT')])
    assert rows.binding('fn1_button') == 0


# The mod settings a bound button steps (lib/bindings/xpp/declared.c): the control, the setting's linked variable and
# its values in list order. ASPECT RATIO lists the shared presets and 21:9, widest first. FRAMING GUIDELINE's variable
# holds the guide type, -1 for STOCK GUIDE and 4 to 9 for the mod guides.
WIDE_21_9 = 7 | 3 << 16
ASPECT_CODES = sorted([*(aspect.code for aspect in ASPECTS), WIDE_21_9],
                      key=lambda code: (code & 0xffff) / (code >> 16), reverse=True)
SETTING_BUTTONS = {'ASPECT RATIO': ('fn1_button', 'shape_aspect_ratio', ASPECT_CODES),
                   'SURROUND VIEW': ('fn2_button', 'shape_surround_view', [0, 1, 2]),
                   'NEXT FRAMING GUIDELINE': ('ae_lock_button', 'shape_guide', [-1, 4, 5, 6, 7, 8, 9])}


def _setting(camera, name):
    return int.from_bytes(camera.read(camera.mod_address(name), 4), 'little', signed=True)


@needs_built('aspect-ratio', 'surround-view', 'framing-guideline')
@walkthrough('Step ASPECT RATIO, SURROUND VIEW and FRAMING GUIDELINE with bound buttons', role='test')
def mod_setting_buttons(camera, guide):
    rows = Rows(camera, guide)
    rows.bind([(control, label) for label, (control, _, _) in SETTING_BUTTONS.items()])
    assert set(SETTING_BUTTONS) <= set(rows.choices[False]), rows.choices[False]
    for label, (control, name, values) in SETTING_BUTTONS.items():
        assert rows.binding(control) != 0, control
        for _ in range(2):
            before = _setting(camera, name)
            expected = values[(values.index(before) + 1) % len(values)]
            with guide.step(f'Press {LABEL[control]} for {label}'):
                camera.press(BUTTON_INPUT[control], until=False, description=f'{LABEL[control]} to step {label}')
                camera.wait_until(lambda name=name, expected=expected: _setting(camera, name) == expected,
                                  f'{label} to step from {before} to {expected}')
                assert not nav.page_open(camera) and camera.menu_open() == 0, (control, camera.state())
    rows.bind([(control, 'DEFAULT') for control, _, _ in SETTING_BUTTONS.values()])
    assert not any(rows.binding(control) for control, _, _ in SETTING_BUTTONS.values())


# Position controls

def _saved_position(camera, control, index):
    """The value name SETTINGS.JSN holds for notch `index` of `control`; None while it holds none."""
    positions = _saved(camera).get(control, {}).get('positions', [])
    return positions[index] if index < len(positions) else None


def _digits(text):
    return ''.join(character for character in text if character.isdigit())


def _assignable(camera, control):
    """The notches the page lists, in saved order: the body catalog's positions without the declaration's
    native_positions (the drive dial's movie notch stays stock's), ordered by its position_order when it gives one
    (lib/bindings/xpp/xt3.py)."""
    row = next(row for row in CONTROLS if row['id'] == control)
    positions = {position['id']: position for position in camera.control_positions(control)}
    order = row.get('position_order') or [name for name in positions if name not in row.get('native_positions', {})]
    return [positions[name] for name in order]


def _notch_labels(camera, control):
    """The page's notch captions, as the generated control catalog writes them: the declaration's
    position_captions by position id when it gives them, else the position ids."""
    captions = next(row.get('position_captions') for row in CONTROLS if row['id'] == control)
    return [captions[position['id']] if captions else position['id'] for position in _assignable(camera, control)]


def _notch_values(camera, count):
    """The value of each notch row of the open page, read by position (two notches may share a label)."""
    values = []
    for index in range(count):
        nav.goto_index(camera, 1 + index)
        values.append(nav.focused(camera)[1])
    return values


# The ISO dial's extended notch H (25600). In the boot program stock kept the INPUT ISO when the COMMAND ISO was
# applied as 25600 or 51200 (emulator runs), so the guides apply standard sensitivities only. L is native
# (xt3-511.json native_positions) and has no saved slot.
EXTENDED_ISO_NOTCHES = ('H',)


def _settable(camera, action, key):
    """Whether `key` is a value stock takes for `action` wherever its dial rests: one that a standard notch of the
    action's own dial selects natively (xt3-511.json position_defaults; the ISO dial's EXTENDED_ISO_NOTCHES and the
    shutter dial's B, code -1, aside). Stock refuses the others there: extended ISO through ISO DIAL SETTING (A)
    COMMAND, and shutter codes outside the range its absolute shutter set accepts at T (0x101d7ec..0x101d9a4),
    which the adapter refuses. An action no dial sets natively takes all of its values."""
    control, defaults = next(((control, defaults) for control, defaults in POSITION_DEFAULTS.items()
                              if defaults['action'] == action), (None, None))
    if defaults is None:
        return True
    ids = [position['id'] for position in camera.control_positions(control)]
    return key in {value for position, value in zip(ids, defaults['values'])
                   if position not in EXTENDED_ISO_NOTCHES or action != 'iso'
                   if action != 'shutter_speed' or value < 0x80}


def _choose_notch(rows, control, index, avoid):
    """Set notch `index` of the open page to the first settable value (_settable) whose key is not in `avoid` and
    that is not its current one; the row and SETTINGS.JSN follow, and SETTINGS.JSN saves the key the picker lists at
    that place. Returns (the value's caption, its key)."""
    camera = rows.camera
    nav.goto_index(camera, 1 + index)
    current = nav.focused(camera)[1]
    camera.press('menu_ok', until=lambda: nav.state(camera).picker == 1, description=f'the picker of notch {index}')
    captions = nav.picker_choices(camera)
    action = _saved_action(camera, control)
    keys = _action_keys(action)
    assert len(keys) == len(captions) == len(set(captions)), (control, keys, captions)
    rows.keys[action] = dict(zip(captions, keys))
    choice = next(position for position, caption in enumerate(captions)
                  if keys[position] not in avoid and caption != current and _settable(camera, action, keys[position]))
    before = _saved_position(camera, control, index)

    def took_effect():
        camera.wait_until(lambda: nav.focused(camera)[1] == captions[choice], f'notch {index} to show {captions[choice]}')
        camera.wait_until(lambda: _saved_position(camera, control, index) not in (None, before),
                          f'SETTINGS.JSN to save notch {index} of {LABEL[control]}')
    rows.pick(choice, (captions[choice],), f'{_notch_labels(camera, control)[index]} > {captions[choice]}', took_effect)
    assert _saved_position(camera, control, index) == str(keys[choice]), (control, index, keys[choice])
    return captions[choice], keys[choice]


def _visit(rows, control, notches=(), avoid=()):
    """From REC: open the page of `control`, assert its rows and read every notch's value, change the `notches`
    to values whose keys are apart from `avoid` and each other, and return to REC. Returns (the values read first,
    {notch: (changed caption, its key)})."""
    camera = rows.camera
    labels = _notch_labels(camera, control)
    rows.group()
    nav.enter_group(camera, LABEL[control])
    assert nav.row_labels(camera) == [FUNCTION_ROW, *labels], nav.row_labels(camera)
    values = _notch_values(camera, len(labels))
    assert all(values), values
    changed = {}
    for index in notches:
        changed[index] = _choose_notch(rows, control, index, {*avoid, *(key for _, key in changed.values())})
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    return values, changed


def _notches(camera, control):
    """Two notches of `control` other than the one its dial rests on, among those the catalog gives a key (the
    emulator turns the dial only to those)."""
    positions = _assignable(camera, control)
    resting = camera.control_position(control)
    free = [index for index, position in enumerate(positions) if position['id'] != resting and position['key']]
    return free[len(free) // 3], free[2 * len(free) // 3]


def _turn(rows, control, notch, applies=None):
    """Turn `control` to `notch`. Unbound, stock's key bitmap shows the turn; bound, the bindings engine consumes
    it, so the turn is complete once stock holds `applies`, the (action, key) the notch applies."""
    camera = rows.camera
    position, caption = _assignable(camera, control)[notch], _notch_labels(camera, control)[notch]
    until, description = None, f'{LABEL[control]} to {caption}'
    if applies is not None:
        action, key = applies
        until = lambda: rows.stock_value(action) == key
        description += f' to set {STOCK_ACTION_LABELS[action]} to key {key}'
    with rows.guide.step(f'Turn {LABEL[control]} to {caption}'):
        camera.set_position(control, position['id'], until=until, description=description)


def _position_pages(control):
    """The page of one position control, bound to its own action (ISO where it has none)."""
    action = STOCK_ACTION_LABELS[OWN_ACTION.get(control, 'iso')]

    @walkthrough(f'Open the {LABEL[control]} page, bind {action} and change a notch value', role='test')
    def page(camera, guide):
        rows = Rows(camera, guide)
        rows.bind([(control, action)])
        assert rows.binding(control) != 0
        notch = _notches(camera, control)[0]
        defaults, changed = _visit(rows, control, [notch])
        if control in POSITION_DEFAULTS:
            assert len(set(defaults)) == len(set(POSITION_DEFAULTS[control]['values'])), defaults
        if OWN_ACTION.get(control) == 'iso':
            for label, value in zip(_notch_labels(camera, control), defaults):
                if _digits(label):
                    assert _digits(value) == _digits(label), (label, value)
        assert _saved(camera)[control]['action'] == OWN_ACTION.get(control, 'iso')
        reread, _ = _visit(rows, control)
        assert reread[notch] == changed[notch][0], (reread, changed)
        assert reread[:notch] + reread[notch + 1:] == defaults[:notch] + defaults[notch + 1:]
    page.walkthrough_factory = True
    return page


def _position_dial(control):
    """Turn one position control: its own action follows a changed notch, a reassigned dial applies the other
    action's changed values and leaves stock's own setting alone, and DEFAULT hands the dial back."""
    other = STOCK_ACTION_LABELS[OTHER_ACTION[control]]
    own = OWN_ACTION.get(control)

    @walkthrough(f'Turn {LABEL[control]} bound to its action, to {other}, then back to DEFAULT', role='test')
    def dial(camera, guide):
        rows = Rows(camera, guide)
        first, second = _notches(camera, control)
        mapped = OTHER_ACTION[control]
        defaults = None
        if own:
            if own == 'exposure_compensation':
                _compensation_applies(rows, control)
            rows.bind([(control, STOCK_ACTION_LABELS[own])])
            before = rows.stock_value(own)
            defaults, changed = _visit(rows, control, [first, second], avoid={before})
            for notch in (first, second, first):
                _turn(rows, control, notch, (own, changed[notch][1]))
        _stored_by_stock(rows, mapped)
        if mapped == 'exposure_compensation':
            _compensation_applies(rows, control)
        rows.bind([(control, other)])
        assert rows.binding(control) != 0
        neutral = rows.steady_value(own) if own else None
        if own == 'exposure_compensation':          # stock's EV reads 0 under another action
            assert [row[3] for row in _conversion(camera, STOCK_ACTIONS[own]['setting']) if row[0] == neutral] == [0], neutral
        start = rows.stock_value(mapped)
        _, changed = _visit(rows, control, [first, second], avoid={start})
        for notch in (first, second, first):
            _turn(rows, control, notch, (mapped, changed[notch][1]))
            if own:
                assert rows.stock_value(own) == neutral, (control, neutral)
        held = rows.steady_value(mapped)
        rows.bind([(control, 'DEFAULT')])
        assert rows.binding(control) == 0
        mode = camera.record_mode()
        for notch in (second, first):
            _turn(rows, control, notch)
            if own:
                rows.await_value(own, rows.keys[own][defaults[notch]], f'{LABEL[control]} notch {notch} natively')
            # A notch that moves stock to another record mode hands the setting to that mode: at the drive dial's
            # ADV. (eRecordMode 0x20) stock alone reads ISO key 0. Back in the first mode the held value returns.
            value = rows.steady_value(mapped)
            if camera.record_mode() == mode:
                assert value == held, (control, notch, held, value)
        assert camera.record_mode() == mode, (control, mode, camera.record_mode())
    dial.walkthrough_factory = True
    return dial


for _control in POSITIONS:
    globals()[f'position_page_{_control}'] = _position_pages(_control)
    globals()[f'position_dial_{_control}'] = _position_dial(_control)
del _control


# Off-notch EXPOSURE COMP. and SHUTTER SPEED

def _notch_value(camera, control, notch):
    """The key a numbered notch of `control` selects natively (xt3-511.json position_defaults)."""
    ids = [position['id'] for position in camera.control_positions(control)]
    return POSITION_DEFAULTS[control]['values'][ids.index(notch)]


def _turn_native(rows, control, notch, action):
    """Turn unbound `control` to numbered `notch`; stock's `action` follows the notch: the dials still work."""
    key = _notch_value(rows.camera, control, notch)
    with rows.guide.step(f'Turn {LABEL[control]} to {notch}'):
        rows.camera.set_position(control, notch, description=f'{LABEL[control]} to {notch}')
        rows.await_value(action, key, f'{LABEL[control]} at {notch}')


def _refused(rows, action, inputs):
    """Each (title, input) of `inputs` bound to `action` leaves stock's value as it was."""
    for title, act in inputs:
        before = rows.steady_value(action)
        with rows.guide.step(f'{title}: {STOCK_ACTION_LABELS[action]} stays'):
            act()
            assert rows.steady_value(action) == before, (title, before, rows.stock_value(action))
            assert not nav.page_open(rows.camera) and rows.camera.menu_open() == 0, rows.camera.state()


@walkthrough('EXPOSURE COMP. and SHUTTER SPEED change nothing off C and T, the dials keep working, and at T a press '
             'moves one shutter speed', role='test')
def off_notch_actions(camera, guide):
    """Stock moves EV only at C and the shutter speed only at T with its command dial (0x1cbaf20, 0x1cbbe70): bound
    to a button or the rear dial with the dial on a number, either action does nothing, and the dial still sets
    stock's value afterwards. EV at C keeps the compensation it held before."""
    rows = Rows(camera, guide)
    ev, shutter = 'exposure_compensation_dial', 'shutter_speed_dial'
    compensation, speed = STOCK_ACTION_LABELS['exposure_compensation'], STOCK_ACTION_LABELS['shutter_speed']
    _compensation_applies(rows, ev)
    with guide.step(f'Turn {LABEL[ev]} to C'):
        camera.set_position(ev, 'C', description=f'{LABEL[ev]} to C')
    held = rows.steady_value('exposure_compensation')
    rows.bind([('command_dial', compensation), ('fn1_button', compensation), ('fn2_button', speed)])
    _turn_native(rows, ev, '+1', 'exposure_compensation')
    _refused(rows, 'exposure_compensation', [
        (f'Press {LABEL["fn1_button"]}', lambda: camera.press('fn1', until=False, description=f'{compensation} off C')),
        (f'Turn {LABEL["command_dial"]}', lambda: camera.turn_dial(DIAL_INPUT['command_dial'], 1,
                                                                  description=f'{compensation} off C'))])
    _turn_native(rows, ev, '+2', 'exposure_compensation')
    with guide.step(f'Turn {LABEL[ev]} back to C'):
        camera.set_position(ev, 'C', description=f'{LABEL[ev]} to C')
        rows.await_value('exposure_compensation', held, f'{LABEL[ev]} at C')

    _turn_native(rows, shutter, '250', 'shutter_speed')
    _refused(rows, 'shutter_speed', [
        (f'Press {LABEL["fn2_button"]}', lambda: camera.press('fn2', until=False, description=f'{speed} off T'))])
    _turn_native(rows, shutter, '125', 'shutter_speed')
    with guide.step(f'Turn {LABEL[shutter]} to T'):
        camera.set_position(shutter, 'T', description=f'{LABEL[shutter]} to T')
    keys = _action_keys('shutter_speed')
    before = rows.steady_value('shutter_speed')
    with guide.step(f'Press {LABEL["fn2_button"]} at T for the next {speed}'):
        camera.press('fn2', until=False, description=f'{speed} at T')
        camera.wait_until(lambda: rows.stock_value('shutter_speed') != before, f'{speed} to step from {before}')
        after = rows.steady_value('shutter_speed')
    assert abs(keys.index(after) - keys.index(before)) == 1, (before, after)
    _turn_native(rows, shutter, '250', 'shutter_speed')
    rows.bind([('command_dial', 'DEFAULT'), ('fn1_button', 'DEFAULT'), ('fn2_button', 'DEFAULT')])


# Dials

@walkthrough('Step ISO with the front and rear command dials, then hand them back to stock', role='test')
def dials(camera, guide):
    rows = Rows(camera, guide)
    _bind_iso(rows, DIAL_INPUT)
    for control, dial in DIAL_INPUT.items():
        start = rows.stock_value()
        with guide.step(f'Turn {LABEL[control]} to the next {STOCK_ROW}'):
            camera.turn_dial(dial, 1, description=f'{LABEL[control]} to step {STOCK_ROW}')
            stepped = rows.await_change(start, LABEL[control])
        with guide.step(f'Turn {LABEL[control]} back to the previous {STOCK_ROW}'):
            camera.turn_dial(dial, -1, description=f'{LABEL[control]} to restore {STOCK_ROW}')
            restored = rows.await_change(stepped, LABEL[control])
        assert restored == start, (control, start, stepped, restored)
    rows.bind([(control, 'DEFAULT') for control in DIAL_INPUT])
    # The ISO action left ISO DIAL SETTING (A) at COMMAND, where stock's own FRONT DIAL sets ISO. On a value notch
    # stock takes the ISO DIAL's ISO.
    notch = next(position['id'] for position in camera.control_positions('sensitivity_dial')
                 if position['key'] is not None and position['id'] not in ('A', *EXTENDED_ISO_NOTCHES))
    with guide.step(f'Turn {LABEL["sensitivity_dial"]} to {notch}'):
        camera.set_position('sensitivity_dial', notch, description=f'{LABEL["sensitivity_dial"]} to {notch}')
    for control, dial in DIAL_INPUT.items():
        assert rows.binding(control) == 0
        start = rows.steady_value()
        with guide.step(f'Turn {LABEL[control]}: {STOCK_ROW} stays'):
            camera.turn_dial(dial, 1, description=f'{LABEL[control]} stock function')
        assert rows.steady_value() == start


@walkthrough('Step ISO with the front and rear command dial presses', role='test')
def dial_presses(camera, guide):
    """Each command dial press bound to ISO steps it."""
    rows = Rows(camera, guide)
    _bind_iso(rows, PRESS_INPUT)
    for control, name in PRESS_INPUT.items():
        before = rows.stock_value()
        with guide.step(f'Press {LABEL[control]}'):
            camera.press(name, until=False, description=f'{LABEL[control]} to step {STOCK_ROW}')
            rows.await_change(before, LABEL[control])


# Buttons

@walkthrough('Step ISO with Fn1, Fn2, AE-L and AF-ON', role='test')
def function_buttons(camera, guide):
    rows = Rows(camera, guide)
    controls = ['fn1_button', 'fn2_button', 'ae_lock_button', 'af_lock_button']
    _bind_iso(rows, controls)
    _press_steps(rows, controls, 'Press')


@walkthrough('Step ISO with Q and the four selector buttons', role='test')
def selector_buttons(camera, guide):
    rows = Rows(camera, guide)
    controls = ['quick_menu_button', 'selector_up_button', 'selector_right_button', 'selector_down_button',
                'selector_left_button']
    _bind_iso(rows, controls)
    _press_steps(rows, controls, 'Press')


@walkthrough('Step ISO with the focus lever press', role='test')
def focus_lever(camera, guide):
    rows = Rows(camera, guide)
    _bind_iso(rows, ['focus_stick_press'])
    _press_steps(rows, ['focus_stick_press'], 'Press')


@walkthrough('Hand Fn1 back to its stock function with DEFAULT', role='test')
def default_pass_through(camera, guide):
    rows = Rows(camera, guide)
    _bind_iso(rows, ['fn1_button'])
    _press_steps(rows, ['fn1_button'], 'Press')
    rows.bind([('fn1_button', 'DEFAULT')])
    assert rows.binding('fn1_button') == 0
    before, record = rows.stock_value(), camera.stock_state()
    with guide.step('Press Fn1 for its stock function'):
        camera.press('fn1', until=False, description='Fn1 handed back to stock')
        assert rows.steady_value() == before
    while camera.stock_state() != record:           # a stock screen Fn1 opened
        camera.press('back', until=lambda: camera.stock_state() == record, description='the shooting screen')


# SHUTTER and MOVIE REC

def _counts(camera):
    return [camera.u32(camera.mod_address(SHUTTER_COUNTS) + 4 * index) for index in range(3)]


def _stock_keys(camera):
    """xpp_stock_key_post's counts (lib/menu/xpp/post.c): presses posted, releases posted, presses refused,
    releases owed, releases lost."""
    return [camera.u32(camera.mod_address(STOCK_KEY_COUNTS) + 4 * index) for index in range(5)]


@walkthrough('Fire the stock S1 and S2 key events with SHUTTER on Fn1', role='test')
def shutter_events(camera, guide):
    """Event level only: the emulator has no still-capture model, so no picture is asserted."""
    rows = Rows(camera, guide)
    rows.bind([('fn1_button', 'SHUTTER')])
    before, posted = _counts(camera), _stock_keys(camera)
    with guide.step('Press Fn1 to release the shutter'):
        camera.press('fn1', until=lambda: _counts(camera)[0] > before[0], description='SHUTTER to post S1 and S2')
        camera.wait_until(lambda: _stock_keys(camera)[1] >= posted[1] + 2, 'the S2 and S1 releases to reach stock')
    after, keys = _counts(camera), _stock_keys(camera)
    assert after[0] == before[0] + 1, (before, after)           # one press begun
    assert after[1] == before[1], (before, after)               # stock queued the full press
    # The stock key injector posted S1 and S2 and both releases, refusing no press and losing no release.
    assert [keys[i] - posted[i] for i in (0, 1, 2, 4)] == [2, 2, 0, 0], (posted, keys)


@walkthrough('Hold AE-L set to SHUTTER: the shutter stays pressed until AE-L is let go', role='test')
def shutter_held(camera, guide):
    """AE-L's key code is above the notification codes, but stock sends its release as for any button."""
    rows = Rows(camera, guide)
    rows.bind([('ae_lock_button', 'SHUTTER')])
    before, posted, seen = _counts(camera), _stock_keys(camera), {}

    def held():
        if _counts(camera)[0] == before[0]:
            return False
        seen.setdefault('since', camera.board.virtual_ticks)
        seen['keys'] = _stock_keys(camera)
        return camera.board.virtual_ticks - seen['since'] >= HOLD_TICKS
    with guide.step('Hold AE-L'):
        camera.hold_until('ae_lock', held, description='SHUTTER held for a second')
        assert [seen['keys'][i] - posted[i] for i in (0, 1)] == [2, 0], (posted, seen)     # S1 and S2, no release
    with guide.step('Let AE-L go'):
        camera.wait_until(lambda: _stock_keys(camera)[1] == posted[1] + 2, 'the S2 and S1 releases to reach stock')
        keys = _stock_keys(camera)
        assert [keys[i] - posted[i] for i in (0, 1, 2, 4)] == [2, 2, 0, 0], (posted, keys)
        assert _counts(camera)[0] == before[0] + 1, (before, _counts(camera))


def _movie_paths(camera):
    """Movie files in the camera folders of the guest-written FAT, from the first SD card slot."""
    extension = camera.catalog.data['observation']['record_mode']['movie_extension']
    found = set()

    def walk(entries):
        for entry in entries:
            if entry['kind'] == 'directory':
                walk(entry.get('children') or ())
            elif entry['path'].upper().startswith('/DCIM/') and entry['path'].upper().endswith(extension):
                found.add(entry['path'])
    walk(json.loads(camera.board.card_medium(0).tree()))
    return found


@walkthrough('Start and stop a movie recording with MOVIE REC on Fn1', role='test')
def movie_rec(camera, guide):
    from fujimod._native.emulator import NativeError
    from emulator.viewer.xp5.walkthrough import movie_summary
    assert camera.movie_recording is not None, 'MOVIE REC runs on the movie recording bench (XT3_MOVIE_RECORDING=1)'
    rows = Rows(camera, guide)
    rows.bind([('fn1_button', 'MOVIE REC')])
    located = camera.catalog.data['observation']['record_mode']
    dial = located['drive_dial']
    with guide.fixture('Turn the drive dial to movie'):
        camera.board.set_adc_input(dial['channel'], dial['movie'])
        camera.wait_until(lambda: camera.record_mode() == located['movie'], 'stock movie record mode', seconds=5)
        camera.settle(camera.catalog.data['execution']['page_quiet_instructions'])
    before, presses = _movie_paths(camera), _counts(camera)[2]
    with guide.step('Press Fn1 to start recording'):
        camera.press('fn1', until=False, description='MOVIE REC to start')
        assert _counts(camera)[2] == presses + 1, _counts(camera)
    camera.settle(round(MOVIE_SECONDS * 1e9))
    with guide.step('Press Fn1 to stop recording'):
        camera.press('fn1', until=False, description='MOVIE REC to stop')
        assert _counts(camera)[2] == presses + 2, _counts(camera)
    movie = {}

    def saved():
        try:
            fresh = sorted(_movie_paths(camera) - before)
        except NativeError:
            return False
        if len(fresh) > 1:
            raise RuntimeError('One recording saved more than one movie file')
        if not fresh:
            return False
        try:
            movie.update(movie_summary(camera.card_file(fresh[0])), path=fresh[0])
        except (NativeError, ValueError):
            return False
        return True
    camera.wait_until(saved, 'a new complete movie file on the SD card', instruction_limit=MOVIE_LIMIT)
    shown = camera.observe_recorded_movie(movie)
    assert shown, movie
