"""X70 1.10 walkthrough adapter. RuntimeBoard only; never accesses USB.

Runtime installation is an explicit fixture (early inits only). Image builds
boot their actual SD image, including late init. Coverage probes are passive
CPU debugging, separate from devices, and armed only during recorded inputs.
Every input goes through the FujiMod remote (BoardRemote) attached to the
board; touch will arrive there as another control (``set_input``).
"""
from contextlib import contextmanager
from functools import wraps
from pathlib import Path
import json
import struct

from fujimod.emulator import registers
from fujimod import perf
from emulator.viewer.tab_rail import TabRailCamera
from emulator.viewer.compiled_menu_evidence import CompiledMenuEvidence
from emulator.viewer.fixed_lens import FixedLens
from emulator.viewer.native_movie import NativeMovieWorkflow
from emulator.testbed.guest_calls import run_early_inits
from .capture import SD_MAX_DIRTY_SECTORS
from .focalized_ui_menu import Q_PAGE_ASSIGNMENT, Q_PAGE_CHOICES
from tools.focalized_ui.fn_picker import FOCAL_STOCK_FN_PICKER, picker as focal_shown_picker, stock_view
from .playback import PLAYBACK_CLEAN_PAGES, PLAYBACK_LCD_PAGES
from emulator.viewer.probe_table import ProbeTable
from .power import supply_released

TICKS_PER_SECOND = 12_000_000
CAPTURE_TIMEOUT_TICKS = 30 * TICKS_PER_SECOND
MEMORY_OBSERVATION_TICKS = TICKS_PER_SECOND // 1000
# Stock Q scene: row 0x1b46240, renderer 0x19ebca0 (LIVE-HOSTS.md).
Q_LCD_PAGE = 0x17f
# Stock UILIB_SUB_SCR_MOVIEREC, MOVIEREC_EVF_H and MOVIEREC_STILL.
MOVIE_RECORDING_PAGES = (0xb8, 0xb9, 0xba)
# The observed startup exposure changes on every frame until it converges.
EXPOSURE_STABLE_FRAMES = 2
EXPOSURE_SETTLE_SECONDS = 6
EXPOSURE_SAMPLE_TICKS = 100_000
# How long the owner holds the SD-boot buttons at power-on.
SD_CARD_BOOT_BUTTON_SECONDS = 0.3


def menu_observation(symbols, display, action_choice_owners=None):
    """Focalized UI's published menu observation for a built image.

    Release and debug images publish it; None when the image has no GL
    display. A build that lacks a required symbol fails here, naming it,
    instead of later on a read.
    """
    if display is None:
        return None
    from .focalized_ui_menu import FocalizedUIMenu
    return FocalizedUIMenu(symbols, action_choice_owners)


def _spanned(kind):
    """Record one phase span around a normal method or function."""
    def decorate(function):
        @wraps(function)
        def measured(*args, **kwargs):
            board = getattr(args[0], 'board', None) if args else None
            with perf.span(kind, board=board):
                return function(*args, **kwargs)
        return measured
    return decorate


def checked_access_point(mode, board_profile, access_point, phone=None):
    """Refuse an access point that no image-mode Wi-Fi overlay can reach.

    A phone joins the camera's own network on the same board, so it selects that overlay itself."""
    if access_point is None:
        if phone is not None:
            raise ValueError('A walkthrough phone needs a declared access point beside it')
        return None
    overlays = board_profile.get('overlays', ()) if isinstance(board_profile, dict) else ()
    if mode != 'image':
        raise ValueError('Walkthrough access points require an image-mode walkthrough')
    if phone is None and 'x70-110-browser-camera' not in overlays:
        raise ValueError('Walkthrough access point requires the x70-110-browser-camera board overlay')
    return access_point


def checked_ota_release(mode, board_profile, access_point, ota_release):
    """Refuse an OTA fixture that has no image-mode Wi-Fi network or brings its own."""
    if not ota_release:
        return False
    overlays = board_profile.get('overlays', ()) if isinstance(board_profile, dict) else ()
    if mode != 'image':
        raise ValueError('OTA release fixture requires an image-mode walkthrough')
    if 'x70-110-browser-camera' not in overlays:
        raise ValueError('OTA release fixture requires the x70-110-browser-camera board overlay')
    if access_point is not None:
        raise ValueError('OTA release fixture supplies its own access point; remove @access_point')
    return True


def merged_card_settings(files, added):
    """`files` with `added` over it; SETTINGS.JSN merges their settings, so
    a fixture's settings survive."""
    from tools.walkthroughs.fixtures import SETTINGS
    merged = {**files, **added}
    if SETTINGS in files and SETTINGS in added:
        settings = {**json.loads(files[SETTINGS]), **json.loads(added[SETTINGS])}
        merged[SETTINGS] = json.dumps(settings, separators=(',', ':'), sort_keys=True).encode('ascii')
    return merged


def still_face_results(board_profile, face_result_profile):
    """The face detector results a guide boots with.

    Still-capture inputs include the detector's answer, as the X-E2 and X-E2S
    still-capture overlays declare: no faces unless the guide declares a
    profile. Stock X70 starts face detection on bracket stills
    (record_current_start_face_detection, 0x01190118, operation 0xd7) and
    develops them only after the detector completes."""
    if board_profile == {'inputs': 'still-capture'} and face_result_profile is None:
        return 'empty'
    return face_result_profile


def timing_overlays(board_profile, *, firmware, root):
    """The run overlays of an image timing walkthrough: one display period
    overlay and at most one execution (instruction rate) overlay of `firmware`."""
    from tools.emulator.prepare.run_configuration import overlay
    message = ('Image timing walkthroughs require one X70 display timing overlay '
               'and at most one X70 execution overlay')
    if (set(board_profile) != {'configuration_id', 'overlays'}
            or board_profile['configuration_id'] != firmware
            or not 1 <= len(board_profile['overlays']) <= 2):
        raise ValueError(message)
    kinds = []
    for selected in board_profile['overlays']:
        timing = overlay(selected, root=root)
        if timing['configuration_id'] != firmware:
            raise ValueError(message)
        kinds.append(timing['change']['kind'])
    if kinds.count('display_timing') != 1 or set(kinds) - {'display_timing', 'execution'}:
        raise ValueError(message)
    return tuple(board_profile['overlays'])


def image_overlays(board_profile, *, root):
    """The timing overlays an image walkthrough boots with, none for the camera
    builder's own run; any other board profile is refused before the boot."""
    from . import builder
    browser = dict(configuration_id=builder.CONFIGURATION, overlays=[builder.BROWSER_OVERLAY])
    if board_profile in (None, {'inputs': 'still-capture'}, {'inputs': 'ordinary-still'},
                         {'inputs': 'movie-recording'}, {'inputs': 'hdmi'}, {'transport': 'usb'}, browser):
        return ()
    return timing_overlays(board_profile, firmware=builder.FIRMWARE, root=root)


class X70Camera(FixedLens, NativeMovieWorkflow, CompiledMenuEvidence, TabRailCamera):
    @property
    def function_button_selector(self):
        # The FUNCTION contact uses the native Fn6/Wi-Fi assignment slot.
        return 5

    def arm_menu_evidence(self):
        super().arm_menu_evidence()
        from .overlay_construction import OverlayConstruction
        self._overlay_construction = OverlayConstruction(self.board)
        self._overlay_construction.arm(self._probes)
        for core in (0, 1):
            self.board.native.instruction_points(core, sorted(self._probes))

    def _breakpoint(self, cpu, core, address):
        if construction := getattr(self, '_overlay_construction', None):
            construction.hit(address)
        if transfers := getattr(self, '_playback_transfers', None):
            transfers.hit(address)
        if observer := getattr(self, '_movie_playback', {}).get('observer'):
            observer.hit(address)
        super()._breakpoint(cpu, core, address)

    def _observe_playback_transfers(self):
        from emulator.viewer.playback_transfers import PlaybackTransfers
        from .playback import PROBES
        if not hasattr(self, '_playback_transfers'):
            self._playback_transfers = PlaybackTransfers(self.board, PROBES)
        self._playback_transfers.arm(self._probes)
        for core in (0, 1):
            self.board.native.instruction_points(core, sorted(self._probes))

    def _stop_playback_transfers(self):
        transfers = self.__dict__.pop('_playback_transfers', None)
        if transfers is not None:
            transfers.disarm(self._probes)
            for core in (0, 1):
                self.board.native.instruction_points(core, sorted(self._probes))

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, camera_settings=None, board_options=None, access_point=None,
                 phone=None, ota_release=False,
                 fail_on_frame_miss=True, shared_boot=True, sd_card=None, face_result_profile=None,
                 data_cache_timing=False, data_cache_checked=()):
        from emulator.browser_factory import make_board
        from tools.continue_rec_scanout import load_profile
        if sd_card is not None and not isinstance(sd_card, dict):
            raise TypeError('SD card options must be a mapping')
        sd_card = dict(sd_card or {})
        unknown = set(sd_card) - {'present', 'write_protected', 'transfer_ticks'}
        if unknown:
            raise ValueError('Unknown SD card option: ' + ', '.join(sorted(unknown)))
        for name in ('present', 'write_protected'):
            if name in sd_card and type(sd_card[name]) is not bool:
                raise TypeError('SD card ' + name + ' must be a bool')
        transfer_ticks = sd_card.get('transfer_ticks')
        if transfer_ticks is not None and (type(transfer_ticks) is not int or transfer_ticks < 1):
            raise ValueError('SD card transfer_ticks must be a positive integer')
        face_result_profile = still_face_results(board_profile, face_result_profile)
        if data_cache_checked and inventory.manifest['mode'] != 'image':
            raise ValueError('Checked data caches follow an image build\'s mods')
        if data_cache_timing and (inventory.manifest['mode'] != 'image' or access_point is not None):
            raise ValueError('Data-cache timing needs an image build without the Wi-Fi run')
        self._initialize(inventory, output, catalog, fail_on_frame_miss)
        # Settings a guide declares for the boot, before any menu input.
        declared_camera_settings = dict(camera_settings or {})
        manifest = inventory.manifest
        ota_release = checked_ota_release(manifest['mode'], board_profile, access_point, ota_release)
        access_point = checked_access_point(manifest['mode'], board_profile, access_point, phone)
        root = Path(__file__).resolve().parents[3]
        self.fixtures = []
        from tools.walkthroughs.fixtures import checked_files
        card_files = checked_files({} if card_files is None else card_files)
        if ota_release:
            if 'FUJIMOD/NETWORKS.JSN' in card_files:
                raise ValueError('OTA release fixture joins through the UI; remove the NETWORKS.JSN card fixture')
            ota_files, access_point = self._prepare_ota_release()
            card_files = checked_files(merged_card_settings(card_files, ota_files))
        if access_point is not None:
            self.fixtures.append(dict(description='Declared virtual MT5931 access point',
                ssid=access_point.get('ssid'), bssid=access_point.get('bssid'),
                channel=access_point.get('channel'), rcpi=access_point.get('rcpi'),
                limits='Declared 20-byte NIC capability reply; scan, link and network traffic execute in the MT5931 model'))
        if phone is not None:
            self.fixtures.append(dict(description='Declared virtual phone', address=phone.get('address'),
                limits='Joins the network the camera serves; radio frames, DHCP and TCP execute in the MT5931 model'))
        self.fixtures.append(dict(description='Declared preboot SD card files',
                                  files={name: dict(size=len(data)) for name, data in sorted(card_files.items())},
                                  limits='Initial media only; subsequent reads and writes execute stock FAT/SD code'))
        if sd_card:
            self.fixtures.append(dict(description='Declared SD card model',
                present=sd_card.get('present', True),
                write_protected=sd_card.get('write_protected', False),
                transfer_ticks=transfer_ticks,
                limits='Explicit modeled contacts and transfer ticks; stock FAT/SD code still executes'))
        if settings_capture is None:
            camera_settings = {'white_balance': 'auto', **declared_camera_settings}
        else:
            from emulator.owner_settings import owner_camera_settings
            camera_settings, unrepresented = owner_camera_settings(root / settings_capture)
            camera_settings.update(declared_camera_settings)
            self.fixtures.append(dict(description='Saved camera settings from a normal-REC DRAM capture',
                capture=str(settings_capture), settings=camera_settings,
                unrepresented={name: hex(value) for name, value in unrepresented.items()},
                limits='Only main-record settings the checked layout names are declared; unnamed stored bytes keep stock defaults'))
        if declared_camera_settings:
            self.fixtures.append(dict(description='Declared camera settings at boot',
                settings=declared_camera_settings,
                limits='Stock settings bank holds these values before the first instruction; no menu input sets them'))
        if manifest['mode'] == 'stock':
            from . import builder
            movie_recording = board_profile == {'inputs': 'movie-recording'}
            if board_profile not in (None, {'inputs': 'still-capture'}, {'inputs': 'ordinary-still'},
                                     {'inputs': 'movie-recording'}, {'transport': 'usb'}):
                raise ValueError('The camera builder opens the registered stock run; '
                                 'alternate walkthrough board profiles are unavailable')
            if settings_capture is not None or declared_camera_settings:
                raise ValueError('The camera builder boots the reference camera; per-guide '
                                 'camera settings are unavailable')
            if board_options:
                raise ValueError('The camera builder owns the run configuration; board options are unavailable')
            options = dict(configuration_id=builder.CONFIGURATION, overlays=[builder.BROWSER_OVERLAY],
                           video_encoder_backend='software')
            self.board = self._open_stock_board(card_files, movie_recording=movie_recording,
                card_present=sd_card.get('present', True),
                card_write_protected=sd_card.get('write_protected', False),
                transfer_ticks=transfer_ticks, face_result_profile=face_result_profile)
            options['quantum'] = self.board.quantum
            self._builder_boot = True
            virtual = builder.profile().resolved['configuration']['browser_camera']['virtual_card']
            self.fixtures.append(dict(
                description=('Stock boot with declared SD card files' if card_files
                             else 'Stock boot without an SD card'),
                sectors=virtual['sectors'] if card_files else None,
                limits='No mod image, hooks or runtime installation'))
            boot_budget = self.catalog.data['boot']['image']['budget']
        elif manifest['mode'] == 'image':
            from . import builder
            from tools.walkthroughs import boot_ninja
            overlays = image_overlays(board_profile, root=root)
            movie_recording = board_profile == {'inputs': 'movie-recording'}
            if access_point is not None and transfer_ticks is not None:
                raise ValueError('The Wi-Fi run uses the catalog SD card transfer timing')
            if access_point is not None and overlays:
                raise ValueError('The Wi-Fi run uses the catalog display timing')
            if settings_capture is not None or declared_camera_settings:
                raise ValueError('The camera builder boots the reference camera; per-guide '
                                 'camera settings are unavailable')
            if board_options:
                raise ValueError('The camera builder owns the run configuration; board options are unavailable')
            options = dict(configuration_id=builder.CONFIGURATION, overlays=[builder.BROWSER_OVERLAY],
                           video_encoder_backend='software')
            if overlays:
                options.update(board_profile)
                self.fixtures.append(dict(description='Declared emulator display and processor timing',
                    configuration=builder.FIRMWARE, overlays=list(overlays)))
            # SD boot v2 from FFBOOT: the release SD card, the boot ROM and the
            # boot controls; stages 2 and 3 apply the boot patch.
            release = boot_ninja.card_files(boot_ninja.CardRequest(manifest['target'], str(inventory.build)))
            def image_board(selected_options, *, run_to_rec=True):
                contacts = dict(card_present=sd_card.get('present', True),
                                card_write_protected=sd_card.get('write_protected', False))
                if access_point is not None and phone is None:
                    return builder.open_wifi_image(builder.card_files(release, card_files), access_point,
                                                   run_to_rec=run_to_rec, **contacts)
                return builder.open_camera('sd-card', release, card_files,
                    run_to_rec=run_to_rec, transfer_ticks=transfer_ticks, face_result_profile=face_result_profile,
                    movie_recording=movie_recording, overlays=overlays,
                    data_cache_timing=data_cache_timing, data_cache_checked=tuple(data_cache_checked),
                    access_point=access_point, phone=phone, **contacts)
            self._image_board = image_board
            self.board = image_board(options)
            ranges = [[hex(begin), hex(end)] for begin, end in data_cache_checked]
            if data_cache_checked and access_point is not None:
                self.fixtures.append(dict(description='Data caches unchecked', ranges=ranges,
                    limits='The Wi-Fi run opens through Board.from_inputs, which takes no checked ranges'))
            elif data_cache_checked:
                self.fixtures.append(dict(description='Checked data caches over the mods\' cached storage',
                    ranges=ranges, limits='Each core\'s L1 follows these physical ranges; an access that meets '
                    'another core\'s dirty or stale line there stops the run (decomp/mods/CROSS_CORE.md)'))
            if movie_recording:
                from emulator.viewer.camera_builder import MOVIE_RECORDING_INPUTS
                self.fixtures.append(dict(description='Declared movie recording inputs',
                    **MOVIE_RECORDING_INPUTS,
                    limits='Silent PCM input and explicit processing delays; stock audio '
                           'configuration, DMA and sensor mode still execute'))
            options['quantum'] = self.board.quantum
            self._builder_boot = True
            self.fixtures.append(dict(description='Declared SD write overlay budget',
                sectors=SD_MAX_DIRTY_SECTORS, sector_bytes=512,
                limits='Host sparse-media resource budget; stock FAT, SD transfers and drained-media checks still execute'))
            self.fixtures.append(dict(description='SD boot v2 from FFBOOT',
                files=sorted(release), button_release_seconds=SD_CARD_BOOT_BUTTON_SECONDS,
                limits='The camera builder holds the catalog SD-boot controls from power-on; '
                       'boot ROM, FFBOOT, stages 2 and 3 and stock NAND loading execute'))
            boot_budget = self.catalog.data['boot']['image']['budget']
        elif manifest['mode'] == 'runtime':
            if board_profile is not None:
                raise ValueError('Alternate board profiles require an image-mode walkthrough')
            if card_files:
                raise ValueError('Preboot card files require an image-mode walkthrough')
            if settings_capture is not None:
                raise ValueError('Saved camera settings require a stock or image-mode walkthrough')
            if board_options:
                raise ValueError('Board options require a stock or image-mode walkthrough')
            if sd_card:
                raise ValueError('SD card options require a stock or image-mode walkthrough')
            options = load_profile(root/self.catalog.data['boot']['runtime']['options'], make_board, firmware_profile=self.catalog.profile)
            options.update(quantum=1000, video_encoder_backend='software')
            self.board = make_board(**options)
            boot_budget = self.catalog.data['boot']['runtime']['budget']
        else:
            raise ValueError('Walkthroughs require image or runtime builds')
        if board_profile == {'transport': 'usb'}:
            from tools.emulator.prepare.board_inputs import PowerInputs
            power = next((d for d in self.board.devices if isinstance(d, PowerInputs)), None)
            if power is not None:
                power.usb_connected = False
            self.board.native.input_level('usb_cable', False)
        # Waits stop at the end of the translated block after a watched store,
        # not after the store itself; runs stay deterministic and much faster.
        self.board.set_execution_policy('interactive')
        self.fixtures.append(dict(description='Execution policy', policy='interactive',
            limits='Watched-store waits stop at the end of the translated block'))
        # Every keyframe must include the same physical panel and input driver,
        # including the shared base captured before the first remote input.
        from tools.raw_exposure.remote import connect_controls
        connect_controls(self.board)
        self.fixtures.append(dict(description='H.264 encoder backend', backend='software'))
        if options.get('audio_input_profile') == 'declared-silent-stereo-pcm48000':
            self.fixtures.append(dict(description='Declared external audio input',
                sample_rate=48000, channels=2, sample_bits=16, constant_sample=0,
                limits='Silent PCM input; stock audio configuration and DMA still execute'))
        if board_profile is None and options.get('audio_input_profile') == 'declared-silent-stereo-pcm48000':
            self.fixtures.append(dict(description='Declared movie processing latencies',
                ticks={name: options[name] for name in (
                    'image_work_data_ticks', 'movrsz_ticks', 'raw_readback_ticks')},
                sensor_frame_clock=options['sensor_frame_clock'],
                limits='Explicit processing delays; stock sensor mode selects the frame clock'))
        self._session_options = options
        self.session = self._menu_session(self.board, options)
        perf.attach_board(self.board)
        self.fixtures.append(dict(description='External shutter GPIO falling-edge IRQ law',
            pins=[dict(port=0, pin=2, core=0, source=10),
                  dict(port=0, pin=3, core=0, source=11)],
            limits='Declared GPIO/interrupt law; physical electrical mapping and timing unmeasured'))
        self._initialize_recording()
        print('Booting fresh RuntimeBoard walkthrough session', flush=True)
        self._start_boot_heap_observation()
        # open_camera already returned at REC; a graph-board boot still runs
        # the walkthrough's own bounded boot here.
        if not getattr(self, '_builder_boot', False):
            self._boot(boot_budget)
        # Stock feature guides qualify their own scanner/scene outcomes. They
        # do not need the mod guides' fixed auto-exposure comparison baseline.
        if manifest['mode'] != 'stock':
            self._settle_exposure()
        if manifest['mode'] == 'runtime':
            self._install_runtime()
        if observer := getattr(self, '_session_allocations', None):
            self._restored_session_heap = self._session_heap_state()
            observer.close()
            self.board.instruction_observer = None

    def _open_stock_board(self, card_files, **options):
        from . import builder
        return builder.open_camera('stock', {}, card_files, **options)

    def _initialize(self, inventory, output, catalog, fail_on_frame_miss):
        self.catalog = catalog
        self.inventory = inventory
        # Passive stock views must not depend on which imports a mod uses.
        self.symbols = {**catalog.stock_symbols(), **inventory.symbols}
        self.fail_on_frame_miss = fail_on_frame_miss
        from .focalized_ui_display import FocalizedUIDisplay
        self.focalized_ui_display = FocalizedUIDisplay.from_build(inventory.build, inventory.manifest)
        self.focalized_ui_menu = menu_observation(
            self.symbols, self.focalized_ui_display, inventory.action_choice_owners)
        self.output = Path(output)

    def _initialize_recording(self):
        from emulator.boards.profile import construction_state
        self.options = construction_state(self.board._factory_options)
        self.guide = None
        self.input_index = None
        self._input_scope = False
        self._candidates = set()
        self._fn_candidates = set()
        self._originals = None
        self._closed = False
        self._scene_started = False
        self._scene_requested = False
        self._scene_input = None
        self._starting = {}
        self._prepared = False
        self._base = None
        self._remote_camera = None

    @classmethod
    def from_booted_board(cls, inventory, output, board):
        """Use an existing release boot and its settings, SD card, and flash."""
        catalog = inventory.camera_catalog
        if inventory.manifest['mode'] != 'image' or board.firmware_id != catalog.firmware_id:
            raise ValueError('Expected the booted walkthrough release image')
        camera = cls.__new__(cls)
        camera._initialize(inventory, output, catalog, fail_on_frame_miss=True)
        camera.board = board
        camera.fixtures = [dict(description='Existing SD boot v2 release board at REC')]
        camera._session_options = dict(board._factory_options, quantum=board.quantum)
        camera.session = camera._menu_session(board, camera._session_options)
        camera._initialize_recording()
        # The caller booted and qualified REC. Keep that scene, stock settings,
        # media, and execution history through the guide.
        camera._prepared = True
        return camera

    BOOT_STATE = ('_restored_session_heap', '_scene_requested', '_scene_started', '_scene_input',
                  '_input_display_frame', '_starting', 'fixtures')

    def boot_state(self):
        """The plain-data fields a cold boot leaves, beside the board's archive."""
        from copy import deepcopy
        from tools.walkthroughs.execution import checked
        return dict({name: deepcopy(getattr(self, name, None)) for name in self.BOOT_STATE},
                    failure=deepcopy(self.board.failure), execution=checked(self.execution_provenance()))

    def _prepare_ota_release(self):
        """Build the release fixtures and start the camera's HTTPS server.

        Both releases carry the image's own extension pack, which is linked
        against this image's resident code. The image boots from its own SD
        card; the fixture adds only the settings that name the release host,
        so the guide runs the image's installed mods."""
        from tools import ota_server, sd_boot_v2_release
        from tools.release import version
        mods = {mod['name'] for mod in self.inventory.manifest.get('mods') or []}
        if sd_boot_v2_release.CONFIRMING_MOD not in mods:
            raise ValueError(f'OTA release fixture requires {sd_boot_v2_release.CONFIRMING_MOD} '
                             'in the image: it publishes the release\'s extension pack')
        extensions = Path(self.inventory.build) / 'extensions.bin'
        if not extensions.is_file():
            raise ValueError(f'{extensions}: OTA release fixture requires the image\'s extension pack')
        first_version = version.current()
        directory = self.output / 'ota-release'
        tools = ota_server.walkthrough_tools(extensions.parent.parent / ota_server.WALKTHROUGH_TOOLS)
        generated = ota_server.build_releases(directory, first_version=first_version,
            release_version=version.next_release(first_version), extensions=extensions, **tools)
        server = ota_server.ReleaseServer(generated.release, generated.inputs.root,
            generated.inputs.server_chain, generated.inputs.server_key)
        self._ota_release_server = server
        self._ota_release = generated
        point = ota_server.access_point(server.port, ssid=ota_server.SSID,
            passphrase=ota_server.WALKTHROUGH_PASSPHRASE)
        from tools.walkthroughs.fixtures import SETTINGS
        card = {SETTINGS: ota_server.updates_settings()}
        card.update(self._trust_test_root(generated.inputs.bundle))
        self.fixtures.append(dict(description='Generated FujiMod OTA release',
            first_version=generated.first_version, release_version=generated.release_version,
            card_files=sorted(card), host=ota_server.HOST_ADDRESS,
            port=server.port,
            limits='Generated release tree and TLS root; the camera joins through CONNECT WI-FI'))
        return card, point

    def _trust_test_root(self, bundle):
        """The image's own system manifests, pinning the test server's root as
        the trust bundle, and that bundle's store file."""
        from hashlib import sha256
        from tools import sd_boot_v2_release
        from tools.walkthroughs import boot_ninja
        TRUST_BUNDLE = '/etc/ssl/cert.pem'  # FM_TLS_ROOTS_PATH
        data = Path(bundle).read_bytes()
        digest = sha256(data).hexdigest()
        files = {f'FUJIMOD/SYSTEM/STORE/{sd_boot_v2_release.store_name(digest)}': data}
        release = boot_ninja.card_files(boot_ninja.CardRequest(
            self.inventory.manifest['target'], str(self.inventory.build)))
        for name, raw in release.items():
            if not (name.startswith('FUJIMOD/SYSTEM/') and name.endswith('.JSN')):
                continue
            manifest = json.loads(raw)
            if TRUST_BUNDLE in manifest.get('fs', {}):
                manifest['fs'][TRUST_BUNDLE] = digest
                files[name] = json.dumps(manifest, indent=2).encode()
        if len(files) < 2:
            raise ValueError('The image\'s SD card pins no trust bundle')
        return files

    def _start_boot_heap_observation(self):
        if 'Focalized_sessionGo' not in self.symbols:
            return
        self._probes = ProbeTable()
        self._observation_probes = ProbeTable()
        self._input_scope = False
        self.input_index = None
        self.board.instruction_observer = self._breakpoint
        self._attach_session_heap()

    def _menu_session(self, board, options):
        from .render import osd_memory, read_render_state, memory_state
        from .session import X70MenuSession
        from emulator.viewer.frame_memory import MemoryFrames
        if 'Focalized_frameTelemetry' in self.symbols:
            from tools.focalized_ui.frame_monitor import observe_frames
            observe_frames(board, self.symbols, fail_on_miss=self.fail_on_frame_miss)
        self._frame_readiness = {}
        # A new board has its own display timeline. Resume restores the saved
        # threshold after creating its session; a cold boot starts at zero.
        self._input_display_frame = 0
        self.__dict__.pop('_qualified_capture', None)
        self.__dict__.pop('_overlay_construction', None)
        self.__dict__.pop('_terminal_power_off', None)
        self.osd_memory = osd_memory(board)
        self.render_probe = lambda: read_render_state(board)
        self.render_wait_probe = lambda: read_render_state(board,watch_ui=False)
        return X70MenuSession(board, None, options=options,
            frame_source=MemoryFrames(self.osd_memory), state_reader=memory_state)

    @property
    def render_budget(self):
        return self.catalog.data['execution']['max_render_instructions']

    def _boot_states(self, budget):
        # Bound autonomous boot work separately from first-run key actions,
        # which retain the session's existing input and render bounds.
        remaining = max(0, budget-self.board.instructions)
        while remaining > 0:
            before = self.board.instructions
            state = self.check(self.session.run({
                'limit': min(5_000_000, remaining), 'pixels': False}))
            remaining -= self.board.instructions-before
            yield state

    def _rec_entry_ready(self, state):
        ui = state.get('ui', {})
        return (state.get('navigation', {}).get('ready') is True
                and ui.get('mode') == self.catalog.modes['record'] and ui.get('pending') == 0
                and self.word(self.catalog.data['observation']['system_mode']) == 1)

    def _boot_to_rec_entry(self, budget):
        """Reach the native REC entry before installing the external scene."""
        state = {}
        for state in self._boot_states(budget):
            if self._rec_entry_ready(state):
                return
        raise RuntimeError(f'Camera did not reach REC entry within {budget} instructions: '
                           f"{state.get('ui')}; {state.get('navigation', {}).get('input_readiness')}")

    @_spanned('boot')
    def _boot(self, budget, *, with_scene=True):
        state = {}
        for state in self._boot_states(budget):
            ui = state.get('ui', {})
            if ui.get('mode') == 5:
                raise RuntimeError('Requested camera settings opened first-run setup (UI_MODE_SETUP_REC)')
            if (with_scene and state.get('navigation', {}).get('ready') is True
                    and ui.get('mode') == self.catalog.modes['record']):
                self.start_scene()
            if (self._rec_entry_ready(state) and ui.get('busy') == 0
                    and state.get('rec_initialization_idle') is True):
                return
        raise RuntimeError(f'Camera did not reach idle REC within {budget} instructions: '
                           f"{state.get('ui')}; {state.get('navigation', {}).get('input_readiness')}")

    def _menu_registration_ready(self):
        """Check that boot has registered each reachable mod choice."""
        return self._unregistered_menu_item() is None

    def _unregistered_menu_item(self):
        """The first reachable mod choice boot has not registered, or None."""
        owners = self._qfn_owners()
        for name, item in self.inventory.items.items():
            if not item['choice_capacity'] or 'native' in item or 'inline' in item:
                continue
            if self._built(item['address']):
                # The node is built before its binding's capacity and commit
                # callback are written; arm_menu_evidence checks both.
                binding = self.inventory.binding
                if (self.word(item['binding'] + binding['capacity']) != item['choice_capacity']
                        or not self.word(item['binding'] + binding['apply'])):
                    return f"{item.get('identity', name)} (binding incomplete)"
                continue
            parent = self.inventory.items.get(item['parent_item'])
            if parent:
                if not self._built(parent['address']):
                    continue
            elif item.get('parent'):
                # A row attached to a stock page is built with that page when
                # stock builds it. Boot readiness covers the rows of the mods'
                # own pages and the Q/Fn owners; a stock page built on first
                # open is not a missing registration at boot.
                continue
            if not parent and item['address'] in owners:
                continue
            return f"{item.get('identity', name)} (not built)"
        return None

    def _settle_exposure(self):
        """Wait for consecutive latched live frames with the same exposure."""
        target = self.board.virtual_ticks + round(EXPOSURE_SETTLE_SECONDS * TICKS_PER_SECOND)
        observed = []
        stable = 0
        while True:
            sample = self.board.native.frame_exposure('live_frames')
            if sample is not None and (not observed or sample[0] != observed[-1][0]):
                previous = observed[-1] if observed else None
                observed.append(sample)
                if previous is not None and sample[0] == previous[0] + 1 and sample[1:] == previous[1:]:
                    stable += 1
                else:
                    stable = 1
                if stable >= EXPOSURE_STABLE_FRAMES:
                    # The former fixed wait also covered asynchronous mod menu
                    # registration, which recording inspects immediately after boot.
                    if self.inventory.manifest['mode'] != 'image':
                        return
                    if self._menu_registration_ready():
                        return
            if self.board.virtual_ticks >= target:
                missing = self._unregistered_menu_item() if self.inventory.manifest['mode'] == 'image' else None
                raise RuntimeError('REC auto exposure did not converge' + (
                    f' or menu item {missing} did not register' if missing else '') + f': {observed[-4:]}')
            until = min(target, self.board.virtual_ticks + EXPOSURE_SAMPLE_TICKS)
            self.wait_until(lambda: self.board.virtual_ticks >= until, 'REC auto exposure settling',
                            seconds=1, until_tick=until, track_frames=False)

    def check(self, state):
        if state.get('failure') or state.get('execution_error'):
            raise RuntimeError(str(state.get('failure') or state['execution_error']))
        return state

    def _install_runtime(self):
        manifest, board = self.inventory.manifest, self.board
        if not manifest['live_safe'] or manifest['firmware_sha256'] != board.manifest['source_sha256']:
            raise ValueError('Runtime manifest must be live-safe and match firmware')
        regions, words = [], []
        for region in manifest['regions']:
            raw = (self.inventory.build/region['file']).read_bytes()
            address = int(region['address'], 16)
            if len(raw) != region['size']:
                raise ValueError('Runtime region extent differs')
            if board.read_memory(address, len(raw), 0) != bytes(len(raw)):
                raise ValueError('Runtime region is occupied')
            regions.append((address, raw))
        if any(word.get('phase') == 'overlays' for word in manifest['words']):
            self._settle_overlay_load()
        for word in manifest['words']:
            address = int(word['address'], 16)
            observed = self.word(address)
            expected = int(word['old'], 16)
            if observed != expected:
                raise ValueError(
                    f'Runtime stock word differs: {word["address"]} '
                    f'(expected {expected:#010x}, got {observed:#010x})')
            words.append((address, struct.pack('<I', int(word['new'], 16))))
        for address, raw in regions:
            board.write_memory(address, raw, 0)
        run_early_inits(board, manifest)
        for address, raw in words:
            board.write_memory(address, raw, 0)
        self.fixtures.append(dict(description='Verified runtime placement and early initialization',
            limits=('Late inits and settings-file loading are not exercised; early inits use the scoped '
                    'scanner-context stub; overlay-phase words are checked after the stock overlay load completes'),
            regions=manifest['regions'], words=manifest['words'],
            inits=[entry for entry in manifest.get('inits', []) if entry.get('stage') == 'early']))

    def _settle_overlay_load(self):
        """Wait for stock's flash loader to finish writing every overlay bank.

        The loader copies the overlay arena in 0x20000-byte blocks on its own
        task, so REC entry can be ready before the last block lands. Runtime
        INSTALL requires every hook site to still hold its stock word, and an
        overlay-phase site only has that word after the copy completes."""
        sections = [section for section in self.board.manifest['sections']
                    if section['name'].startswith('overlay')]
        if not sections:
            raise RuntimeError('Runtime overlay hooks need a mapped overlay arena')
        start = min(int(section['address']) for section in sections)
        end = max(int(section['address']) + int(section['size']) for section in sections)
        extent = (end - start + 0x1ffff) & ~0x1ffff
        progress = self.catalog.stock_symbols()['flashloader_loaded_progress']
        self.wait_until(lambda: self.word(progress) >= extent,
                        'the stock overlay arena load', seconds=30, track_frames=False)

    def word(self, address):
        if isinstance(address, str):
            address = self.symbols[address]
        return int.from_bytes(self.board.read_memory(address, 4, 0), 'little')

    def card_file(self, path):
        """Observe guest-written FAT media without changing card or guest state."""
        from tools.emulator.prepare.card import CardFiles
        return CardFiles.for_board(self.board).read(path)

    def passive_setting_value(self, setting_id):
        from .setting_observation import current_value, OBSERVED_SETTINGS
        return current_value(self.board, setting_id) if setting_id in OBSERVED_SETTINGS else None

    def setting_id(self, item):
        if 'native' in item:
            return item['native']['setting']
        return self.word(item['binding'] + self.inventory.menu['binding_id'])

    def start_recording(self, guide):
        if self.board.instruction_observer is not None:
            raise RuntimeError('Walkthrough needs exclusive passive breakpoint ownership')
        self.guide = guide
        guide.report['recording_scheduler_quantum'] = self.board.quantum
        guide.report['fixtures'].extend(self.fixtures)
        guide.report['profile'] = self.options
        guide.report['limits'] = ('Native composed display output after display settling; emulator execution is not a physical-camera observation. '
            'Input frames are explicit external fixtures.')
        self._start_tick = self.board.virtual_ticks
        self._last_recording_sample = -1
        self._originals = (self.session._advance,)
        self.session._advance = self._advance
        self._input_packet = None
        self.arm_menu_evidence()
        if not self._prepared:
            # The SDK suppresses input records throughout shared preparation,
            # so these menu callbacks cannot earn evidence. Keep RAM frame
            # observations active while avoiding unused instruction probes.
            with self.pause_menu_probes():
                self._prepare_scene()
                self._prepare_english()
                self._prepare_white_balance()
                print('Native walkthrough preparation complete', flush=True)
                self._prepared = True
                self._base = self.checkpoint()
        guide.report.update(self._starting)

    def _prepare_english(self):
        """Confirm stock loaded the English catalog the profile requested before boot."""
        self._starting['starting_language'] = dict(self.check_boot_language('en'), language='English')

    def check_boot_language(self, language):
        """Check the active stock catalog before navigating the release image."""
        from tools.catalog_records import firmware_records

        directory = firmware_records()[self.catalog.firmware_id][0]
        setting = json.loads((directory / 'settings.generated.json').read_text())['settings']['language']
        index, = setting['values'][language]
        resources = self._menu_references().resources
        expected = resources.symbols[f'ov48b_language_catalog_{index:02d}']
        actual = self.word(resources.catalog_address)
        if actual != expected:
            label = 'English' if language == 'en' else language
            raise RuntimeError(f'Requested {label} resource catalog {expected:#x}, found {actual:#x}')
        return dict(language=language, catalog=hex(actual), limits='Requested profile setting before cold boot')

    def _prepare_white_balance(self):
        """Confirm stock loaded the AUTO white balance the profile requested before boot."""
        # MODE_WB_AUTO in ui_input_settings.white_balance.
        if self.word(self.symbols['ui_input_settings'] + 0x34) != 0:
            raise RuntimeError('Requested AUTO profile setting did not reach stock white balance')
        self._starting['starting_white_balance'] = dict(preset='AUTO', value=0,
            limits='Requested profile setting before cold boot')



    @_spanned('checkpoint')
    def checkpoint(self):
        """Retain one owner-bound native keyframe and host recording metadata."""
        from tools.walkthroughs.execution import checked
        from copy import deepcopy
        heap_state = self._session_heap_state()
        with self.pause_menu_probes(observe_heap=False):
            return dict(board_owner=self.board,board=self.board.checkpoint(), heap_state=heap_state,
                        failure=deepcopy(self.board.failure),
                        execution=checked(self.execution_provenance()),
                        scene_requested=self._scene_requested, scene_started=self._scene_started,
                        scene_input=self._scene_input,
                        input_display_frame=getattr(self, '_input_display_frame', 0),
                        starting=dict(self._starting), fixtures=list(self.fixtures))


    @_spanned('restore')
    def resume(self, snapshot, output):
        """Continue from a checkpoint() in a new output, as a freshly opened camera.

        Only between recordings: the board, scene stream and every device return
        to the captured state; per-guide observation state starts empty."""
        if not self._closed and self._originals:
            raise RuntimeError('Resume requires the previous recording to be stopped')
        from tools.walkthroughs.execution import checkpoint_origin
        from copy import deepcopy
        origin = checkpoint_origin(snapshot['execution'])
        self.board=snapshot['board_owner']
        self.board.restore_checkpoint(snapshot['board'])
        self._restored_session_heap = snapshot.get('heap_state')
        self.board.failure=deepcopy(snapshot['failure'])
        perf.attach_board(self.board)
        self.__dict__.pop('_references',None)
        self.__dict__.pop('_playback_transfers', None)
        self.__dict__.pop('_movie_playback', None)
        self.__dict__.pop('_playback_full_resolution', None)
        self.photo_store.invalidate()
        if self._remote_camera is not None:
            self._remote_camera.close()
            self._remote_camera = None
        self._walkthrough_checkpoint_origin = origin
        self.output = Path(output)
        self.fixtures = list(snapshot['fixtures'])
        self.session = self._menu_session(self.board, self._session_options)
        self._input_display_frame = snapshot['input_display_frame']
        self.__dict__.pop('_qualified_capture', None)
        self.__dict__.pop('_last_osd_diagnostic', None)
        self.guide = None
        self.input_index = None
        self._input_scope = False
        self._candidates, self._fn_candidates = set(), set()
        self._originals = None
        self._closed = False
        self._scene_started = snapshot['scene_started']
        self._scene_requested = snapshot['scene_requested']
        self._scene_input = snapshot['scene_input']
        self._starting = dict(snapshot['starting'])
        self._prepared = True
        return self

    @property
    def base(self):
        """The checkpoint after boot and shared preparation, before any guide."""
        return self._base

    def power_cycle(self, after_power_off=None, *, boot_options=None, card_present=None, card_medium=None,
                    reinsert_sd_card=False, on_progress=None):
        """Shut down through POWER, then cold boot with the same SD medium.

        The caller declares this lifecycle change as a guide fixture. External
        card contacts or a replacement medium may change before boot.
        card_present/card_medium declare those external changes explicitly.
        reinsert_sd_card cycles the contacts on the existing medium after OFF.
        boot_options declares constructor inputs for that next boot; retained
        SD and NAND media still replace its initial media before execution.
        on_progress(board) observes the cold boot about every million
        instructions, from before its first instruction.
        """
        if (self.inventory.manifest['mode'] != 'image' or self.guide is None
                or self.guide._recording):
            raise ValueError('Power cycling requires a declared image-mode guide fixture')
        if reinsert_sd_card and (card_present is not None or card_medium is not None):
            raise ValueError('Reinserting the existing SD card cannot change its presence or medium')
        from tools.emulator.prepare.card import CardFiles, retain_card_media
        from tools.raw_exposure.remote import connect_controls
        from tools.walkthroughs.execution import checked
        previous = checked(self.execution_provenance())
        guide, old = self.guide, self.board
        controls = json.loads(old.native.control_state())
        positions = {row['id']:controls['positions'][row['id']] for row in controls['inputs']
                     if 'initial' in row and row['id'] != 'power_switch'}

        assert not supply_released(old), 'POWER hold was released before switching off'
        self.set_input('power_switch', 'position', position='OFF', edge=True)
        self.wait_until(lambda: supply_released(old), 'stock POWER shutdown', seconds=15, track_frames=False)
        shutdown = 'supply off: power hold FFF88084 bit 0 released for 100000 ticks'
        if reinsert_sd_card:
            card = CardFiles.for_board(old)
            if not card.state()['present']:
                raise RuntimeError('Reinsertion requires an inserted SD card')
            card.set_inserted(False)
            if card.state()['present']:
                raise RuntimeError('SD card contacts did not report removal')
            card.set_inserted(True)
            if not card.state()['present']:
                raise RuntimeError('SD card contacts did not report reinsertion')
        elapsed = old.virtual_ticks - self._start_tick
        self._remote_camera.close()
        self._remote_camera = None
        if observer := self.__dict__.pop('_session_allocations', None):
            observer.close()
        old.instruction_observer = None
        for core in (0, 1):
            old.native.instruction_points(core, [])
        self.session._advance, = self._originals
        if after_power_off is None and not boot_options and card_present is None and card_medium is None:
            # An observed boot stops before its first instruction and runs
            # below; otherwise the builder runs it to REC.
            old.power_on(hold_controls=True, run_to_rec=on_progress is None)
            fresh = old
        else:
            # The builder normally returns at REC. Media must be attached to
            # the held board before ROM or firmware can read either device.
            fresh = self._image_board(dict(self._session_options, **(boot_options or {})),
                                      run_to_rec=False)
            retain_card_media(old, fresh)
            if card_medium is not None or card_present is not None:
                card = CardFiles.for_board(fresh)
                if card_medium is not None:
                    state = card.state()
                    card.retain(card_medium, state['present'], state['protected'])
                if card_present is not None:
                    card.set_inserted(card_present)
            if old.nand is not None:
                if fresh.nand is None:
                    raise ValueError('Power cycle changed the native NAND topology')
                fresh.nand.retain(old.nand.medium())
            if after_power_off is not None:
                after_power_off(fresh)
        if fresh is not old or on_progress is not None:
            # Use the standard native boot limit for retained media too.
            boot = fresh.boot_to_rec(on_progress=on_progress)
            if boot['status'] != 'rec':
                raise RuntimeError(f'Cold boot with retained media did not reach REC: {boot}')
            fresh.release_holds()
        # The builder connects the catalog contacts during the boot, so the
        # retained poses apply through the contact driver instead.
        connect_controls(fresh)
        for identifier, position in positions.items():
            fresh.session.set_position(identifier, position)
        self.board = fresh
        self.session = self._menu_session(fresh, self._session_options)
        self._originals = (self.session._advance,)
        self.__dict__.pop('_playback_transfers', None)
        self.__dict__.pop('_movie_playback', None)
        self.__dict__.pop('_references', None)
        # The published description belongs to the board that is going away.
        self._focalized_ui_published = None
        self.__dict__.pop('_walkthrough_checkpoint_origin', None)
        self._scene_started = self._scene_requested = False
        self._scene_input = None
        self._input_packet = None
        self._base = None
        self.guide = None
        fixture_start = len(self.fixtures)
        self._start_boot_heap_observation()
        # The builder returns the fresh board at REC; reinstall the declared
        # scene that a graph-board boot would have started.
        self.start_scene()
        self.guide = guide
        self._start_tick = -elapsed
        self.session._advance = self._advance
        commits, checks = guide.report['option_commits'], guide.report['option_checks']
        # Idle REC can precede the late Fn/Q registrations, just as on the
        # initial boot. Observe their completion before arming choice probes.
        self.wait_until(self._menu_registration_ready, 'mod menu registration after power on',
                        seconds=EXPOSURE_SETTLE_SECONDS, track_frames=False)
        self.arm_menu_evidence()
        guide.report['option_commits'], guide.report['option_checks'] = commits, checks
        self._wait_input_tasks()
        # The builder already applied POWER ON before ROM execution. Check the
        # retained contact instead of waiting to send a duplicate ON input.
        if json.loads(fresh.native.control_state())['positions']['power_switch'] != 'ON':
            raise RuntimeError('The cold boot did not retain the POWER ON position')
        guide.report['fixtures'].extend(self.fixtures[fixture_start:])
        guide.report.setdefault('power_cycles', []).append(dict(
            before=previous, shutdown=shutdown, after=checked(self.execution_provenance()),
            card_replaced=card_medium is not None,
            sd_card_reinserted=reinsert_sd_card,
            storage=('Declared replacement SD with retained native NAND before first instruction'
                if card_medium is not None else 'Retained native SD and NAND media; no files replaced or synthesized'),
            control_positions=positions))

    def _wait_input_tasks(self):
        """Wait until every task the remote reads keys through exists.

        Idle REC can come before stock creates the overlay's UILIB task. A
        cold boot reaches its first key after the exposure settle; a power
        cycle asks for input at once, and the remote refuses a missing task
        outright ("Input task is missing") instead of waiting for it."""
        from emulator.viewer.x70_110.state import Reader, task_state
        from tools.raw_exposure.remote import facts
        wanted = set(facts()['input_tasks']['entries'])
        def present():
            _, tasks = task_state(Reader(self.board))
            return wanted <= {int(t['entry'], 16) for t in tasks if t.get('entry') and t.get('active')}
        self.wait_until(present, 'input tasks after power on', seconds=5, track_frames=False)

    def _default_scene(self):
        from tools.emulator_workflow.scene import asset_digest, load_scene
        root = Path(__file__).resolve().parents[3]
        asset, selection = load_scene(self.board, root/self.catalog.data['scene']['asset'])
        digest = asset_digest(asset)
        fixtures = self.fixtures if self.guide is None else self.guide.report['fixtures']
        self._scene_input = dict(asset=asset.relative_to(root).as_posix(), sha256=digest)
        fixtures.append(dict(
            description='Default RAF scene shared with the web app',
            asset=asset.relative_to(root).as_posix(), sha256=digest,
            **selection, limits='Declared external RAF radiance input; native sensor, ISP, statistics and DMA laws'))

    def foreground_drawing(self):
        """Whether a screen overlay foreground painter retires stock's OSD.

        A painter that draws this way clears stock's OSD commands on every
        frame it draws, so no finished stock OSD exists.
        """
        from emulator.testbed.guest_calls import guest_call
        symbol = self.symbols.get('FM_ScreenOverlay_foregroundVisible')
        return symbol is not None and bool(guest_call(self.board, symbol))

    def _prepare_foreground_scene(self):
        """Qualify the displayed composition when a foreground painter draws it."""
        from tools.walkthroughs.display import capture_display
        from tools.walkthroughs.scene import check_scene, pixel_metrics, require_scene
        from emulator.scanout import main_plane_state, observe
        from .focalized_ui_display import GL_RUNNING
        def ready():
            state = dict(navigation=dict(ready=self.session.inputs.availability()['ready']),
                         ui=dict(mode=self.word(0xcbd3e0), pending=self.word(0xcbd3ec)))
            return (self._rec_entry_ready(state)
                    and self.session.state_reader(self.board).get('rec_initialization_idle') is True)
        self.wait_until(ready, 'the REC view behind the foreground painter', seconds=5, track_frames=False)
        assert self.foreground_drawing(), 'foreground painter is no longer visible'
        assert self.live_view_state() is not None, 'foreground painter is not over live view'
        display = self.focalized_ui_display
        assert display is not None, 'no foreground display owner'
        def presentation_state():
            return dict(owner=display.owns_display(self.board),
                        session=display.session_state(self.board),
                        frames=display.frame_count(self.board),
                        assets_pending=display.assets_pending(self.board))
        initial = presentation_state()
        latest = initial
        started = self.board.virtual_ticks
        def presented():
            nonlocal latest
            latest = presentation_state()
            return (latest['owner'] and latest['session'] == GL_RUNNING
                    and latest['frames'] > 0 and not latest['assets_pending'])
        try:
            self.wait_until(presented, 'the first asset-ready foreground presentation',
                            seconds=5, track_frames=False)
        except TimeoutError as error:
            raise TimeoutError('Foreground presentation did not become ready: '
                               f'initial={initial!r}, final={latest!r}, '
                               f'elapsed_ticks={self.board.virtual_ticks - started}') from error
        # output_frame publishes flips/presented before apply_owned_frame stages
        # the layer and display_apply_saved_state writes the hardware window.
        # An asset-ready flip is necessary, but its old scanout can still be clear.
        assert self.foreground_drawing(), 'foreground painter is no longer visible'
        started = self.board.virtual_ticks
        first_graphics = None
        def painted_scene():
            nonlocal first_graphics
            assert ready(), 'REC behind the foreground painter is no longer ready'
            assert self.live_view_state() is not None, 'foreground painter is not over live view'
            if not presented():
                return False
            frame = capture_display(self)
            assert frame is not None, 'no native display composition behind the foreground painter'
            scanout = json.loads(frame.state)
            assert main_plane_state(scanout) and not scanout.get('declared_backdrop_used'), \
                'foreground composition has no native sensor plane'
            exposed = check_scene(self, frame, boundary='capture')
            # A full sheet can cover the scene. Qualify the actual sensor plane
            # independently as well as any scene pixels exposed in the composition.
            main = observe(self.board.native, instance=self.osd_memory.lcd_instance(),
                           main_video=True)
            assert main is not None and main.rgb is not None, 'no native sensor raster behind the foreground'
            scene = require_scene(pixel_metrics(main.rgb.shape[1], main.rgb.shape[0],
                                                main.rgb.tobytes(), bytes([1]) * (72 * 48)))
            planes, graphics_diagnostics = [], []
            for plane in scanout.get('graphics', []):
                diagnostic = dict(plane)
                graphics_diagnostics.append(diagnostic)
                if not plane.get('visible', True):
                    continue
                assert plane.get('packing') == 'ABGR byte order, byte 0 straight alpha', \
                    f'unsupported foreground graphics packing: {plane!r}'
                raw = self.board.native.physical_inspect(
                    int(plane['source'], 0), plane.get('captured_bytes', plane['stride_bytes'] * plane['height']))
                for byte in (0, 3):
                    diagnostic[f'nonzero_byte{byte}_step4'] = sum(
                        value != 0 for row in range(plane['height'])
                        for value in raw[row * plane['stride_bytes'] + byte:
                                         row * plane['stride_bytes'] + plane['width'] * 4:4])
                painted = diagnostic['nonzero_byte0_step4'] if plane.get('alpha_field') else 0
                if painted:
                    planes.append(dict(source=plane['source'], painted_pixels=painted))
            if first_graphics is None:
                first_graphics = graphics_diagnostics
            self.guide.report['foreground_scene_preparation'] = dict(
                rec_ready=True, foreground_visible=True, presented_frames=display.frame_count(self.board),
                scene=scene, exposed_scene=exposed, graphics=planes, graphics_diagnostics=graphics_diagnostics,
                scanout_wait=dict(initial_graphics_diagnostics=first_graphics,
                                  elapsed_ticks=self.board.virtual_ticks - started))
            return bool(planes)
        try:
            self.wait_until(painted_scene, 'painted pixels in the native foreground scanout',
                            seconds=5, track_frames=False)
        except TimeoutError as error:
            raise TimeoutError('visible foreground has no scanned-out graphics pixels; '
                               f'final_presentation={latest!r}, '
                               f'elapsed_ticks={self.board.virtual_ticks - started}') from error
        # This observer is a guest call, so it cannot run inside a wait's native
        # predicate read set. All scanout and live-view reads above are passive.
        assert self.foreground_drawing(), 'foreground painter is no longer visible'

    def _prepare_scene(self):
        """Supply RAF input, then require its visible scene and a finished REC OSD.

        A visible screen-overlay foreground painter retires stock's OSD, so no
        finished OSD exists while one draws; the displayed composition
        qualifies the scene in that state instead.
        """
        from tools.walkthroughs.scene import wait_for_scene
        self.start_scene()
        if self.foreground_drawing():
            self._prepare_foreground_scene()
            return
        def ready():
            state = dict(navigation=dict(ready=self.session.inputs.availability()['ready']),
                         ui=dict(mode=self.word(0xcbd3e0), pending=self.word(0xcbd3ec)))
            return self._rec_entry_ready(state)
        try:
            wait_for_scene(self, ready, allow_current_osd_composition=True)
        except TimeoutError:
            # The painter can become visible after preparation starts, which
            # retires the OSD the wait needs; its composition stands in.
            if not self.foreground_drawing():
                raise
            self._prepare_foreground_scene()

    def display_composition_state(self, probe, *, allow_current_osd_composition=False):
        """Stock X70 clean/info presentations can retire their OSD buffer."""
        display_mode = self.word(self.symbols['ui_input_settings'] + 0xf0)
        page = probe['current_page']
        if (probe.get('ui_mode') != self.catalog.modes['record']
                or page not in self._shooting_pages()
                or not (display_mode == 2 or display_mode == 5 and page == 0x50
                        or allow_current_osd_composition and display_mode == 8)
                or display_mode == 2 and self.word(
                    self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])):
            return None
        return dict(display_mode=display_mode, current_page=page)

    def ui_page_state(self):
        """The UI mode, UILIB page and display mode, as live_view_state reads them."""
        from .render import FIELDS
        fields = ('ui_mode', 'current_page', 'display_mode')
        ranges = [FIELDS[name] for name in fields[:2]]
        ranges.append((self.symbols['ui_input_settings'] + 0xf0, 4))
        values = self.board.read_memory_many(ranges, cpu_id=0)
        return dict(zip(fields, (int.from_bytes(value, 'little') for value in values)))

    def live_view_state(self):
        """Use checked UILIB roles, not REC mode alone, to identify live view."""
        from emulator.viewer.live_view import pages
        state = self.ui_page_state()
        # MODE_DISP_INFO_ON=5 and MODE_DISP_LCD_OFF=7 disable the scene.
        # Stock can apply that choice before UILIB replaces the prior REC page.
        if state['ui_mode'] != self.catalog.modes['record'] or state['display_mode'] in (5, 7):
            return None
        name = pages(self.catalog.entry['id']).get(state['current_page'])
        return dict(state, page_name=name) if name is not None else None

    def begin_segment(self):
        """Start this node's local clock after replaying its prerequisites."""
        self._start_tick = self.board.virtual_ticks
        self._last_recording_sample = -1
        self._screen_input = None
        self._sample_recording(force=True)

    def start_scene(self):
        self._scene_requested = True
        self._start_scene_if_ready()

    def _start_scene_if_ready(self):
        if self._scene_started:
            return
        self._default_scene()
        self._scene_started = True
        fixtures = self.fixtures if self.guide is None else self.guide.report['fixtures']
        fixtures.append(dict(description='Declared zero-face result for the default scene',
            profile='empty', latency_ticks=400000,
            limits='Native external detector result bank; guest START, bounded input and latched IRQ47; no face classifier'))


    def _seconds(self):
        return (self.board.virtual_ticks-self._start_tick) / TICKS_PER_SECOND

    def _presented_frames(self):
        from tools.walkthroughs.display import presented_frames
        return presented_frames(self, getattr(self, '_selected_output', 'lcd'))

    def _sample_recording(self, force=False):
        from tools.walkthroughs.display import sample_memory_recording
        sample_memory_recording(self, force=force)

    @contextmanager
    def display_output(self, output):
        """Select the stock OSD memory source; no guest setting changes."""
        if output not in ('lcd', 'hdmi'):
            raise ValueError('Walkthrough output must be lcd or hdmi')
        previous = getattr(self, '_selected_output', 'lcd')
        self._selected_output = output
        try:
            yield
        finally:
            self._selected_output = previous

    @contextmanager
    def display_preview(self, output, *, label, width=.6):
        """Present an actual secondary display while recording the LCD."""
        from tools.walkthroughs.display import capture_display
        if output not in ('lcd', 'hdmi'):
            raise ValueError('Walkthrough preview output must be lcd or hdmi')
        if getattr(self, '_selected_output', 'lcd') != 'lcd':
            raise RuntimeError('Display preview requires the primary LCD output')
        if getattr(self, '_display_preview', None) is not None:
            raise RuntimeError('A secondary display preview is already visible')
        self._sample_recording(force=True)
        frame = capture_display(self, output)
        if frame is None:
            raise RuntimeError('Secondary display has no native output: '+output)
        handle = self.guide.show_display(frame, label=label, width=width)
        self._display_preview = (output, handle)
        try:
            yield handle
        finally:
            self._display_preview = None
            handle.hide()

    def _remote(self):
        """The FujiMod remote on this board, created on first input."""
        if self._remote_camera is None:
            from tools.raw_exposure.remote import board_remote, facts
            self._remote_facts = facts()
            self._remote_camera = board_remote(self.board, self._remote_facts,
                                               observer=self._observe_remote_wait)
        return self._remote_camera

    def _observe_remote_wait(self):
        """Walkthrough observation before each remote wait; returns its reads.

        Remote waits run outside RuntimeBoard.run, so this delivers a pending
        passive probe and keeps the same display-wait witnesses and recording
        samples that walkthrough waits keep (tools/walkthroughs/waits.py)."""
        self._deliver_instruction_event()
        self.check(dict(failure=self.board.failure, execution_error=self.session.execution_error))
        if self._scene_requested:
            self._start_scene_if_ready()
        self._sample_recording()
        native = self.board.native
        native.read_set_begin()
        try:
            # Remote waits execute the native owner outside RuntimeBoard.run.
            # Drain run observers inside the read set so frame publications
            # remain watched while the remote waits for its next input.
            for observe in tuple(getattr(self.board, '_run_observers', ())):
                observe()
            if observer := getattr(self, '_input_observer', None):
                observer()
            if self.guide is not None:
                from tools.walkthroughs.display import observe_memory_frames
                observe_memory_frames(self)
        finally:
            reads = json.loads(native.read_set_end())
        return reads

    @contextmanager
    def observe_input(self, predicate):
        """Retain passive evidence while native scanner acknowledgment runs."""
        if getattr(self, '_input_observer', None) is not None:
            raise RuntimeError('Nested input observation')
        self._input_observer = predicate
        try:
            yield
        finally:
            self._input_observer = None

    def _deliver_instruction_event(self):
        """Pass a probe the remote stopped at to the passive observer."""
        event = self.board.native.instruction_event()
        if event is None:
            return
        core, pc = event
        if self.board.instruction_observer is None:
            raise RuntimeError('Instruction points require a host observer')
        self.board.instruction_observer(self.board.cpus[core], core, pc)
        self.board.native.instruction_resume(core, pc)

    def _key_control(self, name):
        """The physical control bound to a walkthrough key name."""
        from tools.raw_exposure.remote import control_for_key
        key = self.catalog.data['inputs']['bindings'][name]
        self._remote()
        return control_for_key(self._remote_facts, key)

    def set_level_pose(self, *, roll=0.0, pitch=0.0):
        """Set the X70 accelerometer from a level pose in degrees."""
        from .inputs import level_sensor_gravity, level_sensor_node
        gravity = level_sensor_gravity(self.board, roll=roll, pitch=pitch)
        node = level_sensor_node(self.board.session)
        self.board.session.set_gravity_g(node, gravity)
        self.board.record('External level pose', node=node, roll=roll, pitch=pitch,
                          sensor_gravity_g=list(gravity), source='walkthrough level pose',
                          basis='inverse of cfgdata mount matrix and accelerometer calibration')

    @_spanned('input')
    def set_input(self, control_id, state, *, edge=None, stage=None, position=None, steps=None,
                  seconds=3, roll=0.0, pitch=0.0):
        """Apply one remote input, recording ``edge`` when the input applies.

        ``edge`` True records a press and sets ``input_index``; False records a
        release; None records nothing. A new assertion first waits for remote
        input readiness, so the recorded time is the guest time of the input.
        The remote returns once stock scanner debounce accepts the input.
        State ``turn`` turns the control ``steps`` steps. Returns the guest
        tick at which the input applied."""
        if control_id == 'level':
            if state != 'pose':
                raise ValueError('Level input state must be pose')
            if edge is not None or stage is not None or position is not None or steps is not None:
                raise ValueError('Level pose accepts only roll and pitch')
            applied = self.board.virtual_ticks
            self.set_level_pose(roll=roll, pitch=pitch)
            return applied
        from fujimod.remote import control
        remote = self._remote().blocking
        reference = control(control_id)
        deadline = self.board.virtual_ticks + int(seconds * TICKS_PER_SECOND)
        try:
            if state != 'released':
                self._wait_remote_ready(remote, deadline, control_id=control_id)
            if edge is not None:
                self._sample_recording(force=True)
                index = self.guide.input(self._presentation(control_id, steps), edge, self._seconds())
                if edge:
                    self.input_index = index
            applied = self.board.virtual_ticks
            if state == 'turn':
                remote.turn(reference, steps, deadline=deadline)
            else:
                remote.set_input(reference, state, deadline=deadline, stage=stage, position=position)
            return applied
        finally:
            self._deliver_instruction_event()

    def _wait_remote_ready(self, remote, deadline, *, control_id=None):
        """Observe both input gates together after any remote continuation."""
        from .input_readiness import record_parameters_pending
        from tools.walkthroughs.waits import wait_until
        while True:
            from fujimod.remote import control
            remote.wait_until_ready(deadline=deadline, control=control(control_id) if control_id else None)
            self._deliver_instruction_event()
            recording = (self.word(self.catalog.data['observation']['system_mode']) == 1
                and not self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
                and not (control_id == 'movie_record_button'
                         and (self.word(0x18d10c8) & 0xffff) in MOVIE_RECORDING_PAGES))
            if not recording:
                return
            if control_id == 'wifi_button':
                # ui_operation_kind_is_eligible rejects Fn during timer 53's
                # transient shooting display, including DISP/BACK's result.
                timer = self.symbols['frame_policy'] + 0xc5bc + 53*4
                if self.word(timer):
                    wait_until(self, lambda: not self.word(timer), 'stock Fn display timer gate',
                        instruction_limit=self.render_budget, deadline=deadline)
                    continue
            if not record_parameters_pending(self.board):
                return
            wait_until(self, lambda: not record_parameters_pending(self.board),
                'recording parameters after remote input readiness',
                instruction_limit=self.render_budget, deadline=deadline)

    @staticmethod
    def _presentation(control_id, steps=None):
        """Record catalog identities, including the direction of a dial turn."""
        if steps:
            return control_id + ('.increase' if steps > 0 else '.decrease')
        return control_id

    def movie_record_input(self):
        """The input scope of a movie-record button press: the button stops a
        recording without waiting for the recording-parameter gate."""
        return self._input(movie_record_button=True)

    def start_movie_recording(self, predicate, description, seconds):
        """Hold the movie-record button until ``predicate`` holds: the X70
        starts a recording only while the button is still down."""
        self.set_input('movie_record_button', 'pressed', edge=True)
        try:
            self.wait_until(predicate, description, seconds=seconds)
        finally:
            self.set_input('movie_record_button', 'released', edge=False)

    def _record_key_contact(self, control_id):
        """Press and release one physical control inside the caller's input scope."""
        self._tap(control_id)
        return control_id

    def _tap(self, control_id):
        self.set_input(control_id, 'pressed', edge=True)
        self.set_input(control_id, 'released', edge=False)

    def touch_panel_sample(self, phase, x, y):
        """Sample a finger at the current virtual tick without waiting for a guest acknowledgment."""
        operation = {'start': 'press', 'move': 'drag', 'end': 'release'}[phase]
        self.board.native.touch_control('touchscreen', operation, x, y)
        index = self.guide.touch(phase, x, y, self._seconds())
        if phase == 'start':
            self.input_index = index

    def touch_screen(self, phase, x, y, *, seconds=3):
        """One finger's ``phase`` (start, move, end) at LCD pixel ``x``, ``y``
        through the remote's touch screen, recorded for the annotated video.
        Returns once the touch task has decoded a report showing it."""
        if phase not in ('start', 'move', 'end'):
            raise ValueError('Touch phase must be start, move, or end')
        from fujimod.remote import control
        remote = self._remote().blocking
        screen = control('touchscreen')
        deadline = self.board.virtual_ticks + int(seconds * TICKS_PER_SECOND)
        try:
            if phase == 'start':
                self._wait_remote_ready(remote, deadline)
            self._sample_recording(force=True)
            self._input_display_frame = self._presented_frames()
            index = self.guide.touch(phase, x, y, self._seconds())
            if phase == 'start':
                self.input_index = index
                remote.touch_start(screen, x, y, deadline=deadline)
            elif phase == 'move':
                remote.touch_move(screen, x, y, deadline=deadline)
            else:
                remote.touch_end(screen, deadline=deadline)
        finally:
            self._deliver_instruction_event()

    def tap_screen(self, x, y, *, hold=0.12, until=None):
        """Tap LCD pixel ``x``, ``y``: the finger rests ``hold`` seconds, or
        until ``until()`` holds."""
        with self.guide.action(), self._input():
            self.touch_screen('start', x, y)
            if until is not None:
                self.wait_until(until, 'touch held until its result')
            else:
                target = self.board.virtual_ticks + round(hold * TICKS_PER_SECOND)
                self.wait_until(lambda: self.board.virtual_ticks >= target, 'touch hold',
                                seconds=hold + 1, until_tick=target)
            self.touch_screen('end', x, y)
            self._capture(allow_selection_change=True)

    def _advance(self, limit, **kwargs):
        # Sampling only observes paused RuntimeBoard state. Guest time and device
        # scheduling are unaffected by how frequently frames are sampled.
        if type(limit) is not int or limit < 0:
            raise ValueError('Instruction budget must be a nonnegative integer')
        from tools.walkthroughs.waits import wait_until
        from tools.walkthroughs.display import observe_memory_frames
        end = self.board.instructions + limit
        deadline = kwargs.get('pause_at_tick')
        def complete():
            observe_memory_frames(self)
            return (self.board.instructions >= end
                    or deadline is not None and self.board.virtual_ticks >= deadline)
        wait_until(self, complete, 'bounded input continuation', instruction_limit=limit, deadline=deadline)

    def _key(self, name, *, capture=True, ready=None, description=None, ready_seconds=3):
        from tools.walkthroughs.menu_frames import gl_menu_style
        control_id = self._key_control(name)
        with self._input():
            active = self.menu_active()
            q_return = (name == 'q'
                        and active
                        and self.menu()['menu_id'] == 0xad
                        and (not self.focalized_ui_menu or not self.focalized_ui_menu.native_q(self.board)
                             or self.focalized_ui_menu.q_page(self.board) in (None, 0)))
            q_open = (name == 'q' and not active
                      and self.word(0xcbd3e0) == self.catalog.modes['record'])
            focal_q_open = (q_open and 'Focalized_qSessionActive' in self.symbols
                            and gl_menu_style(self))
            self._tap(control_id)
            if name == 'q':
                self.start_scene()
            if ready is not None:
                self.wait_until(ready, description, seconds=ready_seconds, track_frames=False)
            if capture:
                if focal_q_open:
                    self.wait_until(lambda: self.focalized_ui_menu.native_q(self.board),
                                    'Focalized Quick Menu', seconds=3, track_frames=False)
                self._capture(allow_selection_change=True, expected_pages=(
                    self._shooting_pages if q_return else
                    (Q_LCD_PAGE,) if q_open and not focal_q_open else None))
            return self.check(self.session.sample(False))

    @contextmanager
    def _input(self, *, movie_record_button=False):
        if self._input_scope:
            raise RuntimeError('Nested walkthrough input')
        from .render import read_render_state, _drained
        from .input_readiness import OV48B_OBJECT_LISTS, record_parameters_pending
        from ..menu_animation import animation_state
        gl_owned = (self.focalized_ui_display is not None
                    and self.focalized_ui_display.owns_display(self.board))
        gl_navigation = gl_owned and not self._q_uses_native_cursor()
        # This is C_REC's gate for opening a shooting control. An active
        # native picker owns its keys; DRIVE can hold a parameter preview
        # pending until MENU/OK, so waiting here would prevent its acceptance.
        if (not gl_owned and self.word(self.catalog.data['observation']['system_mode']) == 1
                and not self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
                and not (movie_record_button and (self.word(0x18d10c8) & 0xffff) in MOVIE_RECORDING_PAGES)):
            self.wait_until(lambda: not record_parameters_pending(self.board),
                            'stock recording-parameter input gate')
        # Finish the preceding menu packet and its slide before sending the
        # next key. Metadata can precede both construction and animation.
        if not gl_owned and self.menu_active():
            from tools.walkthroughs.waits import wait_until
            def preceding_frame():
                prior = read_render_state(self.board)
                animation = animation_state(self.board, self.catalog.data['observation']['animation_enabled'],
                                            OV48B_OBJECT_LISTS)
                return _drained(prior) and not animation['pending']
            wait_until(self, preceding_frame, 'preceding menu render input gate', instruction_limit=self.render_budget)
        if not gl_owned and (layout := self.inventory.canvas):
            self.wait_until(lambda: not self.word(layout['live_host']) or not self.word(layout['live_busy']),
                            'canvas host input gate', seconds=15)
        from emulator.viewer.render_memory import ConsumedPacket
        # Focalized UI takes the input in its own queue; stock's packet would never
        # be consumed, even after GL hands the row to a stock screen.
        self._input_packet = None if gl_navigation else ConsumedPacket()
        self._input_display_frame = self._presented_frames()
        self._input_scope = True
        self._screen_input = None
        self._candidates.clear()
        self._fn_candidates.clear()
        self._option_candidates = []
        self._inline_candidates = {}
        self._trigger_candidate = None
        self._native_input_menu = self.menu()
        previous_node = self._native_input_menu['pointer']
        before = {} if gl_navigation else self._q_values()
        try:
            yield
            if self.guide._recording:
                from tools.walkthroughs.canvas_inline import finish_input
                finish_input(self)
                for candidate in self._option_candidates:
                    if 'native_value_address' in candidate and self.word(candidate['native_value_address']) != candidate['native_value']:
                        raise RuntimeError('Native stock accepted setting did not reach its committed value')
                self.guide.report['option_commits'].extend(self._option_candidates)
            gl_after = self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board)
            after = {} if gl_after else self._q_values()
            for owner, value in after.items():
                if owner in before and value != before[owner]:
                    self._cover('q', owner, before=before[owner], after=value)
            node = self.menu()['pointer']
            native = self.inventory.native_by_node.get(node)
            if native and node != previous_node and native['surface_name'] == 'fn':
                self._cover('fn', native['canonical'], menu_pointer=node, setting_id=native['setting'])
            if not gl_after:
                self._cover_fn_popup(self.menu())
            for owner, item in self.inventory.items.items():
                if item.get('stock_node') == node and node != previous_node:
                    self._cover('menu', owner, menu_pointer=node)
            nodes = self._nodes()
            entered = set()
            for owner, pointer in nodes.items():
                if pointer == node and node != previous_node:
                    self._cover('menu', owner, menu_pointer=node)
                    entered.add(owner)
            for owner in self._candidates:
                item = self.inventory.items[owner]
                target = item['open_page'] or owner
                if nodes.get(target) == node:
                    if owner not in entered:
                        self._cover('menu', owner, menu_pointer=node)
                        entered.add(owner)
                    if target != owner and target not in entered:
                        self._cover('menu', target, menu_pointer=node)
                        entered.add(target)
            if self.guide._recording and self.input_index is not None:
                self._screen_input = dict(index=self.input_index,
                                          fixture_count=len(self.guide.report['fixtures']))
        finally:
            self._input_scope = False
            self.input_index = None

















    def press(self, name, *, navigation=False, capture=True):
        if (navigation and getattr(self, '_focalized_ui_navigation_depth', 0)
                and self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board)
                and name in ('up', 'down', 'left', 'right', 'back')):
            state = self._focalized_ui_navigate(name)
            return state
        if name == 'aeaf':
            return self.tap_focus_lock()
        if name == 'drive':
            return self.tap_control('drive_button', navigation=navigation)
        with self.guide.action(navigation=navigation, capture=capture):
            return self._key(name, capture=capture)

    def press_and_wait(self, name, predicate, description, *, seconds=3):
        """Keep native commit evidence armed until acceptance, without a capture."""
        with self.guide.action(capture=False):
            return self._key(name, capture=False, ready=predicate, description=description,
                             ready_seconds=seconds)

    @_spanned('capture')
    def take_photo(self, *, expected_count=1, hold_seconds=None, hold_frames=None, capture=True):
        """S1/S2 through the native scanner, followed by real FAT/JPEG validation."""
        from emulator.viewer.playback_transfers import capture_commands
        from .playback import JPEG_START_PROBE, STILL_START_PROBE
        from tools.walkthroughs.photos import PhotoInventory, completed_capture_photos
        from tools.emulator.prepare.card import CardBusy, CardUnavailable
        from tools.emulator.prepare.card import InvalidFile
        if type(expected_count) is not int or not 1 <= expected_count <= 5:
            raise ValueError('A shutter workflow requires one to five photos')
        if expected_count > 1 and hold_seconds is None and hold_frames is None:
            raise ValueError('Burst and bracketing workflows must declare hold_seconds or hold_frames')
        if hold_seconds is not None and (not isinstance(hold_seconds, (int, float)) or not 0 < hold_seconds <= 15):
            raise ValueError('Shutter hold_seconds must be positive and at most 15')
        # Capture's streamed Resize work is not a playback DMA consumer.
        # Stop the preceding photo's observer before encoding another image.
        self._stop_playback_transfers()
        inventory = PhotoInventory(self.board, self.photo_store)
        before = None
        def baseline():
            nonlocal before
            try:
                before = inventory.poll(strict=True)
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            return True
        self.wait_until(baseline, 'complete JPEG inventory on drained SD media', seconds=15)
        if self.word(self.symbols['menu_cursor']+self.inventory.menu['cursor_active']):
            raise RuntimeError('Taking a photo requires the menu to be closed')
        # No menu choice is being accepted during acquisition. Keep physical
        # inputs, display waits, SD/JPEG checks and command receipts active,
        # without paying for unrelated menu instruction breakpoints.
        inputs = []
        def observe_still_input():
            number = len(self.guide.report.get('capture_commands', [])) + 1
            name = f'captures/{number:03}/still-{len(inputs)+1:02}-options.bin'
            path = self.output/name
            path.parent.mkdir(parents=True,exist_ok=True)
            # current_processing_saved_request after scan_convert_template.
            options = bytes(self.board.inspect_memory(0x1560600,0x400,0))
            path.write_bytes(options)
            source = self.board.native.device_buffer('exr2-isp-still-processor','raw-input')
            inputs.append(dict(options_file=name, raw_bytes=len(source)))
        self.guide.report.setdefault('capture_still_inputs', []).append(inputs)
        with self.guide.action(capture=capture), self._input(), self.pause_menu_probes(), capture_commands(self, start_probe=STILL_START_PROBE,
                encoder_probe=JPEG_START_PROBE,
                on_start=observe_still_input if expected_count > 1 else None) as still_starts:
            from emulator.viewer.shutter import physical_shutter
            from emulator.x70_capture_state import FRAME_OBJECT
            def acquired_raw():
                # Stock can retire a bracket's S2 object during input
                # acknowledgment. A fresh still START consumes its acquired
                # RAW data; later card validation still proves every JPEG.
                return dict(still_start=still_starts[0]) if still_starts else None
            started = physical_shutter(self.board, self._shutter_stages(), self.word, self.wait_until,
                                       FRAME_OBJECT, hold_seconds=hold_seconds,
                                       hold_until=None if hold_frames is None
                                       else lambda: still_starts.reached(hold_frames),
                                       input_observer=self.observe_input,
                                       after_half=still_starts.clear,
                                       completed_capture=acquired_raw)
            shutter_input = self._shutter_input
            self.guide.report.setdefault('capture_starts', []).append(dict(started,
                instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
            photos = {}
            def completed():
                nonlocal photos
                # A burst saves one JPEG per still START (see native_menu.take_photo).
                count = expected_count if hold_frames is None else len(still_starts)
                result = completed_capture_photos(self, inventory, before, count)
                if result is None:
                    return False
                photos = result
                return True
            # Each burst frame runs every still pass and its SD write, so each gets 15 s.
            self.wait_until(completed, 'new guest-written JPEG on drained SD media',
                            seconds=15*max(1, len(still_starts)), track_frames=False, max_run_instructions=3_000_000,
                            ignored_devices=(self.board.native_storage_nodes['sd-host'],))
            self._capture(allow_selection_change=True)
            self.wait_until(completed, 'exact captured photo set after native rendering', seconds=15)
            if self.word(self.symbols['menu_cursor']+self.inventory.menu['cursor_active']):
                raise RuntimeError('Photo acquisition unexpectedly opened a menu')
        ordered = list(photos.values())
        self._last_photo = ordered[-1]
        self.guide.report.setdefault('photos', []).append(dict(
            input_index=shutter_input, instructions=self.board.instructions,
            virtual_ticks=self.board.virtual_ticks, files=ordered))
        return dict(self._last_photo, photos=ordered)

    # Stock UI mode PLAY (ui_modes); native catalogs locate it per body.
    playback_ui_mode = 4

    def _stock_reference(self, pointer, stock=None, prefer=None, force_via=False):
        """A menu reference to `pointer` through the opening rows live menus carry."""
        from fujimod.walkthroughs.text import MenuReference
        stock = self._menu_references().stock if stock is None else stock
        incoming = {}
        for parent, node in stock.nodes.items():
            for row in node['rows']:
                incoming.setdefault(row['child'], []).append((parent, row['key']))

        def build(node, seen=(), forced=False):
            if node in seen:
                raise ValueError('Stock menu opening-row cycle')
            code = stock.nodes[node]['code']
            if not forced and 0 <= code < len(stock.roots) and stock.roots[code] == node:
                return MenuReference(code)
            openers = incoming.get(node) or []
            if prefer is not None:
                preferred = [opener for opener in openers if prefer(opener[0])]
                openers = preferred or openers
            if len(openers) != 1:
                raise ValueError(f'{node:#x} has {len(openers)} opening rows')
            parent, key = openers[0]
            opening = build(parent, (*seen, node))
            return MenuReference(code, via=MenuReference(opening.menu, key, via=opening.via))
        return build(pointer, forced=force_via)

    def stock_setting_node(self, name):
        """The stock menu occurrence that holds `name`'s values, with its opener."""
        from dataclasses import replace
        setting = self.setting_name(name)
        stock = self._menu_references().stock
        # A setting occurs in several live occurrences (shooting list, Q clone,
        # locator value table). Only the occurrence a shooting-menu row opens is
        # the one this adapter drives.
        candidates, rejected = [], []
        def root_opener(pointer):
            node = stock.nodes[pointer]
            return 0 <= node['code'] < len(stock.roots) and stock.roots[node['code']] == pointer
        for node in stock.nodes.values():
            if node['setting'] != setting or not node['rows']:
                continue
            try:
                reference = self._stock_reference(node['pointer'], stock, prefer=root_opener)
            except ValueError as error:
                rejected.append((hex(node['pointer']), str(error)))
                continue
            candidates.append((reference.menu, node, reference))
        if not candidates:
            raise ValueError(f'{self.catalog.firmware_id}: {name} has no openable stock menu '
                             f'occurrence: {rejected}')
        routes = [code for code, route in self.catalog.root_routes.items()
                  if route.get('entry') == 'shooting_menu']
        shootable = [entry for entry in candidates if entry[0] in routes]
        code, node, reference = (shootable or candidates)[0]
        choices = []
        for row in node['rows']:
            # A shared page names no single opening row, so its rows stay unlabeled;
            # every committed choice is still verified through its stored value.
            try:
                label = self.menu_reference(replace(reference, key=row['key'])).name
            except ValueError:
                label = None
            choices.append(dict(key=row['key'], label=label))
        return dict(name=name, node=node, reference=reference, choices=choices, stock=stock)

    def image_quality_setting(self):
        """The stock image-quality setting pair (quality, ccd_raw) as committed."""
        base = self.symbols['ui_input_settings']
        return self.word(base + 0x60), self.word(base + 0x6c)

    def stock_setting_commit(self, name, applies, label, order=None, observe=None):
        """Commit the first stock choice of `name` whose committed state `applies` accepts."""
        from tools.walkthroughs.navigation import select_value
        found = self.stock_setting_node(name)
        keys = [row['key'] for row in found['choices']]
        if order is not None:
            keys.sort(key=lambda key: order.index(key) if key in order else len(order))
        tried = []
        for key in keys:
            self.select_menu_item(found['reference'])
            self.open_menu_item(found['reference'])
            if self.menu()['setting_id'] != found['node']['setting']:
                raise RuntimeError(f'Stock {name} picker did not open')
            try:
                select_value(self, key)
            except (AssertionError, ValueError) as error:
                tried.append(dict(key=key, error=str(error)))
                self.press('back', navigation=True)
                continue
            self.press('menu')
            self.select_menu_item(found['reference'])
            self.open_menu_item(found['reference'])
            committed = self.menu()['selected_item']['value']
            self.press('menu')
            self.return_to_shooting()
            # The working settings copy settles after the menu closes.
            self._capture(allow_selection_change=True)
            state = applies()
            tried.append(dict(key=key, committed=committed, state=state,
                              **({} if observe is None else dict(reading=observe()))))
            if committed != key or state is None:
                continue
            result = dict(setting=found['node']['setting'], key=key, state=state, tried=tried,
                          basis=f'{label} committed through the native menu, reopened and '
                                'observed in the stock setting')
            self.guide.report.setdefault('stock_settings', []).append(dict(result, name=name))
            return result
        raise ValueError(f'{self.catalog.firmware_id}: no {name} choice reached {label}: {tried}')

    def take_raw_photo(self):
        """Record an uncompressed exposure through native input and read its RAF."""
        from tools.walkthroughs.photos import saved_photos
        self.return_to_shooting()
        def raw_quality():
            pair = self.image_quality_setting()
            # ccd_raw 1 is RAW only, 2 is RAW with a JPEG; either records a RAF.
            return pair if pair[1] in (1, 2) else None
        # ui_apply_setting's IMAGE QUALITY codes from the camera-verified table in
        # tools/x70_film_calibration.py: 4 is RAW only, 2/3 carry RAW with a JPEG.
        quality = self.stock_setting_commit('UI_SETP_QUALITY', raw_quality, 'a RAW image quality',
                                            order=[4, 2, 3, 0, 1],
                                            observe=self.image_quality_setting)
        photo = self.take_photo()
        if not photo['path'].upper().endswith('.RAF'):
            photos = saved_photos(self.board, strict=True, store=self.photo_store)
            wanted = photo['path'][:-4] + '.RAF'
            photo = next((entry for path, entry in photos.items() if path.upper() == wanted.upper()), None)
            if photo is None:
                raise RuntimeError('The RAW exposure wrote no RAF beside its JPEG')
        raw = dict(photo, quality=quality)
        self.guide.report.setdefault('raw_photos', []).append(raw)
        return raw

    def develop_raw_photo(self, raw):
        """Convert the shown RAF in stock playback and read the JPEG it saves."""
        from tools.walkthroughs.photos import saved_photos
        photos = saved_photos(self.board, strict=True, store=self.photo_store)
        before = set(photos)
        if raw['path'].upper().endswith('.RAF'):
            # FINE+RAW occupies one playback entry, shown as its paired JPEG.
            # Only an exposure taken at RAW alone (ccd_raw 1, see take_raw_photo) has
            # no JPEG; it is shown from the RAF itself.
            pair = raw['path'][:-4].upper() + '.JPG'
            entry = next((entry for path, entry in photos.items() if path.upper() == pair), None)
            if entry is None:
                if 'quality' not in raw or raw['quality']['state'][1] != 1:
                    raise RuntimeError(f"{raw['path']} was not recorded as RAW only, but the SD card "
                                       'holds no JPEG beside it')
                entry = raw
        else:
            entry = raw
        shown = self.enter_playback(entry)
        # UI_SETP_PLAY_RAWDEVELOP names the stock RAW CONVERSION page, which is a
        # playback-kind root the catalog has no menu route for. Reach it through
        # the playback row that opens it instead of entering it as a menu.
        stock = self._menu_references().stock
        page = next((node for node in stock.nodes.values()
                     if node['setting'] == self.setting_name('UI_SETP_PLAY_RAWDEVELOP')),
                    None)
        if page is None or not page['rows']:
            raise RuntimeError('Stock playback offers no RAW CONVERSION page')
        reference = self._stock_reference(page['pointer'], stock, force_via=True)
        with self.guide.action():
            self._open_playback_list(page['parent'])
            self.select_menu_item(reference)
            self.open_menu_item(reference)
            if self.menu()['pointer'] != page['pointer']:
                raise RuntimeError('Stock RAW CONVERSION page did not open')
            # Q previews the conversion (its STORE prompt); MENU/OK then saves the JPEG.
            from tools.walkthroughs.text_entry import drawn_texts
            self.press('q')
            self.wait_until(lambda: any('STORE' in text for text in drawn_texts(self)),
                            'RAW CONVERSION preview', seconds=30)
            self.press('menu')

        def developed():
            from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile
            try:
                photos = saved_photos(self.board, strict=True, store=self.photo_store)
            except (CardBusy, CardUnavailable, InvalidFile):
                return None  # the camera is still writing the developed JPEG
            new = [entry for path, entry in photos.items() if path not in before]
            return new[0] if len(new) == 1 else None

        try:
            self.wait_until(lambda: developed() is not None,
                            'the JPEG the camera developed from the RAF', seconds=30)
        except Exception:
            menu = self.menu()
            self.guide.report['raw_develop_failure'] = dict(
                menu=dict(pointer=hex(menu['pointer']), menu_id=menu['menu_id'],
                          setting_id=menu['setting_id'],
                          rows=[row['value'] for row in menu['raw_items']]),
                page=[dict(key=row['key'], child=hex(row['child'])) for row in page['rows']],
                photos=sorted(saved_photos(self.board, strict=True, store=self.photo_store)))
            raise
        photo = developed()
        # Stock stays in playback after converting. S1 returns to shooting,
        # where playback of the developed JPEG starts (PLAY) as after a capture.
        self.half_press_shutter()
        self.guide.report.setdefault('raw_developments', []).append(
            dict(raw=raw['path'], photo=photo, playback=shown,
                 basis='Stock playback RAW CONVERSION from the recorded RAF'))
        return photo

    def _open_playback_list(self, pointer):
        """Open the stock PLAYBACK MENU list from playback, as MENU does there.

        The list opens from three playback tabs of the shared rail and has no
        catalog route, so a menu reference cannot enter it on its own."""
        for _ in range(4):
            if self.menu_active():
                menu = self.menu()
                if menu['pointer'] == pointer:
                    return
                if menu['pointer'] != self.address('tabs'):
                    raise RuntimeError(f"Playback MENU opened {menu['pointer']:#x}, not the PLAYBACK MENU list")
                self.press('right', navigation=True)
            else:
                self.press('menu', navigation=True)
        raise RuntimeError('Stock PLAYBACK MENU list did not open from playback')

    def enter_movie_playback(self, movie):
        from .movie_playback import enter
        return enter(self, movie)

    def pause_movie_playback(self):
        from .movie_playback import pause
        return pause(self)

    def stop_movie_playback(self):
        from .movie_playback import stop
        return stop(self)

    @_spanned('assertion')
    def enter_playback(self, photo):
        self.__dict__.pop('_movie_playback', None)
        from tools.walkthroughs.photos import playback_consumer, saved_photos
        photos = {entry['path'].upper(): entry for entry in saved_photos(self.board, strict=True, store=self.photo_store).values()}
        if photo['path'].upper() not in photos:
            raise ValueError('Requested photograph is not on the card')
        self._observe_playback_transfers()
        current = None
        previous_path = None

        def displayed():
            nonlocal current
            record = self.word(0x1907890)
            if not record:
                return False
            path = bytes(self.board.read_memory(record+0x20, 64, 0)).split(b'\0', 1)[0]
            path = path.decode('ascii', errors='replace').replace('\\', '/').upper()
            entry = photos.get(path)
            if (entry is None or path == previous_path
                    or playback_consumer(self, entry) is None):
                return False
            current = entry
            return True

        try:
            self.press('play')
            # PLAY opens the newest or previously viewed file. Traverse the
            # native DCF ring with LEFT, proving each decoded display before
            # another input; file ordering is not inferred from filenames.
            with self.pause_menu_probes(retain=self._playback_transfers.probes):
                for _ in range(len(photos)):
                    self.wait_until(displayed, 'stock playback decoding the selected JPEG', seconds=15)
                    if current['path'].upper() == photo['path'].upper():
                        break
                    previous_path = current['path'].upper()
                    self.press('left', navigation=True)
                else:
                    raise RuntimeError('Native playback did not reach the requested photograph')
            # A RAW binds its playback record before the still decoder writes the
            # record dimensions at +0x130, so wait for them before comparing.
            expected = self.playback_dimensions(photo)
            def measured():
                record = self.word(0x1907890)
                return bool(record) and struct.unpack(
                    '<2H', self.board.read_memory(record+0x130, 4, 0)) in expected
            try:
                self.wait_until(measured, 'the stock playback record dimensions of '
                                + photo['path'], seconds=30)
            except Exception:
                record = self.word(0x1907890)
                self.guide.report['playback_record'] = dict(record=record, expected=sorted(expected),
                    words=[] if not record else list(struct.unpack(
                        '<16H', self.board.read_memory(record+0x120, 32, 0))))
                raise
        except (RuntimeError, TimeoutError):
            from copy import deepcopy
            failure = dict(photo=photo,
                native_registers={kind: [node[0] for node in json.loads(self.board.native.device_states(kind))]
                         for kind in ('exr2-jpeg-decoder', 'exr2-isp-warp')},
                transfers=deepcopy(dict(decoder=vars(self._playback_transfers.decoder),
                    resize=vars(self._playback_transfers.resize))),
                display=self.session.state.get('display'))
            self.guide.report['playback_failure'] = failure
            (self.guide.output / 'playback-failure.json').write_text(
                json.dumps(failure, indent=2) + '\n')
            raise
        self._last_photo = photo
        shown = self.observe_playback(photo)
        # Intermediate reviews may use the camera's decoded EXIF preview.
        # Only a primary-JPEG consumer starts the final playback hold clock.
        self._playback_full_resolution = (dict(path=photo['path'],tick=self.board.virtual_ticks)
            if shown.get('full_resolution') else None)
        return shown

    @_spanned('assertion')
    def observe_playback(self, photo):
        """Read the current native photo consumer without advancing execution."""
        from tools.walkthroughs.photos import playback_consumer
        consumer = playback_consumer(self, photo)
        if consumer is None:
            from copy import deepcopy
            transfers = getattr(self, '_playback_transfers', None)
            self.guide.report['playback_failure'] = dict(photo=photo,
                transfers=None if transfers is None else deepcopy(dict(
                    decoder=vars(transfers.decoder), resize=vars(transfers.resize))),
                capture=(self.guide.report.get('captures') or [None])[-1])
            raise RuntimeError('Playback is not displaying the captured JPEG')
        # Matching stock accessors playback_record_get_width/height read the
        # bound record at +0x130/+0x132. Its selected path is copied at +0x20
        # by playback_read_path_source_metadata (0x1d25060).
        record = self.word(0x1907890)
        if not record:
            raise RuntimeError('Playback has no bound photo record')
        native_path = bytes(self.board.read_memory(record+0x20, 64, 0)).split(b'\0',1)[0].decode('ascii')
        path = native_path.replace('\\', '/')
        dimensions = struct.unpack('<2H', self.board.read_memory(record+0x130, 4, 0))
        if path.upper() != photo['path'].upper() or dimensions not in self.playback_dimensions(photo):
            raise RuntimeError(f'Playback record differs from captured JPEG: {path}, {dimensions}')
        return dict(path=path, native_path=native_path, dimensions=dimensions, **consumer)

    def playback_dimensions(self, photo):
        """The record dimensions stock may report: the file's own image, or the
        embedded preview it decodes for a RAW."""
        size = photo.get('dimensions') or (photo['width'], photo['height'])
        accepted = {tuple(size)}
        for preview in photo.get('previews') or ():
            if preview.get('width') and preview.get('height'):
                accepted.add((preview['width'], preview['height']))
        return accepted

    @_spanned('assertion')
    def photo_information_screen(self):
        """The stock photo-information screen now shown in playback, or None."""
        page = self.word(0x18d10c8) & 0xffff
        return {0xf8: 'UILIB_SUB_SCR_PLAYINFO', 0xf9: 'UILIB_SUB_SCR_PLAYINFO2'}.get(page)

    def show_photo_information(self):
        if not hasattr(self, '_last_photo'):
            raise RuntimeError('Photo information requires a captured photo in playback')
        self._capture(allow_selection_change=True, expected_pages=PLAYBACK_LCD_PAGES)
        def page_now():
            return self.word(0x18d10c8) & 0xffff
        page = page_now()
        from tools.walkthroughs.photos import playback_consumer
        with self.guide.action():
            with self._input():
                seen_pages = {page}
                for _ in range(len(PLAYBACK_LCD_PAGES)):
                    if page in (0xf8, 0xf9):
                        break
                    previous_page = page
                    self._tap(self._key_control('back'))
                    self.wait_until(lambda: page_now() != previous_page
                        and page_now() in PLAYBACK_LCD_PAGES,
                        'native playback display page', seconds=15)
                    page = page_now()
                    if page in (0xf8, 0xf9):  # Stock LCD PLAYINFO / PLAYINFO2.
                        break
                    if page in seen_pages:
                        break
                    seen_pages.add(page)
                else:
                    raise RuntimeError('DISP/BACK did not publish a native photo-information screen')
                if page not in (0xf8, 0xf9):
                    raise RuntimeError('DISP/BACK did not publish a native photo-information screen')
                # PLAYSTART first advances to PLAYMODE, which has no finished
                # OSD frame to capture. Keep that intermediate transition
                # inside the same action and wait for the information page's
                # JPEG consumer before the action captures its final screen.
                self.wait_until(lambda: playback_consumer(self, self._last_photo) is not None,
                                'photo-information display of the captured JPEG', seconds=15)
        self.wait_until(lambda: playback_consumer(self, self._last_photo) is not None,
                        'photo-information JPEG consumer after screen capture', seconds=15)
        self.check(self.session.sample(False))
        page = page_now()
        shown = self.observe_playback(self._last_photo)
        osd = self.word(0xc62dd0)
        if not osd:
            raise RuntimeError('Photo information has no published metadata')
        dimensions = struct.unpack('<2H', self.board.read_memory(osd+0x130, 4, 0))
        if dimensions != tuple(shown['dimensions']):
            raise RuntimeError('Photo-information dimensions differ from the bound photo')
        shown.update(info_display=True, info_page=page, dimensions=dimensions,
                     info_screen=('UILIB_SUB_SCR_PLAYINFO', 'UILIB_SUB_SCR_PLAYINFO2')[page-0xf8])
        self.guide.report.setdefault('photo_information', []).append(shown)
        return shown

    def show_photo_information_off(self):
        """DISP/BACK to a stock clean playback page, still showing the captured JPEG.

        The clean pages are the stock OSDOFF sub-screens: the firmware leaves the
        decoded photo on the video layer and stops drawing the OSD group, so the
        published frame is the picture alone. The page name is the OSD basis; the
        visible-pixel fraction proves the picture, not a cleared screen.
        """
        from io import BytesIO
        from PIL import Image
        photo = getattr(self, '_last_photo', None)
        if photo is None:
            raise RuntimeError('The information-off page requires a captured photo in playback')
        def page_now():
            return self.word(0x18d10c8) & 0xffff
        self._capture(allow_selection_change=True, expected_pages=PLAYBACK_LCD_PAGES)
        with self.guide.action():
            with self._input():
                seen = set()
                for _ in range(len(PLAYBACK_LCD_PAGES)):
                    page = page_now()
                    if page in PLAYBACK_CLEAN_PAGES:
                        break
                    if page in seen:
                        raise RuntimeError('DISP/BACK cycled without reaching clean playback')
                    seen.add(page)
                    self._tap(self._key_control('back'))
                    self.wait_until(lambda previous=page: page_now() != previous
                                    and page_now() in PLAYBACK_LCD_PAGES,
                                    'a stock playback display page', seconds=15)
                else:
                    raise RuntimeError('DISP/BACK did not reach clean playback')
        frame = self._capture(allow_selection_change=True, expected_pages=PLAYBACK_CLEAN_PAGES)
        shown = self.observe_playback(photo)
        with Image.open(BytesIO(frame.png())) as image:
            rgb = image.convert('RGB')
            pixels = rgb.width * rgb.height
            data = rgb.tobytes()
        visible = sum(1 for index in range(0, len(data), 3) if max(data[index:index + 3]) > 8)
        shown.update(page=page_now(), drawn=page_now(), osd_group=False,
                     osd_basis='Stock OSDOFF playback sub-screen',
                     visible_pixels=visible, pixels=pixels,
                     visible_fraction=visible / pixels,
                     photo_visible=visible * 2 > pixels)
        self.guide.report.setdefault('photo_information_off', []).append(shown)
        return shown

    def wait_until(self, predicate, description, *, seconds=3, until_tick=None,
                   track_frames=True, max_run_instructions=None, ignored_devices=()):
        from tools.walkthroughs.waits import wait_until
        return wait_until(self, predicate, description,
                          deadline=self.board.virtual_ticks + int(seconds*TICKS_PER_SECOND),
                          until_tick=until_tick, track_frames=track_frames,
                          max_run_instructions=max_run_instructions,
                          ignored_devices=ignored_devices)

    def _shooting_pages(self):
        mode = self.word(self.symbols['ui_input_settings'])
        display_mode = self.word(self.symbols['ui_input_settings'] + 0xf0)
        if mode == 0x1d:
            return (0x35, 0x36, 0x37)
        multi_exposure_pages = (0x4d, 0x4e, 0x4f) if display_mode == 2 else (0x4a, 0x4b, 0x4c)
        if mode == 0x1f:
            if display_mode == 5:
                return (0x50,)
            return multi_exposure_pages
        # A DRIVE selection can change record mode before its REC page changes.
        if self.render_probe()['current_page'] in multi_exposure_pages:
            return multi_exposure_pages
        # Native MOVIE preview publishes B2 after its REC-mode promotion.
        if mode == 0x2c:
            return (0xb2,)
        # Record mode 1 with SRAUTO enabled uses the SRAUTO REC pages.
        # The names map 47..52 to SRAUTO LCD/EVF/OSD_OFF variants; the info
        # panel shares page 80 with the other shooting display modes.
        if mode == 1 and self.word(self.symbols['ui_input_settings'] + 0xc) == 1:
            if display_mode == 2:
                return (0x32, 0x33, 0x34)
            if display_mode == 5:
                return (0x50,)
            return (0x2f, 0x30, 0x31)
        # SP_FIREWORKS has a dedicated REC page set even though its mode is
        # part of the broader scene-position range.
        if mode == 0x12:
            if display_mode == 2:
                return (0x47, 0x48, 0x49)
            if display_mode == 5:
                return (0x50,)
            return (0x44, 0x45, 0x46)
        # Scene positions (MODE_RECORD_SP_*, 5..28 and 47..59: the AUTO
        # lever's scenes, Low-Light among them) and Advanced Filter use the
        # native SP shooting page.
        if mode == 0x20 or 0x05 <= mode <= 0x1c or 0x2f <= mode <= 0x3b:
            if display_mode == 2:
                return (0x41,)
            if display_mode == 5:
                return (0x50,)
            return (0x3e,)
        # UILIB_SUB_SCR_RECMODE_INFO is a distinct native LCD page. BACK
        # may leave REC on this display variant while closing a menu; the
        # normal display-level pixel gate must qualify its opaque info panel.
        if self.word(self.symbols['ui_input_settings'] + 0xf0) == 5:
            return (0x50,)
        # Native OSD_OFF uses the landscape, portrait and wide clean scenes.
        if display_mode == 2:
            return (0x2c, 0x2d, 0x2e, 0x50)
        return (1, 0x29, 0x2a, 0x2b)

    _DISPLAY_LEVELS = {'standard': (0, 8), 'info_off': (2,), 'info_panel': (5,)}

    def display_levels(self):
        """The body's shooting display levels, in DISP/BACK order from standard."""
        return list(self._DISPLAY_LEVELS)

    def display_level(self):
        """The shooting display level the stock UI selected."""
        native = self.word(self.symbols['ui_input_settings'] + 0xf0)
        return next((level for level, modes in self._DISPLAY_LEVELS.items() if native in modes), None)

    def set_display_level(self, level):
        """Press DISP/BACK until the native display mode matches the request."""
        if level not in self._DISPLAY_LEVELS:
            raise ValueError('Unknown shooting display level: '+str(level))
        state = self.check(self.session.sample(False))
        if state['ui']['mode'] != self.catalog.modes['record'] or self.word(
                self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']):
            raise RuntimeError('Display level requires shooting view with the menu closed')
        address = self.symbols['ui_input_settings'] + 0xf0
        for _ in range(8):
            if self.display_level() == level:
                self._capture(allow_selection_change=True,
                              expected_pages=self._shooting_pages,
                              expected_display_mode=self.word(address))
                assert self.display_level() == level
                self.guide.report.setdefault('display_levels', []).append(dict(
                    level=level, native_mode=self.word(address)))
                return
            previous = self.word(address)
            self.press('back', navigation=True)
            self.wait_until(lambda: self.word(address) != previous,
                            'native display level after DISP/BACK')
        raise AssertionError('DISP/BACK did not select native display level '+level)

    def open_function_picker(self, pointer, control=None):
        # Stock ui_operation_kind_is_eligible (0x1042640) rejects Fn while
        # timer 53 owns the transient shooting display, including DISP/BACK.
        self.wait_until(lambda: not self.word(self.symbols['frame_policy'] + 0xc5bc + 53*4),
                        'stock Fn display timer gate')
        if self.focalized_ui_menu is None:
            return super().open_function_picker(pointer, control)
        # Name the stock view before the press: the press's own coverage
        # reads the screen it opened (_focal_fn_view).
        self._focal_fn_picker = dict(action=None, view=dict(pointer=pointer))
        display = self.focalized_ui_display
        if display is not None:
            generation = display.session_generation(self.board)
            frames = display.frame_count(self.board)
        self.press('fn') if control is None else self.tap_control(control)

        def stock_ready():
            menu = self.menu()
            return (self.menu_active()
                    and menu['pointer'] == pointer and menu['selected_item'] is not None
                    and bool(menu['raw_items']))

        def focal_picker():
            """The Focalized UI picker Fn opened, once laid out with its rows."""
            ui = self.focalized_ui_menu
            if not ui.open(self.board) or not ui.laid_out(self.board):
                return None
            description = ui.describe(self.board)
            menu = None if description is None else self._focalized_ui_screen(description)
            return (menu if menu is not None and focal_shown_picker(menu)
                    and menu['raw_items'] and menu['selected_item'] is not None else None)

        def opened():
            # Stock's view cannot show while Focalized UI owns the screen.
            if self.focalized_ui_menu.open(self.board):
                return focal_picker() is not None
            return stock_ready()

        self.wait_until(opened, 'function picker rows and cursor')
        menu = focal_picker()
        if menu is None:
            self._focal_fn_picker = None
            self._capture(allow_selection_change=True)
            assert stock_ready(), 'Native function picker changed during rendering'
            return
        if display is not None:
            # The picker is laid out before GL takes the output and shows
            # it; until then the screen is still stock's shooting display.
            baseline = display.minimum_frame_count(self.board, frames, generation)
            self.wait_until(lambda: display.presented_after(self.board, baseline)
                            and not display.assets_pending(self.board),
                            'Focalized UI function picker on screen')
        transport = self.symbols.get('x70_qfn_fn_view')

        def fn_setting():
            from tools.walkthroughs.native_settings import fn_picker as qfn_session
            return qfn_session(self, dict(menu, pointer=transport))['setting_id']

        self._focal_fn_picker['view'] = stock_view(
            menu, pointer, transport=transport, stock=self._stock_view, fn_setting=fn_setting)
        self._capture(allow_selection_change=True)
        current = focal_picker()
        assert current is not None and current['picker_action'] == menu['picker_action'], (
            'Focalized UI picker changed during rendering')

    def _stock_view(self, pointer):
        """A stock choice view's identity and option keys, in its table's order."""
        from emulator.viewer.stock_menu import descriptor
        view = descriptor(self.board.read_memory, pointer, self.catalog.menu_layout,
                          root_count=self.catalog.data['menus']['root_count'])
        return dict(view, keys=[row['value'] for row in view['raw_items']])

    def _focal_fn_stock_node(self, action):
        """The stock view the Fn press named, when `action` is the native
        FUNCTION picker it opened (FOCAL_STOCK_FN_PICKER): that picker lists
        the view's own table (stock_view)."""
        opened = getattr(self, '_focal_fn_picker', None)
        if (opened is None or opened['action'] != action
                or action & 0xFFFF != FOCAL_STOCK_FN_PICKER):
            return None
        return opened['view']['pointer']

    def _focal_fn_view(self, menu):
        """`menu` as the stock Fn view a Focalized UI picker shows in place of
        it, when the Fn press named that view and the picker is the one it
        opened; otherwise `menu` unchanged."""
        opened = getattr(self, '_focal_fn_picker', None)
        if opened is None or not focal_shown_picker(menu):
            return menu
        if opened['action'] is None:
            # The first picker after the press, which it opened. A FUNCTION
            # picker's action carries that open's generation; a shortcut's
            # names its row, and closing the menu ends the binding (menu).
            opened['action'] = menu['picker_action']
        if menu['picker_action'] != opened['action']:
            return menu
        return dict(menu, **opened['view'])

    def set_focus_mode(self, mode):
        # ui_name_mode_focus (matching stock 0x8b8fc8) combines the physical
        # selector with AF-area selection: four AF-S and four AF-C values.
        positions = {'mf':('M',(0,)), 'afs':('S',range(1,5)), 'afc':('C',range(5,9))}
        position, expected = positions[mode]
        with self.guide.action(navigation=True):
            self.set_control_position('focus_mode_selector', position,
                lambda: self.word(self.catalog.data['observation']['focus_mode']) in expected)
            self._capture(allow_selection_change=True)

    def set_control_position(self, control_id, position, result):
        """Move a positional control through the remote until ``result()`` holds.

        The recorded input spans the move until the stock result arrives."""
        with self._input():
            self.set_input(control_id, 'position', position=position, edge=True)
            self.wait_until(result, f'{control_id} {position} result')
            self._sample_recording(force=True)
            self.guide.input(self._presentation(control_id), False, self._seconds())

    def physical_controls(self):
        """The body catalog's physical controls, as the remote reads them."""
        self._remote()
        return self._remote_facts['physical_controls']['controls']

    def control_positions(self, control_id):
        """The body catalog's positions of a positional control, in order."""
        self._remote()
        return [dict(id=item['id'], label=item.get('label') or item['id']) for item in
                self._remote_facts['physical_controls']['controls'][control_id]['positions']]

    def control_position(self, control_id):
        """The control's current physical position, read through the remote."""
        from fujimod.remote import control
        return self._remote().blocking.read(control(control_id)).value.position

    FOCUS_RING = 'control_ring'

    def _select_focus_position(self, position):
        self.set_focus_mode({'M': 'mf', 'S': 'afs', 'C': 'afc'}[position])

    def tap_focus_lock(self):
        self.tap_control('af_ae_lock_button')

    def tap_control(self, name, *, navigation=False):
        """Press and release a physical body control through the remote."""
        with self.guide.action(navigation=navigation), self._input(movie_record_button=name == 'movie_record_button'):
            self._tap(name)
            self._capture(allow_selection_change=True)

    def hold_key(self, name, seconds):
        """Hold a physical key for `seconds` of camera time, then release it, without a capture."""
        if type(seconds) not in (int, float) or seconds <= 0:
            raise ValueError('A held key requires a positive duration')
        control_id = self._key_control(name)
        with self.guide.action(capture=False), self._input():
            self.set_input(control_id, 'pressed', edge=True)
            try:
                until = self.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
                self.wait_until(lambda: self.board.virtual_ticks >= until, 'held key: ' + name,
                                seconds=seconds + 1, until_tick=until, track_frames=False)
            finally:
                self.set_input(control_id, 'released', edge=False)

    def tap_physical(self, identifier, *, navigation=False, screens=None):
        """Press and release a body control and capture the result, as the other cameras do.
        The X70 capture finds its own screens, so ``screens`` selects nothing here."""
        del screens
        self.tap_control(identifier, navigation=navigation)

    def advance_ticks(self, ticks):
        """Run the camera for `ticks` of guest time with no input."""
        target = self.board.virtual_ticks + ticks
        self.wait_until(lambda: self.board.virtual_ticks >= target, 'declared input time',
                        seconds=ticks / TICKS_PER_SECOND + 1, until_tick=target)

    def queue_key(self, name):
        """Close and open a key's contact now, without waiting for readiness or for stock to
        read either edge."""
        from emulator.testbed.contact_inputs import ContactInputs
        from tools.raw_exposure.remote import connect_controls
        self._remote()  # the remote installs the body's contact panel
        contacts = ContactInputs(self.board, driver=connect_controls(self.board),
                                 ready=self._contact_ready, advance=self.advance_ticks)
        contacts.pulse(self._key_control(name))

    def _contact_ready(self, control_id, deadline):
        from fujimod.remote import control
        self._remote().blocking.wait_until_ready(deadline=deadline, control=control(control_id))

    def hold_until(self, name, predicate):
        """Hold a physical key until its native UI destination is ready."""
        control_id = self._key_control(name)
        def reached():
            ui = self.focalized_ui_menu
            if ui is not None and ui.open(self.board):
                screen = ui.describe(self.board)
                return screen is not None and predicate(screen.model())
            return predicate(self.menu())

        with self.guide.action(navigation=True), self._input():
            self.set_input(control_id, 'pressed', edge=True)
            try:
                self.wait_until(reached, 'held key destination: ' + name)
            finally:
                self.set_input(control_id, 'released', edge=False)
            self.start_scene()
            self._capture(allow_selection_change=True)

    def _shutter_stages(self):
        """``stage`` for physical_shutter: one recorded press spans the stages."""
        self._shutter_input = None
        pressed = False
        def stage(name):
            nonlocal pressed
            first, pressed = not pressed, True
            released = name == 'released'
            applied = self.set_input('shutter_button', 'released' if released else 'stage', stage=None if released else name,
                            edge=True if first else False if released else None)
            if first:
                self._shutter_input = self.input_index
            return applied
        return stage

    def half_press_shutter(self, *, capture=True):
        """Pulse S1 through the remote without taking a shot.

        A caller whose next step photographs the same screen passes False,
        so the press does not spend a frame on it."""
        active_address = self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']
        qfn = self.inventory.qfn
        q_return = bool(qfn and self.word(qfn['session']) ==
                        self.catalog.data['observation']['q_display_session']
                        or self.word(0x18d10c8) & 0xffff == Q_LCD_PAGE)
        # A menu over REC: stock's cursor, or a mod canvas (TONE CURVE) that
        # keeps the menu's scene with the cursor closed.
        probe = self.render_probe()
        menu_open = (not q_return and probe.get('ui_mode') == self.catalog.modes['record'] and (
            self.word(active_address) or probe['current_page'] not in
            self._shooting_pages() + MOVIE_RECORDING_PAGES))
        stage = self._shutter_stages()
        with self.guide.action(capture=capture), self._input():
            stage('half_press')
            try:
                if q_return:
                    # S1's IRQ/debounce precedes the asynchronous Q close.
                    # Keep the physical half-press until the native controller
                    # has ended its staged transaction before reading the
                    # shooting page's consecutive stock display commits.
                    self.wait_until(lambda: not self.word(active_address)
                                    and (not qfn or not self.word(qfn['session'])),
                                    'Q shutter return and staged commit')
            finally:
                stage('released')
            # S1 over a menu closes its cursor first; stock switches its
            # scene from the menu's (0x8b) to the shooting page up to ~0.3 s
            # later. Live view is already quiet in between, so a settled
            # scanout alone can be taken while the scene is still the menu's.
            # Once the cursor has closed, require the shooting page.
            menu_return = None if not menu_open else (
                lambda: None if self.word(active_address) else self._shooting_pages())
            if capture:
                self._capture(allow_selection_change=True,
                              expected_pages=self._shooting_pages if q_return else menu_return)

    def acquire_focus(self):
        """Hold S1 until stock's autofocus verdict for this press is in focus, then release."""
        from emulator.viewer.focus_verdict import hold_until_focused
        with self.guide.action(), self._input():
            verdict = hold_until_focused(self)
            self._capture(allow_selection_change=True)
        return verdict

    def hold_half_press_shutter(self, seconds):
        """Hold S1 for `seconds` of camera time, as while waiting for focus, then release."""
        stage = self._shutter_stages()
        with self.guide.action(), self._input():
            stage('half_press')
            try:
                until = self.board.virtual_ticks + int(seconds*TICKS_PER_SECOND)
                self.wait_until(lambda: self.board.virtual_ticks >= until, 'held half-press',
                                seconds=seconds + 1, until_tick=until)
            finally:
                stage('released')
            self._capture(allow_selection_change=True)

    def shooting_display(self):
        """Whether stock's current overlay scene is a shooting page."""
        return self.render_probe()['current_page'] in self._shooting_pages()

    def connect_hdmi(self):
        from importlib import import_module
        output=import_module('decomp.mods.hdmi-rec.walkthroughs.output')
        output._declare_sink(self,self.guide)
        with self.guide.step('Connect HDMI for live shooting'):
            output._connector(self,self.guide,connected=True,predicate=lambda:output._live_view_ready(self))
            self.check_hdmi(live=True)

    def check_hdmi(self,*,live):
        from importlib import import_module
        output=import_module('decomp.mods.hdmi-rec.walkthroughs.output')
        frame=output._hdmi_frame(self,self.guide,live=live)
        (self.output/('hdmi-live.png' if live else 'hdmi-menu.png')).write_bytes(frame.png)
        return frame

    def menu(self):
        """The visible owner's menu observation, including editors and rails."""
        q_screen = self._focalized_q_screen()
        if q_screen is not None:
            return q_screen
        if self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board):
            return self._focalized_ui_screen(self._focalized_ui_description())
        self._focalized_ui_published = None
        if getattr(self, '_focal_fn_picker', None) and self._focal_fn_picker['action'] is not None:
            # Focalized UI closed the picker Fn opened.
            self._focal_fn_picker = None
        menu = super().menu()
        if (menu['menu_id'] == self.catalog.grid['menu_code']
                or menu['pointer'] == self.address('edit_quick_menu')):
            menu.update(screen_kind='grid', columns=self.catalog.grid['columns'],
                        wraps_navigation=False,
                        visible_indices=[row['index'] for row in menu['raw_items']])
        return menu

    def _focalized_q_screen(self):
        """Read Focalized Quick Menu's grid and assignment pages.

        A build with a native Q cursor can still use the stock grid model.
        Assignment pages always use the app's published focus and choices."""
        ui = self.focalized_ui_menu
        if ui is None or not ui.q_observed() or not ui.native_q(self.board):
            return None
        page = ui.q_page(self.board)
        if page == 0 and not self._q_uses_native_cursor():
            return self._focalized_q_tiles(ui)
        return ui.q_screen(self.board, pointer=self.address('edit_quick_menu'),
                           grid=self.catalog.grid)

    def _q_uses_native_cursor(self):
        return (self.focalized_ui_menu is not None and self.focalized_ui_menu.native_q(self.board)
                and self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']))

    def menu_matches(self, pointer):
        q_screen = self._focalized_q_screen()
        if q_screen is not None:
            return pointer == q_screen['pointer']
        if self.focalized_ui_menu is not None:
            if self.focalized_ui_menu.open(self.board):
                description = self.focalized_ui_menu.describe(self.board)
                return description is not None and self._focalized_ui_node(description) == pointer
            if self.focalized_ui_menu.entering(self.board):
                return False
            if (self.focalized_ui_display is not None and self.focalized_ui_display.owns_display(self.board)
                    and not self.focalized_ui_menu.native_q(self.board)):
                return False
            if self.focalized_ui_menu.stock_shown(self.board):
                probe = self.render_probe()
                return probe['menu_pointer'] == pointer and probe['ui_idle']
        return super().menu_matches(pointer)

    def _native_menu_row(self, menu, index):
        from .menu_rows import native_menu_row
        return native_menu_row(self, menu, index)

    def _shown_menu_rows(self, rows):
        from emulator.testbed.guest_calls import guest_call

        shown, registered = self.symbols['x70_menu_item_shown'], self._nodes()
        return [row for row in rows if row['address'] in registered
                and guest_call(self.board, shown, row['address'])]

    def _mod_menu_label(self, item):
        from .menu_rows import computed_menu_label
        return computed_menu_label(self, item)

    def _focalized_ui_node(self, description):
        """The node a Focalized UI screen shows, a FUNCTION picker's stock view included."""
        if getattr(self, '_focal_fn_picker', None) is None:
            return description.node
        return self._focalized_ui_screen(description)['pointer']

    def _focalized_ui_screen(self, description):
        return self._focal_fn_view(description.model())

    def _focalized_ui_description(self):
        """Focalized UI's screen on top. While Focalized UI rewrites it, the last
        complete one: callers include wait predicates, which cannot wait."""
        description = self.focalized_ui_menu.describe(self.board)
        if description is not None:
            self._focalized_ui_published = description
            return description
        if getattr(self, '_focalized_ui_published', None) is not None:
            return self._focalized_ui_published
        found = {}

        def published():
            found['description'] = self.focalized_ui_menu.describe(self.board)
            return found['description'] is not None

        self.wait_until(published, 'the Focalized UI menu description', seconds=15,
                        track_frames=False)
        self._focalized_ui_published = found['description']
        return found['description']

    def _focalized_ui_enter_root(self, root):
        """Open MENU and route GL's root, or return False for a stock menu."""
        for _ in range(8):
            if self.focalized_ui_menu.open(self.board):
                break
            self._wait_menu(lambda state: state['navigation']['ready']
                            and not state['ui']['busy'] and not state['ui']['pending'])
            if self.focalized_ui_menu.closed(self.board) and self.menu_is_open():
                return False
            if self.focalized_ui_menu.stock_shown(self.board):
                # A stock screen Focalized UI opened: MENU/OK would act on it.
                self.press('back', navigation=True)
                continue
            if not self.focalized_ui_menu.entering(self.board):
                from tools.walkthroughs.waits import wait_focalized_ui_started
                wait_focalized_ui_started(self)
                self.press('menu', navigation=True)
            self.wait_until(lambda: self.focalized_ui_menu.describe(self.board) is not None
                            or self.focalized_ui_menu.closed(self.board) and self.menu_is_open(),
                            'menu renderer after MENU', seconds=15, track_frames=False)
        else:
            raise AssertionError('Could not return to the Focalized UI menu')
        moved = False
        for _ in range(40):
            description = self._focalized_ui_description()
            hint = getattr(self, '_focalized_ui_root_hint', None)
            target_tab = self.focalized_ui_menu.root_tab(self.board, *hint) if hint and hint[0] == root else None
            if description.popup or description.editor or description.depth > 1:
                if description.popup and self._await_list_gone():
                    continue
                self._focalized_ui_navigate('back')
            elif not description.rail and description.node == root:
                if moved:
                    self._navigation_destination()
                return True
            elif (description.rail and description.node == root and
                  target_tab in (None, description.tab)):
                self._focalized_ui_navigate('right')
            elif not description.rail:
                # A stock-owned page can be the app's depth-one screen. It
                # has no rail: BACK returns to its stock parent, while LEFT
                # leaves the screen unchanged.
                tabs = self.focalized_ui_menu.root_tabs(self.board, description.node)
                self._focalized_ui_navigate('back' if tabs == [] else 'left')
            elif target_tab is not None and description.tab != target_tab:
                up = (description.tab - target_tab) % description.tab_count
                down = (target_tab - description.tab) % description.tab_count
                self._focalized_ui_navigate('down' if 2 * down < up else 'up')
            else:
                # The rail holds both roots' tabs: select one of `root`'s.
                # UP stays on the rail; DOWN leaves it and needs LEFT before
                # another tab move. Count both keys for the shortest route.
                tabs = ([target_tab] if target_tab is not None else
                        self.focalized_ui_menu.root_tabs(self.board, root))
                if not tabs:
                    raise AssertionError('Focalized UI rail offers no tab of the requested root')
                up = min((description.tab - tab) % description.tab_count for tab in tabs)
                down = min((tab - description.tab) % description.tab_count for tab in tabs)
                self._focalized_ui_navigate('down' if 2 * down < up else 'up')
            moved = True
        raise AssertionError('Could not reach the Focalized UI menu root')

    def _await_list_gone(self):
        """A list the menu is moving out is still reported until it has gone
        (MenuStack.c, Focalized_MenuObservation_stack), while the page beneath
        it already takes the keys: BACK on the reported list would leave that
        page. When the published list is leaving, waits for it to go and
        answers True; a list that is open is left to the caller."""
        menu = self.focalized_ui_menu
        if menu is None:
            return False

        def settled():
            # Mid-write the menu says nothing of the list: that is not "gone".
            return not menu.open(self.board) or menu.popup_state(self.board) is not None

        self.wait_until(settled, 'what the menu presents', seconds=5, track_frames=False)
        if not menu.popup_leaving(self.board):
            return False
        self.wait_until(lambda: settled() and not menu.popup_leaving(self.board),
                        'a leaving list to go', seconds=5, track_frames=False)
        # The screen read while the list was leaving is no longer the one on top.
        self._focalized_ui_published = None
        return True

    def _focalized_ui_navigate(self, key):
        """Await a native GL menu transition inside its input scope. Intermediate
        moves need the published cursor, while the destination needs pixels."""
        # A change GL has yet to lay out would read as this key's effect.
        self.wait_until(lambda: self.focalized_ui_menu.laid_out(self.board),
                        'Focalized UI layout before ' + key, seconds=15, track_frames=False)
        before = self._focalized_ui_description()
        def position(description):
            # Scroll animation updates the visible window and tab badge too;
            # neither proves that the key reached the menu's input handler.
            return (description.node, description.cursor, description.popup,
                    description.editor, description.rail, description.depth,
                    description.tab if before.rail else None,
                    description.kind,
                    tuple((row.key, row.current_value, row.checked) for row in
                          description.rows[:description.count]))
        previous = position(before)
        destination = (before.rows[before.cursor].child
            if key == 'right' and not before.rail and not before.popup and not before.editor
            and before.kind != 'grid'  # RIGHT moves between tiles.
            and before.cursor < before.count else 0)
        def moved():
            current = self.focalized_ui_menu.describe(self.board)
            if current is not None:
                return (current.node == destination if destination else position(current) != previous)
            if self.focalized_ui_menu.native_q(self.board):
                return True
            # YIELDING publishes an intent, before stock receives its new
            # cursor. A root reload can also expose stock's retained root;
            # neither is arrival at the row's destination.
            if self.focalized_ui_menu.stock_shown(self.board):
                if self.focalized_ui_display is not None and self.focalized_ui_display.owns_display(self.board):
                    return False
                return (super(X70Camera, self).menu()['pointer'] == destination
                        if destination else True)
            return (self.menu_matches(destination) if destination
                    else self.focalized_ui_menu.closed(self.board))
        with self.guide.action(navigation=True, capture=False), self._input():
            self._tap(self._key_control(key))
            try:
                self.wait_until(moved, 'Focalized UI navigation after ' + key,
                                seconds=15, track_frames=False)
            except TimeoutError as error:
                current = self.focalized_ui_menu.describe(self.board)
                raise TimeoutError(
                    f'{error}; phase={self.word("Focalized_sessionPhase")}, '
                    f'destination={destination:#x}, before={previous[:8]}, '
                    f'now={position(current)[:8] if current is not None else None}') from error
        return self.check(self.session.sample(False))

    def _stock_navigate(self, key):
        """Await the stock cursor/parent handoff without capturing an intermediate row."""
        def position(probe):
            return (probe['menu_pointer'], probe['cursor'], probe.get('subcursor'),
                    probe['ui_mode'], self.word(
                        self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']))
        before = position(self.render_probe())
        def moved():
            probe = self.render_probe()
            return probe['ui_idle'] and position(probe) != before
        with self.guide.action(navigation=True, capture=False), self._input():
            self._tap(self._key_control(key))
            self.wait_until(moved, 'stock menu navigation after ' + key)
        return self.check(self.session.sample(False))

    def _activate_menu_row(self, destination):
        if self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board):
            self.wait_until(lambda: self.focalized_ui_menu.laid_out(self.board),
                            'Focalized UI layout before activation', seconds=15, track_frames=False)
        return super()._activate_menu_row(destination)

    def open_menu_item(self, name):
        if self.focalized_ui_menu is None:
            return super().open_menu_item(name)
        with self._focalized_ui_navigation():
            if self._select_relocated_menu_record(name):
                row = self.menu()['selected_item']
                self._activate_menu_row(row['child_pointer'] or None)
                return
            return super().open_menu_item(name)

    def _select_relocated_menu_record(self, name):
        if not isinstance(name, str) or name not in self.symbols:
            return False
        address = self.symbols[name]
        if address not in self.inventory.items:
            return False
        from tools.walkthroughs.menu_labels import select_relocated_record
        return select_relocated_record(self, address)

    def select_menu_item(self, name):
        if self.focalized_ui_menu is None:
            return super().select_menu_item(name)
        previous = getattr(self, '_focalized_ui_root_hint', None)
        self._focalized_ui_root_hint = self._focalized_ui_selection_root(name) or previous
        try:
            with self._focalized_ui_navigation():
                return self._select_focalized_ui_menu_item(name)
        finally:
            self._focalized_ui_root_hint = previous

    def _focalized_ui_selection_root(self, name):
        """The first stock root row on a declared item's actual ancestry."""
        if not isinstance(name, str):
            return None
        item = self.inventory.items[self.symbols[name]]
        seen = set()
        while item['parent_item']:
            parent = item['parent_item']
            if parent in seen:
                raise ValueError('Mod menu parent cycle')
            seen.add(parent)
            item = self.inventory.items[parent]
        root, key = item['parent'], item['key']
        stock = self._menu_references().stock
        seen = set()
        while root in stock.nodes:
            if root in seen:
                raise ValueError('Stock menu parent cycle')
            seen.add(root)
            code = stock.nodes[root]['code']
            if code in self.catalog.root_routes and stock.roots[code] == root:
                return root, key
            opener = stock.opener(root)
            if opener is None:
                return None
            root, key = opener
        return None

    def _select_focalized_ui_menu_item(self, name):
        if self._select_relocated_menu_record(name):
            self._navigation_destination()
            return
        moved = False
        if self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board) and isinstance(name, str):
            item = self.inventory.items[self.symbols[name]]
            parent = self._nodes().get(item['parent_item']) if item['parent_item'] else item['parent']
            # A sibling row often lives just behind the current picker. Keep
            # the nearest matching ancestor instead of reopening its full route.
            for _ in range(40):
                # BACK can end the session: after MENU STYLE selects a stock
                # style, Focalized UI hands the menu to the stock tree.
                if not self.focalized_ui_menu.open(self.board):
                    break
                description = self._focalized_ui_description()
                if not description.popup and not description.editor and description.node == parent:
                    break
                if not description.popup and not description.editor and description.depth <= 1:
                    break
                if description.popup and self._await_list_gone():
                    # The list was only leaving; the page beneath is the one
                    # to route from.
                    continue
                self._focalized_ui_navigate('back')
                moved = True
            else:
                raise AssertionError('Could not leave the Focalized UI submenu')
        result = super().select_menu_item(name)
        if moved:
            self._navigation_destination()
        return result

    def shooting_menu(self):
        if self.focalized_ui_menu is None or not self._focalized_ui_enter_root(self.address('shooting')):
            return super().shooting_menu()

    def setup_menu(self):
        if self.focalized_ui_menu is None or not self._focalized_ui_enter_root(self.address('setup')):
            return super().setup_menu()

    def menu_active(self):
        ui = self.focalized_ui_menu
        return (ui is not None and (ui.open(self.board) or ui.native_q(self.board))
                or super().menu_active())

    def menu_is_open(self):
        if self.focalized_ui_menu is not None and (self.focalized_ui_menu.open(self.board)
                                                  or self.focalized_ui_menu.native_q(self.board)):
            return True
        if (self.focalized_ui_display is not None and self.focalized_ui_display.owns_display(self.board)
                and not self.focalized_ui_menu.native_q(self.board)):
            return False  # The display is entering or retiring; no menu is published.
        if not super().menu_is_open():
            return False
        if self.menu()['pointer'] != self.address('shooting'):
            return True
        # Q's S1 teardown can retain an active shooting-root cursor over
        # live view. Require the root's actual RAM paint before skipping MENU.
        from .menu_pixels import root_menu_pixels
        buffer = self.osd_memory.read_buffer(self.osd_memory.lcd_instance())
        return buffer is not None and root_menu_pixels(buffer.image())['passed']

    def advance(self, instructions):
        if type(instructions) is not int or instructions < 0:
            raise ValueError('Instruction budget must be a nonnegative integer')
        while instructions:
            count = min(instructions, 1_000_000)
            self.check(self.session.run({'limit': count, 'pixels': False}))
            instructions -= count

    def _wait_menu(self, predicate):
        # Native cursor activation precedes the remaining construction stores
        # in the main UI task. Wait for its queue handoff before using the row.
        return super()._wait_menu(lambda state: self.render_probe()['ui_idle'] and predicate(state))

    def _navigate_menu_key(self, key):
        if self._focalized_q_screen() is not None:
            return self._focalized_q_navigate(key)
        if self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board):
            return self._focalized_ui_navigate(key)
        return self._stock_navigate(key)

    def _focalized_q_navigate(self, key):
        """Move inside the Quick Menu app and wait for its published focus."""
        def position():
            menu = self.menu()
            return (menu['pointer'], menu['menu_id'], menu['cursor'])
        before = position()
        with self.guide.action(navigation=True, capture=False), self._input():
            self._tap(self._key_control(key))
            self.wait_until(lambda: position() != before, 'Q page navigation after ' + key)
        return self.check(self.session.sample(False))

    def until(self, key, predicate, limit=50):
        moved = False
        for _ in range(limit):
            if predicate(self.menu()):
                if moved:
                    self._navigation_destination()
                return
            self._navigate_menu_key(key)
            moved = True
        if not predicate(self.menu()):
            raise AssertionError(f'Navigation exhausted {limit} {key} inputs: {self.menu()}')
        if moved:
            self._navigation_destination()

    def dial(self, direction=1):
        if type(direction) is not int or direction not in (-1, 1):
            raise ValueError('Dial direction must be -1 or 1')
        with self.guide.action():
            self._dial(direction)

    def _dial(self, direction):
        with self._input():
            # Rotary choices retain the Q cursor and page while changing
            # their value. The previous display completion cannot qualify
            # the new label; observe a fresh wait during this input.
            q = self.inventory.qfn
            in_q = q and self.word(q['session']) == self.catalog.data['observation']['q_display_session']
            before = self._q_values() if in_q else None
            self.turn_control('command_control', direction)
            if in_q:
                self.wait_until(lambda: self._q_values() != before, 'native Q rotary choice')
            self._capture(allow_selection_change=True)

    def turn_control(self, control_id, steps, result=None, *, attempts=1, seconds=3):
        """Turn a dial or ring ``steps`` steps through the remote as one recorded input.

        With ``result``, the input lasts until ``result()`` holds; a turn the
        stock decoder spends without acting is repeated up to ``attempts`` times."""
        for attempt in range(attempts):
            self.set_input(control_id, 'turn', steps=steps, edge=True if attempt == 0 else None)
            if result is None:
                break
            try:
                self.wait_until(result, f'{control_id} turn result', seconds=seconds)
                break
            except AssertionError:
                if attempt + 1 == attempts:
                    raise
        self._sample_recording(force=True)
        self.guide.input(self._presentation(control_id, steps), False, self._seconds())

    def media_ownership(self, frame):
        from .media_ownership import observe
        return observe(self, frame)

    def capture(self,*,pixels=None):
        frame = self._capture() if pixels is None else self._capture(pixels=pixels)
        from tools.walkthroughs.media_policy import observe_capture
        observe_capture(self, frame)
        from tools.walkthroughs.screens import record_screen
        record_screen(self, frame)
        return frame

    def _walkthrough_screens(self):
        """Observe X70 menu/Q identity at a settled screenshot boundary."""
        gl_open = self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board)
        active = gl_open or self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
        if self.inventory.canvas and not active:
            canvas = self._canvas_screen()
            if canvas:
                from tools.walkthroughs.canvas_inline import screens as inline_screens
                # The canvas owns the picture. Compare the same raw stock
                # cursor fields the display receipt uses even when stock has
                # no active menu and menu() reports a cursor of None.
                context = self.render_wait_probe()
                return (dict(pointer=context['menu_pointer'], cursor=context['cursor']),
                        [('canvas', canvas['identity'], canvas['screen']), *inline_screens(self, canvas['host'], canvas['screen'])])
        if not active:
            return None
        menu, observed = self.menu(), []
        from ..dialog_memory import owned_review
        if not gl_open and owned_review(self) is not None:
            # The review owns the visible rows. Its retained Q/Fn/list
            # cursor supplies no illustrated parent-option coverage.
            return menu, observed
        qvalues = {} if gl_open else self._q_values()
        if qvalues:
            if self.guide.report['captures'][-1]['current_page'] != Q_LCD_PAGE:
                raise RuntimeError('Q values lack a published Q screen')
            observed.extend(('q', self.inventory.items[owner]['identity'], value)
                            for owner, value in qvalues.items()
                            if ('q', self.inventory.items[owner]['identity'], value) in self.inventory.screen_requirements)
        else:
            nodes = self._nodes()
            from tools.walkthroughs.screens import hidden_rows
            observed.extend(hidden_rows(self, menu, nodes))
            shown = [row['value'] for row in menu['raw_items']
                     if row['index'] in menu['visible_indices']]
            for owner, item in self.inventory.items.items():
                native = item.get('native')
                parent = item.get('parent') or nodes.get(item.get('parent_item'))
                if (parent == menu['pointer'] and item['key'] in shown
                        and ('row', item['identity'], 0) in self.inventory.screen_requirements):
                    observed.append(('row', item['identity'], 0))
                if item['choice_capacity'] and not menu.get('selected_item'):
                    continue
                choice = menu['selected_item']['value'] if item['choice_capacity'] else 0
                if native:
                    if native['node'] != menu['pointer'] or native['surface_name'] == 'q':
                        continue
                    from tools.walkthroughs.native_settings import option
                    choice = option(native, choice)
                identity = ('menu', item['identity'], choice)
                if identity not in self.inventory.screen_requirements:
                    continue
                if (nodes.get(owner) == menu['pointer'] or item.get('stock_node') == menu['pointer']
                        or (not gl_open and not native and self.inventory.qfn and self.word(self.inventory.qfn['session']) == self.catalog.data['observation']['fn_assignment_session']
                            and self.setting_id(item) == menu['setting_id'])):
                    observed.append(identity)
        return menu, observed

    @_spanned('capture')
    def _capture(self, *, allow_selection_change=False, expected_pages=None, expected_display_mode=None,
                 selection_guard=None,pixels=None):
        from .input_readiness import OV48B_OBJECT_LISTS, record_parameters_pending
        from ..menu_animation import animation_state
        from tools.walkthroughs.display import (
            SettledDisplay, presented_frames, settled_scanout_frame,
        )
        menu = getattr(self, 'focalized_ui_menu', None)
        if menu is not None and (overflows := menu.input_overflows(self.board)):
            raise RuntimeError(f'Focalized UI delivered {overflows} key events late: they found '
                               'its frame step or a draw holding the tree')
        if (expected_pages is None
                and not (self.focalized_ui_menu is not None and self.focalized_ui_menu.open(self.board))
                and self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
                and self.menu()['menu_id'] == self.catalog.grid['menu_code']):
            from .dialog_review import quick_menu_parent_pages
            expected_pages = lambda: quick_menu_parent_pages(self, Q_LCD_PAGE)
        from .dialog_review import capture_pages
        parent_pages = expected_pages
        expected_pages = lambda: capture_pages(self, parent_pages)
        output = getattr(self, '_selected_output', 'lcd')
        boundary = self.board.execution_boundary()
        cached = getattr(self, '_qualified_capture', None)
        if (cached is not None and cached['boundary'] == boundary and cached['output'] == output
                and not (self.focalized_ui_menu is not None and self.focalized_ui_menu.native_q_pending(self.board))):
            probe = self.render_probe()
            context = tuple(probe.get(name) for name in ('menu_pointer', 'cursor', 'subcursor', 'current_page'))
            controls = self.board.native.control_state()
            pages = expected_pages() if callable(expected_pages) else expected_pages
            requested_mode = expected_display_mode() if callable(expected_display_mode) else expected_display_mode
            display_mode = self.word(self.symbols['ui_input_settings'] + 0xf0)
            if (cached['context'] == context and cached['controls'] == controls
                    and (pages is None or probe['current_page'] in pages)
                    and (requested_mode is None or requested_mode == display_mode)):
                selection_pixels = cached['selection_pixels']
                if requested_mode is not None and selection_pixels is None:
                    selection_pixels = self.catalog.implementation('frame_pixels')(self, cached['png'])
                    if selection_pixels is None:
                        from .shooting_pixels import display_level_pixels
                        selection_pixels = display_level_pixels(cached['png'], mode=requested_mode)
                if (selection_pixels is None or selection_pixels['passed']) and (
                        pixels is None or pixels(cached['png'])):
                    if selection_guard is not None and not selection_guard():
                        raise RuntimeError('Native menu left its required screenshot context')
                    return cached['frame']
        focalized_ui_menu = getattr(self, 'focalized_ui_menu', None)
        focalized_ui_display = getattr(self, 'focalized_ui_display', None)
        def selection(probe, previous=None):
            # While Focalized UI owns the display its menu is the selection on
            # screen (none while it enters); stock's cursor behind it can
            # change without changing the picture.
            if focalized_ui_menu is not None and focalized_ui_menu.native_q(self.board):
                q = self._focalized_q_screen()
                if q is not None:
                    return (q['pointer'], q['cursor'], probe['current_page'], probe.get('subcursor'))
                return (probe['menu_pointer'], probe['cursor'], probe['current_page'], probe.get('subcursor'))
            if focalized_ui_display is not None and focalized_ui_display.owns_display(self.board):
                if focalized_ui_menu is None or not focalized_ui_menu.open(self.board):
                    return previous
                modal = focalized_ui_menu.modal(self.board)
                if modal is not None and modal.keyboard:
                    # A recipe refresh can rebuild the page behind a keyboard.
                    # Keep checking the foreground selection while it is open.
                    keyboard = (modal.key, bytes(modal.title.utf8), bytes(modal.text.utf8))
                    return ('keyboard', keyboard, None)
                description = focalized_ui_menu.describe(self.board)
                if description is None or not description.count:
                    return previous  # entering, or mid-write
                return (description.node, description.cursor, None)
            return (probe['menu_pointer'], probe['cursor'], probe['current_page'], probe.get('subcursor'))
        before = self.render_probe()
        context = selection(before)
        start, probe = self.board.instructions, 0
        self._selection_pixels_rejection = None
        rejected_frame = None
        scene_rejection = None
        deadline = self.board.virtual_ticks + CAPTURE_TIMEOUT_TICKS
        settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
        selection_pixels = None
        observed_display_frame = None
        trace = dict(gates={}, last=None)
        self.guide.report['capture_wait'] = trace
        def trace_gate(gate, **details):
            trace['gates'][gate] = trace['gates'].get(gate, 0) + 1
            construction = getattr(self, '_overlay_construction', None)
            trace['last'] = dict(gate=gate, probe=after,
                construction_return=None if construction is None else construction.receipt(),
                settled_display=settled.metadata(output),
                animation=animation, recording_pending=recording_pending, packet_consumed=consumed,
                **details)
            if sum(trace['gates'].values()) in (1000, 5000):
                print('Capture wait: ' + json.dumps(trace['last']), flush=True)
        def qualify_osd(candidate):
            nonlocal rejected_frame, selection_pixels
            selection_pixels = self.catalog.implementation('frame_pixels')(self, candidate['png'])
            display_mode = expected_display_mode() if callable(expected_display_mode) else expected_display_mode
            if display_mode is not None and selection_pixels is None:
                from .shooting_pixels import display_level_pixels
                selection_pixels = display_level_pixels(candidate['png'], mode=display_mode)
            if selection_pixels is not None and not selection_pixels['passed']:
                self._selection_pixels_rejection = selection_pixels
                rejected_frame = dict(selected=candidate,instructions=self.board.instructions,
                                      virtual_ticks=self.board.virtual_ticks)
                return False
            if pixels is not None and not pixels(candidate['png']):
                rejected_frame=dict(selected=candidate,instructions=self.board.instructions,
                    virtual_ticks=self.board.virtual_ticks)
                return False
            return True
        def ready():
            nonlocal context, after, animation, recording_pending, packet, consumed
            nonlocal rejected_frame, scene_rejection, selection_pixels, settled, observed_display_frame
            if selection_guard is not None and not selection_guard():
                raise RuntimeError('Native menu left its required screenshot context')
            number = presented_frames(self, output)
            if number == observed_display_frame:
                return None
            # Read readiness once per actual display frame. On intervening
            # wakeups only display timing is a dependency, so unrelated UI
            # queue writes cannot repeatedly restart this observation.
            observed_display_frame = number
            owns_focalized_ui_display = (focalized_ui_display is not None
                and focalized_ui_display.owns_display(self.board))
            # Read fresh UI state at each display wakeup. Its unrelated queue
            # traffic cannot settle pixels and need not wake the frame wait;
            # native construction and idle checks below still gate acceptance.
            after = self.render_wait_probe()
            if (allow_selection_change and after.get('ui_mode') == self.catalog.modes['record']
                    and (after.get('ui_busy') or after.get('ui_pending'))
                    and (before.get('ui_mode') == self.catalog.modes['setup'] or not
                         self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']))):
                self.start_scene()
            current = selection(after, context)
            if current != context:
                if not allow_selection_change and context is not None and current[:2] != context[:2]:
                    phase = (None if focalized_ui_menu is None else
                             self.word(focalized_ui_menu.symbols['Focalized_sessionPhase']))
                    raise RuntimeError(f'Guide menu selection changed while settling: '
                                       f'{context and context[:2]} -> {current[:2]}; '
                                       f'Focalized UI session phase {phase}; before={before}; after={after}')
                context = current
                settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
            animation = animation_state(self.board, self.catalog.data['observation']['animation_enabled'],
                                            OV48B_OBJECT_LISTS)
            # MENU activates the shooting-root cursor before C_REC finishes
            # its parameter operation; native pickers own their previews.
            recording_controller = (not owns_focalized_ui_display and after.get('ui_mode') == self.catalog.modes['record']
                and after['current_page'] in self._shooting_pages()
                and (not self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
                     or after['menu_pointer'] == self.address('shooting')))
            # C_REC keeps its menu/input eligibility gate set throughout a
            # movie. Its named recording pages still publish qualified OSD
            # buffers; a screenshot does not request another REC operation.
            recording_pending = (recording_controller and after['current_page'] not in MOVIE_RECORDING_PAGES
                                 and record_parameters_pending(self.board))
            pages = expected_pages() if callable(expected_pages) else expected_pages
            packet = getattr(self, '_input_packet', None)
            # Focalized UI takes input in its own queue and draws its own pages:
            # the settled display after the input is its readiness.
            native_q = focalized_ui_menu is not None and focalized_ui_menu.native_q(self.board)
            q_pending = focalized_ui_menu is not None and (focalized_ui_menu.pending(self.board)
                or native_q and focalized_ui_menu.native_q_pending(self.board))
            # The menu can close while the shooting layer still presents its
            # old pixels. Wait for the requested Focal frame to reach scanout.
            shooting_frame_pending = (owns_focalized_ui_display and focalized_ui_menu is not None
                and focalized_ui_menu.closed(self.board) and focalized_ui_menu.presentation_pending(self.board))
            assets_pending = (owns_focalized_ui_display and
                              focalized_ui_display.assets_pending(self.board))
            consumed = (owns_focalized_ui_display and not self._q_uses_native_cursor()
                        or packet is None or packet.observe(after))
            construction = getattr(self, '_overlay_construction', None)
            ui_ready = owns_focalized_ui_display or after['ui_idle'] or construction is not None and construction.ready(after)
            # A rendered OSD frame is still on its way to the display: stock
            # has queued it to VGLIB (ov48b_updates.busy, batch_busy) or a
            # render changed objects without queueing its frame yet
            # (ov48b_updates.queued, commands_dirty). UILIB looks idle
            # meanwhile and the screen still shows the frame before. A slow
            # VGLIB frame (CUPERTINO's vector rows) spans several display
            # frames, which must not count towards settling.
            if not owns_focalized_ui_display and (after.get('batch_busy') or after.get('commands_dirty')):
                ui_ready = False
                settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
            if (q_pending or shooting_frame_pending or assets_pending or not consumed
                    or (not owns_focalized_ui_display or native_q) and (
                    animation['pending'] or recording_pending
                    or pages is not None and after['current_page'] not in pages)):
                trace_gate('input, animation, recording or page', q_pending=q_pending,
                           shooting_frame_pending=shooting_frame_pending,
                           native_q=native_q, focalized_ui_owns_display=owns_focalized_ui_display,
                           focalized_ui_phase=None if focalized_ui_menu is None else
                           self.word(focalized_ui_menu.symbols['Focalized_sessionPhase']),
                           expected_pages=None if pages is None else sorted(pages))
                settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
            elif not owns_focalized_ui_display and not ui_ready:
                trace_gate('native UI completion')
                # Timer and UILIB work can wake between every display frame.
                # Keep observing their actual pixels across those wakeups;
                # acceptance still requires completed construction and drained
                # rendering, and a changed selection retires this history.
                settled.observe(self, output)
            else:
                trace_gate('display settling')
                from tools.walkthroughs.scene import MissingScene
                try:
                    selected = settled_scanout_frame(self, settled, output,
                        qualify_osd=None if owns_focalized_ui_display else qualify_osd)
                except MissingScene as error:
                    scene_rejection = error
                    selected = None
                if selected is not None:
                    if (owns_focalized_ui_display and focalized_ui_menu is not None
                            and focalized_ui_menu.open(self.board) and not native_q
                            and selected['metadata'].get('scanout', {}).get('rectangles')):
                        settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
                        return None
                    if pixels is not None and owns_focalized_ui_display and not pixels(selected['png']):
                        return None
                    shown_menu = after
                    canvas = None if owns_focalized_ui_display else self._canvas_screen()
                    if (owns_focalized_ui_display and self.focalized_ui_menu is not None
                            and self.focalized_ui_menu.open(self.board)):
                        # A predicate cannot wait: a description mid-write
                        # means the frame is not settled yet.
                        description = self.focalized_ui_menu.describe(self.board)
                        if description is None:
                            return None
                        shown_menu = self._focalized_ui_screen(description)
                    elif native_q and self._focalized_q_screen() is not None:
                        shown_menu = self.menu()
                    self._sample_recording(force=True)
                    self.guide.report.setdefault('captures', []).append(dict(
                        menu_pointer=shown_menu.get('menu_pointer', shown_menu.get('pointer')),
                        cursor=shown_menu['cursor'],
                        canvas_host=None if canvas is None else canvas['host'],
                        canvas_identity=None if canvas is None else canvas['identity'],
                        canvas_screen=None if canvas is None else canvas['screen'],
                        current_page=after['current_page'], copied_command=after['copied_command'],
                        animation=animation, frame_memory=selected.get('frame_memory'),
                        selection_pixels=selection_pixels,
                        construction_return=None if construction is None else construction.receipt(),
                        settle_instructions=self.board.instructions-start,
                        max_settle_instructions=self.render_budget,
                        output=selected.get('output', getattr(self, '_selected_output', 'lcd')),
                        output_metadata=selected['metadata']))
                    frame = selected['frame']
                    png = selected['png']
                    capture_context = tuple(after.get(name) for name in (
                        'menu_pointer', 'cursor', 'subcursor', 'current_page'))
                    # A route and its illustrated step often request the same
                    # frame at one paused boundary. Retain GL's completed proof
                    # under the same controls/context rules as stock's proof.
                    self._qualified_capture = dict(boundary=self.board.execution_boundary(),
                        output=getattr(self, '_selected_output', 'lcd'),
                        controls=self.board.native.control_state(), context=capture_context,
                        png=png, frame=frame, selection_pixels=selection_pixels)
                    return frame
            return None
        after, animation, recording_pending, packet, consumed = before, None, False, None, False
        from tools.walkthroughs.waits import wait_until
        try:
            return wait_until(self, ready, 'completed and settled display frame',
                              instruction_limit=self.render_budget, deadline=deadline, track_frames=False)
        except BaseException as error:
            self.guide.report['capture_failure'] = dict(before=before, after=after,
                settled_display=settled.metadata(output) if settled.graphics is not None else None,
                animation=animation, recording_pending=recording_pending,
                requested_packet=None if packet is None else packet.token, packet_consumed=consumed,
                selection_pixels_rejection=getattr(self, '_selection_pixels_rejection', None),
                controls=json.loads(self.board.native.control_state()),
                construction_return=None if getattr(self, '_overlay_construction', None) is None
                    else self._overlay_construction.receipt())
            if not isinstance(error, TimeoutError):
                raise
        from tools.walkthroughs.display import capture_display
        shown = capture_display(self, output, diagnostics=False)
        if shown is not None:
            self.output.mkdir(parents=True, exist_ok=True)
            (self.output/'capture-failure.png').write_bytes(shown.png())
            self.guide.report['capture_failure']['shown_frame'] = 'capture-failure.png'
        if rejected_frame is not None:
            from tools.walkthroughs.display import save_rejected_frame
            self.guide.report['capture_failure']['rejected_frame'] = save_rejected_frame(self,rejected_frame)
        if scene_rejection is not None:
            raise scene_rejection
        raise RuntimeError('The display did not settle on one picture for guide screenshot')

    def stop_recording(self):
        if self._closed:
            return
        self._closed = True
        try:
            if self._originals and self.guide:
                if getattr(self, '_terminal_power_off', None):
                    pass  # Terminal power-off has no display or playback tail.
                elif hasattr(self, '_movie_playback'):
                    from .movie_playback import finish
                    finish(self)
                else:
                    from tools.walkthroughs.photos import finish_playback_recording
                    finish_playback_recording(self,ticks_per_second=TICKS_PER_SECOND)
                heap = getattr(self, '_session_heap', None)
                try:
                    self.wait_for_menu_session_cleanup()
                except TimeoutError:
                    # Report the unsettled state; only added blocks fail.
                    heap.finish_unsettled()
                if heap is not None:
                    heap.finish_pending()
                self.guide.report['final_state'] = self.session.sample(False)
                if self._scene_started:
                    self.guide.report['scene_input'] = self._scene_input
        finally:
            if server := self.__dict__.pop('_ota_release_server', None):
                server.close()
            if self._originals:
                self.session._advance, = self._originals
                try:
                    for core in (0, 1):
                        self.board.native.instruction_points(core, [])
                finally:
                    self.board.instruction_observer = None







    def return_to_shooting(self):
        for _ in range(20):
            state = self.check(self.session.sample(False))
            ui = state['ui']
            active = self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
            if self.focalized_ui_menu is not None and not self.focalized_ui_menu.closed(self.board):
                if self.focalized_ui_menu.open(self.board):
                    self._focalized_ui_navigate('back')
                    continue
                if self.focalized_ui_menu.native_q(self.board):
                    if (self.focalized_ui_menu.q_observed() and self.focalized_ui_menu.q_page(self.board)
                            in (Q_PAGE_ASSIGNMENT, Q_PAGE_CHOICES)):
                        page = self.focalized_ui_menu.q_page(self.board)
                        self._focalized_q_navigate('back')
                        self.wait_until(lambda: self.focalized_ui_menu.q_page(self.board) != page,
                                        'Q assignment page back to its tiles', seconds=15,
                                        track_frames=False)
                        continue
                    # Q opened on Focalized UI's own session moves no stock
                    # cursor: what BACK does is close the app.
                    with self.guide.action(navigation=True, capture=False), self._input():
                        self._tap(self._key_control('back'))
                        self.wait_until(lambda: self.focalized_ui_menu.closed(self.board),
                                        'closed native Q before shooting', seconds=15, track_frames=False)
                    continue
                if not self.focalized_ui_menu.stock_shown(self.board) or not active:
                    # Stock can report REC before the GL session has reclaimed
                    # a returned picker or finished its compositor teardown.
                    self.wait_until(lambda: self.focalized_ui_menu.closed(self.board)
                                    or self.focalized_ui_menu.open(self.board)
                                    or self.focalized_ui_menu.stock_shown(self.board) and bool(self.word(
                                        self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])),
                                    'Focalized UI stock-screen handoff', seconds=15, track_frames=False)
                    continue
            if not active and ui['mode'] == self.catalog.modes['setup']:
                # GL can retire after stock deactivates SET-UP's cursor but
                # before its asynchronous REC handoff. BACK already belongs
                # to that future REC display and would cycle it into INFO.
                self.start_scene()
                self.wait_until(lambda: self.render_probe()['ui_mode'] == self.catalog.modes['record'],
                                'REC mode after closing the stock menu', seconds=15)
                continue
            if ui['mode'] == self.catalog.modes['record'] and (ui['busy'] or ui['pending']):
                self.start_scene()
                # A mode change is asynchronous. Extra BACKs do not finish it
                # and can leak into the newly rebuilt REC UI.
                def initialized():
                    return not self.word(0xcbf3a0) and not self.word(0xcbd3ec)
                from tools.walkthroughs.waits import wait_until
                wait_until(self, initialized, 'native REC initialization', instruction_limit=360_000_000)
                continue
            if not active and ui['mode'] == self.catalog.modes['record']:
                from .input_readiness import record_parameters_pending
                self.start_scene()
                # UI mode 3 precedes C_REC finishing its native transition.
                # State 4 is the idle handler that accepts MENU/Fn again.
                self.wait_until(lambda: self.word(0x15e4f48) & 0xffff == 4
                                and not self.word(0xcbd3ec) and not self.word(0xcbf3a0)
                                and self.word(self.catalog.data['observation']['system_mode']) == 1
                                and not record_parameters_pending(self.board),
                                'idle REC controller after closing the menu', seconds=15)
                display_mode = self.word(self.symbols['ui_input_settings'] + 0xf0)
                # The inactive cursor and idle REC controller precede UILIB's
                # shooting page. BACK in that gap changes the display level
                # instead of closing a menu, including into INFO's scene-less
                # display. Wait for the actual destination frame. After a DRIVE
                # change the page follows the record mode, so read it each check.
                self._capture(allow_selection_change=True, expected_pages=self._shooting_pages,
                              expected_display_mode=display_mode)
                return
            self._stock_navigate('back')
            if not self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']):
                # Cursor teardown can precede the asynchronous REC-mode
                # handoff. Do not send another BACK into the closing UI.
                self.wait_until(lambda: self.render_probe()['ui_mode'] == self.catalog.modes['record'],
                                'REC mode after closing the stock menu', seconds=15)
        raise AssertionError('Setup-to-REC did not complete through native input')
