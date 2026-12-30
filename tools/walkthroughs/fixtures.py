"""Declared preboot SD files, shared across a guide's prerequisite chain."""
from tools.walkthroughs.card_json import card_json
from hashlib import sha256
from functools import lru_cache
import json
import re
import socket
import struct
from pathlib import Path, PurePosixPath

from .modes import QUICK, checked as checked_mode


RECIPE_SCHEMA = (Path(__file__).resolve().parents[2]
                 / 'decomp/mods/lib/settings/generated/recipe-file.schema.json')
# Real version 1 files, which the camera converts as it reads them.
VERSION_1_RECIPES = Path(__file__).resolve().parents[2] / 'decomp/mods/recipes/tests/upgrade/version1'


@lru_cache(maxsize=1)
def recipe_validator():
    from jsonschema import Draft202012Validator
    return Draft202012Validator(json.loads(RECIPE_SCHEMA.read_text()))


@lru_cache(maxsize=1)
def version_1_recipes():
    return frozenset(path.read_bytes() for path in VERSION_1_RECIPES.glob('*.JSN'))


@lru_cache(maxsize=None)
def check_recipe(name, data):
    """Refuse a recipe file that is neither current nor one of the kept version 1 files.

    A guide that wrote old names by mistake would otherwise test the conversion instead of its own subject."""
    if data in version_1_recipes():
        return
    error = next(recipe_validator().iter_errors(json.loads(data)), None)
    if error is not None:
        raise ValueError(f'{name} is not a recipe file (recipe-file.schema.json): {error.json_path}: {error.message}')


class UnreadableRecipe(bytes):
    """A recipe file the guide needs damaged, or of a version this Fujimod cannot read."""


def check_unreadable(name, data):
    """Refuse a good recipe file declared unreadable: the guide would show an ordinary load."""
    try:
        check_recipe(name, bytes(data))
    except ValueError:  # Not JSON, or JSON the schema refuses.
        return
    raise ValueError(f'{name} is declared unreadable, but it is a good recipe file')


def checked_files(files):
    result = {}
    for name, data in files.items():
        if not isinstance(name, str):
            raise ValueError('Card fixture requires a relative FAT path')
        path = PurePosixPath(name)
        if (path.is_absolute() or '..' in path.parts
                or '\\' in name or str(path) != name or not path.parts):
            raise ValueError('Card fixture requires a relative FAT path')
        name = name.upper()
        if name in ('FFSYS.BIN', 'FFBOOT.BIN') or name in result or type(data) not in (bytes, UnreadableRecipe):
            raise ValueError('Invalid or duplicate walkthrough card fixture: '+name)
        if name.endswith('.JSN') and name.startswith(('FUJIMOD/RECIPES/', 'FUJIMOD/CSETTING/')):
            (check_unreadable if type(data) is UnreadableRecipe else check_recipe)(name, data)
        elif type(data) is UnreadableRecipe:
            raise ValueError(name+' is declared an unreadable recipe file, but it is no recipe file')
        result[name] = data
    return result


def card_files(files, *, camera_observes=False):
    """Declare preboot SD card files the emulator seeds.

    `camera_observes` declares them the emulator's setup of a precondition the guide observes on a
    physical camera's own SD card: a physical run does not seed them (`merged_files(seeded=False)`), and the
    guide reads what the camera holds instead. Without it a physical run refuses the guide."""
    files = checked_files(files)
    def decorate(function):
        function.walkthrough_card_files = files
        function.walkthrough_card_files_observed = camera_observes
        return function
    return decorate


def earlier_photo(size=(640, 480)):
    """A small JPEG for a guide that needs photos on its SD card, not how they were taken."""
    from io import BytesIO
    from PIL import Image
    exif = Image.Exif()
    exif[0x10f] = 'FUJIFILM'
    exif.get_ifd(0x8769).update({0x9000: b'0230', 0x9003: '2026:12:21 12:00:00',
                                 0xa002: size[0], 0xa003: size[1]})
    data = BytesIO()
    Image.new('RGB', size, (90, 120, 150)).save(data, 'JPEG', exif=exif)
    return data.getvalue()


def replacement_card(camera, files=()):
    """A second FujiMod SD card of the inserted card's size, for a power-cycle swap.

    The camera boots FujiMod from its SD card, so the replacement carries the
    build's release boot files as well as `files`; without them the camera
    cannot start FujiMod and stays off."""
    from emulator.viewer.x70_110.capture import SD_MAX_DIRTY_SECTORS
    from fujimod.emulator.media import format_card
    from tools.emulator.prepare.camera_run import recipe_for
    from tools.emulator.prepare.card import CardFiles
    from tools.walkthroughs import boot_ninja
    target = camera.inventory.manifest['target']
    boot_files = boot_ninja.card_files(boot_ninja.CardRequest(target, str(camera.inventory.build)))
    options = dict(recipe_for(target)['virtual_card'])
    assert options.pop('filesystem') == 'fat32'
    options.update(sectors=CardFiles.for_board(camera.board).state()['capacity_bytes'] // 512,
                   max_dirty_sectors=SD_MAX_DIRTY_SECTORS)
    return format_card({**boot_files, **dict(files)}.items(), **options)

def settings_loaded(camera, *names):
    """Wait until each named x70_settings_file has read and applied the card.

    lib/settings reads SETTINGS.JSN from its timer once the late init stage
    has started it and REC is idle, so a boot fixture can apply after REC.
    """
    for name in names:
        def loaded(name=name):
            # x70_settings.h: eight pointer/size words precede x70_settings_io
            # (state, loads, errors, found and applied at words 0, 5, 7, 9
            # and 10). A watched store can stop between the load's field
            # writes; the tick publishes the document state (READY 2 or
            # WRITING 3) to its owners only after the load has applied.
            io = struct.unpack('<16i', camera.board.read_memory(camera.symbols[name] + 32, 64, 0))
            if not io[5] or io[0] not in (2, 3):
                return False
            assert io[9] == 1 and io[10] == 1 and io[7] == 0, (name, io)
            return True
        camera.wait_until(loaded, 'loaded card settings: ' + name)


SETTINGS = 'FUJIMOD/SETTINGS.JSN'


def merge_settings(base, override):
    """Merge prerequisite settings objects; differing values are refused."""
    result = dict(base)
    for key, value in override.items():
        if isinstance(value, dict) and isinstance(result.get(key), dict):
            result[key] = merge_settings(result[key], value)
        elif key in result and result[key] != value:
            raise ValueError('Conflicting prerequisite card fixture: '+SETTINGS+' '+key)
        else:
            result[key] = value
    return result


def merged_files(functions, *, mode='integration', seeded=True):
    """The SD card files of a prerequisite chain. `seeded=False` (a physical camera's own SD card) leaves out
    the files of guides that observe their precondition on the camera (`card_files(camera_observes=True)`)."""
    mode = checked_mode(mode)
    result, settings = {}, None
    for function in functions:
        if not seeded and getattr(function, 'walkthrough_card_files_observed', False):
            continue
        for name, data in checked_files(getattr(function, 'walkthrough_card_files', {})).items():
            if name == SETTINGS:
                value = card_json(data)
                if not isinstance(value, dict):
                    raise ValueError(SETTINGS+' fixture must be a JSON object')
                settings = value if settings is None else merge_settings(settings, value)
                continue
            if name in result and result[name] != data:
                raise ValueError('Conflicting prerequisite card fixture: '+name)
            result[name] = data
    if mode == QUICK and (settings is None or 'animations' not in settings):
        settings = merge_settings(settings or {}, {'animations': {'enabled': False}})
    if settings is not None:
        # Prerequisite chains merge their settings fixtures; recordings
        # otherwise start from the mods' own defaults, with no settings file.
        result[SETTINGS] = json.dumps(settings, separators=(',', ':'), sort_keys=True).encode('ascii')
    return result


def file_identity(files):
    return {name:dict(size=len(data), sha256=sha256(data).hexdigest()) for name, data in sorted(files.items())}


STABLE_ID = re.compile(r'[a-z0-9]+(?:-[a-z0-9]+)*')


def board_profile(configuration_id, overlays=(), *, private_overlays=()):
    """Select one run configuration and its overlays before either CPU starts."""
    if type(configuration_id) is not str or not STABLE_ID.fullmatch(configuration_id):
        raise ValueError('Walkthrough board profile must name a run configuration ID')
    for values in (overlays, private_overlays):
        if (not isinstance(values, (list, tuple))
                or any(type(item) is not str or not STABLE_ID.fullmatch(item) for item in values)):
            raise ValueError('Walkthrough board profile overlays must be unique overlay IDs')
    if len(set((*overlays, *private_overlays))) != len(overlays) + len(private_overlays):
        raise ValueError('Walkthrough board profile overlays must be unique overlay IDs')
    selection = dict(configuration_id=configuration_id, overlays=list(overlays))
    if private_overlays:
        selection['private_overlays'] = list(private_overlays)
    def decorate(function):
        function.walkthrough_board_profile = selection
        return function
    return decorate


def usb_transport(function):
    """Select the firmware body's checked USB transport recipe before boot."""
    function.walkthrough_board_profile = {'transport': 'usb'}
    return function


def merged_profile(functions):
    """Return the one selected run configuration, or None; conflicts are refused."""
    profiles = {json.dumps(getattr(function, 'walkthrough_board_profile', None), sort_keys=True)
                for function in functions} - {'null'}
    if len(profiles) > 1:
        raise ValueError('Conflicting prerequisite board profiles')
    return card_json(next(iter(profiles))) if profiles else None


def access_point(mapping):
    """Declare the one virtual MT5931 access point the camera can see."""
    if not isinstance(mapping, dict) or not mapping or any(type(key) is not str for key in mapping):
        raise ValueError('Walkthrough access point must be a non-empty mapping')
    try:
        value = card_json(json.dumps(mapping))
    except (TypeError, ValueError):
        raise ValueError('Walkthrough access point must be JSON-serializable') from None
    def decorate(function):
        function.walkthrough_access_point = value
        return function
    return decorate


def phone(mapping):
    """Declare the virtual phone that joins the access point the camera serves."""
    if not isinstance(mapping, dict) or not mapping or any(type(key) is not str for key in mapping):
        raise ValueError('Walkthrough phone must be a non-empty mapping')
    try:
        value = card_json(json.dumps(mapping))
    except (TypeError, ValueError):
        raise ValueError('Walkthrough phone must be JSON-serializable') from None
    def decorate(function):
        function.walkthrough_phone = value
        return function
    return decorate


def merged_phone(functions):
    """Return the one declared phone, or None; conflicts are refused."""
    phones = {json.dumps(getattr(function, 'walkthrough_phone', None), sort_keys=True)
              for function in functions} - {'null'}
    if len(phones) > 1:
        raise ValueError('Conflicting prerequisite phones')
    return card_json(next(iter(phones))) if phones else None


def placed_phone(phone):
    """The phone with a free port of this computer for each bridge that declares port 0.

    A fixed port may still belong to another camera, and the phone's client would then reach that one."""
    bridges = []
    for bridge in phone.get('bridge', ()):
        if bridge['host_port'] == 0:
            with socket.create_server(('127.0.0.1', 0)) as probe:
                bridge = dict(bridge, host_port=probe.getsockname()[1])
        bridges.append(bridge)
    return dict(phone, bridge=bridges) if bridges else phone


def merged_access_point(functions):
    """Return the one declared access point, or None; conflicts are refused."""
    points = {json.dumps(getattr(function, 'walkthrough_access_point', None), sort_keys=True)
              for function in functions} - {'null'}
    if len(points) > 1:
        raise ValueError('Conflicting prerequisite access points')
    return card_json(next(iter(points))) if points else None


def cold_boot(function):
    """Boot the guide's own camera from power-on instead of restoring the
    shared boot snapshot, for guides whose evidence is the cold boot itself."""
    function.walkthrough_cold_boot = True
    return function


def merged_cold_boot(functions):
    """Whether any guide in a chain requires its own cold boot."""
    return any(getattr(function, 'walkthrough_cold_boot', False) for function in functions)


def ota_release(function=None):
    """Serve a generated FujiMod release over the walkthrough's access point."""
    def decorate(function):
        function.walkthrough_ota_release = True
        return function
    return decorate if function is None else decorate(function)


def merged_ota_release(functions):
    """Whether a guide chain requires the generated OTA release fixture."""
    enabled = any(getattr(function, 'walkthrough_ota_release', False) for function in functions)
    if enabled:
        profile = merged_profile(functions)
        overlays = profile.get('overlays', ()) if isinstance(profile, dict) else ()
        if 'x70-110-browser-camera' not in overlays:
            raise ValueError('OTA release fixture requires the x70-110-browser-camera board overlay')
    return enabled


def settings_capture(directory):
    """Boot with the camera settings saved in a normal-REC DRAM capture.

    The directory is repository-relative. The camera reads only that capture's
    hash-checked main-record window, and the boot declares what it derived.
    """
    if type(directory) is not str or not directory or directory.startswith('/'):
        raise ValueError('Settings capture must be a repository-relative directory')
    def decorate(function):
        function.walkthrough_settings_capture = directory
        return function
    return decorate


def merged_settings_capture(functions):
    """Return the one saved-settings capture a guide chain boots with, or None."""
    captures = {getattr(function, 'walkthrough_settings_capture', None) for function in functions} - {None}
    if len(captures) > 1:
        raise ValueError('Conflicting prerequisite settings captures')
    return next(iter(captures), None)


def camera_settings(**settings):
    """Boot with these camera settings stored, without menu input.

    Names and values come from the firmware catalog's settings layout
    (fujimod/catalog/firmware/<body>/<version>/settings.generated.json), so
    iso='16' is the layout's ISO value 800 and dynamic_range='dr100' its
    DR100. The stock settings bank carries them from the first instruction,
    which keeps a guide out of the menus that would otherwise set them.
    """
    if not settings:
        raise ValueError('Camera settings fixture needs at least one setting')
    for name, value in settings.items():
        if not isinstance(name, str) or type(value) is not str:
            raise ValueError('Camera settings are named string values: '+repr(name))
    def decorate(function):
        function.walkthrough_camera_settings = dict(settings)
        return function
    return decorate


FACE_RESULT_PROFILES = ('empty', 'box64x20', 'box172x120')


def face_results(profile):
    """Boot with the face detector returning this declared result profile.

    'box172x120' is one face in the detector's working image; the stock face
    pipeline still runs on it. No classifier looks at the scene's pixels."""
    if profile not in FACE_RESULT_PROFILES:
        raise ValueError('Unknown face result profile: ' + repr(profile))
    def decorate(function):
        function.walkthrough_face_results = profile
        return function
    return decorate


def merged_face_results(functions):
    """Return the one face result profile a guide chain boots with, or None."""
    profiles = {getattr(function, 'walkthrough_face_results', None) for function in functions} - {None}
    if len(profiles) > 1:
        raise ValueError('Conflicting prerequisite face result profiles')
    return next(iter(profiles), None)


def sd_card_transfer(ticks):
    """Boot with the SD host charging this many guest ticks per data transfer.

    The stock FAT and SD code still runs; only the modeled card's speed
    changes. A slow card lets a burst's pending writes back up as they do
    on a camera."""
    if type(ticks) is not int or ticks < 1:
        raise ValueError('SD card transfer ticks must be a positive integer')
    def decorate(function):
        function.walkthrough_sd_card_transfer = ticks
        return function
    return decorate


def merged_sd_card_transfer(functions):
    """Return the one SD card transfer timing a guide chain boots with, or None."""
    ticks = {getattr(function, 'walkthrough_sd_card_transfer', None) for function in functions} - {None}
    if len(ticks) > 1:
        raise ValueError('Conflicting prerequisite SD card transfer timings')
    return next(iter(ticks), None)


def data_cache_timing(function):
    """Boot with each processor's L1 data-cache fills charged to virtual time.

    The catalog's fill and write-back cycles apply; a body whose catalog
    declares none refuses. Every RAM access takes the slow path."""
    function.walkthrough_data_cache_timing = True
    return function


def merged_data_cache_timing(functions):
    """Whether any guide of a chain boots with data-cache timing."""
    return any(getattr(function, 'walkthrough_data_cache_timing', False) for function in functions)


def merged_camera_settings(functions):
    """The camera settings every guide of a chain declares, merged in order."""
    merged = {}
    for function in functions:
        merged.update(getattr(function, 'walkthrough_camera_settings', None) or {})
    return merged


def stock_lens(function):
    """Declare that the guide needs the body's fitted stock lens mounted before boot.

    This is a preboot declaration, not a board profile other bodies must model: the stock
    runner includes it in the checkpoint identity and translates it into the body's own
    lens-link board profile only for adapters that declare one, so a body whose board
    already mounts its lens (or has none to mount) runs the guide unchanged."""
    function.walkthrough_stock_lens = True
    return function


def mounted_lens(part):
    """Boot with this catalog X-mount lens part on the body instead of its fitted lens.

    For a guide whose stock behavior depends on the lens, such as a function
    stock offers only for a lens without an aperture ring. A body whose mod
    image boots mount no lens refuses it."""
    if not isinstance(part, str) or not part:
        raise ValueError('A mounted lens is a catalog lens part id')
    def decorate(function):
        function.walkthrough_lens = part
        return function
    return decorate


def merged_lens(functions):
    """The lens part a chain of guides declares, or None for the body's fitted lens."""
    declared = {getattr(function, 'walkthrough_lens', None) for function in functions} - {None}
    if len(declared) > 1:
        raise ValueError('Guides of one chain declare different lenses: ' + ', '.join(sorted(declared)))
    return next(iter(declared), None)


def merged_stock_lens(functions):
    """Whether any guide of a chain declares the fitted stock lens before boot."""
    return any(getattr(function, 'walkthrough_stock_lens', False) for function in functions)


def stock_movie(function):
    """Declare that the guide records a movie through the body's native movie inputs.

    Like `stock_lens`, a preboot declaration: the stock runner includes it in the checkpoint
    identity and translates it into the body's movie-recording board profile only for
    adapters that declare `MOVIE_RECORDING_PROFILE`; other bodies' boards are built unchanged."""
    function.walkthrough_stock_movie = True
    return function


def merged_stock_movie(functions):
    """Whether any guide of a chain declares the movie recording inputs before boot."""
    return any(getattr(function, 'walkthrough_stock_movie', False) for function in functions)


def boot_options(functions, *, mode='integration', seeded=True):
    """The camera options a chain of guides boots with.

    Every option a guide can ask of its boot is set here and nowhere else:
    `boot_identity` is computed from this result, so guides share a booted
    camera only when all of them agree."""
    options = dict(card_files=merged_files(functions, mode=mode, seeded=seeded))
    if profile := merged_profile(functions):
        options['board_profile'] = profile
    if capture := merged_settings_capture(functions):
        options['settings_capture'] = capture
    if declared := merged_camera_settings(functions):
        options['camera_settings'] = declared
    if faces := merged_face_results(functions):
        options['face_result_profile'] = faces
    if ticks := merged_sd_card_transfer(functions):
        options['sd_card'] = dict(transfer_ticks=ticks)
    if merged_data_cache_timing(functions):
        options['data_cache_timing'] = True
    if lens := merged_lens(functions):
        options['lens'] = lens
    if access_point := merged_access_point(functions):
        options['access_point'] = access_point
    if phone := merged_phone(functions):
        options['phone'] = phone
    if merged_ota_release(functions):
        options['ota_release'] = True
    if merged_cold_boot(functions):
        options['shared_boot'] = False
    return options


def boot_identity(functions, *, mode='integration'):
    """A hashable identity of the boot a chain of guides asks for.

    Two chains with the same identity may resume one booted camera. It holds
    every boot option, with SD card files by size and hash, and the stock lens
    and stock movie declarations, which are part of the booted board like the
    stock runner's key."""
    options = boot_options(functions, mode=mode)
    options['card_files'] = file_identity(options['card_files'])
    return json.dumps(dict(options=options, stock_lens=merged_stock_lens(functions),
                           stock_movie=merged_stock_movie(functions)), sort_keys=True)


STILL_CAPTURE_INPUTS = {'inputs': 'still-capture'}


def still_capture_inputs(function):
    """Select the body's declared still sensor input before boot."""
    function.walkthrough_board_profile = dict(STILL_CAPTURE_INPUTS)
    return function


def still_path_inputs(function):
    """Select the still-capture inputs only where the body photographs on no other board
    (`tools.walkthroughs.target.still_path_profile`), for a guide whose photograph needs no declared
    sensor input elsewhere. `function.walkthrough_still_path` says whether it did."""
    from tools.walkthroughs.target import still_path_profile
    profile = still_path_profile()
    function.walkthrough_still_path = profile is not None
    if profile is not None:
        function.walkthrough_board_profile = profile
    return function


def ordinary_still_inputs(function):
    """Select ordinary still sensor input without external face results."""
    function.walkthrough_board_profile = {'inputs': 'ordinary-still'}
    return function


def movie_recording_inputs(function):
    """Select the body's declared movie recording inputs (sensor, microphone, encoder) before boot."""
    function.walkthrough_board_profile = {'inputs': 'movie-recording'}
    return function


def hdmi_inputs(function):
    """Select the body's declared HDMI sink and cable input before boot."""
    function.walkthrough_board_profile = {'inputs': 'hdmi'}
    return function
