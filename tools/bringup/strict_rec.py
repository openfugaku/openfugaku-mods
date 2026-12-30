"""Strict ROM boots to REC.

Every body boots generator-built requested settings. A first-start
page refuses. The stock power-off stays available from REC as an explicit run
(`stock_power_off`). Owner first-start setup (`first_start.py`) accepts the
presented pages through `accept_first_start`.
"""
from tools.emulator.prepare.run_configuration import option_preset
import hashlib
import json
from pathlib import Path

from tools import catalog_records

from .physical_keys import PhysicalKeyTransport
from .remote import Remote
from .state_value import read_field
from .ui_readiness import state as readiness_state


def _hash(data):
    return hashlib.sha256(data).hexdigest()


def state(board, document, plan):
    controls = document['facts']['remote_menu']['value']
    addresses = dict(ui_mode=plan['ui_mode'], system_mode=plan['system_mode'],
        cursor=plan['menu_cursor'], menu_active=controls['menu_active_address'],
        menu_node=controls['menu_node_address'], pending_mode=controls['pending_mode_address'])
    graphics = board.scanout_state()['instances']
    active = any(c['enabled'] and c['configured'] and c['width'] > 1 and c['height'] > 1
                 for instance in graphics for layer in instance['graphics'] for c in layer['channels'])
    identity = all(_hash(bytes(board.read_memory(check['address'], check['size']))) == check['sha256']
                   for check in document['facts']['identity_checks']['value'])
    return {name: read_field(board.read_memory, plan,
                             'pending_ui_mode' if name == 'pending_mode' else name, address=address)
            for name, address in addresses.items()} | dict(
                readiness=readiness_state(board.read_memory, plan['ui_readiness']) if plan.get('ui_readiness') else dict(pending=False),
                identity_ready=identity, graphics_active=active)


def ready(value, plan):
    rec_mode = (plan['ui_modes'] or {}).get('rec', 3) if plan.get('ui_modes') is not None else 3
    return (value['ui_mode'] == rec_mode and value['system_mode'] == 1
            and not value['menu_active'] and not value['pending_mode']
            and not value['readiness']['pending'] and value['identity_ready'] and value['graphics_active'])


# decomp/mods/lib/init.S: the late init thunk writes 2 to this shared word
# after the Main and Overlays boot subscribers have returned. Until then the mods are not ready
# for the user, even with REC on screen.
LATE_INIT_STATE = 'x70mod_inits_late_state'
LATE_INIT_COMPLETE = 2


def _late_init_state(image_build):
    """The build's late-stage status word address, or None without late inits."""
    manifest = json.loads((Path(image_build) / 'manifest.json').read_bytes())
    if not any(row['stage'] in ('late', 'overlays') for row in manifest.get('inits', [])):
        return None
    addresses = [int(row['address'], 0) for row in manifest['symbols'] if row['name'] == LATE_INIT_STATE]
    if len(addresses) != 1:
        raise ValueError(f'Image build has late inits but no single {LATE_INIT_STATE} symbol; rebuild mods')
    return addresses[0]


def _late_init_complete(board, address):
    if address is None:
        return True
    return int.from_bytes(bytes(board.read_memory(address, 4)), 'little') == LATE_INIT_COMPLETE



def startup_presented(value, plan):
    setup_rec_mode = (plan['ui_modes'] or {}).get('setup_rec', 5) if plan.get('ui_modes') is not None else 5
    return (value['system_mode'] == 3 and value['ui_mode'] == setup_rec_mode
            and value['menu_active'] and not value['pending_mode']
            and not value['readiness']['pending']
            and value['identity_ready'] and value['graphics_active'])


def persistent_packet(power):
    endpoint, _, first = power._mcu_registers
    registers = power.serial_registers(endpoint)
    packet = bytes(registers[first + n] for n in range(16))
    if packet[14] != 0xaa or sum(packet) % 256:
        raise ValueError('Stock first-start workflow did not leave a valid persistent MCU packet')
    return packet


async def accept_first_start(board, document, plan, *, on_progress, instruction_limit, transcript, observe_page=None, owner_setup=None):
    """Accept each presented first-start page through native MENU/OK."""
    transport = PhysicalKeyTransport(board, document,
        on_progress=on_progress, instruction_limit=instruction_limit,
        state_ready=lambda: not state(board, document, plan)['readiness']['pending'])
    remote = Remote(document, transport)
    await remote.verify_identity()
    transcript.update(input_events=transport.events, pages=[])
    if owner_setup is not None:
        from .owner_setup import language_and_date
        transcript['owner_setup'] = await language_and_date(board, remote,
            lambda name: observe_page(board, name), owner_setup)
    from .emulator_target import advance
    def closed(value):
        # First-start retains its setup boot role until the cold restart.
        # Normal REC's system role is checked by ready() on the fresh board.
        return (value['ui_mode'] == plan['ui_modes']['rec'] and value['system_mode'] in (1, 3)
                and not value['menu_active'] and not value['pending_mode']
                and not value['readiness']['pending'] and value['identity_ready']
                and value['graphics_active'] and not board.nand.state()['busy'])
    for _ in range(16):
        advance(board, max(1, transport.ceiling-board.instructions), on_progress=transport._progress,
            stop_when=lambda: startup_presented(state(board, document, plan), plan)
                              or closed(state(board, document, plan)))
        before = state(board, document, plan)
        if closed(before):
            break
        if not startup_presented(before, plan):
            raise RuntimeError('First-start workflow has no presented page to accept')
        page = dict(before=before, instructions=board.instructions, virtual_ticks=board.virtual_ticks)
        transcript['pages'].append(page)
        if observe_page is not None:
            page['observation'] = observe_page(board, len(transcript['pages']))
        await remote.press('EXE_M',
            expected=lambda s: s['menu_node'] != before['menu_node'] or not s['menu_active'],
        )
        page['after'] = state(board, document, plan)
    else:
        raise RuntimeError('Native first-start workflow exceeded sixteen presented pages')
    observed = state(board, document, plan)
    if not closed(observed):
        raise RuntimeError('Native first-start acceptance did not close its final page')
    transcript.update(final_state=observed, instructions=board.instructions, virtual_ticks=board.virtual_ticks)
    return transcript


def _supply_off(board):
    failure = board.failure
    return isinstance(failure, dict) and str(failure.get('message', '')).startswith('supply off:')


def power_off(board, document, recipe_path, *, on_progress, instruction_limit=None, words=()):
    """Run the existing declared OFF inputs to their byte-checked stock halt.

    ``words`` are the running mod build's declared word writes (manifest
    ``words``): the stop function's bytes must equal stock with exactly those
    written in it, and the result lists them.

    A recipe's ``sleep_stop`` instead ends where the stock OFF sleeps: the
    declared core waits at the on-chip copy of a stock WFI whose copied bytes
    equal the stock bytes.
    """
    from tools import firmware_registry as registry
    from .locators.firmware_image import FirmwareImage
    from .persistence_recipe import sleep_stop
    from emulator.boards.profile import number
    from emulator.boards.service_rehearsal import _inputs
    raw = Path(recipe_path).read_bytes()
    recipe = json.loads(raw)
    if (recipe.get('schema') != 1 or recipe.get('execution_scope') != 'emulator-only'
            or recipe['firmware_id'] != document['firmware_id']
            or recipe['source_sha256'] != document['firmware_sha256']):
        raise ValueError('Persistent shutdown recipe identity differs')
    image = FirmwareImage(document['firmware_id'])
    sleep = recipe.get('sleep_stop')
    if sleep is not None:
        stop, copy, stock, copied = sleep_stop(image, sleep)
        core = sleep['core']
        stock_function = dict(address=copy['source'], size=copy['size'], sha256=_hash(stock),
                              copy_address=copy['destination'])
    else:
        stop = number(recipe['poweroff_pc'])
        entry, end = image.function_at(stop)
        code = image.read(entry, end - entry)
        patched = bytearray(code)
        hooks = [w for w in words if entry <= int(w['address'], 16) < end]
        for word in hooks:
            at = int(word['address'], 16) - entry
            if int.from_bytes(code[at:at + 4], 'little') != int(word['old'], 16):
                raise ValueError('Declared power-off hook word differs from stock instructions')
            patched[at:at + 4] = int(word['new'], 16).to_bytes(4, 'little')
        if (image.read(stop, 4) != bytes.fromhex('feffffea')
                or bytes(board.read_memory(entry, len(code))) != bytes(patched)):
            raise ValueError('Declared power-off stop differs from stock instructions')
        declared = recipe.get('poweroff_function')
        if declared is not None and (number(declared['address']) != entry
                or declared['size'] != len(code) or declared['sha256'] != _hash(code)):
            raise ValueError('Declared power-off function differs from stock instructions')
        stock_function = dict(address=entry, size=len(code), sha256=_hash(code),
                              mod_words=[dict(address=w['address'], new=w['new'], mod=w['mod']) for w in hooks])
    before = board.instructions
    _inputs(board, recipe['off_inputs'])
    limit = number(recipe['shutdown_instructions'])
    if instruction_limit is not None:
        limit = min(limit, instruction_limit)
    terminal = None
    boundary = None
    # A sleeping board never wakes, so the run returns once a device deadline
    # passes with every core still waiting rather than skipping time forever.
    idle = 0
    if sleep is not None:
        board.native.set_idle_stop(True)
    try:
        while board.failure is None and board.instructions - before < limit:
            executed = board.instructions
            try:
                board.run(min(1_000_000, limit - board.instructions + before))
            except Exception:
                if not _supply_off(board):
                    raise
            on_progress(board)
            boundary = board.execution_boundary()
            if sleep is not None:
                # The core reports the pc after the WFI it waits in.
                if (boundary[7][core] and boundary[3][core][0] == copied + 4
                        and bytes(board.native.mem_read(core, copy['destination'], copy['size'])) == stock):
                    terminal = dict(kind='observed-stock-sleep-wait', pc=stop, copied_pc=copied,
                                    cores=[core], supply_off=False)
                    break
                idle = idle + 1 if board.instructions == executed else 0
                if idle > 10_000:
                    raise RuntimeError('Stock shutdown waits without waking short of its declared sleep stop: '
                                       + str(dict(boundary=boundary)))
                continue
            stopped = [core for core, registers in enumerate(boundary[3]) if registers[0] == stop]
            # The power controller cuts the supply once the halt has released the
            # power hold; a core already in the stock halt loop ends there.
            if stopped and (board.failure is None or _supply_off(board)):
                terminal = dict(kind='observed-stock-power-off-loop', pc=stop, cores=stopped,
                                supply_off=_supply_off(board))
                break
    finally:
        if sleep is not None:
            board.native.set_idle_stop(False)
    if terminal is None:
        raise RuntimeError('Stock persistence shutdown did not reach its declared power-off stop: '
                           + str(dict(failure=board.failure, boundary=boundary)))
    return dict(kind='stock-power-off', recipe_path=str(recipe_path), recipe_sha256=_hash(raw),
        derivation=recipe.get('derivation'),
        off_inputs=recipe['off_inputs'], terminal_stop=terminal,
        stock_function=stock_function,
        instructions=board.instructions, executed_instructions=board.instructions-before,
        virtual_ticks=board.virtual_ticks, substitutions=[])


def stock_power_off(board, document, *, on_progress, instruction_limit=None, words=()):
    """Power off from REC through the firmware's checked stock OFF recipe."""
    from tools import firmware_registry as registry
    from .emulator_target import RECIPES
    from .persistence_recipe import materialize
    template = RECIPES[document['firmware_id']].persistence_template
    if template is None:
        raise ValueError(f'{document["firmware_id"]} has no checked stock OFF recipe')
    recipe = materialize(registry.ROOT / template, document['firmware_id'],
        registry.ROOT / '.tools/emulator-boards/persistent-input-recipes')
    return power_off(board, document, recipe, on_progress=on_progress, instruction_limit=instruction_limit,
                     words=words)


def construct(document, plan, run, *, instruction_limit=300_000_000,
              cold_observer=None, image_build=None, card_files=None, stock_card=False,
              image_card_present=None, transport_profile_id=None, option_overlay_id=None, card_layout=None,
              first_start_media=None, camera_settings=None, configuration_storage=None, card_present=None,
              access_point=None, phone=None, face_result_profile=None, movie_recording=False,
              card_transfer_ticks=None, data_cache_timing=False, lens=None, stock_lens=False,
              data_cache_checked=()):
    """A strict board at reset, before its first instruction.

    Settings are generated from the checked catalog and update before reset.
    ``image_card_present`` selects the external media state for a prepared
    image handoff (default present) and is invalid without ``image_build``.
    ``camera_settings`` (layout names to string values, a guide's
    @camera_settings fixture) are stored over the recipe's own before reset.
    ``configuration_storage='complete-settings-bank'`` explicitly selects the existing
    complete bank-plus-profile generator. The separately checked
    ``firmware-fixed-backup-bank`` selects a whole installed-update backup prefix.
    Automatic reference/profile selection stays unchanged.
    ``lens`` (a guide's @mounted_lens) names the catalog lens part a mod image
    boot mounts instead of the recipe's fitted lens.
    ``first_start_media`` opens retained stock first-start NAND and SD card
    bytes as the declared external input instead of generating settings; a
    firmware-generated wireless name exists only in such retained media.
    ``card_present`` states whether the SD card of a ``stock_card`` boot is
    inserted (default ``None``: inserted exactly when it has files); ``False``
    keeps the modeled SD host with no card, so a NAND boot runs its card
    mount and continues with the stock stage 1. ``face_result_profile``
    selects declared face detector results for an image boot. ``movie_recording``
    adds the shared movie inputs (``camera_builder.MOVIE_RECORDING_INPUTS``) and
    the software H.264 encoder. ``card_transfer_ticks`` replaces the SD host's
    guest ticks per data transfer of an image boot's card. ``data_cache_timing``
    charges an image boot's L1 data-cache fills to virtual time. ``stock_lens``
    mounts the recipe's lens for a ``stock_card`` boot, whose mount is empty
    otherwise; an image boot always mounts it, or ``lens``.
    ``data_cache_checked`` lists physical (begin, end) ranges, the image's mod
    storage (tools/walkthroughs/data_cache.py), that each core's L1 data cache
    follows, refusing a cross-core stale or dirty line there.
    """
    if card_transfer_ticks is not None and image_build is None:
        raise ValueError('SD card transfer timing needs an image build')
    if data_cache_timing and image_build is None:
        raise ValueError('Data-cache timing needs an image build')
    if data_cache_checked and image_build is None:
        raise ValueError('Checked data caches need an image build')
    if face_result_profile is not None and image_build is None:
        raise ValueError('Declared face results need an image build')
    if configuration_storage not in (None, 'complete-settings-bank', 'firmware-fixed-backup-bank'):
        raise ValueError('Unknown configuration storage fixture')
    if configuration_storage is not None and first_start_media is not None:
        raise ValueError('Complete settings bank cannot combine with retained first-start media')
    from emulator.browser_factory import make_board
    from emulator.boards.boot_profile import resolve_boot
    from .emulator_target import RECIPES
    if 'ui_readiness' not in plan and document.get('firmware_id') != 'xa3-222':
        raise ValueError('Strict qualification requires a checked pending-operation layout')
    if image_card_present is not None and type(image_card_present) is not bool:
        raise ValueError('Image card presence must be a boolean')
    if image_card_present is not None and image_build is None:
        raise ValueError('Image card presence requires a prepared image handoff')
    if card_layout is not None and not stock_card:
        raise ValueError('Card layout applies only to stock SD card boots')
    fid = document['firmware_id']
    recipe = RECIPES[fid]
    if lens is not None and (recipe.lens is None or image_build is None):
        raise ValueError('A guide lens needs a body whose mod image boots mount one')
    if stock_lens and (recipe.lens is None or not stock_card):
        raise ValueError('A stock lens needs a stock SD card boot of a body whose recipe names its lens')
    if transport_profile_id is not None and transport_profile_id != recipe.usb_transport_id:
        raise ValueError('Requested USB transport profile differs from the execution recipe')
    private_overlays = recipe.private_overlays if transport_profile_id is not None else ()
    transport_overlays = recipe.transport_overlays if transport_profile_id is not None else ()
    options = option_preset(recipe.option_overlay_id, private=recipe.private_options)
    if option_overlay_id is not None:
        if option_overlay_id not in (recipe.still_option_overlay_id, recipe.ordinary_still_option_overlay_id,
                recipe.movie_option_overlay_id):
            raise ValueError('Requested option overlay differs from the execution recipe')
        if transport_profile_id is not None:
            raise ValueError('Choose one alternate input recipe per strict boot')
        private_overlays = (*private_overlays, option_overlay_id)
    for name in ('settings', 'user_journals', 'mcu_profile', 'clock_seconds_2000'):
        options.pop(name, None)
    profile = resolve_boot(fid, configuration_id=recipe.configuration_id,
                           overlays=(*recipe.overlays, *transport_overlays),
                           private_overlays=private_overlays)
    if option_overlay_id is not None or transport_profile_id is not None:
        options.update(profile.run_selection.factory_options)
        run['run_selection_sha256'] = profile.run_selection.digest
    if transport_profile_id is not None and 'sensor_capture' not in profile.board:
        # The USB-only graph has no sensor geometry for the REC preset's frame clock.
        options.pop('sensor_frame_clock', None)
    if option_overlay_id is not None:
        levels = profile.run_selection.preset.get('initial_gpio', [])
        options['initial_gpio'] = [dict(row, level=int(row['level'])) for row in levels]
        run['option_overlay_id'] = option_overlay_id
        # Still develop waits for its detector pass: X30 Film BKT queues develop
        # only after 0x11cc3a4 -> 0x149e7a8 programs the 0xfff14000 detector
        # (640x480 source) and 0x11ccccc completes. X70 walkthroughs answer
        # the same request (0x1190118 -> 0x145a7f8) with declared empty results.
        options['face_result_profile'] = 'empty'
    if movie_recording:
        if option_overlay_id is not None or transport_profile_id is not None:
            raise ValueError('Choose one alternate input recipe per strict boot')
        from emulator.viewer.camera_builder import MOVIE_RECORDING_INPUTS
        options.update(MOVIE_RECORDING_INPUTS, video_encoder_backend='software')
        run['movie_recording_inputs'] = dict(MOVIE_RECORDING_INPUTS, video_encoder_backend='software')
    if access_point is not None:
        options['access_point'] = dict(access_point)
    if phone is not None:
        options['phone'] = dict(phone)
    if camera_settings:
        if first_start_media is not None:
            raise ValueError('Retained first-start media keep their own camera settings')
        options['camera_settings'] = {**(options.get('camera_settings') or {}), **camera_settings}
    from tools.emulator.prepare.persistent import reference_camera
    reference_sections = reference_camera(fid)
    options.update(storage_profile='settings' if reference_sections or configuration_storage else 'profile')
    configuration_input = None
    fixed_backup_input = None
    if configuration_storage is not None:
        from emulator.boards.browser_media import _layout
        layout = _layout(fid)
        if not layout.get('bank') or (not reference_sections and not layout.get('defaults')):
            raise ValueError('Complete settings bank requires a checked bank and defaults or reference sections')
        if configuration_storage == 'firmware-fixed-backup-bank':
            from .fixed_backup_bank import prepare
            fixed_backup_input = prepare(document, profile, layout, options.get('camera_settings') or {})
        configuration_input = dict(kind='complete-settings-bank',
            bank_source='captured-reference-sections' if reference_sections else 'verified-update-stock-defaults',
            firmware_id=fid, firmware_sha256=document['firmware_sha256'],
            layout_sha256=_hash(json.dumps(layout, sort_keys=True, separators=(',', ':')).encode()),
            source=layout['source'], defaults=layout.get('defaults'), bank=layout['bank'],
            reference_sections={name:_hash(data) for name,data in sorted(reference_sections.items())},
            limits='Declared external input before execution; generated defaults are not captured camera calibration.')
    if 'control_bus1' in profile.board.get('service_controllers', {}):
        options.pop('secondary_bus_profile', None)
    if card_files and image_build is None and not stock_card:
        raise ValueError('Preboot card files require an explicit image build')
    retained_media = None
    if first_start_media is not None:
        if image_build is not None or stock_card or card_files or card_layout is not None:
            raise ValueError('Retained first-start media cannot combine with an image or stock card')
        from . import first_start
        directory = Path(first_start_media).resolve()
        if not directory.is_relative_to(Path(__file__).resolve().parents[2] / '.tools'):
            raise ValueError('Retained first-start media require an ignored directory under .tools')
        manifest = json.loads((directory / 'manifest.json').read_text())
        if manifest.get('firmware_id') != fid:
            raise ValueError('Retained first-start media belong to another firmware')
        config = {'first_start': manifest['owner_setup']}
        board = first_start._open(directory, manifest, profile, config,
                                  verify_source_profile=False)
        options = dict(manifest['factory_options'])
        retained_media = dict(kind='retained-first-start-media',
            directory=str(directory.relative_to(Path(__file__).resolve().parents[2])),
            manifest_sha256=hashlib.sha256((directory / 'manifest.json').read_bytes()).hexdigest(),
            firmware_sha256=manifest['firmware_sha256'],
            nand_sha256=manifest['files']['nand.json'],
            card_sha256=manifest['files']['card.json'])
    elif stock_card:
        if image_build is not None:
            raise ValueError('Stock media cannot install a mod image')
        # A stock card opens on the camera builder's declared run, which holds
        # no boot controls; the caller sets them.
        from tools.emulator.prepare.catalog_board import open_layer_card
        from tools import firmware_registry as registry
        if card_layout is not None and not card_files:
            raise ValueError('A declared card layout needs the stock card files')
        board = open_layer_card(registry.load(fid), card_files or {},
                                hold_controls=False,
                                card_present=bool(card_files) if card_present is None else card_present,
                                card_layout=card_layout,
                                lens=Path(__file__).resolve().parents[2] / recipe.lens if stock_lens else None,
                                access_point=options.get('access_point'), phone=options.get('phone'),
                                movie_recording=movie_recording)
        run['stock_media'] = dict(files=sorted(card_files or {}), filesystem='fat32')
        if stock_lens:
            run['lens'] = recipe.lens
        if movie_recording:
            # The camera builder takes the movie inputs; it selects its own H.264 encoder.
            from emulator.viewer.camera_builder import MOVIE_RECORDING_INPUTS
            run['movie_recording_inputs'] = dict(MOVIE_RECORDING_INPUTS)
    elif image_build is None:
        board = make_board(firmware_profile=profile, discovery=False, **options)
    else:
        from emulator.testbed.image_boot import PreparedImage
        image = PreparedImage.from_build(fid, image_build)
        card_present = True if image_card_present is None else image_card_present
        run['initial_image'] = image.identity
        run['initial_image_card_present'] = card_present
        # A guide's @mounted_lens replaces the body's fitted lens part.
        fitted = recipe.lens if lens is None else catalog_records.record_relative('part', lens)
        run['lens'] = None if fitted is None else str(fitted)
        lens = None if fitted is None else Path(__file__).resolve().parents[2] / fitted
        board = image.make_board(profile, options, card_files=card_files, card_present=card_present, lens=lens,
                                 face_result_profile=face_result_profile, movie_recording=movie_recording,
                                 camera_inputs=_camera_inputs(option_overlay_id),
                                 transfer_ticks=card_transfer_ticks,
                                 data_cache_timing=data_cache_timing,
                                 data_cache_checked=data_cache_checked)
    if fixed_backup_input is not None:
        configuration_input = fixed_backup_input.install(board)
    transport_cable_disconnected = False
    if transport_profile_id is not None and profile.board.get('inputs', {}).get('usb_connected') is True:
        native_usb = any(getattr(device, 'name', None) == 'usb' for device in board.devices)
        if not board.devices:
            nodes = {node['name']: (node.get('model') or {}).get('kind')
                     for node in board.prepared['devices']['nodes']}
            native_usb = 'usb' in nodes
        if not native_usb:
            raise ValueError('Selected USB transport profile did not construct native endpoint hardware')
        power = next((device for device in board.devices if type(device).__name__ == 'PowerInputs'), None)
        board.native.input_level('usb_cable', False)
        if power is None:
            if board.devices:
                raise ValueError('Selected USB transport profile has no power input owner')
        else:
            power.usb_connected = False
        transport_cable_disconnected = True
    requested = dict(board._factory_options.get('camera_settings') or {})
    external_inputs = [dict(kind='requested-camera-settings', requested=requested,
                            clock_seconds_2000=board._factory_options['clock_seconds_2000'])]
    if configuration_input is not None:
        external_inputs.append(dict(configuration_input, requested=requested, virtual_ticks=board.virtual_ticks))
    if retained_media is not None:
        external_inputs.append(dict(retained_media, virtual_ticks=board.virtual_ticks))
    if image_build is not None:
        external_inputs.append(dict(kind='prepared-image-card-presence', present=card_present,
                                    source='strict-rec.image_card_present',
                                    virtual_ticks=board.virtual_ticks))
    if cold_observer is not None:
        cold_observer(board)
    run.update(execution_mode='strict', substitutions=[], started_from=dict(kind='cold-boot'),
               boot_instruction_limit=instruction_limit, external_inputs=external_inputs)
    if transport_profile_id is not None:
        run['transport_profile_id'] = transport_profile_id
    if transport_cable_disconnected:
        external_inputs.append(dict(usb_connected=False,
            source='strict-REC-before-USB-attachment', virtual_ticks=board.virtual_ticks))
    return board


# Run inputs an image boot's FujiMod camera takes from the selected option
# overlay itself; the base option preset's timings stay with the host boards.
CAMERA_INPUTS = ('audio_input_profile', 'raw_readback_ticks', 'image_work_data_ticks')


def _camera_inputs(option_overlay_id):
    if option_overlay_id is None:
        return {}
    from tools.emulator.prepare.run_configuration import overlay
    selected = overlay(option_overlay_id, private=True)['change']['preset']['factory_options']
    return {name: selected[name] for name in CAMERA_INPUTS if name in selected}

async def boot(document, plan, run, *, on_progress=None, on_board=None,
               instruction_limit=300_000_000, **construction):
    """Cold boot a strict REC board; first-start setup refuses.

    First-start execution is a separate research tool, never a boot dependency.
    """
    from .emulator_target import advance
    board = construct(document, plan, run, instruction_limit=instruction_limit, **construction)
    try:
        if on_board is not None:
            on_board(board)
        image_build = construction.get('image_build')
        late_state = _late_init_state(image_build) if image_build is not None else None
        start = board.instructions
        def progress(current):
            if current.instructions - start >= instruction_limit:
                raise RuntimeError('Strict REC boot exhausted its instruction budget')
            if on_progress is not None:
                on_progress(current)
        def initialized():
            value = state(board, document, plan)
            return (ready(value, plan) and _late_init_complete(board, late_state)
                    or startup_presented(value, plan) and not board.nand.state()['busy'])
        advance(board, instruction_limit, on_progress=progress, stop_when=initialized)
        observed = state(board, document, plan)
        if startup_presented(observed, plan):
            run['first_start_state'] = observed
            raise RuntimeError('Strict boot opened first-start setup; its saved or requested settings are incomplete')
        if not ready(observed, plan):
            raise RuntimeError('Strict boot did not complete REC initialization')
        if not _late_init_complete(board, late_state):
            raise RuntimeError('Strict boot reached REC before the mods finished their late init stage')
        if late_state is not None:
            run['late_init_state'] = dict(symbol=LATE_INIT_STATE, address=late_state, value=LATE_INIT_COMPLETE)
        # A loader image opens with the catalog's provisional panel. At REC the
        # running firmware's calibration exists, so replace it with the panel
        # the firmware loads.
        if image_build is not None:
            board.release_holds()
        run.update(boot_complete=True, boot_instructions=board.instructions,
                   boot_virtual_ticks=board.virtual_ticks)
        return board
    except Exception as error:
        # Observation must not replace the original boot failure or advance time.
        failure = dict(exception_type=type(error).__name__, message=str(error))
        for name, observe in (
                ('instructions', lambda: board.instructions),
                ('virtual_ticks', lambda: board.virtual_ticks),
                ('state', lambda: state(board, document, plan)),
                ('execution_boundary', lambda: board.execution_boundary()),
                ('failure', lambda: board.failure)):
            try:
                failure[name] = observe()
            except Exception as observation_error:
                failure.setdefault('observation_errors', {})[name] = (
                    type(observation_error).__name__ + ': ' + str(observation_error))
        run['boot_failure'] = failure
        raise
