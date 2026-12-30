"""The photo's own film icon on the playback screen and on the information screen.

One film of each kind stock's playback can meet: a stock film keeps stock's
sprites, an added film and a card film show their picker icon in the same
place, and a film code this build does not know shows no film, as in stock."""
from io import BytesIO
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.icons import expected_icons, film_slug, icon_names
from tools.walkthroughs.films.photo import added_film_mode
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.native_objects import native_objects
from tools.walkthroughs.photos import saved_photos
from .prepared import CARD_FILMS, ordinary_films_ready

VELVIA, ACROS = 3, 20
VELVIA_MODE, UNKNOWN_MODE = 0x200, 0x700        # MakerNote FilmMode codes; stock has no 0x700


def _stock_sprites(camera):
    """Stock's film sprites, in its own order: (playback screen, information screen)."""
    from decomp.mods.lib.films.generate import indicator_admission
    from decomp.mods.lib.films.info_plates import INFO_PLATES
    body = camera.catalog.firmware_id
    return indicator_admission(body)['film'], INFO_PLATES[body]['values']


def _playback_screens(camera):
    """The stock playback screens with the shooting data over the picture."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_layout import enum_names
    names = enum_names(Corpus(camera.catalog.firmware_id), 'UILIB_SUB_SCR_PLAYINFO')
    return {names['UILIB_SUB_SCR_PLAYSTART'], names['UILIB_SUB_SCR_PLAYMODE']}


def _ready_for_keys(camera):
    """Playback drops a key sent while the page's work is still queued, as enter_playback waits for between photos."""
    camera.wait_until(lambda: all(task['status'] == 0x12 for task in camera.render_probe()['tasks'].values()),
                      'native UI and graphics queues drained', seconds=15)


def _film_artwork(camera):
    """{resource: box} of every film sprite or film icon on the finished screen."""
    known = {icon for icons in icon_names(camera).values() for icon in icons}
    known.update(*_stock_sprites(camera))
    reads = []

    def settled():
        objects = sorted((resource, box) for resource, _, box in native_objects(camera))
        reads.append(objects)
        return len(reads) > 2 and objects and reads[-1] == reads[-2] == reads[-3]
    camera.wait_until(settled, 'finished playback screen', seconds=15)
    return {resource: box for resource, box in reads[-1] if resource in known}


def _view(camera, guide, photo, label):
    """The film artwork on the photo's playback screen and on its information screen."""
    camera.enter_playback(photo)
    _ready_for_keys(camera)
    # The information screen first: the photo's metadata is then read, so the
    # playback screen that follows draws it from its first frame.
    camera.show_photo_information()
    with guide.step(f'View the information of the {label} photograph'):
        information = _film_artwork(camera)
    screens = _playback_screens(camera)
    for _ in range(8):
        page = camera.render_probe()['current_page']
        if page in screens:
            break
        _ready_for_keys(camera)
        camera.press('back', capture=False)
        camera.wait_until(lambda: camera.render_probe()['current_page'] != page, 'next playback screen', seconds=15)
    assert page in screens, 'DISP/BACK did not return to the playback screen'
    with guide.step(f'View the {label} photograph in playback'):
        shown = _film_artwork(camera)
    camera.half_press_shutter()
    camera.return_to_shooting()
    guide.report.setdefault('playback_film_icons', []).append(
        dict(film=label, playback=[[hex(r), b] for r, b in shown.items()],
             information=[[hex(r), b] for r, b in information.items()]))
    return shown, information


def _centered(box, slot):
    """An icon is a square of the sprite's height at its center; painted edges round by a pixel."""
    middle, half = (slot[0] + slot[2]) / 2, (slot[3] - slot[1]) / 2
    square = middle - half, slot[1], middle + half, slot[3]
    return all(abs(edge - want) <= 1 for edge, want in zip(box, square, strict=True))


def _photo(film_mode):
    """A small photograph whose Fujifilm MakerNote names this FilmMode."""
    note = struct.pack('<8sIH', b'FUJIFILM', 12, 2)     # offsets count from the note, its directory at 12
    note += struct.pack('<HHI4s', 0x0000, 7, 4, b'0130') + struct.pack('<HHIHH', 0x1401, 3, 1, film_mode, 0)
    note += bytes(4)
    exif = Image.Exif()
    exif[0x10f] = 'FUJIFILM'
    exif.get_ifd(0x8769).update({0x9000: b'0230', 0x9003: '2026:12:21 12:00:00', 0x927c: note,
                                 0xa002: 640, 0xa003: 480})
    data = BytesIO()
    Image.new('RGB', (640, 480), (90, 120, 150)).save(data, 'JPEG', exif=exif)
    return data.getvalue()


def _shoot(camera, guide, values):
    """One photograph per film value: [(film, photo)]."""
    films = catalog(camera).films
    photos = []
    for value in values:
        film = next(film for film in films if film.value == value)
        choose_film(camera, guide, films.index(film))
        camera.prepare_still_capture()
        camera.return_to_shooting()
        photos.append((film, camera.take_photo()))
    return photos


@walkthrough('The photo\'s own film icon in playback', role='test', start_from=ordinary_films_ready)
def photo_film_icon(camera, guide):
    stock, *added = _shoot(camera, guide, (VELVIA, ACROS, *CARD_FILMS[:1]))
    sprites = _stock_sprites(camera)
    film, photo = stock
    shown = _view(camera, guide, photo, film.label)
    # Stock's playback screen has no PROVIA sprite, so VELVIA is its first; the information screen's is its second.
    assert [list(screen) for screen in shown] == [[sprites[0][0]], [sprites[1][1]]], shown
    slots = [next(iter(screen.values())) for screen in shown]

    for film, photo in added:
        added_film_mode(camera.card_file(photo['path']), film.value)
        icon = expected_icons(camera, film_slug(film))[0]
        for screen, slot in zip(_view(camera, guide, photo, film.label), slots):
            assert list(screen) == [icon], (film.label, hex(icon), screen)
            assert _centered(screen[icon], slot), (film.label, screen, slot)


def _only_photo(camera, guide, label):
    camera.return_to_shooting()
    photo, = saved_photos(camera.board, strict=True).values()
    return _view(camera, guide, photo, label)


@card_files({'DCIM/100_FUJI/DSCF0001.JPG': _photo(VELVIA_MODE)})
@walkthrough('Stock\'s film icon for a photograph from another SD card', role='test')
def known_film(camera, guide):
    """The control for `unknown_film`: the camera reads this photograph's MakerNote."""
    shown = _only_photo(camera, guide, 'Velvia / VIVID')
    sprites = _stock_sprites(camera)
    assert [list(screen) for screen in shown] == [[sprites[0][0]], [sprites[1][1]]], shown


@card_files({'DCIM/100_FUJI/DSCF0001.JPG': _photo(UNKNOWN_MODE)})
@walkthrough('No film icon for another camera\'s film', role='test')
def unknown_film(camera, guide):
    assert _only_photo(camera, guide, 'unknown film') == ({}, {}), guide.report['playback_film_icons']
