"""X-S10 3.11: the film and metering icons of the shooting screen with the values the mods add.

An added film leaves the camera's own film at PROVIA, and HIGHLIGHT and RAW HIGHLIGHT metering stand on MULTI, so stock
draws PROVIA's and MULTI's icon for them. Each value has to have an icon of its own on the shooting screen, at stock's
place, and stock's icon has to come back with stock's value. The picture is the check: the white part of the icon, so
that a change of the picture behind it is no difference."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

FILM = 'IMAGE QUALITY SETTING', 'FILM SIMULATION'
METERING = 'SHOOTING SETTING', 'PHOTOMETRY'
PROVIA, FILMS = 0x00, {'NOSTALGIC Neg.': 0x20, 'REALA ACE': 0x21, 'Neutral': 0x22, 'Positive Film': 0x23}
MULTI, METERINGS = 0, {'HIGHLIGHT': 5, 'RAW HIGHLIGHT': 6}
STILL_FILM_BOX = 682, 434, 718, 470     # stock's icon parts on the standard display
MOVIE_FILM_BOX = 682, 168, 718, 204
METERING_BOX = 140, 439, 170, 464
INFO_FILM_BOX = 356, 323, 416, 353      # and on the INFO display
INFO_METERING_BOX = 606, 323, 666, 353
INFO_BOXES = INFO_FILM_BOX, INFO_METERING_BOX
WHITE, INFO_WHITE = 3 * 225, 3 * 130    # the INFO display's icons are grey on dark grey


def _choose(camera, setting, key):
    tab, row = setting
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, tab))
    nav.open_picker(camera, row)
    for _ in range(nav.state(camera).choices):
        before = nav.state(camera)
        if before.choice_key == key:
            break
        camera.press('down', until=lambda: nav.state(camera).choice != before.choice, description='the next choice')
    assert nav.state(camera).choice_key == key, (row, hex(nav.state(camera).choice_key))
    nav.apply_choice(camera, nav.state(camera).choice)
    nav.close_page(camera)


def _seen(camera, box):
    white = INFO_WHITE if box in INFO_BOXES else WHITE
    return tuple(sum(pixel) >= white for pixel in camera.pixels(box))


def _icon(camera, box, run=1_500_000_000):
    record = camera.catalog.modes['record']
    camera.wait_until(lambda: not camera.menu_open() and camera.mode() == record, 'the shooting screen', seconds=5)
    camera._run_for(run)
    return _seen(camera, box)


def _to_display(camera, shown, name):
    """DISP/BACK through the shooting displays until `shown`; a press during a change of display is dropped."""
    for _ in range(6):
        camera._run_for(1_500_000_000)
        if shown(camera):
            return
        camera._menu_key('DISP_B')
    raise AssertionError(f'DISP/BACK did not bring the {name} display')


def _info(camera):
    """The film cell's plain dark grey, where the other displays have the live view or black."""
    left, top, *_ = INFO_FILM_BOX
    return 3 * 40 < sum(camera.pixels((left, top, left + 1, top + 1))[0]) < 3 * 70


def _standard(camera):
    return not _info(camera) and any(_seen(camera, METERING_BOX))


def _film(box):
    def icon(camera, guide, name):
        with guide.step(f'The shooting screen with {name}'):
            return (_icon(camera, box),)
    return icon


def _both_displays(camera, guide, name):
    with guide.step(f'The shooting screen with {name}'):
        standard = _icon(camera, METERING_BOX)
    _to_display(camera, _info, 'INFO')
    with guide.step(f'The INFO display with {name}'):
        info = _icon(camera, INFO_METERING_BOX)
    _to_display(camera, _standard, 'standard')
    return standard, info


def _own_icons(camera, guide, setting, stock, added, icon):
    first = icon(camera, guide, f"stock's {setting[1]}")
    shown = {}
    for name, key in added.items():
        _choose(camera, setting, key)
        shown[name] = icon(camera, guide, name)
    _choose(camera, setting, stock)
    last = icon(camera, guide, f"stock's {setting[1]} again")
    assert last == first
    for display in zip(first, *shown.values()):     # each display: stock's icon, then each added value's
        assert all(any(white) for white in display), list(added)
        assert len(set(display)) == 1 + len(added), [display.index(white) for white in display]
    assert camera.focal_health().error == 0


def _film_follows(camera, guide, box):
    """Each film shows at once when the menu closes on it and still two seconds later, without a restart: from PROVIA,
    which the added films leave in stock's own setting, back to it, and from one added film to another."""
    icons, wrong = {'PROVIA': _icon(camera, box)}, []
    with guide.step('The shooting screen with PROVIA'):
        values = [('PROVIA', *_film_values(camera))]
    for name in ('REALA ACE', 'PROVIA', 'REALA ACE', 'NOSTALGIC Neg.', 'Positive Film', 'PROVIA'):
        key = FILMS.get(name, PROVIA)
        _choose(camera, FILM, key)
        with guide.step(f'{name}, as the menu closes'):
            at_once = _icon(camera, box, run=0)
            values.append((name, *_film_values(camera)))
        with guide.step(f'{name}, two seconds later'):
            later = _icon(camera, box, run=2_000_000_000)
            values.append((name, *_film_values(camera)))
        icons.setdefault(name, later)
        if at_once != icons[name] or later != icons[name]:
            wrong.append((name, at_once == icons[name], later == icons[name]))
    print('film, film_choice_key, film_sims_active:', values, flush=True)
    assert not wrong, wrong
    assert len(set(icons.values())) == len(icons), [list(icons.values()).index(icon) for icon in icons.values()]
    assert all(any(icon) for icon in icons.values())
    assert all(choice == FILMS.get(name, 0) and (active != 0) == (name in FILMS) for name, choice, active in values), values
    assert camera.focal_health().error == 0


def _film_values(camera):
    return nav.mod_int(camera, 'film_choice_key'), nav.mod_int(camera, 'film_sims_active')


@walkthrough('The shooting screen follows the added film on the X-S10', role='test')
def film_still(camera, guide):
    camera.set_mode_dial('M')
    _film_follows(camera, guide, STILL_FILM_BOX)


@walkthrough('The INFO display follows the added film on the X-S10', role='test')
def film_info(camera, guide):
    camera.set_mode_dial('M')
    _to_display(camera, _info, 'INFO')
    _film_follows(camera, guide, INFO_FILM_BOX)


@movie_recording_inputs
@walkthrough('The movie shooting screen shows the added film on the X-S10', role='test')
def film_movie(camera, guide):
    camera.set_mode_dial('F')
    _own_icons(camera, guide, FILM, PROVIA, FILMS, _film(MOVIE_FILM_BOX))


@walkthrough('The shooting screen shows HIGHLIGHT and RAW HIGHLIGHT metering on the X-S10', role='test')
def metering(camera, guide):
    camera.set_mode_dial('M')
    # RAW HIGHLIGHT is offered only while a RAW file is recorded.
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    nav.set_row(camera, 'IMAGE QUALITY', 'RAW')
    nav.close_page(camera)
    _own_icons(camera, guide, METERING, MULTI, METERINGS, _both_displays)
