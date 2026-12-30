"""Native HIDE FILMS choices, shared native tables and persistent settings."""
import json
from tools.walkthroughs.films.choices import film_setting
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.catalog import KNOWN_BUILTINS, card_film_fixture, catalog, target_builtins
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.films.visibility import (body_rows, hidden_ids, hide_row, hide_rows, installed_ids,
                                                 offered_ids, picker_rows, starts_hidden_ids)
from tools.walkthroughs.heroes import scenario
from tools.walkthroughs import saved_settings

# These guides read lib/films' list, which XP5 bodies do not link; stock_rows.py walks HIDE FILMS there.
WALKTHROUGH_NEEDS_LINKED = ('FM_Films_list',)
CARD_FILES, CARD_IDS = card_film_fixture()
# The X-T20's seventh added film (lib/films/xt20-choice): stable ID 24, picker key 0x20 + 6.
WARM_CHROME_ID, WARM_CHROME_KEY = 24, 0x26
DEFAULT_HIDDEN = {7, 9, 8, 10, 5}


def _defaults(camera):
    """The films hidden without a saved set."""
    return starts_hidden_ids(camera)


def _assert_pickers(camera, hidden):
    """Read the camera's own picker tables, without calls: they list exactly the shown films."""
    rows = body_rows(camera)
    if rows:
        cards = [film for film in installed_ids(camera) if film >= 200]
        first_card = max(keys[-1] for _, _, keys in rows) + 1
        shown = {key for _, ids, keys in rows if not set(ids) <= hidden for key in keys}
        shown |= {first_card + slot for slot, film in enumerate(cards) if film not in hidden}
        # The film the setting holds stays listed until another is chosen.
        held = {camera.word('film_choice_key') or 0}
        for surface, keys in picker_rows(camera).items():
            assert set(keys) <= shown | held, (surface, keys, hidden)
            for _, ids, row_keys in rows:
                if not set(ids) <= hidden:
                    assert set(keys) & set(row_keys), (surface, keys, ids)
        return
    expected = [film.key for film in catalog(camera).picker if film.value not in hidden]
    nodes = [row for row in camera.inventory.native_settings.values()
             if row['mod'] == 'lib-films/picker']
    assert len(nodes) == 7
    from tools.bringup.reference_inputs import firmware_document
    facts = firmware_document(camera.catalog.entry, root=camera.catalog.root)['facts']
    tree = facts['menu_tree']['value']['descriptor']
    for row in nodes:
        node = int(row['node'], 0) if isinstance(row['node'], str) else row['node']
        children = camera.word(node + tree['children_offset'])
        actual = [camera.word(children + tree['child_bytes']*i) for i in range(len(expected)+1)]
        assert actual == expected + [0x7ffffffe], (row['name'], actual, expected)


def _selected(camera):
    return camera.word('film_choice_key') if body_rows(camera) else selected_film(camera)


def _picker(camera):
    if not body_rows(camera):
        return film_setting(camera)
    from tools.walkthroughs.target import stock_setting_row
    return stock_setting_row('ui_shooting_menu_node', 'UI_SETP_FILM_SIM', firmware=camera.catalog.firmware_id)


def _ready(camera, card_ids=CARD_IDS):
    wait_loaded(camera, card_ids)
    camera.wait_until(lambda: hidden_ids(camera) == _defaults(camera),
                      'default hidden films loaded', seconds=10)


def _choose(camera, guide, film, hide):
    apply_menu_choice(camera, guide, hide_row(camera, film), int(hide), 'HIDE' if hide else 'SHOW')


@card_files(CARD_FILES)
@walkthrough('HIDE FILMS under FUJIMOD')
def page(camera, guide):
    _ready(camera)
    with guide.step('Choose HIDE FILMS'):
        camera.select_menu_item(ref(menu='hide_films_item'))
    camera.open_menu_item(ref(menu='hide_films_item'))
    with guide.step('HIDE FILMS'):
        _assert_pickers(camera, _defaults(camera))
        camera.select_menu_item(ref(menu=hide_row(camera, 7)))


def _saved_hidden(camera):
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return None
    try:
        return set(document['films']['hidden'])
    except KeyError:
        return None


@card_files(CARD_FILES)
@walkthrough('HIDE FILMS removes and restores a film without selecting it',
             feature='hide_films', role='hero', hero=ref(menu='hide_films_item'))
def visibility(camera, guide):
    with scenario(guide, 'hide-and-restore-without-selecting-film'):
        _visibility(camera, guide)


def _visibility(camera, guide):
    _ready(camera)
    row = hide_row(camera, 3)
    picker = _picker(camera)
    selected = _selected(camera)
    hidden = set(_defaults(camera))
    with guide.step('Open HIDE FILMS'):
        camera.select_menu_item(ref(menu='hide_films_item'))
        camera.open_menu_item(ref(menu='hide_films_item'))
    for hide in (1, 0):
        apply_menu_choice(camera, guide, row, hide, 'HIDE' if hide else 'SHOW')
        hidden.discard(3)
        if hide:
            hidden.add(3)

        def verify(camera, guide):
            camera.return_to_shooting()
            camera.wait_until(
                lambda: _saved_hidden(camera) == hidden,
                'film visibility saved', seconds=15)
            camera.select_menu_item(picker)
            camera.open_menu_item(picker)
            with guide.step('Velvia is absent from FILM SIMULATION' if hide
                            else 'Velvia is available again in FILM SIMULATION'):
                values = [row['value'] for row, status in
                          zip(camera.menu()['raw_items'], camera.menu()['item_statuses'])
                          if status != 3]
                assert (3 not in values) if hide else (3 in values), values
                _assert_pickers(camera, hidden)
                assert _selected(camera) == selected

        camera.verify_option(row, hide, verify)
    camera.select_menu_item(ref(menu=row))
    with guide.step('SHOW restores the picker without changing the selected film'):
        _assert_pickers(camera, _defaults(camera))
        assert _selected(camera) == selected


def _toggle_batch(ids):
    files, card_ids = card_film_fixture(ident for ident in ids if ident >= 200)

    @card_files(files)
    @walkthrough('Show and hide films '+', '.join(map(str, ids)))
    def run(camera, guide):
        _ready(camera, card_ids)
        defaults = _defaults(camera)
        hidden = set(defaults)
        selected = _selected(camera)
        rows = [films for films in hide_rows(camera) if set(films) & set(ids)]
        assert set(ids) <= {film for films in rows for film in films}, (ids, rows)
        for films in rows:
            starts = set(films) <= defaults
            for hide in dict.fromkeys((not starts, starts)):
                _choose(camera, guide, films[0], hide)
                hidden = hidden | set(films) if hide else hidden - set(films)
                camera.wait_until(lambda: hidden_ids(camera) == hidden, 'the row\'s films in the hidden set', seconds=5)
                _assert_pickers(camera, hidden)
                assert _selected(camera) == selected
    run.walkthrough_factory = True
    run.hidden_film_ids = ids
    return run


# Independent native sessions keep exhaustive coverage within the CPU budget.
# Each branch applies BOTH options; no options are exempted or limits raised.
_OFFERED = tuple(film.value for film in target_builtins())
for _batch, _ids in enumerate(_OFFERED[i:i+4] for i in range(0, len(_OFFERED), 4)):
    globals()[f'every_film_builtin_{_batch+1:02}'] = _toggle_batch(_ids)
for _batch in range(4):
    globals()[f'every_film_card_{_batch+1:02}'] = _toggle_batch(tuple(range(200+4*_batch,204+4*_batch)))


@card_files(CARD_FILES)
@walkthrough('Hidden film choices survive power-on')
def persistence(camera, guide):
    _ready(camera)
    hidden = set(_defaults(camera))
    # Leave an additional color film hidden to distinguish this from defaults.
    for film in (3, CARD_IDS[0]):
        _choose(camera, guide, film, True)
        hidden.add(film)
    camera.return_to_shooting()
    camera.wait_until(lambda: set((saved_settings.saved(camera) or {})
                                 .get('films', {}).get('hidden', [])) == hidden,
                      'hidden set saved', seconds=15)
    with guide.fixture('Power-cycle with the same emulated card'):
        (camera.power_cycle if hasattr(camera, 'power_cycle') else camera.restart_with_sd_card)()
    wait_loaded(camera, CARD_IDS)
    camera.wait_until(lambda: hidden_ids(camera) == hidden, 'hidden set restored', seconds=10)
    with guide.step('Hidden films survive power-on'):
        camera.select_menu_item(ref(menu=hide_row(camera, 3)))
        _assert_pickers(camera, hidden)


def _editor_sources(groups):
    @needs_built('film-editor')
    @card_files(CARD_FILES)
    @walkthrough('FILM EDITOR keeps hidden films as sources: ' +
                 ', '.join(('TONE CURVE', 'COLOR', 'SATURATION', 'BRIGHT SAT')[g] for g in groups))
    def run(camera, guide):
        from tools.walkthroughs.films.observe import choose_editor_row, editor, wait_editor
        _ready(camera)
        camera.select_menu_item(ref(menu='film_editor_item'))
        camera.press('right', navigation=True)
        wait_editor(camera, 1, 0)
        camera.press('menu')
        wait_editor(camera, 2, 0)
        # Hidden films leave the pickers, not the editor: copying a group selects
        # no film, so MONOCHROME (+Ye/R/G) and SEPIA (sources 6..10) stay. The
        # built-in card film (LEICA X) follows as source 21.
        expected = set(range(22))
        for group in groups:
            choose_editor_row(camera, 2, group)
            seen = set()
            for _ in range(len(expected)):
                camera.press('right')
                wait_editor(camera, 2, group)
                seen.add(editor(camera)['sources'][group])
            with guide.step('Every built-in film source'):
                assert seen == expected, (group, seen, expected)
    run.walkthrough_factory = True
    run.__name__ = 'editor_sources' if groups[0] == 0 else f'editor_sources_{groups[0]+1}'
    return run


# One group per guide keeps 22 sources within the per-guide CPU budget.
editor_sources = _editor_sources((0,))
editor_sources_2 = _editor_sources((1,))
editor_sources_3 = _editor_sources((2,))
editor_sources_4 = _editor_sources((3,))


from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD, filename


_RECIPE_FILES, _RECIPE_CARD_IDS = card_film_fixture((215,))


@card_files({**WRITABLE_CARD, **_RECIPE_FILES})
@walkthrough('Recipes use the shown film catalog')
def recipe_choices(camera, guide):
    from decomp.mods.recipes.walkthroughs._helpers import (action, choose_row, on_page, open_edit_row,
                                                           open_favorite, open_root, wait_card)
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    _ready(camera, _RECIPE_CARD_IDS)
    # Change a color film too, proving this list is rebuilt from runtime state.
    _choose(camera, guide, 3, True)
    open_root(camera, guide)
    open_favorite(camera, guide, 1)
    action(camera, guide, 'recipes_setting_edit')
    camera.wait_until(lambda: on_page(camera, 'recipes_edit_page'), 'EDIT/CHECK open', seconds=10)
    open_edit_row(camera, 2)
    menu = camera.menu()
    shown = [row for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3]
    expected = len(catalog(camera).films) - len(DEFAULT_HIDDEN) - 1
    with guide.step('Shown recipe film choices'):
        assert len(shown) == expected, (len(shown), expected)
        choose_row(camera, expected-1)
    camera.press('menu')
    camera.wait_until(lambda: not camera.menu_is_open() or on_page(camera, 'recipes_edit_page'),
                      'recipe film applied', seconds=10)
    wait_card(camera)
    with guide.step('Apply the last shown film to the recipe file'):
        saved = json.loads(camera.card_file('FUJIMOD/CSETTING/' + filename(0)))
        assert saved['film_simulation'] == '215.JSN', saved


def _last_shown_fixture():
    from tools.walkthroughs.target import linked_menu_manifest

    manifest = linked_menu_manifest()
    hidden = {film.value for film in KNOWN_BUILTINS if film.value != 0} | set(CARD_IDS)
    if manifest is not None and 'film_rows_of_body' in manifest['symbols']:
        hidden.add(WARM_CHROME_ID)
    return {**CARD_FILES, 'FUJIMOD/SETTINGS.JSN': json.dumps(
        {'films': {'hidden': sorted(hidden)}}).encode('ascii')}


@card_files(_last_shown_fixture())
@walkthrough('The last shown film cannot be hidden')
def last_shown(camera, guide):
    wait_loaded(camera, CARD_IDS)
    camera.wait_until(lambda: offered_ids(camera) == [0], 'one shown film', seconds=10)
    _assert_pickers(camera, hidden_ids(camera))
    provia = ref(menu=hide_row(camera, 0))
    camera.select_menu_item(provia)
    camera.open_menu_item(provia)
    with guide.step('PROVIA stays shown'):
        menu = camera.menu()
        statuses = dict(zip((row['value'] for row in menu['raw_items']), menu['item_statuses']))
        assert statuses[1] == 2, statuses
        camera.press('down')
        camera.press('menu')
        assert offered_ids(camera) == [0] and 0 not in hidden_ids(camera)


def _stored_monochrome(mono, acros):
    @card_files({})
    @walkthrough(f'Hidden stored film {mono} uses ACROS {acros}')
    def run(camera, guide):
        from tools.bringup.film_observation_inputs import layout
        wait_loaded(camera, [])
        _choose(camera, guide, mono, False)
        camera.select_menu_item(film_setting(camera))
        camera.press('menu')
        camera.until('down', lambda menu: menu['selected_item']['value'] == mono, 40)
        camera.press('menu')
        camera.return_to_shooting()
        assert selected_film(camera) == mono
        _choose(camera, guide, mono, True)
        camera.return_to_shooting()
        options = layout(camera.catalog.firmware_id).options
        camera.wait_until(lambda: camera.word(options+0x108) == 0 and
                          camera.word(options+0x114) == acros,
                          'matching ACROS processing', seconds=10)
        with guide.fixture('Power-cycle the stored hidden MONOCHROME selection'):
            camera.power_cycle()
        wait_loaded(camera, [])
        options = layout(camera.catalog.firmware_id).options
        camera.wait_until(lambda: camera.word(options+0x108) == 0 and
                          camera.word(options+0x114) == acros,
                          'restored matching ACROS processing', seconds=10)
        with guide.step('Stored hidden film remains valid'):
            assert selected_film(camera) == mono
            assert camera.word(options+0x114) == acros
        _choose(camera, guide, mono, False)
        camera.return_to_shooting()
        filter_index = (7,9,8,10).index(mono)
        camera.wait_until(lambda: camera.word(options+0x108) == 2 and
                          camera.word(options+0x114) == filter_index,
                          'shown MONOCHROME restores native processing', seconds=10)
        with guide.step('Shown MONOCHROME uses native processing'):
            assert selected_film(camera) == mono
    run.walkthrough_factory = True
    return run


stored_monochrome = _stored_monochrome(7,20)
stored_monochrome_yellow = _stored_monochrome(9,21)
stored_monochrome_red = _stored_monochrome(8,22)
stored_monochrome_green = _stored_monochrome(10,23)


# LEICA X is built in (card-films builtin/): with no card files HIDE FILMS lists
# exactly that card number, and hiding LEICA X removes its single row from every
# picker. ACROS (+Ye/R/G) are film-sims films 20-23, listed once.
ACROS_IDS = (20, 21, 22, 23)


def _published_ids(camera):
    """Film IDs in each of the seven native picker tables, read without calls."""
    first_card_key = 14 + len(catalog(camera).sources) - 11
    tables = []
    for row in (r for r in camera.inventory.native_settings.values() if r['mod'] == 'lib-films/picker'):
        node = int(row['node'], 0) if isinstance(row['node'], str) else row['node']
        children, keys = camera.word(node + camera.catalog.data['menus']['layout']['fields']['item_array']), []
        while (key := camera.word(children + 8*len(keys))) != 0x7ffffffe:
            keys.append(key)
        tables.append([key - first_card_key + 200 if key >= first_card_key else key for key in keys])
    assert len(tables) == 7 and all(table == tables[0] for table in tables), tables
    return tables[0]


@card_files({})
@walkthrough('HIDE FILMS lists built-in films without SD card files and groups ACROS')
def builtin_rows(camera, guide):
    from tools.walkthroughs.films.observe import loaded_ids
    if body_rows(camera):
        return _builtin_rows_x_processor(camera, guide)
    builtins = tuple(sorted(film.value for film in catalog(camera).builtin_cards))
    wait_loaded(camera, [])
    camera.wait_until(lambda: tuple(sorted(loaded_ids(camera, builtins=True))) == builtins,
                      'built-in card films published', seconds=15)
    camera.wait_until(lambda: hidden_ids(camera) == _defaults(camera),
                      'default hidden films loaded', seconds=10)
    with guide.step('Choose HIDE FILMS'):
        camera.select_menu_item(ref(menu='hide_films_item'))
    camera.open_menu_item(ref(menu='hide_films_item'))
    with guide.step('HIDE FILMS lists LEICA X and the ACROS films'):
        menu = camera.menu()
        rows = [film for films in hide_rows(camera) for film in films]
        shown = [state for state in menu['item_statuses'] if state != 3]
        assert len(shown) == len(rows), (rows, menu['item_statuses'])
        assert {film for film in rows if film >= 200} == set(builtins) and set(ACROS_IDS) <= set(rows), rows
        camera.select_menu_item(ref(menu=hide_row(camera, 213)))
    ids = _published_ids(camera)
    assert all(ids.count(ident) == 1 for ident in builtins + ACROS_IDS), ids
    _choose(camera, guide, 213, True)
    with guide.step('LEICA X leaves the pickers'):
        values = _published_ids(camera)
        assert 213 not in values and all(values.count(i) == 1 for i in ACROS_IDS), values
    _choose(camera, guide, 213, False)
    assert _published_ids(camera).count(213) == 1


def _builtin_rows_x_processor(camera, guide):
    _ready(camera, ())
    rows = hide_rows(camera)
    with guide.step('Each added film and ACROS have one row'):
        camera.open_menu_item('hide_films_item')
        assert rows.count(ACROS_IDS) == 1 and all(film < 200 for films in rows for film in films), rows
        assert len(camera.menu()['raw_items']) == len(rows), rows
    if (WARM_CHROME_ID,) not in rows:
        return
    initial = picker_rows(camera)
    for hide in (True, False):
        _choose(camera, guide, WARM_CHROME_ID, hide)
        expected = {surface: [key for key in keys if not hide or key != WARM_CHROME_KEY]
                    for surface, keys in initial.items()}
        camera.wait_until(lambda: picker_rows(camera) == expected,
                          'the added film in all three published pickers', seconds=5)
