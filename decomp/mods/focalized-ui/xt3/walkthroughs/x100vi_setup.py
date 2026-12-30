"""X-T3 5.11: SET UP > FUJIMOD SET-UP in MENU STYLE X100VI, lib/fujimod-setup-page's page with the X-T3's own
rows attached (xt3_fujimod_setup.c).

From the STOCK look, MENU STYLE > X100VI reopens the menu on FUJIMOD SET-UP's MENU STYLE row. On that page:
HIDE FEATURES lists a toggle per feature, and each flips to HIDE and back (FOCALIZED UI is not one: hidden, MENU
would open the stock menu, which has no row to bring it back); DISPLAY/MONITORING (rec-tally) flips
REC TALLY FRAME and BLINK and back and applies every THICKNESS and TARGET option, then the original;
BOOT SETUP (sd-autostart) installs AUTOMATIC and goes back to MANUAL, the DO NOT TURN OFF THE CAMERA notice over
the page while each change runs; REC, SET-UP, PLAY and BACKGROUND COLOR each apply another color and then their
own again. MENU STYLE > STOCK returns to the STOCK look. Every settled screen has presented each frame it laid out,
Focal reports no error, and no key waited in the runtime's overflow."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.focalized_ui.observation import DIALOG_NONE, DIALOG_NOTICE

from .x100vi_menu import (KIND_VALUE, ROW_LIMIT, STOCK, STYLES, X100VI, SET_UP, _apply_option, _observed, _open_picker,
                          _press, _root, _row, _settled, _text, _tree_up)

FUJIMOD_SET_UP = 'FUJIMOD SET-UP'
FOCALIZED_UI = 'FOCALIZED UI'
ROW_FOCUS = 0x80                        # FOCALIZED_MENU_ROW_FOCUS
MANUAL, AUTOMATIC = 0, 1                # xt3_fujimod_setup.c xt3_boot_choices
BOOT_LIMIT = 40_000_000_000             # instructions a BOOT SETUP change may take (a flash block write)
COLORS = (('REC COLOR', 'fujimod_setup_appearance_rec'), ('SET-UP COLOR', 'fujimod_setup_appearance_setup'),
          ('PLAY COLOR', 'fujimod_setup_appearance_play'),
          ('BACKGROUND COLOR', 'fujimod_setup_appearance_background'))


def _depth(camera):
    return _observed(camera).depth


def _top(camera):
    """Focus the page's first row that can take focus."""
    observed = _observed(camera)
    top = next(i for i in range(observed.row_count) if observed.row_status[i] & ROW_FOCUS)
    while _observed(camera).focused_index > top:
        before = _observed(camera).focused_index
        _press(camera, 'up', lambda before=before: _observed(camera).focused_index != before, 'the row above')


def _focus(camera, label):
    """Focus the row labeled `label` on the shown page, from its first row down."""
    _top(camera)
    for _ in range(ROW_LIMIT):
        observed = _observed(camera)
        if _text(observed.focused_label) == label:
            return observed
        before = observed.focused_index
        _press(camera, 'down', lambda before=before: _observed(camera).focused_index != before, 'the next row')
    raise AssertionError(f'no {label} row on {_text(_observed(camera).title)}')


def _enter(camera, label):
    """OK on the row labeled `label` opens its page."""
    _focus(camera, label)
    depth = _depth(camera)
    _press(camera, 'menu_ok', lambda: _depth(camera) == depth + 1 and _text(_observed(camera).title) == label,
           f'the {label} page')


def _back(camera):
    depth = _depth(camera)
    _press(camera, 'back', lambda: _depth(camera) == depth - 1, 'the page beneath')


def _toggle(camera, guide, label, step):
    """OK flips the focused toggle row `label` and flips it back; its value reads as before."""
    observed = _focus(camera, label)
    index = observed.focused_index
    assert _row(observed, index)[0] == KIND_VALUE and _row(observed, index)[2], (label, _row(observed, index))
    value = observed.row_value[index]
    for turn in ('flip', 'restore'):
        applied = _observed(camera).applied_count
        with guide.step(f'{step} ({turn})'):
            _press(camera, 'menu_ok', lambda applied=applied: _observed(camera).applied_count != applied,
                   f'{label} to toggle')
    assert _observed(camera).row_value[index] == value, (label, value, _observed(camera).row_value[index])


def _features(camera):
    """HIDE FEATURES' rows, first row first: DOWN until the focus wraps to a row
    already seen or stops moving."""
    _top(camera)
    labels = [_text(_observed(camera).focused_label)]
    for _ in range(ROW_LIMIT):
        before = _observed(camera).focused_index
        try:
            _press(camera, 'down', lambda before=before: _observed(camera).focused_index != before,
                   'the next feature')
        except TimeoutError:
            break
        label = _text(_observed(camera).focused_label)
        if _observed(camera).focused_index < before or label in labels:
            break
        labels.append(label)
    _top(camera)
    assert FOCALIZED_UI not in labels, labels
    return [label for label in labels if label]


def _every_option(camera, guide, label):
    """The picker of row `label` applies each of its options, then the one it held."""
    _focus(camera, label)
    picker = _open_picker(camera, label)
    count, original = picker.option_count, picker.option_index
    for index in [i for i in range(count) if i != original] + [original]:
        if not _observed(camera).picker:
            _open_picker(camera, label)
        caption = 'its original option' if index == original else f'option {index + 1}'
        with guide.step(f'Choose {label} > {caption}'):
            _apply_option(camera, index, label)


@walkthrough('Use FUJIMOD SET-UP in the X100VI look on the X-T3', role='test', feature='focalized_ui')
def x100vi_setup(camera, guide):
    assert nav.local_int(camera, 'xt3_style') == STOCK

    # STOCK look: SET UP > FUJIMOD SET-UP > MENU STYLE > X100VI opens FUJIMOD SET-UP on MENU STYLE.
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, FUJIMOD_SET_UP)
    nav.open_picker(camera, 'MENU STYLE')
    nav.move_choice(camera, X100VI)
    with guide.step('Choose MENU STYLE > X100VI'):
        try:
            camera.press('menu_ok', until=lambda: _tree_up(camera), description='the X100VI menu')
        except TimeoutError as error:
            raise AssertionError(f'{error}; root {_root(camera)}; health {camera.focal_health()}; status '
                                 f'{camera.focal_status()}; tree {nav.local_int(camera, "xt3_tree")} style '
                                 f'{nav.local_int(camera, "xt3_style")}; observed depth {_observed(camera).depth} '
                                 f'tabs {_observed(camera).tab_count} title {_text(_observed(camera).title)!r}') from None
        _settled(camera, 'the X100VI menu')
    observed = _observed(camera)
    assert _text(observed.title) == FUJIMOD_SET_UP and _depth(camera) == 2, (_text(observed.title), observed.depth)
    # FUJIMOD SET-UP lays its rows out in its own view: the style is read from its setting.
    assert _text(observed.focused_label) == 'MENU STYLE' and nav.local_int(camera, 'xt3_style') == X100VI, (
        _text(observed.focused_label), nav.local_int(camera, 'xt3_style'))

    # HIDE FEATURES: every feature hides and shows again.
    _enter(camera, 'HIDE FEATURES')
    for feature in _features(camera):
        hidden = nav.mod_int(camera, 'fm_features_hidden_count')
        _toggle(camera, guide, feature, f'Toggle HIDE FEATURES > {feature}')
        assert nav.mod_int(camera, 'fm_features_hidden_count') == hidden, feature
    _back(camera)

    # DISPLAY/MONITORING (rec-tally): every setting, every option.
    _enter(camera, 'DISPLAY/MONITORING')
    _toggle(camera, guide, 'REC TALLY FRAME', 'Toggle REC TALLY FRAME')
    _every_option(camera, guide, 'THICKNESS')
    _toggle(camera, guide, 'BLINK', 'Toggle BLINK')
    _every_option(camera, guide, 'TARGET')
    _back(camera)

    # BOOT SETUP (sd-autostart): AUTOMATIC installs, MANUAL removes; the notice covers the page meanwhile.
    for want, caption, text in ((AUTOMATIC, 'AUTOMATIC', 'INSTALLING AUTOSTART'),
                                (MANUAL, 'MANUAL', 'REMOVING AUTOSTART')):
        _focus(camera, 'BOOT SETUP')
        _open_picker(camera, 'BOOT SETUP')
        with guide.step(f'Choose BOOT SETUP > {caption}'):
            while _observed(camera).option_index != want:
                before = _observed(camera).option_index
                _press(camera, 'down' if want > before else 'up',
                       lambda before=before: _observed(camera).option_index != before, 'the option')
            seen = []

            def notice():
                # The change can finish soon after: keep the notice from the read that saw it.
                observed = _observed(camera)
                if observed.modal_dialog == DIALOG_NOTICE:
                    seen.append((_text(observed.modal_title), _text(observed.modal_text)))
                return bool(seen)
            camera.press('menu_ok', until=notice, description=f'the {caption} notice')
            title, lines = seen[0]
            assert title == 'BOOT SETUP' and text in lines and 'DO NOT TURN OFF THE CAMERA' in lines, (title, lines)
            camera.wait_until(lambda: _observed(camera).modal_dialog == DIALOG_NONE,
                              f'BOOT SETUP {caption} to finish', instruction_limit=BOOT_LIMIT)
            _settled(camera, f'BOOT SETUP {caption}')
        assert camera.mod_value('SdAutostart_installedState') == want

    # APPEARANCE: each color applies another option, then its own again.
    for label, setting in COLORS:
        original = camera.mod_value(setting)
        for move, caption in (('right', 'another color'), ('left', 'its original color')):
            _focus(camera, label)
            depth = _depth(camera)
            _press(camera, 'menu_ok', lambda depth=depth: _depth(camera) == depth + 1, f'the {label} editor')
            before = camera.mod_value(setting)
            with guide.step(f'Choose {label} > {caption}'):
                camera.press(move, until=False, description=f'the {label} cursor')
                _settled(camera, f'the {label} cursor')
                _press(camera, 'menu_ok', lambda depth=depth, before=before: _depth(camera) == depth and
                       camera.mod_value(setting) != before, f'{label} to apply')
            changed = camera.mod_value(setting)
            assert (changed != original) if move == 'right' else (changed == original), (label, original, changed)

    # MENU STYLE > STOCK, on this page, returns to the STOCK look.
    _focus(camera, 'MENU STYLE')
    picker = _open_picker(camera, 'MENU STYLE')
    assert picker.option_count == len(STYLES), picker.option_count
    while _observed(camera).option_index != STOCK:
        before = _observed(camera).option_index
        _press(camera, 'up', lambda before=before: _observed(camera).option_index != before, 'the style')
    with guide.step('Choose MENU STYLE > STOCK'):
        camera.press('menu_ok', until=lambda: nav.local_int(camera, 'xt3_style') == STOCK,
                     description='MENU STYLE STOCK')
    camera.wait_until(lambda: nav.local_int(camera, 'xt3_tree') == 0 and nav.page_open(camera), 'the STOCK menu')
    _settled(camera, 'the STOCK menu')
    nav.close_page(camera)
