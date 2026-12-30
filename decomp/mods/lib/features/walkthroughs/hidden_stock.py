"""HIDE FEATURES: a hidden feature's rows, labels and values are stock's, and SHOW brings the mod's back."""
from io import BytesIO
import struct

from PIL import Image

from emulator.viewer.menu_rows import row_statuses
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.target import stock_setting_opener, stock_setting_row
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.choices import choose_film, hidden_films
from tools.walkthroughs.films.selection import picker, selected_film
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus, select_choice
from tools.walkthroughs.menu_labels import arranged_record_listed, new_style
from tools.walkthroughs.text_entry import shown_texts
from tools.walkthroughs import saved_settings

END = 0x7ffffffe      # X70_MENU_CHILD_END_KEY
RECORD_BYTES = 32     # struct x70_menu_record


def node_field(camera, name):
    """A stock menu node word's offset on this body (X70 children +0x18, records +0x1c;
    X100T's 44-byte nodes +0x20, +0x24), from the catalog's menu layout."""
    return camera.catalog.data['menus']['layout']['fields'][name]


def node_words(camera):
    """Setting id, children and records offsets of a stock menu node."""
    return tuple(node_field(camera, name) for name in ('setting_id', 'item_array', 'handlers_pointer'))
HIDDEN_STATUS = 3


def _saved(camera):
    mods = saved_settings.section(camera, 'mods', {})
    if mods is None:
        return None
    return set(mods.get('hidden', []))


def leave_menu(camera):
    """Leave an open menu with a half-press, which also leaves SET-UP lists, then reach shooting."""
    if camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']):
        camera.half_press_shutter()
    camera.return_to_shooting()


def set_hidden(camera, guide, key, hide):
    """Choose SHOW or HIDE on the feature's HIDE FEATURES row and wait for the saved set."""
    leave_menu(camera)
    apply_menu_choice(camera, guide, f'fm_feature_row_{key}', int(hide), 'HIDE' if hide else 'SHOW')
    camera.return_to_shooting()

    def saved():
        hidden = _saved(camera)
        return hidden is not None and (key in hidden) == hide
    camera.wait_until(saved, 'hidden features saved', seconds=15)


def table(camera, address):
    """(key, child) rows of a children table, up to its END row."""
    rows = []
    for index in range(64):
        key, child = camera.word(address + 8 * index), camera.word(address + 8 * index + 4)
        if key == END:
            return rows
        rows.append((key, child))
    raise AssertionError(('Unterminated children table', hex(address)))


def keys(camera, address):
    return [key for key, _ in table(camera, address)]


def node_keys(camera, node):
    return keys(camera, camera.word(camera.symbols[node] + node_field(camera, 'item_array')))


def records(camera, address, count):
    return [bytes(camera.board.read_memory(address + RECORD_BYTES * i, RECORD_BYTES, 0)) for i in range(count)]


def node_records(camera, node, count):
    return records(camera, camera.word(camera.symbols[node] + node_field(camera, 'handlers_pointer')), count)


def assert_stock_node(camera, node, stock_children, stock_records, count=5):
    """The node's live children and first records are the stock tables' own."""
    live = node_keys(camera, node)
    stock = keys(camera, camera.symbols[stock_children])
    assert live == stock, (node, live, stock)
    assert node_records(camera, node, count) == records(camera, camera.symbols[stock_records], count), node
    return live


def row_key_opening(camera, node):
    """The stock SHOOTING MENU key whose row opens node."""
    address = camera.symbols[node]
    found = [key for key, child in table(camera, camera.symbols['ui_shooting_menu_children']) if child == address]
    assert len(found) == 1, (node, found)
    return found[0]


def shooting_row_words(camera, key):
    """Words 0 and 1 of the SHOOTING MENU row with key: (shown, stock)."""
    def words(children, records_address):
        index = keys(camera, children).index(key)
        return (camera.word(records_address + RECORD_BYTES * index),
                camera.word(records_address + RECORD_BYTES * index + 4))
    node = camera.symbols['ui_shooting_menu_node']
    return (words(camera.word(node + node_field(camera, 'item_array')), camera.word(node + node_field(camera, 'handlers_pointer'))),
            words(camera.symbols['ui_shooting_menu_children'], camera.symbols['ui_shooting_menu_records']))


def statuses(camera):
    menu = camera.menu()
    return row_statuses(menu)


def shown_keys(camera):
    return [key for key, status in statuses(camera).items() if status != HIDDEN_STATUS]


def report(guide, name, **values):
    guide.report.setdefault('hidden_stock', {}).setdefault(name, []).append(values)


def open_row(camera, guide, row, title, pointer=None):
    """Open a row's list; return the keys and the texts it shows."""
    camera.return_to_shooting()
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(title):
        camera.capture()
        if pointer is not None:
            assert camera.menu()['pointer'] == pointer, (hex(camera.menu()['pointer']), hex(pointer))
        return shown_keys(camera), shown_texts(camera)


def open_stock_row(camera, guide, node, title):
    row = ref(menu='ui_shooting_menu_node', key=row_key_opening(camera, node))
    return open_row(camera, guide, row, title, camera.symbols[node])


def choose_row(camera, guide, row, key, label):
    camera.return_to_shooting()
    with guide.step(t'Choose {row.path()}'):
        camera.select_menu_item(row)
    camera.open_menu_item(row)
    with guide.step(f'Choose {label}'):
        select_choice(camera, key)
    camera.press('menu')
    camera.return_to_shooting()


# NOISE REDUCTION -3/-4 (lib/menu-stock-choices/noise/exr2/rows.c show_rows, lib/development/exr2/noise-floor/engine.c).
NR = 220
NR_MENU, NR_Q = 'ui_noise_reduction_menu_node', 'ui_noise_reduction_q_node'
NR_LEVEL_KEYS = [6, 7, 8, 9]
NR_LUMA_OFF = 6


def nr_field(camera):
    """ui_input_settings.noise_reduction, per body (X70 +0x4a0, X100T +0x48c)."""
    from tools.bringup.input_settings_layout import fields
    return fields(camera.catalog.firmware_id)['noise_reduction'][0]
NR_NAMES = ('LUMA NR OFF', 'COLOR NR LOW', 'SPECKLE NR ONLY', 'NR OFF', 'HIGH ISO NR')


def nr_row(camera):
    return ref(menu='ui_shooting_menu_node', key=row_key_opening(camera, NR_MENU))


def assert_nr(camera, guide, hidden):
    stock = keys(camera, camera.symbols['ui_noise_reduction_menu_children'])
    assert stock == [4, 3, 2, 1, 0], stock
    shown, texts = open_stock_row(camera, guide, NR_MENU,
                                  'NOISE REDUCTION lists stock choices' if hidden else 'HIGH ISO NR lists the new levels')
    report(guide, 'noise_reduction', hidden=hidden, shown=shown, texts=texts)
    stage_lines = [text for text in texts if text.startswith(('LUMA NR:', 'CHROMA NR:'))]
    menu_records = node_records(camera, NR_MENU, 5)
    stock_records = records(camera, camera.symbols['ui_noise_reduction_menu_records'], 5)
    if hidden:
        assert shown == stock, shown
        assert node_keys(camera, NR_Q) == keys(camera, camera.symbols['ui_noise_reduction_q_children']), \
            node_keys(camera, NR_Q)
        # Stock's records, labels included; no stage lines; the stock row title.
        assert menu_records == stock_records
        assert not set(NR_NAMES) & set(texts) and not stage_lines, texts
        assert 'NOISE REDUCTION' in texts, texts
    else:
        assert shown == stock + NR_LEVEL_KEYS, shown
        assert node_keys(camera, NR_Q) == stock + NR_LEVEL_KEYS, node_keys(camera, NR_Q)
        assert menu_records != stock_records
        assert 'LUMA NR OFF' in texts and 'HIGH ISO NR' in texts and stage_lines, texts
    camera.press('back', navigation=True)
    live, stock_words = shooting_row_words(camera, row_key_opening(camera, NR_MENU))
    assert (live == stock_words) == hidden, (live, stock_words)


@needs_built('noise-reduction')
@walkthrough('Hidden NOISE REDUCTION -3/-4 shows stock NOISE REDUCTION rows')
def noise_reduction_rows(camera, guide):
    choose_row(camera, guide, nr_row(camera), NR_LUMA_OFF, 'LUMA NR OFF')
    assert camera.word('noise_reduction_enabled') == 1 and camera.word('noise_reduction_value') == NR_LUMA_OFF
    set_hidden(camera, guide, NR, True)
    assert_nr(camera, guide, True)
    # The stock setting underneath the extra level is -2.
    assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == 0
    set_hidden(camera, guide, NR, False)
    assert_nr(camera, guide, False)
    # Shown again, the level chosen before hiding is back.
    report(guide, 'noise_reduction_level', enabled=camera.word('noise_reduction_enabled'),
           value=camera.word('noise_reduction_value'))
    assert camera.word('noise_reduction_enabled') == 1 and camera.word('noise_reduction_value') == NR_LUMA_OFF


STILL = 0xfff44000
# Still-engine words LUMA NR OFF clears (engine.c noise_reduction_word):
# luma texture 0x01c..0x028 and the demosaic texture threshold 0x228.
LUMA_OFF_WORDS = (0x01c, 0x020, 0x024, 0x028, 0x228)
DEMOSAIC_THRESHOLD = 0x228


def still_words(camera):
    """The latest shot's nonzero still-engine registers, by offset."""
    words = camera.guide.report['capture_still_registers'][-1][0]
    return {offset: words.get(hex(STILL + offset), 0) for offset in LUMA_OFF_WORDS}


@still_capture_inputs
@needs_built('noise-reduction')
@walkthrough('Hidden NOISE REDUCTION -3/-4 develops at stock -2')
def noise_reduction_still(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    choose_row(camera, guide, nr_row(camera), NR_LUMA_OFF, 'LUMA NR OFF')
    camera.take_photo()
    shown = still_words(camera)
    with guide.step('LUMA NR OFF develops with the texture stages off'):
        report(guide, 'noise_reduction_still', hidden=False, words={hex(k): v for k, v in shown.items()})
        assert not any(shown.values()), shown
    set_hidden(camera, guide, NR, True)
    camera.take_photo()
    hidden = still_words(camera)
    with guide.step('Hidden, the photograph develops at stock -2'):
        report(guide, 'noise_reduction_still', hidden=True, words={hex(k): v for k, v in hidden.items()})
        assert camera.word(camera.symbols['ui_input_settings'] + nr_field(camera)) == 0
        assert hidden[DEMOSAIC_THRESHOLD], hidden


# HIGHLIGHT METERING (lib/exposure/exr2/added-photometry/photometry.c show_rows).
HIGHLIGHT_METERING = 150
PHOTOMETRY = 'ui_photometry_picker_node'
HIGHLIGHT = 3


@needs_built('highlight-meter')
@walkthrough('Hidden HIGHLIGHT METERING shows stock PHOTOMETRY rows')
def photometry(camera, guide):
    stock = keys(camera, camera.symbols['ui_photometry_children'])
    assert stock == [0, 1, 2], stock
    row = ref(menu='ui_shooting_menu_node', key=row_key_opening(camera, PHOTOMETRY))
    choose_row(camera, guide, row, HIGHLIGHT, 'HIGHLIGHT')
    set_hidden(camera, guide, HIGHLIGHT_METERING, True)
    shown, texts = open_stock_row(camera, guide, PHOTOMETRY, 'PHOTOMETRY lists MULTI, SPOT and AVERAGE')
    selected = camera.menu()['selected_item']
    report(guide, 'photometry', hidden=True, shown=shown, texts=texts,
           selected=selected and selected['value'], cursor=camera.menu()['cursor'])
    assert shown == stock, shown
    camera.press('back', navigation=True)
    camera.return_to_shooting()
    camera.set_display_level('standard')
    with guide.step('Shooting display with HIGHLIGHT saved and the feature hidden'):
        camera.capture()
        # ui_input_settings.photometry: the value metering uses.
        report(guide, 'photometry_status', value=camera.word(camera.symbols['ui_input_settings'] + 0x2c))
    set_hidden(camera, guide, HIGHLIGHT_METERING, False)
    shown, texts = open_stock_row(camera, guide, PHOTOMETRY, 'PHOTOMETRY lists HIGHLIGHT')
    report(guide, 'photometry', hidden=False, shown=shown, texts=texts)
    assert shown[:4] == stock + [HIGHLIGHT], shown


# TONE STEPS (tone-steps/extensions.c show, show_sharpness).
TONE_STEPS = 293
TONES = ('highlight_tone', 'shadow_tone', 'color')
COLOR_PLUS_4 = 6


def assert_tones(camera, listed):
    """The tone rows are `listed`'s keys, or stock's own rows where it is None."""
    hidden = listed is None
    for stem in TONES:
        for surface in (stem, stem + '_q'):
            node = f'ui_{surface}_node'
            if hidden:
                assert_stock_node(camera, node, f'ui_{surface}_children', f'ui_{surface}_records')
            else:
                assert node_keys(camera, node) == listed[node], (node, node_keys(camera, node))
    sharpness = node_records(camera, 'ui_sharpness_node', 5)
    stock = records(camera, camera.symbols['ui_sharpness_records'], 5)
    assert (sharpness == stock) == hidden, 'SHARPNESS labels'


@needs_built('tone-steps')
@walkthrough('Hidden TONE STEPS shows stock tone and SHARPNESS rows')
def tone_steps(camera, guide):
    color = ref(menu='ui_shooting_menu_node', key=3)
    listed = {node: node_keys(camera, node) for stem in TONES
              for node in (f'ui_{stem}_node', f'ui_{stem}_q_node')}
    assert all(len(row) >= 9 for row in listed.values()), listed
    choose_row(camera, guide, color, COLOR_PLUS_4, '+4')
    live = lambda: camera.word(camera.symbols['tone_steps_live_keys'] + 8)
    report(guide, 'color_key', stage='chosen', key=live())
    set_hidden(camera, guide, TONE_STEPS, True)
    report(guide, 'color_key', stage='hidden', key=live())
    assert_tones(camera, None)
    shown, texts = open_row(camera, guide, color, 'COLOR lists the five stock choices',
                            camera.symbols['ui_color_node'])
    report(guide, 'color', hidden=True, shown=shown, texts=texts,
           selected=camera.menu()['selected_item']['value'])
    assert shown == [0, 1, 2, 3, 4], shown
    assert camera.menu()['selected_item']['value'] in shown
    camera.press('back', navigation=True)
    report(guide, 'color_key', stage='viewed hidden', key=live())
    shown, texts = open_row(camera, guide, stock_setting_row('ui_shooting_menu_node', 'UI_SETP_SHARPNESS', firmware=camera.catalog.firmware_id),
                            'SHARPNESS shows stock labels', camera.symbols['ui_sharpness_node'])
    report(guide, 'sharpness', hidden=True, shown=shown, texts=texts)
    assert shown == [0, 1, 2, 3, 4], shown
    camera.press('back', navigation=True)
    set_hidden(camera, guide, TONE_STEPS, False)
    report(guide, 'color_key', stage='shown', key=live())
    assert_tones(camera, listed)
    shown, texts = open_row(camera, guide, color, 'COLOR lists +4 and -4', camera.symbols['ui_color_node'])
    report(guide, 'color', hidden=False, shown=shown, texts=texts)
    assert len(shown) == 9 and camera.menu()['selected_item']['value'] == COLOR_PLUS_4, shown


# ULTRAFINE (lib/menu-shooting/quality/exr2/rows.c FM_UltrafineRows_show).
ULTRAFINE = 295
QUALITY = 'ui_jpeg_quality_menu_node'


@walkthrough('Hidden ULTRAFINE shows the stock IMAGE QUALITY rows')
def image_quality(camera, guide):
    stock = keys(camera, camera.symbols['ui_jpeg_quality_children'])
    assert len(stock) == 5, stock
    set_hidden(camera, guide, ULTRAFINE, True)
    shown, texts = open_stock_row(camera, guide, QUALITY, 'IMAGE QUALITY lists the five stock rows')
    report(guide, 'image_quality', hidden=True, shown=shown, texts=texts)
    assert shown == stock, shown
    assert node_records(camera, QUALITY, 5) == records(camera, camera.symbols['ui_jpeg_quality_records'], 5)
    assert node_keys(camera, 'ui_jpeg_quality_q_node') == keys(camera, camera.symbols['ui_jpeg_quality_q_children'])
    assert not any('ULTRA' in text for text in texts), texts
    camera.press('back', navigation=True)
    set_hidden(camera, guide, ULTRAFINE, False)
    shown, texts = open_stock_row(camera, guide, QUALITY, 'IMAGE QUALITY lists ULTRAFINE')
    report(guide, 'image_quality', hidden=False, shown=shown, texts=texts)
    assert shown[:5] == stock and len(shown) > 5, shown


# FRAMING GUIDELINE (framing-guideline/menu.c, whose list takes the place of stock's SCREEN SET-UP row).
FRAMING_GUIDELINE = 114
GUIDELINE_ROW = 'shape_guideline_setup_item'


@walkthrough('Hidden FRAMING GUIDELINE shows the stock guideline popup')
def framing_guideline(camera, guide):
    stock = camera.symbols['ui_guideline_picker_node']
    stock_keys = keys(camera, camera.word(stock + node_field(camera, 'item_array')))
    set_hidden(camera, guide, FRAMING_GUIDELINE, True)
    row = stock_setting_opener('UI_SETP_OSD_FRAME', firmware=camera.catalog.firmware_id)
    shown, texts = open_row(camera, guide, row, 'FRAMING GUIDELINE lists the stock rows', stock)
    report(guide, 'framing_guideline', hidden=True, shown=shown, texts=texts, stock=stock_keys)
    assert shown == stock_keys, (shown, stock_keys)
    camera.press('back', navigation=True)
    set_hidden(camera, guide, FRAMING_GUIDELINE, False)
    shown, texts = open_row(camera, guide, ref(menu=GUIDELINE_ROW), 'FRAMING GUIDELINE lists the added guides')
    report(guide, 'framing_guideline', hidden=False, shown=shown, texts=texts)
    assert len(shown) > len(stock_keys), shown


# FILM SIMULATIONS and CARD FILMS (film-sims/register.c, card-films/register.c).
FILM_SIMULATIONS, CARD_FILMS = 105, 33
FILM_FIRST = 14       # lib/films FILM_FIRST: the first film-sims value


@walkthrough('Hidden FILM SIMULATIONS and CARD FILMS list only stock films')
def film_simulation(camera, guide):
    linked = catalog(camera)
    builtin = next(i for i, film in enumerate(linked.films) if FILM_FIRST <= film.value < 200)
    choose_film(camera, guide, builtin)
    chosen = selected_film(camera)
    assert chosen == linked.films[builtin].value, chosen
    set_hidden(camera, guide, FILM_SIMULATIONS, True)
    set_hidden(camera, guide, CARD_FILMS, True)
    native = picker(camera)
    row = ref(menu='ui_shooting_menu_node', key=native['key'])
    shown, texts = open_row(camera, guide, row, 'FILM SIMULATION lists stock films', native['node'])
    selected = camera.menu()['selected_item']
    hidden = hidden_films(camera)
    report(guide, 'film_simulation', hidden=True, shown=shown, texts=texts,
           saved=selected_film(camera), selected=selected and selected['value'], hide_films=sorted(hidden))
    by_key = {film.key: film for film in linked.films}
    assert all(by_key[key].value < FILM_FIRST for key in shown), shown
    stock = [film.key for film in linked.picker if film.value < FILM_FIRST and film.value not in hidden]
    assert shown == stock, (shown, stock)
    camera.press('back', navigation=True)
    set_hidden(camera, guide, FILM_SIMULATIONS, False)
    set_hidden(camera, guide, CARD_FILMS, False)
    shown, texts = open_row(camera, guide, row, 'FILM SIMULATION lists the added films', native['node'])
    # Reported, not asserted: whether SHOW gives back the film chosen before hiding.
    report(guide, 'film_simulation', hidden=False, shown=shown, saved=selected_film(camera), chosen=chosen)
    assert any(by_key[key].value >= FILM_FIRST for key in shown), shown


# D RANGE PRIORITY (d-range-priority/menu.c features_changed_on_ui).
D_RANGE_PRIORITY = 43
AUTO = 1


def shooting_setting_key(camera, setting):
    """A SHOOTING MENU row's key: per body (DYNAMIC RANGE X70 0x18, X100T 0x17)."""
    return stock_setting_row('ui_shooting_menu_node', setting, firmware=camera.catalog.firmware_id).key


def stock_tone_values(camera):
    """DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE at this body's ui_input_settings offsets."""
    from tools.bringup.input_settings_layout import fields
    layout = fields(camera.catalog.firmware_id)
    base = camera.symbols['ui_input_settings']
    return tuple(camera.word(base + layout[name][0]) for name in ('drange', 'rec_hight_light', 'rec_shadow'))


def shooting_statuses(camera):
    camera.return_to_shooting()
    # SHARPNESS: a row no priority locks.
    camera.select_menu_item(stock_setting_row('ui_shooting_menu_node', 'UI_SETP_SHARPNESS',
                                              firmware=camera.catalog.firmware_id))
    return statuses(camera)


def d_range_priority_settings_ready(camera):
    """The settings document reached READY (2) or WRITING (3), after a load."""
    # x70_settings_file.io.state follows eight pointer/size words; loads is io word 5.
    base = camera.symbols['d_range_priority_settings'] + 32
    if camera.word(base) < 2 or camera.word(base + 5 * 4) == 0:
        return False
    # The recipes boot catalog refreshes SETTINGS.JSN after its first load,
    # returning the document to READING; wait for that refresh to finish too.
    if 'recipes_status' in camera.symbols:
        status = camera.symbols['recipes_status']
        if camera.word(status) != 0 or camera.word(status + 4) != 1:
            return False
    return True


@walkthrough('Hidden D RANGE PRIORITY gives back stock DYNAMIC RANGE and tone rows')
def d_range_priority(camera, guide):
    before = stock_tone_values(camera)
    # d_range_priority_ready is set in the applied callback, before the document
    # reaches READY; x70_settings_loaded() (menu choices' allowed()) needs READY.
    camera.wait_until(lambda: camera.word('d_range_priority_ready') == 1 and d_range_priority_settings_ready(camera),
                      'D RANGE PRIORITY settings loaded in REC', seconds=30)
    choose_row(camera, guide, ref(menu='d_range_priority_item'), AUTO, 'AUTO')
    held = stock_tone_values(camera)
    locked = shooting_statuses(camera)
    report(guide, 'd_range_priority', before=before, held=held, locked={hex(k): v for k, v in locked.items()})
    dynamic_range = shooting_setting_key(camera, 'UI_SETP_DRANGE')
    highlight_tone = shooting_setting_key(camera, 'UI_SETP_HIGHLIGHT')
    # D RANGE PRIORITY's own row, as this build's menu placed it (X70 0x180).
    native = getattr(camera, 'mod_menu', None)
    item = camera.inventory.items[camera.symbols['d_range_priority_item']]
    priority = native.row_key(item['address']) if native else item['key']
    assert locked[dynamic_range] != 0, locked
    set_hidden(camera, guide, D_RANGE_PRIORITY, True)
    camera.wait_until(lambda: stock_tone_values(camera) == before, 'stock values given back')
    rows = shooting_statuses(camera)
    with guide.step('DYNAMIC RANGE, HIGHLIGHT TONE and SHADOW TONE are unlocked'):
        report(guide, 'd_range_priority', hidden=True, values=stock_tone_values(camera),
               rows={hex(k): v for k, v in rows.items()})
        assert rows[dynamic_range] == 0 and rows[highlight_tone] == 0, rows
        assert rows.get(priority, HIDDEN_STATUS) == HIDDEN_STATUS, rows
        assert stock_tone_values(camera) == before
    set_hidden(camera, guide, D_RANGE_PRIORITY, False)
    camera.wait_until(lambda: stock_tone_values(camera) == held, 'the priority selected again')
    rows = shooting_statuses(camera)
    with guide.step('Shown again, AUTO holds the rows'):
        assert rows[dynamic_range] != 0 and rows[priority] != HIDDEN_STATUS, rows


# CLARITY, GRAIN EFFECT and MONOCHROMATIC COLOR MakerNote tags (lib/makernote).
CLARITY, GRAIN, MONOCHROMATIC = 35, 115, 205
TAGS = {CLARITY: (0x1f03,), GRAIN: (0x1047, 0x104c, 0x1f01), MONOCHROMATIC: (0x1f02,)}
MONOCHROME = 7
ALL_FILMS = {'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'}


def maker_tags(camera, photo):
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'Captured file lacks native Fuji MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    count = struct.unpack_from('<H', maker, offset)[0]
    return {struct.unpack_from('<H', maker, offset + 2 + i * 12)[0] for i in range(count)}


@still_capture_inputs
@card_files(ALL_FILMS)
@walkthrough('Hidden CLARITY, GRAIN EFFECT and MONOCHROMATIC COLOR write no MakerNote tags')
def makernote(camera, guide):
    manual_focus(camera, guide)
    camera.prepare_still_capture()
    linked = catalog(camera)
    choose_film(camera, guide, next(i for i, film in enumerate(linked.films) if film.value == MONOCHROME))
    apply_menu_choice(camera, guide, 'clarity_item', 2, '+3')
    apply_menu_choice(camera, guide, 'film_grain_graininess_item', 1, 'WEAK')
    apply_menu_choice(camera, guide, 'monochromatic_warm_cool_item', 9 + 3, '+3')
    camera.return_to_shooting()
    tags = maker_tags(camera, camera.take_photo())
    with guide.step('Shown, the photograph records all three'):
        report(guide, 'makernote', hidden=False, tags=sorted(hex(t) for t in tags))
        for feature, expected in TAGS.items():
            assert set(expected) <= tags, (feature, sorted(hex(t) for t in tags))
    for feature in TAGS:
        set_hidden(camera, guide, feature, True)
    tags = maker_tags(camera, camera.take_photo())
    with guide.step('Hidden, the photograph records none of them'):
        report(guide, 'makernote', hidden=True, tags=sorted(hex(t) for t in tags))
        for feature, expected in TAGS.items():
            assert not set(expected) & tags, (feature, sorted(hex(t) for t in tags))


# Features whose rows lib/menu leaves out while hidden.
def _parent(camera, item):
    """(reference that shows item's list, stock row keys or None)."""
    entry = camera.inventory.items[camera.symbols[item]]
    if entry['parent_item']:
        page = next(other['name'] for other in camera.inventory.items.values()
                    if other['address'] == entry['parent_item'])
        return ref(menu=page), None, True
    names = {address: name for name, address in camera.symbols.items()}
    node = names[entry['parent']]
    stock = node.removesuffix('_node') + '_children'
    return node, keys(camera, camera.symbols[stock]) if stock in camera.symbols else None, False


def rows_of(camera, item, sibling):
    """The keys item's parent list shows."""
    leave_menu(camera)
    target, _, page = _parent(camera, item)
    if page and new_style(camera):
        # Focalized UI can list a page's rows on SHOOTING MENU, with no row for the page.
        key = camera.inventory.items[camera.symbols[item]]['key']
        return [key] if arranged_record_listed(camera, ref(menu=item)) else []
    if page:
        camera.select_menu_item(target)
        camera.open_menu_item(target)
    else:
        camera.select_menu_item(ref(menu=target, key=sibling))
    return shown_keys(camera)


def _rows_hidden(key, items, extra=None):
    @walkthrough(f'Hidden feature {key} leaves out its rows')
    def run(camera, guide):
        found = {}
        for item in items:
            entry = camera.inventory.items[camera.symbols[item]]
            target, stock, page = _parent(camera, item)
            leave_menu(camera)
            camera.select_menu_item(ref(menu=item))
            shown = shown_keys(camera)
            sibling = None if page else next(k for k in shown if k != entry['key'] and (stock is None or k in stock))
            found[item] = (entry['key'], sibling)
            assert entry['key'] in shown, (item, shown)
        if extra:
            extra(camera, guide, False)
        set_hidden(camera, guide, key, True)
        for item, (row, sibling) in found.items():
            shown = rows_of(camera, item, sibling)
            with guide.step(f'{camera.inventory.items[camera.symbols[item]]["label_text"]} is absent'):
                report(guide, f'rows_{key}', item=item, hidden=True, shown=shown)
                assert row not in shown, (item, shown)
        if extra:
            extra(camera, guide, True)
        set_hidden(camera, guide, key, False)
        for item, (row, sibling) in found.items():
            shown = rows_of(camera, item, sibling)
            with guide.step(f'{camera.inventory.items[camera.symbols[item]]["label_text"]} is back'):
                assert row in shown, (item, shown)
        if extra:
            extra(camera, guide, False)
    run.walkthrough_factory = True
    # A feature the build leaves out has no rows to hide.
    return needs_linked(*items)(run) if items else run


def _tone_curve_rows(camera, guide, hidden):
    """Hidden, SHOOTING MENU shows stock HIGHLIGHT TONE and SHADOW TONE with stock labels."""
    highlight, shadow = (shooting_setting_key(camera, name) for name in ('UI_SETP_HIGHLIGHT', 'UI_SETP_SHADOW'))
    camera.return_to_shooting()
    camera.select_menu_item(stock_setting_row('ui_shooting_menu_node', 'UI_SETP_DRANGE', firmware=camera.catalog.firmware_id))
    rows = statuses(camera)
    live = dict(table(camera, camera.word(camera.symbols['ui_shooting_menu_node'] + node_field(camera, 'item_array'))))
    stock = dict(table(camera, camera.symbols['ui_shooting_menu_children']))
    report(guide, 'tone_curve', hidden=hidden, rows={hex(k): v for k, v in rows.items()},
           nodes={hex(k): (hex(live[k]), hex(stock[k])) for k in (highlight, shadow)})
    if hidden:
        assert rows[highlight] != HIDDEN_STATUS and rows[shadow] != HIDDEN_STATUS, rows
        for key in (highlight, shadow):
            live, stock = shooting_row_words(camera, key)
            assert live == stock, (hex(key), live, stock)
    else:
        assert rows[shadow] == HIDDEN_STATUS, rows


f_log_rows = _rows_hidden(85, ('f_log_recording_item',))
movie_film_rows = _rows_hidden(207, ('movie_film_item',))
menu_opacity_rows = _rows_hidden(193, ('opacity_menu_item', 'opacity_indicators_item'))
pixel_mapping_rows = _rows_hidden(235, ('pixel_map_item',))
date_folders_rows = _rows_hidden(47, ('date_folders_item',))
format_card_name_rows = _rows_hidden(113, ('sd_volume_name_item',))
# TONE CURVE's row replaces stock HIGHLIGHT TONE on its key: hidden, that key is stock's row.
tone_curve_rows = needs_built('tone-curve')(_rows_hidden(292, (), _tone_curve_rows))


@needs_linked('software_nd_item')
@still_capture_inputs
@walkthrough('Hidden SOFTWARE ND turns a selected ND off')
def software_nd(camera, guide):
    camera.prepare_still_capture()
    camera.set_focus_mode('mf')
    with guide.step('Select ND4 in DRIVE'):
        camera.press('drive')
        # The DRIVE page id is the body's; the open native cursor is not.
        camera.wait_until(lambda: camera.word(camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']),
                          'native DRIVE', seconds=30)
        item = camera.inventory.items[camera.symbols['software_nd_item']]
        target = camera.setting_id(item)
        for _ in range(9 + camera.word('x70_drive_mode_count')):
            if camera.menu()['setting_id'] == target:
                break
            camera.press('down')
        assert camera.menu()['setting_id'] == target, camera.menu()
        for _ in range(2):
            camera.press('right')
        camera.press('menu')
        camera.return_to_shooting()
        camera.wait_until(lambda: camera.word('software_nd_user_selected') == 1, 'ND4 selected', seconds=15)
    set_hidden(camera, guide, 280, True)
    with guide.step('SOFTWARE ND is off while hidden'):
        camera.wait_until(lambda: camera.word('software_nd_user_selected') == 0, 'ND released', seconds=15)
    set_hidden(camera, guide, 280, False)
    with guide.step('SHOW leaves the stock DRIVE mode'):
        assert camera.word('software_nd_user_selected') == 0
