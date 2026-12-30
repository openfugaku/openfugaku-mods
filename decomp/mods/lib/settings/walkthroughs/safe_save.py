"""Power-safe FUJIMOD/SETTINGS.JSN (lib/settings DESIGN.md "Power-safe saves").

A save writes SETTINGS.JSN once, in place, as plain JSON padded with newlines
so it never gets shorter. A battery pull cannot be emulated (POWER off runs
stock's shutdown), so the SD cards a pull leaves are built as SD media and
inserted with the camera off: a file torn in the middle of a save (new bytes,
then the old ones), a file cut short by hand and an SD card with a
SETTINGS.TMP an older build left. One guide turns
POWER off right after a change, one swaps SD cards with the camera off.

MENU THEME (menu.style) and FILM BORDERS (film-borders) are the settings
checked; both are written by every save of the shared document. A build
without FILM BORDERS or those themes runs the torn-save, leftover-copy and
SD card swap cases with CLARITY and MENU THEME X100VI.
"""
import json

from fujimod.walkthroughs import ref, walkthrough
from decomp.mods.lib.settings.runtime_layout import COUNT_OFFSET, SALVAGED_OFFSET
from tools.walkthroughs import menu_style
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.applicability import needs
from tools.walkthroughs.fixtures import replacement_card
from tools.walkthroughs.saved_settings import SETTINGS, read, saved

BORDERS = ref(menu='borders_enabled_item')
TEMP = 'FUJIMOD/SETTINGS.TMP'
CUPERTINO, EVA01 = 2, 4
OFF, ON, SLIDE = 0, 1, 1
DOCUMENT = json.dumps({'film-borders': {'borders': 'on', 'style': 'slide'}, 'menu': {'style': 'cupertino'}},
                      indent=2).encode('ascii')


def torn(old, new):
    """What a power loss in the middle of writing `new` over `old` leaves:
    the first half of `new`, then the rest of `old`."""
    cut = len(new) // 2
    return new[:cut] + old[cut:]


def borders(camera):
    return camera.word('borders_enabled'), camera.word('borders_style')


def boot_with(camera, guide, label, files):
    with guide.fixture(f'Turn POWER off, insert {label} and turn it on'):
        camera.power_cycle(card_medium=replacement_card(camera, files), card_present=True)


def choose_theme(camera, guide, style):
    camera.select_menu_item(menu_style.ITEM)
    menu_style.choose(camera, guide, style)
    menu_style.reopen(camera, guide, style)
    camera.return_to_shooting()


@needs(BORDERS)
@needs(menu_style.ITEM, menu_style.LABELS[CUPERTINO])
@walkthrough('A save torn by a power loss loads the defaults, and the next save is whole')
def torn_save(camera, guide):
    old = json.dumps({'menu': {'style': 'eva01'}}, indent=2).encode('ascii')
    boot_with(camera, guide, 'a card whose save lost power while SETTINGS.JSN was written',
              {SETTINGS: torn(old, DOCUMENT)})
    camera.wait_until(lambda: camera.word(camera.symbols['x70_settings_runtime'] + SALVAGED_OFFSET) == 1,
                      'the torn SETTINGS.JSN loaded', seconds=15)
    with guide.step('MENU THEME and FILM BORDERS use their defaults, not a mix of the two saves'):
        assert camera.word('x70_menu_style_selected') not in (CUPERTINO, EVA01)
        assert borders(camera)[0] == OFF
    size = len(read(camera, SETTINGS))
    choose_theme(camera, guide, CUPERTINO)
    camera.wait_until(lambda: (saved(camera) or {}).get('menu') == {'style': 'cupertino'},
                      'MENU THEME CUPERTINO saved', seconds=10)
    with guide.step('The saved SETTINGS.JSN is whole and no shorter'):
        assert len(read(camera, SETTINGS)) >= size
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    camera.wait_until(lambda: camera.word('x70_menu_style_selected') == CUPERTINO, 'MENU THEME after power on',
                      seconds=15)


@needs(BORDERS)
@needs(menu_style.ITEM, menu_style.LABELS[CUPERTINO])
@walkthrough('A SETTINGS.TMP an older build left is never used or removed')
def leftover_copy(camera, guide):
    copy = json.dumps({'menu': {'style': 'eva01'}}).encode('ascii') + b'\n#replace SETTINGS.JSN 00000000 00000000\n'
    boot_with(camera, guide, 'a card with SETTINGS.JSN and an old SETTINGS.TMP', {SETTINGS: DOCUMENT, TEMP: copy})
    camera.wait_until(lambda: camera.word('x70_menu_style_selected') == CUPERTINO and borders(camera) == (ON, SLIDE),
                      'settings from SETTINGS.JSN', seconds=15)
    apply_menu_choice(camera, guide, 'borders_enabled_item', OFF, 'OFF')
    camera.return_to_shooting()
    camera.wait_until(lambda: isinstance(saved(camera), dict) and 'film-borders' not in saved(camera),
                      'FILM BORDERS OFF saved', seconds=10)
    with guide.step('SETTINGS.TMP is left as it was'):
        assert read(camera, TEMP) == copy


@needs(BORDERS)
@walkthrough('A SETTINGS.JSN cut short keeps its whole sections, and saves work again')
def cut_short(camera, guide):
    cut = b'{\n  "film-borders": {"borders": "on", "style": "slide"},\n  "menu": {"sty'
    boot_with(camera, guide, 'a card with a SETTINGS.JSN cut short', {SETTINGS: cut})
    camera.wait_until(lambda: borders(camera) == (ON, SLIDE), 'FILM BORDERS from the whole section', seconds=15)
    with guide.step('FILM BORDERS ON / 35MM SLIDE are kept; MENU THEME is cut off and uses its default'):
        salvaged = camera.word(camera.symbols['x70_settings_runtime'] + SALVAGED_OFFSET)
        # Counts each read of the cut file; stock can read the SD card again before the first save.
        assert salvaged >= 1, salvaged
        assert camera.word('x70_menu_style_selected') != CUPERTINO
    apply_menu_choice(camera, guide, 'borders_enabled_item', OFF, 'OFF')
    camera.return_to_shooting()
    camera.wait_until(lambda: isinstance(saved(camera), dict)
                      and saved(camera).get('film-borders', {}).get('borders') != 'on',
                      'FILM BORDERS OFF saved', seconds=10)
    apply_menu_choice(camera, guide, 'borders_enabled_item', ON, 'ON')
    camera.return_to_shooting()
    camera.wait_until(lambda: (saved(camera) or {}).get('film-borders', {}).get('borders') == 'on',
                      'FILM BORDERS ON saved', seconds=10)
    with guide.step('The saved SETTINGS.JSN is whole again and keeps 35MM SLIDE'):
        document = saved(camera)
        assert document['film-borders'] == {'borders': 'on', 'style': 'slide'}, document
        assert 'menu' not in document, document
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    camera.wait_until(lambda: borders(camera) == (ON, SLIDE), 'settings after power on', seconds=15)


@needs(BORDERS)
@walkthrough('POWER off right after a change keeps a SETTINGS.JSN that loads')
def power_off_during_save(camera, guide):
    apply_menu_choice(camera, guide, 'borders_enabled_item', ON, 'ON')
    camera.return_to_shooting()
    with guide.fixture('Turn POWER off right away and on again'):
        camera.power_cycle()
    camera.wait_until(lambda: saved(camera) is not False, 'SETTINGS.JSN readable', seconds=15)
    document = saved(camera)
    with guide.step('SETTINGS.JSN is whole and FILM BORDERS matches it'):
        assert document is None or isinstance(document, dict), document
        expected = ON if (document or {}).get('film-borders', {}).get('borders') == 'on' else OFF
        camera.wait_until(lambda: borders(camera)[0] == expected, 'FILM BORDERS as saved', seconds=15)
        assert read(camera, TEMP) is None
    if expected == ON:
        apply_menu_choice(camera, guide, 'borders_enabled_item', OFF, 'OFF')
        camera.return_to_shooting()
        camera.wait_until(lambda: isinstance(saved(camera), dict) and 'film-borders' not in saved(camera),
                          'the next save', seconds=10)
    else:
        apply_menu_choice(camera, guide, 'borders_enabled_item', ON, 'ON')
        camera.return_to_shooting()
        camera.wait_until(lambda: (saved(camera) or {}).get('film-borders') == {'borders': 'on'},
                          'the next save', seconds=10)


@needs(BORDERS)
@needs(menu_style.ITEM, menu_style.LABELS[EVA01])
@walkthrough('Swapping cards with the camera off loads and saves each card\'s own SETTINGS.JSN')
def card_swap(camera, guide):
    other = {'menu': {'style': 'eva01'}, 'unowned': {'kept': True}}
    boot_with(camera, guide, 'another card with its own SETTINGS.JSN',
              {SETTINGS: json.dumps(other).encode('ascii')})
    camera.wait_until(lambda: camera.word('x70_menu_style_selected') == EVA01, 'the other card\'s MENU THEME',
                      seconds=15)
    apply_menu_choice(camera, guide, 'borders_enabled_item', ON, 'ON')
    camera.return_to_shooting()
    camera.wait_until(lambda: (saved(camera) or {}).get('film-borders') == {'borders': 'on'},
                      'FILM BORDERS saved to the other card', seconds=10)
    with guide.step('No SETTINGS.TMP is written'):
        assert read(camera, TEMP) is None
    with guide.step('The other card keeps its MENU THEME and gains FILM BORDERS'):
        assert saved(camera)['menu'] == {'style': 'eva01'}


@needs(BORDERS)
@walkthrough('Settings at their defaults are left out of SETTINGS.JSN and still load as defaults')
def defaults_left_out(camera, guide):
    apply_menu_choice(camera, guide, 'borders_enabled_item', ON, 'ON')
    camera.return_to_shooting()
    camera.wait_until(lambda: (saved(camera) or {}).get('film-borders') == {'borders': 'on'}, 'FILM BORDERS ON saved',
                      seconds=10)
    apply_menu_choice(camera, guide, 'borders_enabled_item', OFF, 'OFF')
    camera.return_to_shooting()
    camera.wait_until(lambda: isinstance(saved(camera), dict) and 'film-borders' not in saved(camera),
                      'FILM BORDERS OFF (the default) left out', seconds=10)
    with guide.step('No section is stored empty'):
        assert all(value != {} for value in saved(camera).values()), saved(camera)
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    camera.wait_until(lambda: camera.word(camera.symbols['x70_settings_runtime'] + COUNT_OFFSET) > 0
                      and borders(camera)[0] == OFF, 'FILM BORDERS OFF after power on', seconds=15)


# The same recoveries with settings a build without FILM BORDERS links.
CLARITY = ref(menu='clarity_item')
X100VI = 1
CLARITY_DOCUMENT = json.dumps({'clarity': {'value': 3}, 'menu': {'style': 'x100vi'}}, indent=2).encode('ascii')
PLUS_TWO = 3   # clarity_item choices run +5 .. -5


@needs(CLARITY)
@needs(menu_style.ITEM, menu_style.LABELS[X100VI])
@walkthrough('A save torn by a power loss loads the defaults, and the next save is whole (CLARITY)')
def clarity_torn_save(camera, guide):
    old = json.dumps({'clarity': {'value': -2}}, indent=2).encode('ascii')
    boot_with(camera, guide, 'a card whose save lost power while SETTINGS.JSN was written',
              {SETTINGS: torn(old, CLARITY_DOCUMENT)})
    camera.wait_until(lambda: camera.word(camera.symbols['x70_settings_runtime'] + SALVAGED_OFFSET) == 1,
                      'the torn SETTINGS.JSN loaded', seconds=15)
    with guide.step('MENU THEME and CLARITY use their defaults, not a mix of the two saves'):
        assert camera.word('x70_menu_style_selected') != X100VI
        assert camera.word('clarity_value') == 0
    apply_menu_choice(camera, guide, 'clarity_item', PLUS_TWO, '+2')
    camera.return_to_shooting()
    camera.wait_until(lambda: (saved(camera) or {}).get('clarity') == {'value': 2}, 'CLARITY +2 saved', seconds=10)


@needs(CLARITY)
@walkthrough('A SETTINGS.TMP an older build left is never used or removed (CLARITY)')
def clarity_leftover_copy(camera, guide):
    copy = json.dumps({'clarity': {'value': -2}}).encode('ascii') + b'\n#replace SETTINGS.JSN 00000000 00000000\n'
    boot_with(camera, guide, 'a card with SETTINGS.JSN and an old SETTINGS.TMP',
              {SETTINGS: CLARITY_DOCUMENT, TEMP: copy})
    camera.wait_until(lambda: camera.word('clarity_value') == 3, 'CLARITY from SETTINGS.JSN', seconds=15)
    apply_menu_choice(camera, guide, 'clarity_item', PLUS_TWO, '+2')
    camera.return_to_shooting()
    camera.wait_until(lambda: (saved(camera) or {}).get('clarity') == {'value': 2}, 'CLARITY +2 saved', seconds=10)
    with guide.step('SETTINGS.TMP is left as it was'):
        assert read(camera, TEMP) == copy


@needs(CLARITY)
@needs(menu_style.ITEM, menu_style.LABELS[X100VI])
@walkthrough('Swapping cards with the camera off loads and saves each card\'s own SETTINGS.JSN (CLARITY)')
def clarity_card_swap(camera, guide):
    other = {'menu': {'style': 'x100vi'}, 'unowned': {'kept': True}}
    boot_with(camera, guide, 'another card with its own SETTINGS.JSN',
              {SETTINGS: json.dumps(other).encode('ascii')})
    camera.wait_until(lambda: camera.word('x70_menu_style_selected') == X100VI, 'the other card\'s MENU THEME',
                      seconds=15)
    apply_menu_choice(camera, guide, 'clarity_item', PLUS_TWO, '+2')
    camera.return_to_shooting()
    camera.wait_until(lambda: (saved(camera) or {}).get('clarity') == {'value': 2},
                      'CLARITY saved to the other card', seconds=10)
    with guide.step('No SETTINGS.TMP is written'):
        assert read(camera, TEMP) is None
    with guide.step('The other card keeps its MENU THEME and gains CLARITY'):
        document = saved(camera)
        assert document['menu'] == {'style': 'x100vi'}, document
