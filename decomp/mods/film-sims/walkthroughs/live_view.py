"""Native film commits followed by shooting-display icon evidence."""
from tools.walkthroughs.card_json import card_json
import struct
from pathlib import Path
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.teleconverter import offered
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.catalog import CARD_FILES, catalog
from tools.walkthroughs.films.choices import choose_film, drawn_labels, picker_order
from tools.walkthroughs.films.icons import expected_icons, film_slug, screenshot
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_LOADER
from tools.walkthroughs.native_objects import native_objects as _objects, plate_contents
from tools.walkthroughs.target import firmware_id
from decomp.mods.lib.films.info_plates import INFO_PLATES
from .prepared import CARD_FILMS, films_ready


# The film icon sits immediately left of the stock digital focal length icon
# (native object 0xff000021 at (70, 7), 36 units square) in the top row.
# hud-layout's PHONE layout (its default) moves both to the bottom-right
# corner: the film icon in the corner, the focal length directly above it.
# Per-body stock film-sim icon ids and the icon's draw position come from the
# compiled walkthrough section (generate.py).
INDICATOR_SECTION = '.x70mod.walkthrough_film_indicator'

PHONE_BOXES = ((682, 433, 718, 469), (682, 395, 718, 431))


def _indicator(camera):
    raw = camera.inventory.unloaded_section(INDICATOR_SECTION)
    film = struct.unpack_from('<10I', raw, 0)
    icon_x, icon_y = struct.unpack_from('<2H', raw, 40)
    return film, icon_x, icon_y


def stock_film_sprites(camera):
    """The stock generic film-sim icon ids this body draws (to withdraw)."""
    film, _, _ = _indicator(camera)
    return set(film)


def icon_boxes(camera):
    """(film icon box, digital focal length box) for the built HUD layout."""
    phone = 'hud_layout_phone' in camera.symbols and camera.word('hud_layout_phone') == 1
    if phone:
        return PHONE_BOXES
    _, icon_x, icon_y = _indicator(camera)
    # The film icon is 36x36 at the body's icon position; the focal length icon
    # follows at the X70 spacing (36 units right) unless the body moves it.
    return ((icon_x, icon_y, icon_x + 36, icon_y + 36),
            (icon_x + 36, icon_y, icon_x + 72, icon_y + 36))


def view_icons(camera, guide, films):
    camera.set_display_level('standard')
    # Commit the initial default again, after a different choice.
    choose_film(camera, guide, 1)
    # Visit the films in the picker's own row order, so each choice is one
    # row from the last (the X-E2S picker does not follow catalog order).
    order = picker_order(camera)
    for film in sorted(films, key=lambda film: order.index(film) if film in order else len(order)):
        choose_film(camera, guide, catalog(camera).films.index(film), row_step=False)
        with guide.step(f'View {film.label} in shooting'):
            assert camera.session.sample(False)['ui']['mode'] == 3
            assert not camera.menu_is_open()
            assert selected_film(camera) == film.value
        assert_icon(camera, guide, film.value, film.label,
                    expected_icons(camera, film_slug(film))[0])


@card_files(CARD_FILES)
@walkthrough('View every stock and built-in film icon in shooting', start_from=films_ready)
def film_icons(camera, guide):
    view_icons(camera, guide, [f for f in catalog(camera).films if f.value < 200])


if CARD_FILMS:
    @needs_linked(CARD_LOADER)
    @card_files(CARD_FILES)
    @walkthrough('View every card film icon in shooting', start_from=films_ready)
    def card_film_icons(camera, guide):
        view_icons(camera, guide, [f for f in catalog(camera).films if f.value >= 200])


def overlaps(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def assert_icon(camera, guide, value, label, icon):
    objects = list(_objects(camera))
    matches = [box for resource, kind, box in objects if resource == icon and kind != 1]
    assert matches, ('No native shooting icon object', label, hex(icon), objects)
    film_box = icon_boxes(camera)[0]
    assert matches == [film_box], (label, 'film icon is not at its HUD place', matches)
    # The stock film sprites are replaced by the one icon.
    assert not [r for r, kind, _ in objects if r in stock_film_sprites(camera) and kind != 1], \
        (label, 'stock film sprite still drawn', objects)
    # Nothing else drawn may cover the icon (backgrounds use resource 0xff000000).
    assert not [(hex(r), box) for r, kind, box in objects
                if kind != 1 and r not in (icon, 0xff000000, 0) and overlaps(box, film_box)], \
        (label, 'film icon overlaps another indicator', objects)
    assert all(obj['text'].strip() != label for obj in drawn_labels(camera)), \
        ('Full film name remains in shooting', label)
    with Image.open(screenshot(camera, guide)) as frame:
        # Require visible high-contrast icon ink inside its actual native
        # object bounds; a resource id alone cannot qualify a screenshot.
        # The light plate behind a glyph reaches near-white on a stock film
        # badge but only ~160 on Neutral's gray plate, so qualify the plate's
        # presence, not near-white ink.
        ink = max((sum(1 for p in frame.convert('RGB').crop(box).getdata()
                      if min(p) >= 150) for box in matches), default=0)
    assert ink >= 20, ('Shooting icon has no visible ink', label, matches, ink)
    guide.report.setdefault('live_view_film_icons', []).append(dict(
        value=value, label=label, resource=icon, boxes=matches,
        ink=ink, screenshot=guide.report['steps'][-1]['screenshot']))


# These are the shipped optional documents, not rewritten film fixtures.
OPTIONAL_ROOT = Path(__file__).resolve().parents[2] / 'card-films/builtin'
OPTIONAL_FILES = {str(p.relative_to(folder)).replace('\\', '/'): p.read_bytes()
                  for folder in (OPTIONAL_ROOT / 'acros', OPTIONAL_ROOT / 'leica-x')
                  for p in folder.rglob('*.JSN')}


if CARD_FILMS:
    @card_files(OPTIONAL_FILES)
    @walkthrough('View the shipped Leica X icon in shooting')
    def optional_film_icons(camera, guide):
        from tools.walkthroughs.films.choices import film_setting
        from tools.walkthroughs.films.observe import wait_loaded
        # Card copies of the retired ACROS films (208-211) are left out.
        ids = (213,)
        wait_loaded(camera, ids)
        camera.set_display_level('standard')
        count = next(row['size'] // 116 for row in camera.inventory.manifest['symbols']
                     if row.get('mod') == 'lib-films/picker' and row['name'] == 'film_recipes')
        for ident in ids:
            _, raw = next((p, raw) for p, raw in OPTIONAL_FILES.items()
                             if '/FILMS/' in p and Path(p).name.startswith(str(ident)))
            document = card_json(raw)
            key = 14 + count + ident - 200
            camera.return_to_shooting()
            with guide.step('Choose FILM SIMULATION'):
                camera.select_menu_item(film_setting(camera))
            camera.open_menu_item(film_setting(camera))
            with guide.step(f"Choose {document['name']}"):
                camera.until('down', lambda menu: menu['selected_item']['value'] == key, 64)
            camera.press('menu')
            camera.return_to_shooting()
            with guide.step(f"View {document['name']} in shooting"):
                assert not camera.menu_is_open()
                assert camera.session.sample(False)['ui']['mode'] == 3
                assert selected_film(camera) == ident
            assert_icon(camera, guide, ident, document['name'],
                        expected_icons(camera, document.get('icon', 'custom'))[0])


DIGITAL_FOCAL_LENGTH = ref(menu='ui_shooting_menu_node', key=0x6b)


def choose_focal_length(camera, guide, index, label):
    camera.return_to_shooting()
    with guide.step('Choose DIGITAL TELE-CONV.'):
        camera.select_menu_item(DIGITAL_FOCAL_LENGTH)
    camera.open_menu_item(DIGITAL_FOCAL_LENGTH)
    with guide.step(f'Choose {label}'):
        select_choice(camera, index)
    camera.press('menu')
    camera.return_to_shooting()


if offered():
    @card_files(CARD_FILES)
    @walkthrough('View film icons beside the digital focal length icon', start_from=films_ready)
    def film_icons_with_focal_length(camera, guide):
        camera.set_display_level('standard')
        films = catalog(camera).films
        for index, label in ((1, '35mm'), (2, '50mm')):
            choose_focal_length(camera, guide, index, label)
            film = films[index]
            choose_film(camera, guide, index)
            with guide.step(f'View {film.label} with {label} in shooting'):
                assert not camera.menu_is_open()
            objects = list(_objects(camera))
            film_box, focal_box = icon_boxes(camera)
            focal = [box for r, kind, box in objects if kind != 1 and r in (0xff000021, 0xff000022)]
            assert focal == [focal_box], (label, focal, objects)
            # Side by side at the top left, or stacked at the bottom right.
            assert not overlaps(film_box, focal[0])
            assert_icon(camera, guide, film.value, film.label, expected_icons(camera, film_slug(film))[0])


# The information screen's FILM plate (lib/films info_plates.py). Stock has a
# value sprite only for its own films; an added film draws its icon there.
INFO_PLATE = INFO_PLATES.get(firmware_id())

if INFO_PLATE:
    INFO_FILM_PLATE = INFO_PLATE['plate']

    @card_files(CARD_FILES)
    @walkthrough('View an added film on the information screen', start_from=films_ready)
    def info_screen_film(camera, guide):
        films = catalog(camera).films
        choose_film(camera, guide, 0)
        camera.set_display_level('info_panel')
        with guide.step(f'View {films[0].label} on the information screen'):
            stock = plate_contents(camera, INFO_FILM_PLATE)
            assert stock, 'stock draws no FILM value'
        acros = next(i for i, film in enumerate(films) if film_slug(film) == 'acros')
        choose_film(camera, guide, acros)
        camera.set_display_level('info_panel')
        with guide.step(f'View {films[acros].label} on the information screen'):
            added = plate_contents(camera, INFO_FILM_PLATE)
            assert len(added) == len(stock), (stock, added)
            assert {resource for resource, _ in added} != {resource for resource, _ in stock}, added
            # The icon starts where a value-high square centered in the
            # value's box would, and stays inside that box.
            x, y, width, height = INFO_PLATE['value']
            (_, box), = added
            assert box[:2] == (x + (width - height) // 2, y), added
            assert box[2] <= x + width and box[3] <= y + height, added
