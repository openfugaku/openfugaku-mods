"""FILM EDITOR on the X-T20 (decomp/mods/film-editor/xpp/menu.c).

The I.Q. row opens a list of NEW FILM and the loaded card films. A film's page has EDIT FILM,
which lists the film's color groups over the live view: LEFT and RIGHT copy a group from
another film, PROVIA or a loaded card film that has the group. SAVE on the film's page writes
its file. The live view shows the edit, so a guide reads each source from the color unit."""
import json

from fujimod.walkthroughs import ref
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.films import xpp
from tools.walkthroughs.films.catalog import CARD_FILES, card_film_fixture
from tools.walkthroughs.films.observe import wait_loaded

FILM_EDITOR = ref(menu='film_editor_item')
FILES, IDS = card_film_fixture()
COLOR_UNIT, CHROMA = 0xfff47000, (0x504, 0x508)
GROUPS = ('TONE CURVE', 'COLOR', 'SATURATION', 'BRIGHT SAT')
SATURATION = 2


def film_path(ident):
    return f'FUJIMOD/FILMS/{ident}.JSN'


def document(ident):
    return json.loads(CARD_FILES[film_path(ident)])


def shown(camera):
    return drawn_texts(camera.board, camera.symbols)


def previewed_chroma(camera):
    """The live view's chroma, in the order of `films.xpp.color`."""
    unit = camera.register_unit(COLOR_UNIT)
    first, second = (unit.get(offset, 0) for offset in CHROMA)
    halves = (first & 0xffff, second & 0xffff, first >> 16, second >> 16)
    return [((half & 0x1fff) ^ 0x1000) - 0x1000 for half in halves]


def open_film(camera, guide, name):
    with guide.step(t'Choose {FILM_EDITOR.path()}'):
        camera.select_menu_item(FILM_EDITOR)
    camera.press('menu')
    camera.wait_until(lambda: 'NEW FILM' in camera.native_menu_labels().values(), 'the film list', seconds=10)
    _open_listed(camera, guide, name)


def _open_listed(camera, guide, name):
    with guide.step(f'Choose {name}'):
        camera.select_native_menu_label(name)
    camera.press('menu')
    camera.wait_until(lambda: 'EDIT FILM' in camera.native_menu_labels().values(), f"{name}'s page", seconds=10)


def _press_row(camera, guide, label):
    with guide.step(f'Choose {label}'):
        camera.select_native_menu_label(label)
    camera.press('menu')


def prepare(camera, guide):
    """Desert 01's color groups over the live view, with SATURATION focused; PROVIA's chroma."""
    camera.set_focus_mode('mf')
    wait_loaded(camera, IDS)
    provia = xpp.base_color(camera, guide)['chroma']
    open_film(camera, guide, 'Desert 01')
    _press_row(camera, guide, 'EDIT FILM')
    camera.wait_until(lambda: set(GROUPS) <= set(shown(camera)), 'the film over the live view', seconds=10)
    camera.wait_until(lambda: previewed_chroma(camera) == document(IDS[0])['chroma'], 'Desert 01 in the live view',
                      seconds=10)
    with guide.step('Choose SATURATION'):
        for _ in range(SATURATION):
            camera.press('down')
    return provia


def copy_every_source(camera, guide, provia):
    """Copy SATURATION from PROVIA and each card film with RIGHT; the last film is the result."""
    # The film's own group is no source yet, so RIGHT starts the list: PROVIA, then the card films.
    films = [(document(ident)['name'], document(ident)['chroma']) for ident in IDS]
    for name, chroma in (('PROVIA', provia), *films):
        camera.press('right')
        with guide.step(f'SATURATION from {name}', hold=1.2):
            camera.wait_until(lambda: previewed_chroma(camera) == chroma, f'{name} in the live view', seconds=5)
            texts = shown(camera)
            assert texts[texts.index('SATURATION') + 1] == name, texts
    return films[-1]


def save(camera, guide, chroma):
    """SAVE the film, read its file, and open it again from the list."""
    path = film_path(IDS[0])
    camera.press('back')
    camera.wait_until(lambda: 'SAVE' in camera.native_menu_labels().values(), "Desert 01's page", seconds=10)
    _press_row(camera, guide, 'SAVE')
    camera.wait_until(lambda: 'SAVED' in shown(camera), 'SAVE to report SAVED', seconds=20)
    with guide.step('View the saved film'):
        saved = json.loads(camera.card_file(path))
        assert saved == {**document(IDS[0]), 'chroma': chroma}, saved
    camera.press('back')
    camera.wait_until(lambda: 'NEW FILM' in camera.native_menu_labels().values(), 'the film list', seconds=10)
    _open_listed(camera, guide, 'Desert 01')
    with guide.step('Reopen the saved Desert 01'):
        camera.wait_until(lambda: previewed_chroma(camera) == chroma, 'the saved film in the live view', seconds=10)
