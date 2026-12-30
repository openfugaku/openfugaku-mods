from tools.walkthroughs.card_json import card_json
from contextlib import nullcontext
from copy import deepcopy
from dataclasses import replace
import struct
from fujimod.walkthroughs import ref
from tools.walkthroughs.films.selection import picker, selected_film
from .catalog import BUILTIN_DOCUMENTS,catalog,card_document
from .observe import sources,wait_loaded
from .icons import assert_picker_icon, film_slug


def film_setting(camera):
    """The SHOOTING MENU's FILM SIMULATION row: its key is per body (X70 0x16,
    X100T 0x15)."""
    from tools.walkthroughs.target import stock_setting_row
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_FILM_SIM',
                             firmware=camera.catalog.firmware_id)


def document_recipe(camera, document):
    """A card film document's recipe: its base source with the document's own
    fields, as lib/film-storage document.c builds it."""
    linked = catalog(camera)
    slugs = [film.slug.replace('_', '-') for film in linked.sources]
    value = deepcopy(sources(camera)[slugs.index(document['base'])])
    luma, combined = document.get('luma', {}), document.get('tone_curve', {}).get('combined', {})
    for field, given in (('matrix', document.get('matrix')), ('chroma', document.get('chroma')),
                         ('bounds', luma.get('bounds')), ('corrections', luma.get('shift')),
                         ('gains', luma.get('gain')), ('segments', combined.get('widths')),
                         ('points', combined.get('points'))):
        if given:
            value[field] = list(given)
    if combined.get('table'):
        value['gain_source'] = sources(camera)[slugs.index(combined['table'])]['gain_source']
    return value


def expected_recipe(camera, index):
    linked = catalog(camera)
    if index < len(linked.builtins):
        return sources(camera)[linked.sources.index(linked.builtins[index])]
    film = linked.films[index]
    # The document the camera loaded for this ID: a card file, an unpositioned
    # fixture, or the build's compiled-in film where no card file replaced it.
    document = loaded_cards(camera)[film.value]
    return document_recipe(camera, document)


def hidden_films(camera):
    """Film IDs HIDE FILMS hides (lib/films FM_Films_list.hidden, the ones that start hidden included)."""
    base = camera.symbols['FM_Films_list']
    words = [camera.word(base + 4 * i) for i in range(8)]
    return {film for film in range(256) if words[film // 32] >> (film % 32) & 1}


def card_film_ids(tree):
    """Card film numbers the card's FUJIMOD/FILMS holds (a CardFiles.tree())."""
    def child(entries, name):
        return next((entry for entry in entries if entry['name'].upper() == name), {'children': []})
    numbers = set()
    for entry in child(child(tree['entries'], 'FUJIMOD')['children'], 'FILMS')['children']:
        name = entry['name'].upper()
        if entry['kind'] == 'directory' or not name[:3].isdigit() or not 200 <= int(name[:3]) <= 215:
            continue
        numbers.add(int(name[:3]))
    return numbers


def loaded_cards(camera):
    """Every card film the camera loaded, by ID, with its own document: a
    compiled-in film the card did not replace, or the card file itself."""
    size, base, count = _film_users(camera)
    documents = {}
    for slot in range(count):
        address = base + 8 + slot * size
        ident = camera.word(address)
        # struct film_user: name at 378, followed by name[28], file[13].
        file = bytes(camera.board.read_memory(address + 406, 13, 0)).split(b'\0', 1)[0].decode('ascii')
        builtin = camera.word(address + size - 4) == 1
        documents[ident] = card_json(BUILTIN_DOCUMENTS[file] if builtin
                                      else camera.card_file('FUJIMOD/FILMS/' + file))
    return documents


def _film_users(camera):
    """The loaded-film table's entry stride, base and count."""
    symbol = next(s for s in camera.inventory.manifest['symbols'] if s['name'] == 'film_users')
    size, remainder = divmod(symbol['size'] - 8, 16)
    assert remainder == 0 and size >= 548
    base = camera.symbols['film_users']
    count = camera.word(base)
    assert 0 <= count <= 16
    return size, base, count


def picker_order(camera, card_ids=None):
    """Film rows as exposed by the compiled shooting picker. Without card_ids, the
    card films are the build's built-ins and, where it loads SD card films, the
    card's own FUJIMOD/FILMS files."""
    from tools.emulator.prepare.card import CardFiles
    hidden = hidden_films(camera)
    linked = catalog(camera)
    order = [film for film in linked.picker if film.value not in hidden]
    if card_ids is None:
        card = CardFiles.for_board(camera.board)
        card_ids = (card_film_ids(card.tree()) if linked.loads_cards else set()) | {
            film.value for film in linked.builtin_cards}
    expected = set(card_ids)
    order = [film for film in order if film.value < 200 or film.value in expected]
    cards = {film.value: film for film in order if film.value >= 200}
    if not cards:
        return order
    # ID 213 can be the unpositioned walkthrough fixture or 213LEICA.JSN.
    # Read the loaded filenames, then derive placement from their documents,
    # independently of the published picker and the parser's after_color flag.
    size, base, count = _film_users(camera)
    positioned = []
    documents = loaded_cards(camera)
    for slot in range(count):
        address = base + 8 + slot * size
        ident = camera.word(address)
        # struct film_user: name at 378, followed by name[28], file[13].
        file = bytes(camera.board.read_memory(address + 406, 13, 0)).split(b'\0', 1)[0].decode('ascii')
        document = documents[ident]
        # A compiled document names its own row: the same ID's card fixture
        # names another film where the camera did not load that card.
        if camera.word(address + size - 4) == 1 and document.get('name'):
            cards[ident] = replace(cards[ident], label=document['name'])
        if document.get('position') == 'after_color':
            positioned.append(cards[ident])
    # The same films, each named by the document the camera loaded for its ID.
    order = [cards[film.value] if film.value in cards else film for film in order]
    if positioned:
        order = [film for film in order if film not in positioned]
        # The generator's boundary is before Neutral, ACROS when the target
        # omits Neutral, or MONOCHROME when film-sims' additional built-ins
        # are not registered.
        boundary = next(i for i, film in enumerate(order) if film.slug in ('neutral', 'acros', 'monochrome'))
        order[boundary:boundary] = positioned
    return order


def choose_film(camera, guide, index, *, card_ids=None, row_step=True):
    """Show the native picker with its selected option before committing it."""
    film = catalog(camera).films[index]
    native = picker(camera)
    assert native['parent'] == camera.symbols['ui_shooting_menu_node']
    row = ref(menu='ui_shooting_menu_node', key=native['key'])
    camera.return_to_shooting()
    with guide.step(t'Choose {row.path()}') if row_step else nullcontext():
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    menu = camera.menu()
    assert menu['pointer'] == native['node'] and menu['setting_id'] == native['setting']
    order = picker_order(camera, card_ids)
    assert [row['value'] for row in menu['raw_items']] == [entry.key for entry in order]
    selected = next(i for i, row in enumerate(menu['raw_items'])
                    if row['value'] == menu['selected_item']['value'])
    target = order.index(film)
    if menu['wraps_navigation']:
        # The stock picker wraps: go the shorter way round its rows.
        direction = 'up' if (selected - target) % len(order) < (target - selected) % len(order) else 'down'
    else:
        direction = 'up' if target < selected else 'down'
    with guide.step(f'Choose {film.label}'):
        camera.until(direction, lambda menu: menu['selected_item']['value'] == film.key, len(order)+1)
        assert camera.menu()['selected_item']['value'] == film.key
        if 14 <= film.value < 200:   # film-sims' added names
            assert_label_fits(camera, film.label)
    assert_picker_icon(camera, guide, film.key, film_slug(film))
    camera.press('menu')
    camera.return_to_shooting()
    actual = selected_film(camera)
    assert actual == film.value, ('Film commit changed after returning to shooting', film.value, actual, native)



def choose_added_film(camera, guide, value):
    """Choose one of film-sims' added films by its film ID (14 and up) in FILM SIMULATION."""
    if 'film_choice_key' not in camera.symbols:
        films = catalog(camera).films
        choose_film(camera, guide, next(i for i, film in enumerate(films) if film.value == value))
        return
    # X-Processor Pro: the added films follow the stock rows, keyed from FILM_BODY_FIRST in film ID order
    # (lib/films/xt20-choice/include/film_body_xt20.h).
    from tools.walkthroughs.films.catalog import KNOWN_BUILTINS
    from tools.walkthroughs.target import stock_setting_ids
    label, = (film.label for film in KNOWN_BUILTINS if film.value == value)
    key = 0x20 + value - 14
    setting = stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_FILM_SIM']
    route = camera.catalog.data['native_menu']['settings'][str(setting)]
    camera.return_to_shooting()
    with guide.step(f'Choose FILM SIMULATION {label}'):
        camera.change_stock_setting(setting, key, **route, allow_current=True, settle=True)
        assert camera.word(camera.symbols['film_choice_key']) == key
    camera.return_to_shooting()


def drawn_labels(camera):
    """Rendered stock text objects: text, position, size, horizontal scale and
    clip span (ov48b_state.h ov48b_resource_object), in the stock pane's
    units. byte_font: drawn with the 0xe100+byte fixed-pitch glyphs rather
    than plain Unicode (the proportional help font of stock descriptions)."""
    out = []
    for bank in range(20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        for _ in range(128):
            if not node:
                break
            raw = bytes(camera.board.read_memory(node, 0x3c, 0))
            next_node, _, _, text, _, kind = struct.unpack_from('<6I', raw)
            scale_x, = struct.unpack_from('<H', raw, 0x18)
            width, height = struct.unpack_from('<2H', raw, 0x2a)
            x, y = struct.unpack_from('<2h', raw, 0x30)
            clip_x, _, clip_width, _ = struct.unpack_from('<4H', raw, 0x34)
            if kind == 1 and text:
                units = struct.unpack('<64H', bytes(camera.board.read_memory(text, 128, 0)))
                units = units[:units.index(0)] if 0 in units else units
                value = ''.join(chr(c - 0xe100 if 0xe120 <= c <= 0xe17e else c) for c in units)
                out.append(dict(text=value, x=x, y=y, width=width, height=height, scale_x=scale_x,
                                clip_x=clip_x, clip_width=clip_width,
                                byte_font=any(0xe120 <= c <= 0xe17e for c in units)))
            node = next_node
        else:
            raise AssertionError('Unbounded stock resource object list')
    return out


def assert_label_fits(camera, label):
    """The selected film's full name is drawn, inside its clip (not cut off)."""
    menu = camera.menu()
    if menu.get('owner') == 'focalized-ui':
        # Focalized UI draws the picker itself: its selected row carries the name,
        # and it condenses labels to fit their row, counting any it clips.
        from tools.walkthroughs.menu_rows import menu_row
        selected = next(i for i, row in enumerate(menu['raw_items'])
                        if row['value'] == menu['selected_item']['value'])
        assert menu_row(camera, selected)['label'] == label, (label, menu_row(camera, selected))
        assert camera.word('FM_FocalRenderer_unfitLabels') == 0, ('film name runs past its row', label)
        return
    camera.wait_until(lambda: any(o['text'].strip() == label and o['width'] for o in drawn_labels(camera)),
                      f'{label} drawn', seconds=5)
    for drawn in (o for o in drawn_labels(camera) if o['text'].strip() == label and o['width']):
        assert drawn['clip_x'] <= drawn['x'] and drawn['x'] + drawn['width'] <= drawn['clip_x'] + drawn['clip_width'], \
            ('film name runs past its panel', drawn)
