"""FILM ICONS: STOCK, TILES and FRAMES on every film icon surface.

Resource ids never change with the pack; the drawn native object's data
pointer does (lib/films/icon-packs). Every check reads the actual drawn
objects: each film icon object must point at the selected pack's blob for
that film and style (picker or Q), or, under STOCK, outside every pack.

- `switch_packs` changes the pack through the SCREEN SET-UP row and checks the very
  next FILM SIMULATION row and picker draw and the SETTINGS.JSN section each
  time; `power_cycle` keeps the pack across POWER off and a cold boot, and
  `power_cycle_surfaces` draws it. Where Focalized UI draws the menu, these
  read what it rasterized since the pack changed (focal_artwork.py) instead
  of stock's object lists.
- `surfaces_<theme>_<pack>_<group>` boot with the pack and theme saved and
  screenshot every surface: the FILM SIMULATION row value and picker strip
  (built-in, LEICA X, ACROS and a card film without icon=, the star), HIDE
  FILMS, the shooting display, the Q tile, RECIPES badges and the recipe
  editor's film row and choices, and Film Editor's list with NEW FILM.
"""
import json
import struct

from decomp.mods.lib.settings.runtime_layout import COUNT_OFFSET, MAX_FILES
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import SETTINGS, card_files
from tools.walkthroughs.settings_save import wait_saved
from tools.walkthroughs.text_entry import _font_objects
from tools.walkthroughs.menu_style import offered, stock_offered
from tools.walkthroughs.films.choices import film_setting
from tools.walkthroughs.films.observe import memory, open_film_q, wait_loaded
from tools.walkthroughs.films.selection import picker, selected_film
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.focal_artwork import FocalArtwork
from tools.walkthroughs.target import built

from .menu_icon import RECIPE_FILES
from tools.walkthroughs import saved_settings

PACKS = ('stock', 'tiles', 'frames')
LABELS = ('STOCK', 'TILES', 'FRAMES')
THEMES = ('stock', 'x100vi')
SLUGS = ('provia', 'velvia', 'astia', 'classic-chrome', 'pro-neg-hi', 'pro-neg-std',
         'monochrome', 'mono-ye', 'mono-r', 'mono-g', 'sepia',
         'eterna', 'bleach-bypass', 'classic-neg', 'nostalgic-neg', 'reala-ace',
         'neutral', 'acros', 'acros-ye', 'acros-r', 'acros-g', 'leica-x', 'custom', 'new')
# A card film without icon= draws the card-film artwork (the star).
STAR = {'FUJIMOD/FILMS/200STAR.JSN': b'{"name":"Star","base":"provia"}\n'}
FILES = {**RECIPE_FILES, **STAR}
# Card copies of the retired ACROS films (208-211) are left out of the catalog.
CARD_IDS = (200, 213)
FILM_EDITOR = ref(menu='film_editor_item')
HIDE_FILMS = built('hide-films')
# FILM ICONS exists only on bodies built with icon packs.
ICON_PACKS = built('lib-films/icon-packs')


def settings(pack, theme='stock'):
    document = {'films': {'hidden': []}, 'menu': {'style': theme}}
    if pack:
        document['film_icons'] = {'pack': PACKS[pack]}
    return (json.dumps(document) + '\n').encode('ascii')


def icon_ids(camera):
    """{resource id: (slug, style)} from the linked film_icon_pack_ids."""
    base = camera.symbols['film_icon_pack_ids']
    ids = {}
    for index, slug in enumerate(SLUGS):
        picker_id, q_id = struct.unpack('<2I', memory(camera, base + 8 * index, 8))
        ids[picker_id], ids[q_id] = (slug, 0), (slug, 1)
    return ids


def blobs(camera):
    """{(pack, slug, style): blob address} for built packs (0 when not built)."""
    base = camera.symbols['film_icon_pack_blobs']
    found = {}
    for pack in range(1, len(PACKS)):
        for index, slug in enumerate(SLUGS):
            for style in range(2):
                found[pack, slug, style] = camera.word(base + 4 * (((pack - 1) * len(SLUGS) + index) * 2 + style))
    return found


def drawn(camera):
    """Every drawn native resource object: (resource, data pointer, kind, box)."""
    for bank in range(20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        for _ in range(128):
            if not node:
                break
            raw = memory(camera, node, 0x34)
            following, _, resource, text, _, kind = struct.unpack_from('<6I', raw)
            width, height = struct.unpack_from('<2H', raw, 0x2a)
            x, y = struct.unpack_from('<2h', raw, 0x30)
            yield resource, text, kind, (x, y, x + width, y + height)
            node = following
        else:
            raise AssertionError('Unbounded resource object list')


def wait_pack(camera, pack):
    camera.wait_until(lambda: camera.word(camera.symbols['film_icon_pack_active']) == pack,
                      f'FILM ICONS {LABELS[pack]} applied', seconds=20)
    assert camera.word(camera.symbols['film_icon_pack_status']) == 0


def focal_menu(camera):
    """Focalized UI draws the open menu (MENU STYLE FUJIMOD)."""
    menu = getattr(camera, 'focalized_ui_menu', None)
    return menu is not None and menu.open(camera.board)


def check_surface(camera, guide, surface, pack, need=(), minimum=1, artwork=None):
    """The film icons drawn now use pack: data pointers, never ids. Stock's
    drawn objects give them; a menu Focalized UI draws gives what it
    rasterized since `artwork` was cleared (the pack's last change)."""
    ids, built = icon_ids(camera), blobs(camera)
    pack_addresses = {address for address in built.values() if address}
    focal = focal_menu(camera)
    if focal:
        assert artwork is not None, (surface, 'Focalized UI draws this menu: read its artwork')
        icons = [(ids[resource], data, None) for resource, data in artwork.drawn() if resource in ids]
    else:
        icons = [(ids[resource], text, box) for resource, text, kind, box in drawn(camera)
                 if resource in ids and kind != 1]
    report = [dict(slug=slug, style=('picker', 'q')[style], data=hex(text), box=box)
              for (slug, style), text, box in icons]
    guide.report.setdefault('film_icon_packs', []).append(dict(
        surface=surface, pack=PACKS[pack], renderer='focalized-ui' if focal else 'stock', icons=report,
        screenshot=guide.report['steps'][-1]['screenshot']))
    assert len(icons) >= minimum, (surface, 'film icons drawn', report)
    missing = set(need) - {slug for (slug, _), _, _ in icons}
    assert not missing, (surface, 'missing film icons', missing, report)
    for (slug, style), text, box in icons:
        if pack:
            assert text == built[pack, slug, style] != 0, (surface, slug, style, hex(text), PACKS[pack])
        else:
            assert text and text not in pack_addresses, (surface, slug, style, hex(text), 'not STOCK')


def _choose_picker_film(camera, value):
    native = picker(camera)
    key = native['keys'][native['values'].index(value)]
    camera.until('down', lambda menu: menu['selected_item']['value'] == key, 64)


def menu_surfaces(camera, guide, pack):
    with guide.step('FILM SIMULATION row'):
        camera.select_menu_item(film_setting(camera))
    check_surface(camera, guide, 'FILM SIMULATION row value', pack, need=('provia',))
    camera.open_menu_item(film_setting(camera))
    with guide.step('FILM SIMULATION picker', hold=1):
        pass
    check_surface(camera, guide, 'FILM SIMULATION picker strip', pack, minimum=3)
    _choose_picker_film(camera, 213)
    with guide.step('FILM SIMULATION picker: LEICA X'):
        pass
    check_surface(camera, guide, 'FILM SIMULATION picker: LEICA X', pack, need=('leica-x',), minimum=3)
    camera.press('back')
    if not HIDE_FILMS:
        return
    with guide.step('Choose FUJIMOD > HIDE FILMS'):
        camera.select_menu_item(ref(menu='hide_films_item'))
    camera.open_menu_item(ref(menu='hide_films_item'))
    with guide.step('HIDE FILMS (names only)'):
        camera.select_menu_item(ref(menu='hide_film_213'))
    check_surface(camera, guide, 'HIDE FILMS', pack, minimum=0)


def card_surfaces(camera, guide, pack):
    """The picker on ACROS and on a card film without icon=."""
    camera.select_menu_item(film_setting(camera))
    camera.open_menu_item(film_setting(camera))
    for value, slug, name in ((20, 'acros', 'ACROS'), (200, 'custom', 'Star')):
        _choose_picker_film(camera, value)
        with guide.step(f'FILM SIMULATION picker: {name}'):
            pass
        check_surface(camera, guide, f'FILM SIMULATION picker: {name}', pack, need=(slug,), minimum=3)
    camera.press('back')


def live_and_q(camera, guide, pack):
    from .menu_icon import choose_optional
    camera.set_display_level('standard')
    camera.return_to_shooting()
    with guide.step('Shooting display: PROVIA'):
        assert selected_film(camera) == 0
    check_surface(camera, guide, 'Shooting display: PROVIA', pack, need=('provia',))
    choose_optional(camera, guide, 213, 'LEICA X')
    with guide.step('Shooting display: LEICA X'):
        assert selected_film(camera) == 213
    check_surface(camera, guide, 'Shooting display: LEICA X', pack, need=('leica-x',))
    tile = open_film_q(camera)
    with guide.step('Q: Film Simulation tile, LEICA X'):
        camera.select_q_tile(tile // 4 + 1, tile % 4 + 1)
    check_surface(camera, guide, 'Q tile: LEICA X', pack, need=('leica-x',))
    camera.dial(1)
    with guide.step('Q: Film Simulation tile, next film'):
        pass
    check_surface(camera, guide, 'Q tile: next film', pack)
    camera.half_press_shutter()


def recipes(camera, guide, pack):
    from decomp.mods.recipes.walkthroughs._helpers import (action, choose_item, library_position,
                                                           on_page, open_edit_row, open_library_list,
                                                           open_list_row, open_root, wait_card)
    wait_card(camera, count=4)
    open_root(camera, guide)
    open_library_list(camera, guide)
    with guide.step('RECIPES list'):
        pass
    check_surface(camera, guide, 'RECIPES list badges', pack, minimum=3)
    with guide.step('Choose LEICA X recipe'):
        choose_item(camera, f'recipes_list_row_{library_position(camera, "LEICAX.JSN")}')
    # The BY NAME list marks the LEICA X entry with its film icon.
    check_surface(camera, guide, 'RECIPES list: LEICA X', pack, need=('leica-x',), minimum=1)
    # LEICA X is protected, so EDIT/CHECK is grayed out; use a writable recipe
    # for the editor's film row.
    position = library_position(camera, 'MNUPROV.JSN')
    with guide.step('Choose a writable recipe'):
        choose_item(camera, f'recipes_list_row_{position}')
    open_list_row(camera, position)
    action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    with guide.step('Recipe page: FILM SIMULATION row'):
        choose_item(camera, 'recipes_edit_row_2')
    # The recipe page names its film in text; any icon drawn must be the pack's.
    check_surface(camera, guide, 'Recipe editor: film row', pack, minimum=0)
    open_edit_row(camera, 2)
    with guide.step('Recipe editor: film choices'):
        pass
    check_surface(camera, guide, 'Recipe editor: film choices', pack, minimum=0)
    camera.press('back')


def film_editor(camera, guide, pack):
    from tools.walkthroughs.films.observe import choose_editor_row, wait_editor
    camera.set_focus_mode('mf')
    with guide.step(t'Choose {FILM_EDITOR.path()}'):
        camera.select_menu_item(FILM_EDITOR)
    camera.press('right', navigation=True)
    wait_editor(camera, 1, 0)
    with guide.step('Film Editor: films and NEW FILM'):
        pass
    check_surface(camera, guide, 'Film Editor list', pack, need=('custom', 'leica-x', 'new'), minimum=3)
    # NEW FILM follows the card films.
    choose_editor_row(camera, 1, len(CARD_IDS))
    with guide.step('Film Editor: NEW FILM'):
        pass
    check_surface(camera, guide, 'Film Editor list: NEW FILM', pack, need=('new',), minimum=3)
    camera.press('back', navigation=True)


GROUPS = dict(menu=menu_surfaces, cards=card_surfaces, shooting=live_and_q,
              **({'recipes': recipes} if built('recipes') else {}),
              **({'editor': film_editor} if built('film-editor') else {}))


def _surfaces(theme, pack, group):
    @card_files({**FILES, SETTINGS: settings(pack, theme)})
    @walkthrough(f'FILM ICONS {LABELS[pack]} in {theme.upper()}: {group} surfaces')
    def guide(camera, guide):
        wait_loaded(camera, CARD_IDS)
        wait_pack(camera, pack)
        GROUPS[group](camera, guide, pack)
    guide.walkthrough_factory = True
    return guide


if ICON_PACKS:
    for _theme in THEMES:
        for _pack, _name in enumerate(PACKS):
            for _group in GROUPS:
                globals()[f'surfaces_{_theme}_{_name}_{_group}'] = _surfaces(_theme, _pack, _group)


def _section(camera):
    return saved_settings.section(camera, 'film_icons')


def _row_and_picker(camera, guide, pack, artwork):
    camera.return_to_shooting()
    with guide.step(f'{LABELS[pack]}: FILM SIMULATION row'):
        camera.select_menu_item(film_setting(camera))
    check_surface(camera, guide, f'{LABELS[pack]}: FILM SIMULATION row value', pack, need=('provia',),
                  artwork=artwork)
    camera.open_menu_item(film_setting(camera))
    with guide.step(f'{LABELS[pack]}: FILM SIMULATION picker'):
        pass
    check_surface(camera, guide, f'{LABELS[pack]}: picker strip', pack, minimum=3, artwork=artwork)
    camera.press('back')


def _choose_pack(camera, guide, pack, artwork=None):
    apply_menu_choice(camera, guide, 'film_icons_item', pack, LABELS[pack])
    wait_pack(camera, pack)
    # Only what is drawn from here shows the new pack.
    if artwork is not None:
        artwork.clear()
    camera.return_to_shooting()
    wait_saved(camera, 'film_icons_settings',
               lambda: (_section(camera) or {}) == ({'pack': PACKS[pack]} if pack else {}),
               f'FILM ICONS {LABELS[pack]} saved')

if ICON_PACKS:

    @card_files({**STAR, SETTINGS: settings(0)})
    @walkthrough('Switch FILM ICONS between STOCK, TILES and FRAMES')
    def switch_packs(camera, guide):
        wait_loaded(camera, (200,))
        wait_pack(camera, 0)
        with FocalArtwork(camera) as artwork:
            _row_and_picker(camera, guide, 0, artwork)
            for pack in (1, 2, 0):
                _choose_pack(camera, guide, pack, artwork)
                _row_and_picker(camera, guide, pack, artwork)
        # Both packs built once each, and kept.
        heap = camera.word(camera.symbols['film_icon_pack_heap_bytes'])
        guide.report['film_icon_pack_heap_bytes'] = heap
        assert 2 * 48 * 1024 < heap < 2 * 56 * 1024, heap


    @card_files({**STAR, SETTINGS: settings(0)})
    @walkthrough('Keep FILM ICONS after turning the camera off and on')
    def power_cycle(camera, guide):
        owners = camera.word(camera.symbols['x70_settings_runtime'] + COUNT_OFFSET)
        guide.report['settings_owners'] = owners
        assert 0 < owners <= MAX_FILES, owners
        # FILM ICONS takes one mod setting id (its row); none may be refused.
        count = camera.word(camera.symbols['x70_mod_settings_count'])
        refusals = camera.word(camera.symbols['x70_mod_setting_refusals'])
        guide.report['mod_settings'] = dict(count=count, refusals=refusals)
        assert count < 512 and refusals == 0, (count, refusals)
        wait_pack(camera, 0)
        _choose_pack(camera, guide, 2)
        camera.return_to_shooting()
        with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
            camera.power_cycle()
        wait_pack(camera, 2)
        row = ref(menu='film_icons_item')
        camera.select_menu_item(row)
        camera.open_menu_item(row)
        with guide.step('FILM ICONS after restarting'):
            assert camera.menu()['selected_item']['value'] == 2
        camera.press('back')
        # Only the saved pack is built at boot.
        assert camera.word(camera.symbols['film_icon_pack_heap_bytes']) < 56 * 1024


    @walkthrough('Draw the kept FILM ICONS pack after turning the camera off and on', start_from=power_cycle)
    def power_cycle_surfaces(camera, guide):
        with FocalArtwork(camera) as artwork:
            _row_and_picker(camera, guide, 2, artwork)


    @card_files({**STAR, SETTINGS: settings(0)})
    @walkthrough('UI task stack while building and drawing FILM ICONS packs')
    def stack(camera, guide):
        """Task 1 (UI) stack: the pack is built by the row's change callback and
        every bitmap draw passes the data alias. The lowest STACK_FILL bytes
        above the guard are painted, then scanned for the bytes never written;
        1 KB must stay untouched above the guard."""
        wait_loaded(camera, (200,))
        wait_pack(camera, 0)
        camera.return_to_shooting()
        base = _guard(camera)
        _paint(camera, base)
        marks = {}
        for pack in (1, 2):
            _choose_pack(camera, guide, pack)
            marks[f'{LABELS[pack]} chosen'] = _headroom(camera, base)
            with FocalArtwork(camera) as artwork:
                _row_and_picker(camera, guide, pack, artwork)
            marks[f'{LABELS[pack]} drawn'] = _headroom(camera, base)
        with guide.step('View the UI task stack headroom'):
            guide.report['task1_stack_untouched'] = dict(marks, painted=STACK_FILL)
            assert min(marks.values()) >= 1024, marks
            assert all(camera.word(base + 4 * i) == 0x01010101 for i in range(4))


# Task 1 (UI) stack paint-and-scan for the stack guide.
STACK_FILL = 0x600
PAINT = 0x6a


def _guard(camera):
    """Base of task 1's stack: dispatch_check_task_stack's slot word."""
    interfaces = camera.catalog.stock_symbols()['dispatch_interfaces']
    for interface in (0, 1):
        methods = camera.word(interfaces + 4 * interface)
        if not methods:
            continue
        slot = methods + 0x184          # dispatch_stack_guard_methods.slots[0], task 1
        stack_pointer = camera.word(slot + 0xc)
        base = camera.word(stack_pointer) if stack_pointer else 0
        if base and all(camera.word(base + 4 * i) == 0x01010101 for i in range(4)):
            return base
    raise AssertionError('task 1 stack guard not found')


def _paint(camera, base):
    camera.board.write_memory(base + 16, bytes([PAINT]) * STACK_FILL, 0)


def _headroom(camera, base):
    data = bytes(camera.board.read_memory(base + 16, STACK_FILL, 0))
    untouched = 0
    while untouched < len(data) and data[untouched] == PAINT:
        untouched += 1
    return untouched


# FILM ICONS options (lib/films/icon-choice/x70-110/film_icons.c): every option row shows its name and
# that pack's PROVIA sample, whichever pack is drawn, in every menu theme.
# One guide per theme boots with TILES drawn (so a sample that followed the
# drawn pack would show), opens the options and checks each option: its
# sample is built, one native object draws that option's own sample data
# (36 x 36), a text object (its name) sits right of it in the same row, and
# the screenshot has ink in both boxes apart from the row behind them.
STYLES = ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01')
FILM_ICONS = ref(menu='film_icons_item')
SAMPLE_INK = 0.05   # share of the icon box apart from its row
LABEL_INK = 0.02    # share of the name's box apart from its row


def option_samples(camera):
    """[(data address, size)] per option, from film_icon_samples."""
    base = camera.symbols['film_icon_samples']
    found = []
    for index in range(len(PACKS)):
        magic, width, height, data, size = struct.unpack('<IHHII', memory(camera, base + 20 * index, 16))
        assert magic == 0x58424d52 and (width, height) == (36, 36) and data and size > 256, (
            'FILM ICONS sample not built', LABELS[index], hex(magic), width, height, hex(data), size)
        found.append(data)
    return found


def ink_share(pixels, box):
    """Share of an overlay box's LCD pixels (x 9/8 wider) apart from the
    row colour sampled on the box's outline."""
    import numpy as np
    x0, y0, x1, y1 = box
    area = pixels[y0:y1, x0 * 9 // 8:x1 * 9 // 8].astype(int)
    edge = np.concatenate([area[0], area[-1], area[:, 0], area[:, -1]])
    row = np.median(edge, axis=0)
    return round(float((np.abs(area - row).max(axis=2) > 48).mean()), 3)


def check_options(camera, guide, style):
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(camera.output / guide.report['steps'][-1]['screenshot']).convert('RGB'))
    objects = list(drawn(camera))
    texts = [box for _, _, kind, box in objects if kind == 1]
    rows = []
    for index, data in enumerate(option_samples(camera)):
        icon = [box for _, text, kind, box in objects if text == data and kind != 1]
        assert len(icon) == 1, (style, LABELS[index], 'sample objects', icon)
        x0, y0, x1, y1 = icon = icon[0]
        assert (x1 - x0, y1 - y0) == (36, 36), (style, LABELS[index], icon)
        middle = (y0 + y1) // 2
        name = [box for box in texts if box[1] <= middle < box[3] and x1 <= box[0] < x1 + 24]
        assert len(name) == 1, (style, LABELS[index], 'name beside the sample', icon, name)
        name = name[0]
        rows.append(dict(option=LABELS[index], sample=icon, name=name,
                         sample_ink=ink_share(pixels, icon), name_ink=ink_share(pixels, name)))
    guide.report['film_icons_options'] = rows
    for row in rows:
        assert row['sample_ink'] >= SAMPLE_INK, (style, 'empty sample', row)
        assert row['name_ink'] >= LABEL_INK, (style, 'empty name', row)
    # One option per row, top to bottom in pack order.
    tops = [row['sample'][1] for row in rows]
    assert tops == sorted(tops) and len(set(tops)) == len(tops), (style, tops)


def settled_step(camera, guide, title, attempts=4):
    """A step whose screenshot matches the one before it (as
    menu-theme/contrast.py): CUPERTINO slides its popup in."""
    previous = None
    for attempt in range(attempts):
        with guide.step(title if not attempt else f'{title} (settled)', hold=1):
            pass
        current = (camera.output / guide.report['steps'][-1]['screenshot']).read_bytes()
        if current == previous:
            return
        previous = current
    raise AssertionError(('Screen still moving', title))


def check_row(camera, guide, style):
    """The SCREEN SET-UP row: its value is the plain name in the value
    column, level with the row's name, and no sample is drawn there."""
    objects = list(drawn(camera))
    data = set(option_samples(camera))
    places = {(entry['x'], entry['y']) for entry in _font_objects(camera) if entry.get('text') == 'FILM ICONS'}
    name = [box for _, _, kind, box in objects if kind == 1 and box[0] < 400 and box[:2] in places]
    assert len(name) == 1, (style, 'FILM ICONS row name', name)
    middle = (name[0][1] + name[0][3]) // 2
    value = [box for _, _, kind, box in objects if kind == 1 and box[0] >= 400 and box[1] <= middle < box[3]]
    guide.report['film_icons_row'] = dict(name=name[0], value=value)
    assert len(value) == 1, (style, 'FILM ICONS row value', name, value)
    assert not [box for _, text, _, box in objects if text in data], (style, 'sample drawn on the page')


def _options(option):
    style = STYLES[option]
    document = {'menu': {'style': style}, 'films': {'hidden': []}, 'film_icons': {'pack': 'tiles'}}

    @card_files({SETTINGS: (json.dumps(document) + '\n').encode('ascii')})
    @walkthrough(f'FILM ICONS options show each pack\'s sample in {style.upper()}')
    def guide(camera, guide):
        assert camera.word(camera.symbols['x70_menu_style_selected']) == option
        wait_pack(camera, 1)
        camera.select_menu_item(FILM_ICONS)
        settled_step(camera, guide, f'{style.upper()}: SCREEN SET-UP, FILM ICONS selected')
        check_row(camera, guide, style.upper())
        camera.open_menu_item(FILM_ICONS)
        assert camera.menu()['selected_item']['value'] == 1
        settled_step(camera, guide, f'{style.upper()}: FILM ICONS options')
        check_options(camera, guide, style.upper())
        camera.press('back')
    guide.walkthrough_factory = True
    return guide


if ICON_PACKS:
    for _option, _style in enumerate(STYLES):
        # Each guide asserts its saved style loaded: only where MENU STYLE offers it.
        globals()[f'options_{_style}'] = (stock_offered(_options(_option)) if _option == 0
                                          else offered(_option, _options(_option)))
