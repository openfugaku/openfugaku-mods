"""Passive film-specific observations and bounded native-input navigation."""
from tools.walkthroughs.card_json import card_json
import struct

from emulator import film_stage
from .selection import picker, selected_film


RECIPE_BYTES = 116
FILM_SETTING = 0x19a
FILM_VALUE = 0xca6d7c
SCAN_OPTIONS = 0x15e5254  # dcfu_scan_options
GROUP_FIELDS = (('segments', 'points', 'gain_source'), ('matrix',), ('chroma',),
                ('bounds', 'corrections', 'gains'))


def memory(camera, address, size):
    return bytes(camera.board.read_memory(address, size, 0))


def wait(camera, predicate, description, *, budget=240_000_000):
    from tools.walkthroughs.waits import wait_until
    return wait_until(camera, predicate, description, instruction_limit=budget)


def open_film_q(camera):
    """Enter native Q before reading its Film Simulation tile."""
    camera.press('q', navigation=True)

    def active():
        return camera.menu_active() and camera.menu()['menu_id'] == camera.catalog.grid['menu_code']

    camera.wait_until(active, 'native Q menu after pressing Q')
    tiles = [row['index'] for row in camera.menu()['raw_items']
             if row['child_pointer'] == picker(camera,'film_q_picker')['node']]
    assert len(tiles) == 1, 'Native Q must expose exactly one Film Simulation tile'
    return tiles[0]


def open_film_fn(camera):
    """Await native Fn entry and its populated film picker."""
    native = picker(camera,'film_fn_picker')
    pointer, setting = native['node'], native['setting']
    try:
        camera.open_function_picker(pointer)
    except TimeoutError as error:
        raise TimeoutError(f'Film Simulation Fn picker at {pointer:#x} did not open: {error}; '
                           f'observed {camera.menu()}') from error
    menu = camera.menu()
    assert menu['setting_id'] == setting, (
        f'Expected Film Simulation Fn setting {setting:#x}; '
        f'observed setting {menu["setting_id"]:#x} at {menu["pointer"]:#x}: {menu}')


def recipe(raw):
    result = film_stage.unpack_recipe(raw)
    result['gain_source'] = raw[59]
    return result


def sources(camera):
    from tools.walkthroughs.films.catalog import SOURCES_SECTION, catalog
    raw = camera.inventory.unloaded_section(SOURCES_SECTION)
    return tuple(recipe(raw[index * RECIPE_BYTES:(index + 1) * RECIPE_BYTES])
                 for index in range(len(catalog(camera).sources)))


def builtin_card_recipes(camera):
    """Recipes of the registered built-in card films (FM_filmBuiltIns), in order."""
    _, size, recipe_offset, _, _ = _film_user_layout(camera)
    base = camera.symbols['FM_filmBuiltIns']
    count = camera.word(base)
    assert 0 <= count <= (camera.inventory.symbol_sizes['FM_filmBuiltIns'] - 4) // size
    return tuple(recipe(memory(camera, base + 4 + index * size + recipe_offset, RECIPE_BYTES))
                 for index in range(count))


def editor_sources(camera):
    """FILM EDITOR copy sources: film_sources, then the built-in card films."""
    return sources(camera) + builtin_card_recipes(camera)


def equal_group(left, right, group):
    return all(left[field] == right[field] for field in GROUP_FIELDS[group])


def source_index(value, group, catalog):
    candidates = [(sum(equal_group(value, source, g) for g in range(4)), -index)
                  for index, source in enumerate(catalog) if equal_group(value, source, group)]
    return -max(candidates)[1] if candidates else -1


def editor(camera):
    """Read the owner's working copy; no query callback executes."""
    base = camera.symbols['film_editor']
    _, user_size, _, _, _ = _film_user_layout(camera)
    assert user_size >= 420
    head = struct.unpack('<7i', memory(camera, base, 28))
    user = memory(camera, base + 28, user_size)
    source_offset = camera.inventory.constant('film_editor_sources_offset')
    selected_sources = struct.unpack('<4i', memory(camera, base + source_offset, 16))
    # Name/file/author occupy the tail: name[28], file[13], author[128], plus
    # the struct's trailing alignment byte. The recipe/icons precede metadata.
    name_offset = 378
    return dict(mode=head[0], row=head[1], pending=head[2], slot=head[4], dirty=head[5],
                message=head[6], id=struct.unpack_from('<I', user)[0],
                sources=selected_sources,
                recipe=recipe(user[4:120]), icons=struct.unpack_from('<2I', user, 120),
                name=user[name_offset:name_offset+28].split(b'\0', 1)[0].decode('ascii'),
                file=user[name_offset+28:name_offset+41].split(b'\0', 1)[0].decode('ascii'))


def canvas_screen(camera):
    layout = camera.inventory.canvas
    assert layout is not None, 'Rebuild with the canvas host compiler contract'
    host = camera.word(layout['live_host'])
    screen = camera.word(layout['live_screen'])
    assert host in camera.inventory.canvas_hosts, 'Film editor canvas host is not enrolled'
    entry = camera.inventory.canvas_hosts[host]
    # FILM EDITOR is a declared command now, so the build writes its record in
    # lib/menu-tree rather than the mod.
    assert entry['identity'] == 'film-editor/film_editor_item'
    ident = camera.word(screen + layout['id']) if screen else 0
    assert ident in entry['screens'], (ident, entry)
    return ident


# Per firmware, Film Editor screen -> (minimum channel value, title glyph
# pixels) that distinguish a drawn screen from the previous HOME frame. X-E2
# 4.11: observed TONE CURVE, BRIGHT SAT and SAVE CHANGES? frames.
EDITOR_TITLE_INK = {
    'xe2-411': {
        3: (200, ((92, 11), (238, 12), (273, 13))),
        6: (200, ((130, 11), (212, 11), (258, 12))),
        7: (215, ((250, 25), (280, 29), (316, 31))),
    },
}


def wait_editor(camera, screen, row=None):
    def ready():
        state = editor(camera)
        layout = camera.inventory.canvas
        if not layout or not camera.word(layout['live_host']):
            return False
        return (canvas_screen(camera) == screen and state['mode'] == screen - 1
                and not camera.word(layout['live_busy'])
                and state['pending'] == 0 and state['message'] == 0
                and (row is None or state['row'] == row))
    # Saves include a complete card reload and UI continuations on the
    # 300 ms loader timer. Bound their guest duration, not CPU instructions.
    try:
        camera.wait_until(ready, f'Film Editor screen {screen}, row {row}', seconds=15)
    except TimeoutError as error:
        layout = camera.inventory.canvas
        state = editor(camera)
        raise AssertionError({
            'screen': screen, 'row': row,
            'host': hex(camera.word(layout['live_host'])) if layout else None,
            'busy': camera.word(layout['live_busy']) if layout else None,
            'mode': state['mode'], 'state_row': state['row'], 'pending': state['pending'],
            'message': state['message'], 'menu': camera.menu().get('owner')}) from error
    title = EDITOR_TITLE_INK.get(camera.catalog.firmware_id, {}).get(screen)
    if title is not None and camera.guide is not None:
        # The host can publish a canvas mode in RAM before the LCD has drawn
        # that mode. Wait for the screen's stable title glyph pixels.
        from io import BytesIO
        from PIL import Image
        floor, points = title
        def settled_title(png):
            with Image.open(BytesIO(png)) as image:
                rgb = image.convert('RGB')
                return all(min(rgb.getpixel(point)) >= floor for point in points)
        camera.capture(pixels=settled_title)


def choose_editor_row(camera, screen, row):
    # Each accepted press holds the editor busy until the 300 ms loader tick;
    # presses during that window are dropped by the mod, so wait for idle.
    for _ in range(35):
        wait_editor(camera, screen)
        current = editor(camera)['row']
        if current == row:
            wait_editor(camera, screen, row)
            return
        camera.press('down' if current < row else 'up', navigation=True)
    raise AssertionError(f'Editor row {row} was not reached through native keys')


def live_frame(camera):
    from tools.walkthroughs.framing.memory import main_image
    try:
        wait(camera, lambda: (
            camera.check(camera.session.sample(False)) is not None
            and main_image(camera, pixels=False) is not None
        ), 'native main-image publication')
    except TimeoutError as error:
        layout = camera.osd_memory.layout
        banks = []
        for instance in range(2):
            address = layout.display_saved_bank + instance * 0x1a4
            words = struct.unpack('<20I', memory(camera, address, 0x50))
            banks.append(dict(instance=instance, address=hex(address), words=[hex(word) for word in words]))
        ui = camera.check(camera.session.sample(False))['ui']
        page = camera.render_probe()['current_page']
        raise TimeoutError(f'{error}: UI={ui}; page={page:#x}; '
                           f'LCD instance={camera.osd_memory.lcd_instance()}; saved banks={banks}') from error
    main = main_image(camera)
    assert main is not None and main.rgb is not None, \
        'No real main image publication'
    return main.state


def film_words(camera):
    from .bank import decoder
    selected,address,size=decoder(camera)
    return selected.registers_from_shadow(memory(camera,address,size))


def committed_film_words(camera):
    """Read the hardware bank selected by native descriptor commits."""
    import json
    bank,=card_json(camera.board.native.device_states('exr2-isp-parameters'))
    return {offset:bank['words'][offset//4] for offset in film_stage.MODEL_WORDS}


def recipe_words(expected, *, chroma=None, monochrome=False):
    # scan_compute_signed_coefficients (0x109b1f4) permutes recipe entries
    # 0,3,1,2, then scan_store_coefficient_pair (0x109b75c) stores fields
    # first,third,second,fourth. The register bank therefore holds 0,1,3,2.
    if chroma is None:
        chroma = [expected['chroma'][index] for index in (0, 1, 3, 2)]
    # Stock scan_compute_paired_coefficients (0x1098f4c) disables every band
    # for processing film 2. A copied monochrome recipe uses processing film
    # 0 through the mod, retaining its explicit neutral gains instead.
    bounds = [0]*4 if monochrome else expected['bounds']
    corrections = [0]*5 if monochrome else expected['corrections']
    gains = [0]*5 if monochrome else expected['gains']
    return film_stage.encode([expected['matrix'][i:i+3] for i in (0, 3, 6)],
                             expected['segments'], expected['points'], chroma,
                             bounds, zip(corrections, gains))


def processing_film(camera, *, automatic=False, explicit_recipe=False):
    """Validate the translators against the independent shooting selection."""
    from tools.film_sim_recipes import film_index, filter_index
    selected = selected_film(camera)
    # Mod recipes use processing film 0 and carry their ID at +0x114;
    # stock monochrome uses processing film 2 with a separate filter index.
    automatic_color=automatic and not (explicit_recipe and selected>=14)
    expected = (1, 0, int(automatic_color), film_index(selected),
                selected if selected >= 14 else filter_index(selected))
    from tools.bringup.film_observation_inputs import layout
    native=layout(camera.catalog.firmware_id)
    actual = tuple(camera.word(native.options + offset) for offset in native.fields)
    assert actual == expected, ('Film processing context differs from selected film',
                                selected, expected, actual)
    return expected[3]


def recording_coefficients(camera, expected, *, stock=False, cfg_fixture=None):
    """Compute the selected body's live-view matrix, calibrated chroma and,
    for stock films, curve.

    The recipe contains lookup coefficients, not final hardware words. Stock
    0x109b1f4 applies calibration, color and DR gains before serialization.
    Recipes substitute only their expected lookup data. Stock film choices use
    the unmodified lookup, matrix and curve builders, including body calibration.
    The isolated harness never installs the mod or changes the recording camera.
    """
    from tools.emulator.prepare.harness import FirmwareHarness
    from tools.emulator.prepare.routine_profile import prepare
    from tools.bringup.film_observation_inputs import layout

    native=layout(camera.catalog.firmware_id)
    options = memory(camera, native.options, native.options_bytes)
    if cfg_fixture is None:
        cfg_base = camera.word(native.cfg_pointer)
        cfg = memory(camera, cfg_base, native.cfg_bytes)
    else:
        cfg_base, cfg = cfg_fixture
    profile = camera.catalog.stock_routine_profile
    harness = FirmwareHarness(profile=profile,
        sections=tuple(row['name'] for row in prepare(profile).sections),
        ram_fixture=((native.cfg_pointer, struct.pack('<I', cfg_base)), (cfg_base, cfg)),
        fetch_guard=True)
    source, output = harness.alloc(len(options)), harness.alloc(0x100)
    harness.write(source, options)

    def lookup(context):
        context.write(context.arg(0), struct.pack('<4Q',
            *(value & 0xffff for value in expected['chroma'])))
        context.ret()

    if not stock:
        harness.observe(native.chroma_lookup, lookup, label='Expected recipe chroma lookup')
    matrix = expected['matrix']
    curve = matrix_result = curve_result = None
    try:
        result = harness.call(native.chroma_entry, (output, source), max_instructions=20_000)
        assert result['returned'] and result['failure'] is None, result
        values = struct.unpack('<4h', harness.read(output + 2, 8))
        if stock:
            from tools.bringup.still_film_inputs import layout
            entries = layout(camera.catalog.firmware_id).entries
            matrix_result = harness.call(entries['scan_compute_configuration_matrix'], (output, source), max_instructions=100_000)
            assert matrix_result['returned'] and matrix_result['failure'] is None, matrix_result
            matrix = list(struct.unpack('<9h', harness.read(output + 2, 18)))
            # Stock selects the live curve by processing mode and DR. The source
            # catalog holds mode 0's curves, which X-E2S live view does not use.
            curve_result = harness.call(entries['scan_compute_blended_curve'],
                (source, output, output + 0x20, 0, 0), max_instructions=100_000)
            assert curve_result['returned'] and curve_result['failure'] is None, curve_result
            curve = dict(segments=list(harness.read(output, 9)),
                         points=list(struct.unpack('<28H', harness.read(output + 0x20, 56))))
    finally:harness.board.close()
    # Serialized order: first, third, second, fourth.
    camera.guide.report['fixtures'].append(dict(
        description='Independent stock live-view coefficient oracle',
        firmware=native.firmware,options_address=native.options,cfg_pointer=native.cfg_pointer,
        options_bytes=len(options),cfg_bytes=len(cfg),
        expected_lookup=None if stock else expected['chroma'], harness=result,
        matrix_harness=matrix_result, curve_harness=curve_result))
    return matrix, [values[index] for index in (0, 2, 1, 3)], curve


def assert_recipe_applied(camera, expected, *, automatic=False, explicit_recipe=False):
    kind = processing_film(camera,automatic=automatic,explicit_recipe=explicit_recipe)
    stock = selected_film(camera) < 14 and not explicit_recipe
    cfg_fixture = None
    if stock:
        from tools import firmware_registry as registry
        from tools.film_sim_recipes import Firmware, Cfg, stock_source
        from tools.bringup.film_observation_inputs import layout
        from tools.bringup.stock_film_inputs import layout as stock_film_layout
        firmware = camera.catalog.firmware_id
        native = layout(firmware)
        cfg_base = camera.word(native.cfg_pointer)
        cfg = memory(camera, cfg_base, native.cfg_bytes)
        cfg_fixture = cfg_base, cfg
        elf = registry.unit_path(registry.load(firmware), 'mapped') / f'{firmware}.elf'
        fw = Firmware(elf, firmware_id=firmware)
        expected = dict(expected, **stock_source(fw, Cfg.from_bytes(cfg), selected_film(camera)))
        from hashlib import sha256
        camera.guide.report['fixtures'].append(dict(
            description='Selected-target stock film tone and band oracle',
            firmware=firmware, firmware_elf=str(elf), firmware_elf_sha256=sha256(fw.bytes).hexdigest(),
            curve_id=expected['curve_id'], curve_table=fw.tables['curves'],
            cfg_pointer=native.cfg_pointer, cfg_address=cfg_base, cfg_bytes=len(cfg),
            cfg_sha256=sha256(cfg).hexdigest(), table_proofs=stock_film_layout(firmware)))
    matrix, chroma, curve = recording_coefficients(camera, expected, stock=stock,
                                                    cfg_fixture=cfg_fixture)
    words = recipe_words(dict(expected, matrix=matrix, **(curve or {})), chroma=chroma,
                         monochrome=kind == 2)
    try:
        wait(camera, lambda: words.items() <= committed_film_words(camera).items(),
             'the selected film recipe in the live image pipeline')
    except TimeoutError:
        actual=committed_film_words(camera)
        differences=[(offset,value,actual.get(offset)) for offset,value in words.items()
                     if actual.get(offset)!=value]
        camera.guide.report['film_recipe_mismatch']=dict(count=len(differences),first=differences[:8])
        raise
    actual = committed_film_words(camera)
    assert all(actual[offset] == value for offset, value in words.items())
    # Require a sensor frame after those words reached the image pipeline.
    stream = camera.board.live_preview_state()['frames']
    wait(camera, lambda: camera.board.live_preview_state()['frames'] > stream,
         'a new external scene frame')
    # Settle the actual publication without creating an extra illustrated
    # screen receipt: the enclosing guide.step owns that screenshot boundary.
    camera._capture()
    frame = live_frame(camera)
    assert frame['width'] > 0 and frame['height'] > 0
    return frame


def film_user_layout(extent, constants, *, legacy=False):
    if 'film_user_slot_size' not in constants and legacy:
        # Older arm32 builds have 16 slots and end each slot with builtin.
        slots, recipe_offset = 8, 4
        size, remainder = divmod(extent - slots, 16)
        if remainder:
            raise ValueError('Linked film user table has an unexpected extent')
        builtin = size - 4
    else:
        try:
            slots = constants['film_user_slots_offset']
            size = constants['film_user_slot_size']
            recipe_offset = constants['film_user_recipe_offset']
            builtin = constants['film_user_builtin_offset']
        except KeyError as error:
            raise ValueError(f'Linked film user table is missing {error.args[0]}') from None
    if size <= 0 or slots < 4 or not 4 <= recipe_offset <= size - RECIPE_BYTES or not 4 <= builtin <= size - 4:
        raise ValueError('Linked film user table has an invalid layout')
    capacity, remainder = divmod(extent - slots, size)
    if remainder or capacity <= 0:
        raise ValueError('Linked film user table has an unexpected extent')
    return slots, size, recipe_offset, builtin, capacity


def _film_user_layout(camera):
    inventory = camera.inventory
    return film_user_layout(inventory.symbol_sizes['film_users'],
                            inventory.menu_manifest['owner_constants'],
                            legacy=isinstance(inventory.manifest['symbols'], list))


def loaded_ids(camera, builtins=False):
    """IDs of the published films that come from card files. A built-in card
    film (struct film_user builtin 1) has no file and is left out unless
    builtins; an identical old card file of a built-in (builtin 2) counts."""
    slots, size, _, builtin, capacity = _film_user_layout(camera)
    base = camera.symbols['film_users']
    count = camera.word(base)
    assert 0 <= count <= capacity
    entries = (base + slots + index * size for index in range(count))
    return tuple(camera.word(entry) for entry in entries
                 if builtins or camera.word(entry + builtin) != 1)


def published_builtins(camera):
    """The built-in card films the build links, by ID: published with or without a card."""
    from tools.walkthroughs.films.catalog import catalog
    return tuple(sorted(film.value for film in catalog(camera).builtin_cards))


def wait_loaded(camera, expected):
    # The loader advances on its 300 ms timer, one SD read at a time. A full
    # sixteen-film card can outlast the generic instruction budget, especially
    # when preparation no longer reads a settings fixture before the guide.
    # A build without the SD card loader publishes its built-ins only.
    from tools.walkthroughs.films.catalog import CARD_LOADER
    expected = tuple(expected) if CARD_LOADER in camera.inventory.symbols else ()
    _, _, _, _, capacity = _film_user_layout(camera)
    if len(expected) > capacity:
        raise ValueError(f'Walkthrough declares {len(expected)} SD card films, '
                         f'but the linked film table has {capacity} slots')
    camera.wait_until(lambda: loaded_ids(camera) == expected,
                      'all declared card films to load', seconds=15)


def card_recipe(camera, value):
    slots, size, recipe_offset, _, _ = _film_user_layout(camera)
    ids = loaded_ids(camera, builtins=True)
    assert value in ids
    address = camera.symbols['film_users'] + slots + size * ids.index(value) + recipe_offset
    return recipe(memory(camera, address, RECIPE_BYTES))


def assert_saved_recipe(camera, document, expected):
    """Check durable numeric recipe fields, not just that a file was created."""
    import json
    from tools.walkthroughs.films.catalog import catalog
    value = card_json(document)
    slugs = [film.slug.replace('_', '-') for film in catalog(camera).sources]
    base = sources(camera)[slugs.index(value.get('base', 'provia'))]
    assert value.get('matrix', base['matrix']) == expected['matrix']
    assert value.get('chroma', base['chroma']) == expected['chroma']
    luma = value.get('luma', {})
    assert luma.get('bounds', base['bounds']) == expected['bounds']
    assert luma.get('shift', base['corrections']) == expected['corrections']
    assert luma.get('gain', base['gains']) == expected['gains']
    tone = value.get('tone_curve', {}).get('combined', {})
    assert tone.get('widths', base['segments']) == expected['segments']
    assert tone.get('points', base['points']) == expected['points']
    gain_source = (sources(camera)[slugs.index(tone['table'])]['gain_source']
                   if 'table' in tone else base['gain_source'])
    assert gain_source == expected['gain_source']


def film_stage_decoder(camera):
    """The firmware's checked film-shadow decoder: the X70's film stage, or the
    verified decoder in the firmware's emulator package."""
    from importlib import import_module
    from emulator import film_stage
    firmware_id = camera.catalog.firmware_id
    if firmware_id == 'x70-110':
        return film_stage, film_stage.SHADOW, film_stage.SHADOW_BYTES
    try:
        module = import_module(f"emulator.firmwares.{firmware_id.replace('-', '_')}.film_stage")
    except ModuleNotFoundError:
        raise ValueError(f'No checked film-shadow decoder for {firmware_id}') from None
    decoder = getattr(camera, '_film_stage_decoder', None)
    if decoder is None:
        decoder = module.VerifiedFilmStageDecoder()
        camera._film_stage_decoder = decoder
    elif decoder.firmware_id != firmware_id:
        raise ValueError('Cached film-shadow decoder belongs to another firmware')
    return decoder, module.SHADOW, module.SHADOW_BYTES
