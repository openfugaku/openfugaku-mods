"""Stock walkthrough adapter for checked X-Processor 5 catalog sessions.

Each run restores the strict cold-boot keyframe for its selected configuration.
Physical inputs, observable firmware fields, and available hardware operations come
from the walkthrough catalog. The adapter reads device state, LCD frames, and SD card
contents produced by stock firmware.
"""
from collections.abc import Mapping
from contextlib import contextmanager, nullcontext
from copy import deepcopy
from io import BytesIO
import hashlib
import json
import os
from pathlib import Path
import struct
from typing import NamedTuple

from emulator.viewer.camera import Camera
from . import boot
from .mod_build import ModBuild


class StockControlWiring(NamedTuple):
    """The checked native inputs stock control coverage drives: ladder rungs and contact keys
    (buttons), position controls the board wires (dials), and the Playback button."""
    rungs: list
    positioned: list
    turned: list
    playback: str

STEP_SECONDS = 0.05
SCANNER_ROWS = 192   # rows of the stock key scanner table searched for a physical key
DIAL_SETTLE_SECONDS = 0.3   # a command-dial reaction is drawn within 0.29 s of its acceptance
BURST_RELEASED_SECONDS = 5   # guest seconds a drained burst is watched to confirm the release stopped it
LIMITS = ('Strict XP5 catalog-session execution (exact policy) restored from a shared strict cold-boot '
          'keyframe; screenshots are the LCD frames the display scanned out of what the firmware programmed. '
          'A screenshot is the newest frame after 0.3 s without a new one, or in live view (which redraws '
          'continuously) the newest frame 0.35 s after the input; it is not a decoded stock render-completion proof. '
          'Emulator execution is not a physical-camera observation.')
FOCUS_POSITIONS = {'mf': 'M', 'afs': 'S', 'afc': 'C'}
# lib/menu-projection's Q tile keys and the action declaration members the Q helpers read. XP5 builds carry no
# DWARF, so the values are pinned by _Static_assert in lib/menu-projection/xp5/arch/aarch64/q_tiles.c.
Q_ACTION_KEY_BASE = 0x1000      # Q_KEY_BASE: a tile key at or above it names mod Q action slot key - base
MENU_RECORD_BYTES = 0x60       # FM_MENU_RECORD_BYTES: one row record of a menu node
ACTION_DECL_LABEL = 0x00        # offsetof(struct FM_ActionDecl, label)
ACTION_DECL_VALUE = 0x28        # offsetof(struct FM_ActionDecl, value)


class SlotBoard:
    """The board as one SD slot's card reader: `CardFiles` and `PhotoInventory` take the SD host
    from `native_storage_nodes['sd-host']`, which here names that slot's host."""

    def __init__(self, board, node):
        self._board = board
        self.native_storage_nodes = {'sd-host': node}

    def __getattr__(self, name):
        return getattr(self._board, name)


def _snapshot_digest(workspace):
    """SHA-256 of the boot snapshot, hashed once per snapshot (it is about 0.5 GB) and kept beside it."""
    snapshot = Path(workspace) / boot.SNAPSHOT
    stamp = Path(workspace) / (boot.SNAPSHOT + '.sha256')
    stat = snapshot.stat()
    marker = f'{stat.st_size} {stat.st_mtime_ns}'
    try:
        size_time, digest = stamp.read_text().rsplit(' ', 1)
        if size_time == marker:
            return digest
    except (OSError, ValueError):
        pass
    digest = boot._sha256(snapshot)
    stamp.write_text(f'{marker} {digest}')
    return digest


class XP5Camera(Camera):
    # Every X-Processor 5 body reads its mod build this way (tools.walkthroughs.stage.inventory_loader).
    mod_inventory = ModBuild
    # The development step cache (step_cache.py) is off until __init__ finds its directory.
    _step_cache, _step_chain, _pending_step, _cached_steps = None, (), None, ()
    # The camera trial of a runtime-mode build, held open while the guide runs.
    trial = None
    # An explicit (origin, size) trial arena for a build that does not fit the catalog's.
    trial_region = None
    # Closes a menu that keeps the trial's ROLLBACK busy; without it such a trial fails.
    trial_close_menu = None

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None,
                 settings_capture=None, shared_boot=True):
        body = catalog.data['body_id']
        mode = inventory.manifest.get('mode')
        # A runtime build given with its bundle's SD card is a release's: it starts from that card
        # (mod_build.RELEASE_CARD) instead of the camera trial.
        sd_card = getattr(inventory, 'card', None) if mode == 'runtime' else None
        release = sd_card is not None
        if mode not in ('stock', 'emulator', 'runtime', 'image'):
            raise ValueError(f'{body} walkthroughs run the stock firmware, an emulator, runtime or SD image mod build')
        if mode == 'stock' and inventory.manifest.get('mods'):
            raise ValueError(f'{body} stock walkthroughs carry no mods')
        # The board always boots with the body's declared scene, so the still-capture
        # selection is already in effect; USB transport uses the same board's USB cable control.
        if board_profile not in (None, {'inputs': 'still-capture'}, {'transport': 'usb'}):
            raise ValueError(f'{body} walkthroughs use the catalog run configuration and its declared settings only')
        captured_settings, captured_unrepresented = None, None
        if settings_capture is not None:
            from emulator.owner_settings import owner_camera_settings
            captured_settings, captured_unrepresented = owner_camera_settings(boot.ROOT / settings_capture)
        self.catalog, self.inventory, self.output = catalog, inventory, Path(output)
        data = catalog.data
        self._inputs, self._execution = data['inputs'], data['execution']
        self._observation = data['observation']
        # Stock names win over a mod build's; a stock run has no build symbols.
        self.symbols = {**getattr(inventory, 'symbols', {}), **catalog.stock_symbols()}
        if 'Focalized_observedMenuTree' in self.symbols:
            # What Focal's menu publishes of itself has one layout on every architecture. The reader's lookups of
            # stock's own nodes are ARM32's: XP5 guides read `observed`, not `describe`.
            from emulator.viewer.x70_110.focalized_ui_menu import FocalizedUIMenu
            self.focalized_ui_menu = FocalizedUIMenu(self.symbols)
        trial_settings = None
        if mode == 'runtime' and not release:
            from tools.runtime_install import emulated_trial_xp5
            trial_settings = emulated_trial_xp5.required_camera_settings(catalog.firmware_id)
        if release:
            # A guide's SD card files are an owner's files beside the release's on the same card.
            sd_start = boot.release_sd_start(catalog.firmware_id, sd_card, card_files)
        else:
            sd_start = boot.sd_start(catalog.firmware_id, inventory.card) if mode == 'image' else None
        self.document = boot.spec(catalog, boot.update_file(catalog.entry), camera_settings=trial_settings,
                                  sd_start=sd_start, card_files=None if release else card_files,
                                  captured_settings=captured_settings)
        self.workspace = boot.prepare(self.document, card_files if release else None,
                                      card_files=None if release else card_files)
        card = (boot.card_image(self.document, self.workspace) if release
                else boot.card_paths(self.document, self.workspace))
        second_card = boot.card_paths(self.document, self.workspace, slot=2)
        self.board = boot.open_board(self.document, card, second_card=second_card, power_on=False)
        self.boot_state = boot.restore(self.board, self.workspace)
        self.mod_install = (self.install_mod(inventory.build) if mode == 'emulator'
                            else self.boot_state['evidence']['sd_start'] if mode == 'image' else None)
        self.ticks_per_second = 1_000_000_000
        self.guide, self._closed, self.input_index = None, False, None
        self._frame, self._frame_tick, self._start_tick = None, 0, self.board.virtual_ticks
        self._positions = dict(data['boot']['run_defaults'])
        self._positions.update(data['boot']['positions'])
        ring = self._inputs.get('lens_ring')
        if ring is not None:
            # The ring starts where the board's ring control starts, on the lens fitted at boot.
            self._positions.setdefault(ring['control'], ring['initial'])
            self._fitted_lens = ring['lenses'][0]
        self._last_photo = None
        # The row and tab the stock menu was left on (it reopens there); None after power-on.
        self._menu_row = None
        self._menu_tab = None
        self._menu_rows = None
        self._open_slots()
        self._step_cache, self._step_chain, self._pending_step, self._cached_steps = None, [], None, []
        # Where this run starts: the shared boot snapshot and how it was made.
        self.start_snapshot = dict(
            producer=f'{boot.BOOT_MODULE} produce (tools.emulator.prepare.xp5.Xp5Board; strict exact '
                     'cold boot, no firmware patch, no PC or write watches, set-up user profile)',
            boot_key=self.workspace.name, firmware_sha256=self.document['update_sha256'],
            native_sha256=self.document['native_sha256'],
            wiring_sha256=self.document['catalog_inputs'],
            snapshot_sha256=_snapshot_digest(self.workspace))
        self.fixtures = [
            dict(description='Strict XP5 cold boot of the registered update to a drawn REC screen (exact policy)',
                 configuration=self.document['configuration_id'], overlays=self.document['overlays'],
                 boot_key=self.workspace.name, evidence=self.boot_state['evidence'],
                 snapshot=dict(self.start_snapshot, wiring_basis='SHA-256 of the catalog XP5 inputs used to build the '
                               'session graph. Restore also compares the wiring structurally.'),
                 limits='Loader start from the update file with a generated user profile; the boot ran once in '
                        'a separate process and this camera restored its exact keyframe. Device laws, timings '
                        'and sensor, lens and scene inputs not measured on the camera are declared in the '
                        'configuration.'),
            *([dict(description='SD card start: the mask ROM runs the card\'s stage file, which loads the FujiMod RAM '
                                'image (tools.sd_boot.xp5_mods) before the stock reset stage',
                    sd_start=self.document['sd_start'] | dict(directory=None),
                    limits='The mask ROM is a reference body\'s capture (a declared input); the boot ran once in a '
                           'separate process under the catalog\'s execution policy and this camera restored its '
                           'keyframe. The build\'s immutable ranges and hook words were in RAM when REC held.')]
              if 'sd_start' in self.document and not release else []),
            *([dict(description='SD card start: the mask ROM runs the card\'s loader file, the firmware starts with '
                                'the resident loader in RAM and that loader installs the mod bundle from the SD card',
                    overlay=sd_start['overlay'], files=sd_start['files'], bundle=sd_start['bundle'],
                    guide_files=sd_start['guide_files'],
                    boot_rom=dict(body=sd_start['boot_rom_body'], sha256=sd_start['boot_rom_sha256']),
                    evidence=self.boot_state['evidence']['sd_start'],
                    limits=f'The mask ROM is the one read from the {sd_start["boot_rom_body"]}, not this body\'s '
                           'own. The keyframe is taken when REC holds with every hook word of the resident '
                           'loader and of the bundle at the mod\'s value.')] if release else []),
            dict(description='Settings requested before cold boot', settings=self.document['camera_settings'],
                 limits='Written into the user profile the firmware reads at power-on'),
            dict(description='Dial and lever positions at power-on', positions=dict(data['boot']['positions']),
                 limits='Latched through the body\'s position model before the first instruction'),
            *([dict(description='Internal flash image', sha256=self.document['flash_image_sha256'],
                    limits='A saved image of a camera\'s internal flash, named by FUJIMOD_FLASH_IMAGE, '
                           'replaces the update-derived flash contents; it is not in the repository')]
              if self.document.get('flash_image_sha256') else []),
            dict(description='Declared camera picture', picture=self.document['picture'],
                 limits='The virtual scene the sensor sees, its brightness and focus position; the flat '
                        'stand-in when no picture is named'),
            dict(description='Declared emulator inputs', environment=self.document['environment'],
                 limits='Virtual lens and still/movie pixel paths of the emulator; no optics'),
            dict(description='Declared preboot SD card files',
                 files=sorted(sd_start['files'] | sd_start['guide_files'] if release else card),
                 **({'second_slot_files': sorted(second_card)} if second_card is not None else {}),
                 limits='One SD card per declared host; subsequent reads and writes execute stock '
                        'FAT/SD code'),
        ]
        if settings_capture is not None:
            self.fixtures.append(dict(
                description='Saved camera settings from a normal-REC DRAM capture',
                capture=str(settings_capture), settings=captured_settings,
                unrepresented={name: hex(value) for name, value in captured_unrepresented.items()},
                limits='Only main-record settings the checked layout names are declared; unnamed stored bytes keep stock defaults'))
        self._run(self._execution['step_instructions'])
        if mode == 'runtime' and not release:
            self._attach_trial(inventory.build, trial_settings)
            # The trial's USB session is host state that no checkpoint holds: every guide installs anew.
            self._base = None
            return
        self._base = self.checkpoint()
        if directory := os.environ.get('FUJIMOD_WALKTHROUGH_STEP_CACHE'):
            from .step_cache import StepCache
            self._step_cache = StepCache(directory, dict(
                start=self.start_snapshot, catalog=hashlib.sha256(
                    json.dumps(data, sort_keys=True,
                               default=lambda value: dict(value) if isinstance(value, Mapping) else list(value)
                               ).encode()).hexdigest(),
                build=getattr(inventory, 'identity', lambda: None)()))

    # Execution

    def _run(self, instructions):
        board = self.board
        board.run(instructions)
        if board.failure is not None:
            raise RuntimeError(f'Strict {self.catalog.data["body_id"]} execution failed: {board.failure["message"]}')
        newest = None
        for frame in board.scanout_frames():
            if frame['output'] == self._observation['display_output']:
                newest = frame
        if newest is not None:
            self._frame, self._frame_tick = newest, board.virtual_ticks
            if self.guide is not None and not self._closed:
                self.guide.frame(self._frame_image(), self._seconds())

    def wait_until(self, predicate, description, *, seconds=None, instruction_limit=None, step_instructions=None,
                   track_frames=False):
        """Run until `predicate` answers. Frames are never read while waiting here, so a guide of every body may
        pass `track_frames=False` and none may ask for them."""
        assert not track_frames, f'{description}: this camera reads no frames while it waits'
        limit = self._execution['max_render_instructions'] if instruction_limit is None else instruction_limit
        deadline = None if seconds is None else self.board.virtual_ticks + round(seconds * self.ticks_per_second)
        end = self.board.instructions + limit
        while True:
            value = predicate()
            if value:
                return value
            if self.board.instructions >= end or deadline is not None and self.board.virtual_ticks >= deadline:
                raise TimeoutError(f'{self.catalog.data["body_id"]} walkthrough timed out waiting for {description}: {self.state()}')
            self._run(step_instructions or self._execution['step_instructions'])

    def _run_for(self, seconds):
        end = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
        while self.board.virtual_ticks < end:
            before = (self.board.virtual_ticks, self.board.instructions)
            self._run(self._execution['step_instructions'])
            if (self.board.virtual_ticks, self.board.instructions) == before:
                # A power-off that no wake alarm follows parks the board: virtual time never reaches `end`.
                raise RuntimeError(f'{self.catalog.data["body_id"]} virtual time stopped at '
                                   f'{before[0] / self.ticks_per_second:.3f} s (power supply '
                                   f'{self.board.power_supply()}): the camera powered off')

    def _seconds(self):
        return (self.board.virtual_ticks - self._start_tick) / self.ticks_per_second

    def check(self, state):
        if state.get('failure') or state.get('execution_error'):
            raise RuntimeError(str(state.get('failure') or state['execution_error']))
        return state

    # Mods

    def _attach_trial(self, build, settings):
        """Install a runtime build as the camera queue's RAM trial does, over the emulated stock FF80
        session; the trial holds while the guide runs and drains and rolls back in stop_recording."""
        from tools.runtime_install.emulated_trial_xp5 import EmulatedTrial
        self.trial = EmulatedTrial(self.board, build, run=self._run, run_for=self._run_for,
                                   output=self.output / 'trial', region=self.trial_region,
                                   close_menu=self.trial_close_menu)
        self.mod_install = self.trial.attach()
        self.fixtures.append(dict(
            description='Runtime mod build installed at REC by the camera trial flow '
                        '(tools/runtime_install/trial_xp5.py) over the emulated stock FF80 session',
            manifest_sha256=self.trial.pin, settings=settings, camera_command=self.trial.record['camera_command'],
            limits='The USB cable is attached at REC and the session stays open while the guide runs; '
                   'the gate card\'s RAM words, where the firmware needs them, are written at REC. '
                   'After the guide the mod drains and its hooks roll back; the receipt is trial/trial.json'))

    def install_mod(self, build):
        """Install an emulator build of this firmware (`mod.py build --mode emulator`) between
        run slices and return FujiMod's loader report. The board must already be past the
        build's load-ready word, as a restored REC boot is. The loader checks the build's
        identity, its free reservations and every stock hook word in guest RAM, then places the
        payload and attaches the hooks at once, or writes nothing."""
        return self.board.install_mod(build, self.catalog.entry['id'], self.document['update_sha256'])

    # Observation (RAM, device and card reads only)

    def mode(self):
        """The UI mode byte (REC 3, PLAY 4)."""
        return self.board.read_memory(self.document['ui_mode'], 1)[0]

    def render_probe(self):
        return dict(ui_mode=self.mode(), frame=None if self._frame is None else self._frame['sequence'])

    def state(self):
        return dict(instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks,
                    ui_mode=self.mode(), frame=None if self._frame is None else self._frame['sequence'])

    def _drawn(self):
        return self._frame is not None and boot.drawn(self._frame)

    # SD slots

    def _open_slots(self):
        """One card reader and one photo inventory per SD slot that holds a card."""
        from tools.walkthroughs.photos import PhotoInventory
        located = self._observation['card_slots']
        held = set(self.board.native_storage_nodes.values())
        missing = [node for node in located['nodes'] if node not in held]
        if missing:
            raise ValueError(f'The {self.catalog.data["body_id"]} board holds no SD card in the SD host {missing[0]}')
        self._slots = [SlotBoard(self.board, node) for node in located['nodes']]
        self._inventories = [PhotoInventory(slot) for slot in self._slots]

    def _slot(self):
        """The sole SD slot, or the slot selected in the stock settings store."""
        selection = self._observation['card_slots'].get('selection')
        if selection is None:
            return 0
        select = selection['select']
        value = self._word(select)
        if value not in select['values']:
            raise RuntimeError(f'The stock SELECT SLOT setting holds {value}, not a slot')
        return select['values'].index(value)

    @property
    def _card(self):
        return self._slots[self._slot()]

    @property
    def _inventory(self):
        return self._inventories[self._slot()]

    def card_file(self, path):
        from tools.emulator.prepare.card import CardFiles
        return CardFiles.for_board(self._card).read(path)

    def card_stream(self, path, size):
        """A seekable stream over a card file of `size` bytes, for a file larger than
        `card_file` reads whole (a movie of some seconds already is)."""
        from tools.emulator.prepare.card import CardFiles
        return CardFiles.for_board(self._card).open(path, size)

    def _bound_key(self, *controls):
        """The physical key and control name of the first bound control in `controls`."""
        bindings = self._inputs['bindings']
        for control in controls:
            if control in bindings:
                return bindings[control], control
        raise ValueError(f'No {self.catalog.data["body_id"]} key binding for {" / ".join(controls)}')

    def _menu_keys(self):
        """Menu navigation keys by control name: the stock bindings plus the body's `inputs.menu_keys`,
        for bodies that walk the menu with a pad instead of selector buttons."""
        return {**self._inputs['bindings'], **self._inputs.get('menu_keys', {})}

    # The controls the adapter presses by what they do. A body whose catalog names them differently
    # declares its own in `inputs.roles` (the X-E5: play_button, disp_back_button, q_button).
    ROLES = dict(playback='playback_button', back='disp_back_bluetooth_button', quick_menu='quick_menu_button')

    def _role(self, role):
        """The body control that has `role` and its bound key, as (control, key)."""
        control = self._inputs.get('roles', {}).get(role, self.ROLES[role])
        if control not in self._inputs['bindings']:
            raise ValueError(f'{self.catalog.data["body_id"]}: no key binding for the {role} control {control}')
        return control, self._inputs['bindings'][control]

    def _press_role(self, role, **options):
        control, key = self._role(role)
        self._key(key, presentation=control, **options)

    def _menu_value(self, route, field, target, name):
        """Set one stock menu value list to `target` with the physical keys and keep it with MENU/OK.

        The first use opens the menu from its power-on position and walks to the row
        (observation.menu); the menu reopens on the row it was left on, so a later use of the
        same row is MENU and RIGHT. The list cursor writes the stock settings store, so every
        step is checked there, and the cursor moves toward the target value. A body whose store
        only changes when the value is kept gives the route an `order`, the stored values from the
        top of the list down: the list wraps, so the adapter presses DOWN the number of entries
        from the stored value to the target and checks the store after MENU/OK. Every key waits
        for observation.menu.busy, when declared, to clear. Leaves the camera on the REC screen.
        Returns the stored values the cursor passed through."""
        menu = self._observation['menu']
        keys, settle = self._menu_keys(), menu['settle_seconds']
        back = self._bound_key('disp_back_button', 'disp_back_bluetooth_button')[1]
        # A body that declares how its menu reopens (observation.menu.reopens_in_list: true when
        # the last value list is open again, false when the cursor is on the row) can leave that
        # row: BACK closes an open list, LEFT returns to the tab column, and the tabs step to the
        # new route's tab, whose first row takes the cursor on entry.
        reopens_in_list = menu.get('reopens_in_list')
        relocate = self._menu_row not in (None, route['id']) and reopens_in_list is not None
        # A body whose tab column re-enters its tab on the row it was left on (observation.menu.reenters_on_row)
        # moves between rows of one tab by the difference of their declared row counts.
        same_tab = relocate and route['tab_down'] == self._menu_tab
        if same_tab and menu.get('reenters_on_row') and not (
                len(route['rows']) == 1 and self._menu_rows is not None and len(self._menu_rows) == 1):
            raise RuntimeError(f'The route to {route["id"]} cannot be taken from {self._menu_row} by row difference')
        if same_tab and not menu.get('reenters_on_row'):
            raise RuntimeError(f'The stock menu was left on {self._menu_row} in the tab of {route["id"]}; the '
                               'cursor row on entry to that tab is not located')
        if self._menu_row not in (None, route['id']) and not relocate:
            raise RuntimeError(f'The stock menu was left on {self._menu_row}; the route to {route["id"]} starts '
                               'from the power-on position or from its own row')
        self.return_to_shooting()
        # A body whose REC screen is still settling after a mode change drops an early MENU
        # (observation.menu.ready_seconds); the first key waits for it.
        if ready := menu.get('ready_seconds'):
            self._run_for(ready)

        wait_idle, press = self._menu_presser(route)
        passed = [self._word(field)]
        order = route.get('order')
        try:
            with self.guide.action() if self.guide is not None else nullcontext():
                press('menu_ok_button', 'menu')
                if relocate and reopens_in_list:
                    press('back', 'close-list')
                if self._menu_row is None or relocate:
                    self._menu_walk(route, press, relocate=relocate,
                                    rows_from=self._menu_rows if same_tab and menu.get('reenters_on_row') else None)
                self._menu_row, self._menu_tab, self._menu_rows = route['id'], route['tab_down'], route['rows']
                press('selector_right_button', 'list')
                if order is not None:
                    value = self._word(field)
                    if value not in order or target not in order:
                        raise RuntimeError(f'The stock {name} list holds {value}, outside its order {order}')
                    for step in range((order.index(target) - order.index(value)) % len(order)):
                        press('selector_down_button', f'value-{step}')
                else:
                    # A list is a few entries; a slider route (`increase`) can need ten presses or more.
                    for step in range(16):
                        value = self._word(field)
                        if value == target:
                            break
                        # A slider (route `increase: up`) raises its stored value with UP, a list with DOWN.
                        raise_key, lower_key = (('selector_up_button', 'selector_down_button')
                                                if route.get('increase') == 'up'
                                                else ('selector_down_button', 'selector_up_button'))
                        control = raise_key if target > value else lower_key
                        self._key(keys[control], presentation=control)
                        self.wait_until(lambda: self._word(field) != value, f'the {name} list cursor',
                                        seconds=max(1, settle))
                        self._run_for(settle)
                        wait_idle()
                        self._diagnostic_frame(f'{route["id"]}-value-{step}')
                        passed.append(self._word(field))
                    if self._word(field) != target:
                        raise RuntimeError(f'The stock {name} list did not reach {target} (store {self._word(field)})')
                press('menu_ok_button', 'ok')
            self.return_to_shooting()
        except Exception:
            self._diagnostic_frame(f'{route["id"]}-failure')
            raise
        if self._word(field) != target:
            raise RuntimeError(f'The stock store lost {name} {target} after MENU/OK (store {self._word(field)})')
        return passed

    def _menu_presser(self, route):
        """(wait_idle, press) for one walk of the stock menu: each key is followed by the menu settle
        time and a wait for observation.menu.busy, when declared, to clear."""
        menu = self._observation['menu']
        keys, settle, busy = self._menu_keys(), menu['settle_seconds'], menu.get('busy')

        def wait_idle():
            if busy is not None:
                self.wait_until(lambda: self._word(busy) == busy.get('idle', 0),
                                'the stock menu transaction to finish', seconds=busy.get('timeout_seconds', 10))

        def press(control, label):
            control = self._inputs.get('roles', {}).get(control, self.ROLES.get(control, control))
            self._key(keys[control], presentation=control)
            self._run_for(settle)
            wait_idle()
            self._diagnostic_frame(f'{route["id"]}-{label}')
        return wait_idle, press

    def _menu_walk(self, route, press, *, relocate=False, rows_from=None):
        """From the open menu: LEFT to the tab column, the tabs to the route's tab, then RIGHT into each
        level and its row moves (a negative count presses UP; the lists wrap). `rows_from`, the rows of
        the row the tab re-enters on, turns the row moves into differences."""
        press('selector_left_button', 'tabs')
        steps = route['tab_down'] - ((self._menu_tab or 0) if relocate else 0)
        for step in range(abs(steps)):
            press('selector_down_button' if steps > 0 else 'selector_up_button', f'tab-{step}')
        for depth, rows in enumerate(route['rows']):
            press('selector_right_button', f'enter-{depth}')
            if rows_from is not None:
                rows -= rows_from[depth]
            for step in range(abs(rows)):
                press('selector_down_button' if rows > 0 else 'selector_up_button', f'row-{depth}-{step}')

    def open_menu_route(self, name):
        """Open the stock menu on a catalog menu location (`inputs.routes.NAME` with `route` and the
        `shows` it reaches) with the physical keys and leave it open there. MENU from the REC screen,
        then the route's walk (`_menu_walk`). The walk starts from the menu's power-on position."""
        route = self._routes(name)
        if route is None or 'shows' not in route:
            raise ValueError(f'{self.catalog.data["body_id"]} declares no menu location route {name}')
        if self._menu_row is not None:
            raise RuntimeError(f'The stock menu was left on {self._menu_row}; the route to {name} starts '
                               'from the power-on position')
        self.return_to_shooting()
        if ready := self._observation['menu'].get('ready_seconds'):
            self._run_for(ready)
        _, press = self._menu_presser(route['route'])
        with self.guide.action() if self.guide is not None else nullcontext():
            press('menu_ok_button', 'menu')
            self._menu_walk(route['route'], press)
        path = route['route']
        self._menu_row, self._menu_tab, self._menu_rows = path['id'], path['tab_down'], path['rows']

    def menu_location(self):
        """The node and row of the open stock menu's cursor (observation.menu.cursor), with the menu
        flag (observation.menu.active) open; None while the menu is closed."""
        menu = self._observation['menu']
        active = menu.get('active')
        if active is not None and self._word(active) == active['closed']:
            return None
        cursor = menu['cursor']
        return dict(node=self._word(cursor['node']), row=self._word(cursor['row']))

    def _slot_selection(self, index):
        slots = self._observation['card_slots']
        selection = slots.get('selection')
        body = self.catalog.data['body_id']
        if selection is None:
            raise ValueError(f'{body} has no stock SD slot selection capability')
        if type(index) is not int or not 0 <= index < len(slots['nodes']):
            raise ValueError(f'{body} has SD slots 0 and 1, not {index!r}')
        return slots, selection

    def select_card_slot(self, index):
        """Record stills to SD slot `index` (0 or 1): CARD SLOT SETTING stays SEQUENTIAL and the
        stock SELECT SLOT list is set through the menu; a slot already selected needs no key."""
        slots, located = self._slot_selection(index)
        setting = self._word(located['setting'])
        if setting != located['setting']['sequential']:
            raise RuntimeError(f'CARD SLOT SETTING is not SEQUENTIAL (store {setting})')
        target = located['select']['values'][index]
        changed = self._word(located['select']) != target
        passed = self._menu_value(located['route'], located['select'], target, 'SELECT SLOT') if changed else []
        result = dict(slot=index, node=slots['nodes'][index], select=self._word(located['select']),
                      card_slot_setting=setting, changed=changed, passed=passed)
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(result, name=f'SELECT SLOT {index + 1}'))
        return result

    def observe_card_slot_photo(self, index, photo):
        """Where the firmware wrote `photo`: the file must be on the card in slot `index`, complete,
        and on no other card. Each card is read through its own SD host."""
        from hashlib import sha256
        from tools.emulator.prepare.card import CardFiles
        slots, located = self._slot_selection(index)
        listed = [inventory.poll(strict=True) for inventory in self._inventories]
        path = next((name for name in listed[index] if name.upper() == photo['path'].upper()), None)
        if path is None:
            raise RuntimeError(f'{photo["path"]} is not on the card in slot {index + 1}')
        others = [other for other, names in enumerate(listed)
                  if other != index and any(name.upper() == path.upper() for name in names)]
        if others:
            raise RuntimeError(f'{path} is also on the card in slot {others[0] + 1}; SEQUENTIAL records to one card')
        payload = CardFiles.for_board(self._slots[index]).read(path)
        saved = dict(kind=slots['kinds'][index], slot=index, node=slots['nodes'][index], path=path,
                     bytes=len(payload), sha256=sha256(payload).hexdigest(),
                     select=self._word(located['select']), card_slot_setting=self._word(located['setting']),
                     other_cards=[sorted(names) for other, names in enumerate(listed) if other != index])
        if self.guide is not None:
            self.guide.report.setdefault('card_slots', []).append(dict(
                saved, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return saved

    # Stabilizer

    def stock_ibis_modes(self):
        """The stock IS MODE values, in the order that makes each one a change of the stored value."""
        located = self._observation.get('ibis')
        if located is None:
            return []
        return [dict(id=mode['id'], label=mode['label']) for mode in located['modes']]

    def _stage(self, device):
        """The emulator's sensor stage: sample frames answered, axis positions, coil drive and the
        position that drive commands (the input-capture model with the position-sensor sequencer)."""
        states = [state for state in json.loads(self.board._native.device_states(device)) if 'stage' in state]
        if len(states) != 1:
            raise RuntimeError(f'Expected one {self.catalog.data["body_id"]} sensor stage model')
        return dict(frames=states[0]['state']['frames'], position=list(states[0]['state']['position']),
                    drive=list(states[0]['stage']['drive']), command=list(states[0]['stage']['command']))

    def exercise_ibis_mode(self, mode):
        """Set IS MODE through the stock menu and observe the stabilizer on the REC screen.

        `native_commit`: the settings store holds the value after MENU/OK and the companion core
        holds the operation and its own mode byte for it. `actuator_matches`: the companion's
        stabilizer task is running, the stage answered the servo's sample frames over the settle
        time, and every axis is at the position its coil drive commands (observation.ibis)."""
        located = self._observation.get('ibis')
        if located is None:
            raise ValueError(f'{self.catalog.data["body_id"]} has no stock IBIS capability')
        row = next((entry for entry in located['modes'] if entry['id'] == mode.get('id')), None)
        if row is None:
            raise ValueError(f'No stock IS MODE {mode.get("id")!r}')
        before = self._word(located['setting'])
        passed = self._menu_value(located['route'], located['setting'], row['value'], 'IS MODE')
        stage, companion = located['stage'], located['companion']
        first = self._stage(stage['device'])
        self._run_for(stage['settle_seconds'])
        last = self._stage(stage['device'])
        operation, selected = self._word(companion['operation']), self._word(companion['mode'])
        state = self._word(companion['state'])
        errors = [position - command for position, command in zip(last['position'], last['command'])]
        frames = last['frames'] - first['frames']
        stored = self._word(located['setting'])
        commit = stored == row['value'] and operation == row['operation'] and selected == row['companion_mode']
        follows = (state == companion['state']['running'] and frames >= stage['frames']
                   and all(abs(error) <= stage['tolerance'] for error in errors))
        shown = dict(mode=row['id'], native_commit=commit, actuator_matches=commit and follows,
                     setting=dict(before=before, stored=stored, expected=row['value'], passed=passed),
                     companion=dict(operation=operation, expected_operation=row['operation'], mode=selected,
                                    expected_mode=row['companion_mode'], task_state=state),
                     stage=dict(seconds=stage['settle_seconds'], frames=frames, position=last['position'],
                                command=last['command'], drive=last['drive'], errors=errors,
                                tolerance=stage['tolerance']))
        if self.guide is not None:
            self.guide.report.setdefault('ibis', []).append(dict(
                shown, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return shown

    def _card_entries(self):
        """The recording card's directory tree as the native FAT view lists it (path, kind, bytes, children)."""
        from tools.emulator.prepare.card import CardFiles
        return json.loads(CardFiles.for_board(self._card).medium().tree())

    def unsupported(self, name):
        return self._inputs['unsupported'].get(name)

    def _refuse(self, name):
        raise NotImplementedError(f'{self.catalog.data["body_id"]}: {self.unsupported(name)}')

    def execution_provenance(self):
        mode = ('strict' if self.board._native.execution_policy() == 'exact' and not self.board.discovery
                else 'discovery')
        boot_record = dict(execution_mode=mode, substitutions=[], continuations=[])
        record = dict(execution_mode=mode, substitutions=[], continuations=[],
                      started_from=dict(kind='checkpoint', execution_mode=mode, ancestry=[boot_record]))
        if self._cached_steps:
            record['cached_steps'] = deepcopy(self._cached_steps)
        if origin := getattr(self, '_walkthrough_checkpoint_origin', None):
            current = record['started_from']['ancestry']
            record['started_from'] = deepcopy(origin)
            record['started_from']['ancestry'].extend(row for row in current
                                                      if row not in record['started_from']['ancestry'])
        return record

    # Recording

    def start_recording(self, guide):
        self.guide, self._closed = guide, False
        self._start_tick = self.board.virtual_ticks
        guide.report['fixtures'].extend(deepcopy(self.fixtures))
        guide.report['profile'] = dict(configuration_id=self.document['configuration_id'],
                                       overlays=self.document['overlays'], boot_key=self.workspace.name)
        guide.report['limits'] = LIMITS

    def begin_segment(self):
        self._start_tick = self.board.virtual_ticks

    def stop_recording(self):
        self._closed = True
        if self.trial is not None and not self.trial.finished:
            guide = None
            if self.guide is not None:
                guide = dict(walkthrough=self.guide.report.get('identity', {}).get('walkthrough'),
                             source=self.guide.report.get('source'),
                             prerequisites=[row.get('walkthrough') for row in self.guide.report.get('prerequisites', [])])
            try:
                self.trial.finish(guide)
            finally:
                if self.guide is not None:
                    receipt = self.trial.record
                    self.guide.report['trial'] = dict(
                        receipt='trial/trial.json', complete=receipt['complete'],
                        manifest_sha256=receipt['manifest_sha256'], drained=receipt.get('drained'),
                        hold_guest_seconds=receipt.get('hold', {}).get('guest_seconds'))

    def _frame_image(self):
        import numpy as np
        from fujimod.recording import Frame
        frame = self._frame
        rgba = np.frombuffer(bytes(frame['rgba']), np.uint8).reshape(frame['height'], frame['width'], 4)
        return Frame.rgb(frame['width'], frame['height'], rgba[..., :3].tobytes())

    def capture(self):
        """The newest LCD frame after 0.3 s without a new one; in live view, after 0.35 s.

        The LCD publishes a frame only when its content changes. Menus and playback settle and
        go quiet. Live view never does: the declared scene has a moving band, so every scanout
        (about 30 per second) is new. There the screenshot is the newest frame 0.35 s after the
        call. Measured from the walkthrough keyframe (2026-11-20, scratch walk5/settle.py), the
        drawn reaction to an accepted input (Q, DISP/BACK, MENU, AE-L, Fn1, focus stick, selector,
        dials) ends within 0.29 s of the acceptance (MENU's full-screen redraw at 0.287 s);
        0.35 s adds one frame. Live view is at least 8 new frames since the call; the 1 s
        ceiling stays for anything else."""
        since = self.board.virtual_ticks
        first = None if self._frame is None else self._frame['sequence']
        last = [first, since]

        def settled():
            now = self.board.virtual_ticks
            if self._frame is not None and self._frame['sequence'] != last[0]:
                last[:] = self._frame['sequence'], now
            if self._frame is None:
                return False
            live = first is not None and self._frame['sequence'] - first >= 8
            return now - last[1] >= 0.3e9 or (live and now - since >= 0.35e9) or now - since >= 1e9
        self.wait_until(settled, 'an LCD frame', seconds=5)
        if self.guide is not None:
            self.guide.report.setdefault('captures', []).append(dict(
                output=self._observation['display_output'], sequence=self._frame['sequence'],
                width=self._frame['width'], height=self._frame['height'], frame_tick=self._frame_tick,
                instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return self._frame_image()

    @property
    def base(self):
        """The state after the shared boot, before any guide."""
        return self._base

    def start_at(self, name):
        """Continue from the named stock keyframe (keyframes.py; the catalog's `keyframes`): restore it,
        producing it first when it is absent, check its screen and install this run's mod build again.
        The guide's report names the keyframe as a fixture; its timeline continues."""
        from . import keyframes
        from tools.walkthroughs.execution import checkpoint_origin
        if 'sd_start' in self.document:
            raise ValueError(f'{self.catalog.data["body_id"]} stock keyframes belong to the stock start; a run '
                             'from an SD card has its own start only')
        if self._step_cache is not None:
            self._flush_step()
        elapsed = self.board.virtual_ticks - self._start_tick
        record = keyframes.restore(self, name)
        self._start_tick = self.board.virtual_ticks - elapsed
        self._walkthrough_checkpoint_origin = checkpoint_origin(record['execution'])
        if self.inventory.manifest.get('mode') == 'emulator':
            self.mod_install = self.install_mod(self.inventory.build)
        self._step_chain, self._pending_step = [['keyframe', name]], None
        described = keyframes.fixture(record)
        self.fixtures.append(described)
        if self.guide is not None:
            self.guide.report['fixtures'].append(deepcopy(described))
        return record

    def checkpoint(self):
        from tools.walkthroughs.execution import checked
        return dict(board_owner=self.board, board=self.board.checkpoint(),
                    execution=deepcopy(checked(self.execution_provenance())),
                    frame=self._frame, frame_tick=self._frame_tick, positions=dict(self._positions),
                    last_photo=deepcopy(self._last_photo), fixtures=deepcopy(self.fixtures),
                    menu_row=self._menu_row, menu_tab=self._menu_tab, menu_rows=self._menu_rows)

    def resume(self, snapshot, output):
        """Continue from a checkpoint() in a new output, as a freshly opened camera."""
        if self.guide is not None and not self._closed:
            raise RuntimeError('Resume requires the previous recording to be stopped')
        if self.trial is not None:
            raise RuntimeError('A trial install ends with its guide; the next guide installs on a fresh camera')
        from tools.walkthroughs.execution import checkpoint_origin
        if snapshot['board_owner'] is not self.board:
            raise ValueError(f'{self.catalog.data["body_id"]} checkpoints resume only on the board that took them')
        self.board.restore_checkpoint(snapshot['board'])
        self._walkthrough_checkpoint_origin = checkpoint_origin(snapshot['execution'])
        self.output, self.guide, self._closed, self.input_index = Path(output), None, False, None
        self._frame, self._frame_tick = snapshot['frame'], snapshot['frame_tick']
        self._positions = dict(snapshot['positions'])
        self._last_photo = deepcopy(snapshot['last_photo'])
        self.fixtures = deepcopy(snapshot['fixtures'])
        self._menu_row = snapshot['menu_row']
        self._menu_tab = snapshot['menu_tab']
        self._menu_rows = snapshot['menu_rows']
        self._step_chain, self._pending_step, self._cached_steps = [], None, []
        self._open_slots()
        self._start_tick = self.board.virtual_ticks
        return self

    # Physical input

    def _key(self, name, *, hold_seconds=None, presentation=None):
        """Queue a press and release through the panel; run past the scheduled release time."""
        hold = self._inputs['key_hold_seconds'] if hold_seconds is None else hold_seconds
        press = self.board.virtual_ticks
        release = press + round(hold * self.ticks_per_second)
        label = presentation or name
        if self.guide is not None:
            self.input_index = self.guide.input(label, True, self._seconds())
        self.board.input(name, True, at=press)
        self.board.input(name, False, at=release)
        self.wait_until(lambda: self.board.virtual_ticks > release, f'the release of {name}', seconds=hold + 1)
        if self.guide is not None:
            self.guide.input(label, False, self._seconds())

    def _position_input(self, control_id, position_id):
        """(apply, physical key, state, scanner row) of one catalog position of a control.

        A dial row names a board dial and its position labels; a key row names one board key
        that a position holds pressed (1) or released (0), as a lever whose contact latches. A lens
        row is a control of the mounted lens: the board's catalog control moves it and the scanner
        sees no key."""
        row = self._inputs['positions'].get(control_id)
        if row is None or position_id not in row['positions']:
            raise ValueError(f'No {self.catalog.data["body_id"]} position binding for {control_id} at {position_id}')
        if row.get('lens'):
            return (lambda: self.board.set_position(control_id, row['positions'][position_id])), None, None, None
        if 'key' in row:
            name, held = row['key'], row['positions'][position_id]
            def apply():
                self.board.input(name, bool(held), at=self.board.virtual_ticks)
            return apply, self._inputs['acceptance']['keys'][name], held, row['row']
        dial, name = row['dial'], row['positions'][position_id]
        key, pressed, scanner_row = self._inputs['acceptance']['positions'][dial][name]
        return (lambda: self.board.set_position(dial, name)), key, pressed, scanner_row

    def _held(self, control_id):
        """The position a control holds; a key row not yet moved holds its released position."""
        held = self._positions.get(control_id)
        row = self._inputs['positions'].get(control_id) or {}
        if held is None and 'key' in row:
            held = next(position for position, pressed in row['positions'].items() if not pressed)
        return held

    def _position(self, control_id, position_id):
        """Move a latched dial or lever to one catalog position."""
        apply, *_ = self._position_input(control_id, position_id)
        if self.guide is not None:
            self.input_index = self.guide.input(control_id, True, self._seconds())
        apply()
        self._positions[control_id] = position_id
        # Latched positions are debounced over two 25 ms scanner passes.
        self._run_for(0.2)
        if self.guide is not None:
            self.guide.input(control_id, False, self._seconds())

    def _shutter(self, half, full):
        lines = self._inputs['shutter']
        pressed = lines['pressed_high']
        self.board.gpio_input(*lines['half'], pressed if half else not pressed)
        self.board.gpio_input(*lines['full'], pressed if full else not pressed)

    @contextmanager
    def _input(self):
        with self.guide.action() if self.guide is not None else nullcontext():
            yield

    @staticmethod
    def _presentation(control_id, steps=None):
        if steps:
            return control_id + ('.increase' if steps > 0 else '.decrease')
        return control_id

    def _physical_control_document(self):
        from tools.bringup.reference_inputs import _catalog_controls
        selected = _catalog_controls(self.catalog.entry, root=self.catalog.root)
        if selected is None:
            raise ValueError('Firmware has no catalog control documents')
        return selected['physical_controls']

    def physical_controls(self):
        """The body catalog's physical controls."""
        controls = self._physical_control_document()['controls']
        if 'control_input' not in self._inputs and not any(
                item.get('connection_ids') for item in controls.values()):
            raise ValueError(f'{self.catalog.data["body_id"]}: no catalog control connections')
        return controls

    def stock_control_wiring(self):
        """The checked native inputs (StockControlWiring), when the catalog selects ladder
        coverage."""
        coverage = self._inputs.get('control_input')
        if coverage is None:
            return None
        if coverage['wiring'] != 'physical_ladders':
            raise ValueError('Unknown stock control wiring: ' + coverage['wiring'])
        rungs = [rung['control_id'] for ladder in self._physical_control_document()['ladders']
                 for rung in ladder['rungs']]
        # The board's own wired buttons: ladder rungs plus contact keys (GPIO pads) the catalog
        # cannot yet express as rungs. A bound control must have checked native wiring.
        wired = {item['id'] for item in json.loads(self.board.native.control_state())['inputs']
                 if item['kind'] == 'button' and item['supported']}
        bindings = dict(self._inputs['bindings'])
        bindings.update((f'{pad}.{direction}', key)
                        for pad, directions in self._inputs['pads'].items()
                        for direction, key in directions.items())
        if (not rungs or not set(rungs) <= wired or set(bindings) != wired
                or not set(bindings.values()) <= self._inputs['acceptance']['keys'].keys()):
            raise ValueError('Stock bindings must cover the checked body ladder rungs and wired contact keys, '
                             'and the scanner keys')
        rungs += sorted(wired - set(rungs))
        # Position controls the board wires natively (a mode dial on a scanner ADC) are driven
        # through their position bindings; a wired dial without one, or a binding the board does
        # not wire, is refused so coverage stays complete.
        state = json.loads(self.board.native.control_state())['inputs']
        dials = {item['id'] for item in state if item['kind'] == 'dial' and item['supported']}
        if dials != set(self._inputs.get('positions') or {}):
            raise ValueError('Stock position bindings must cover exactly the dials the board wires')
        # Command dials the board wires are turned one detent each way through their turn bindings.
        rotaries = {item['id'] for item in state if item['kind'] == 'rotary' and item['supported']}
        turns = self._inputs.get('turns') or {}
        if rotaries != set(turns) or not {name for turn in turns.values() for name in turn.values()} \
                <= self._inputs['acceptance']['keys'].keys():
            raise ValueError('Stock turn bindings must cover exactly the command dials the board wires, '
                             'and the scanner keys')
        # The lens aperture ring the board wires is driven through the lens ring binding; without
        # one its positions stay unsupported checks. A binding the board does not wire is refused.
        rings = {item['id'] for item in state if item['kind'] == 'ring' and item['supported']}
        ring = self._inputs.get('lens_ring')
        if ring is None:
            rings = set()
        elif rings != {ring['control']}:
            raise ValueError('The stock lens ring binding must name the aperture ring the board wires')
        playback = coverage['playback']
        if bindings.get(playback) != 'PLAY':
            raise ValueError('Stock Playback check requires a checked PLAY binding')
        return StockControlWiring(rungs, sorted(dials | rings), sorted(rotaries), playback)

    def control_positions(self, control_id):
        from tools.bringup.reference_inputs import _catalog_controls
        controls = _catalog_controls(self.catalog.entry, root=self.catalog.root)['physical_controls']['controls']
        return [dict(id=item['id'], label=item.get('label') or item['id'])
                for item in controls[control_id].get('positions') or ()]

    def control_position(self, control_id):
        """The position this session last drove (or the declared power-on position)."""
        return self._held(control_id)

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Apply one native input (see `_set_input`); a latched position is a cacheable step."""
        if state == 'position' and edge is None:
            return self._step(('position', control_id, position),
                              lambda: self._set_input(control_id, state, edge=edge, position=position,
                                                      steps=steps, seconds=seconds),
                              self.board.virtual_ticks)
        return self._set_input(control_id, state, edge=edge, position=position, steps=steps, seconds=seconds)

    def _set_input(self, control_id, state, *, edge=None, position=None, steps=None, seconds=3):
        """Apply one native input and return once the stock scanner has accepted it.

        Acceptance is the firmware's own call of the located key-event entry
        (`observation.key_event`: x0 the scanner physical key, x1 the state) with the input's
        physical key and state from `inputs.acceptance`; the entry is only observed. A latched
        position that the control already holds sends no new event, so its scanner row's
        debounced state is read instead. ``edge`` True records a press and sets ``input_index``;
        False records a release. A command-dial turn is observed at `observation.dial_event`
        instead when the body declares one (its dials post past the key-event entry)."""
        if state not in ('pressed', 'released', 'position', 'turn'):
            raise ValueError('Unsupported input state: ' + str(state))
        if (state == 'position') != (position is not None) or (state == 'turn') != (steps is not None):
            raise ValueError('Only a position input takes a position and only a turn takes steps')
        ring = self._inputs.get('lens_ring')
        if state == 'position' and ring is not None and control_id == ring['control']:
            return self._ring_position(position, edge, seconds)
        acceptance = self._inputs['acceptance']
        observed = 'key_event'
        if state == 'position':
            move, key, pressed, scanner_row = self._position_input(control_id, position)
            description = f'{control_id} at {position}'
            def apply():
                move()
                self._positions[control_id] = position
        elif state == 'turn':
            if steps not in (1, -1):
                raise ValueError(f'A {self.catalog.data["body_id"]} command-dial turn is one detent')
            name = self._inputs['turns'][control_id]['increase' if steps > 0 else 'decrease']
            key, pressed, description = acceptance['keys'][name], 1, name
            # A body whose dial steps bypass the key queue names their own entry.
            observed = 'dial_event' if 'dial_event' in self._observation else 'key_event'
            # The panel translates a command-dial press to one signed detent.
            def apply():
                self.board.input(name, True, at=self.board.virtual_ticks)
        else:
            base, _, direction = control_id.partition('.')
            name = (self._inputs['pads'][base][direction] if direction
                    else self._inputs['bindings'][control_id])
            key, pressed, description = acceptance['keys'][name], int(state == 'pressed'), name
            def apply():
                self.board.input(name, state == 'pressed', at=self.board.virtual_ticks)
        if edge is not None and self.guide is not None:
            index = self.guide.input(self._presentation(control_id, steps), edge, self._seconds())
            if edge:
                self.input_index = index
        applied = self.board.virtual_ticks
        if state == 'position' and key is None:
            apply()
            self.wait_until(lambda: self.board.control_state()['positions'].get(control_id) == position,
                            f'the lens control {description}', seconds=seconds)
        elif state == 'position' and self._held(control_id) == position:
            self._held_position(self._inputs['positions'][control_id].get('dial'), scanner_row, key, pressed,
                                description)
        else:
            self._accepted(apply, key, pressed, description, seconds, observed=observed, dial=state == 'turn')
        return applied

    def _display_levels(self):
        levels = self._observation.get('display_level')
        if levels is None:
            raise ValueError(f'{self.catalog.data["body_id"]}: the catalog declares no display level word')
        return levels

    def display_levels(self):
        """The body's shooting display levels, in DISP/BACK order from standard."""
        return list(self._display_levels()['levels'])

    def display_level(self):
        """The shooting display level the stock UI selected, or None for another mode."""
        field = self._display_levels()
        mode = self._word(field)
        return next((level for level, modes in field['levels'].items() if mode in modes), None)

    def set_display_level(self, level):
        """Press DISP/BACK until the stock display mode matches the request."""
        if level not in self.display_levels():
            raise ValueError('Unknown shooting display level: ' + str(level))
        for _ in range(8):
            if self.display_level() == level:
                return
            self._press_role('back')
            self._run_for(2)
        raise RuntimeError(f'DISP/BACK did not reach the {level} display level')

    def set_control_position(self, control_id, position, result):
        """Move a positional control until ``result()`` holds."""
        self.set_input(control_id, 'position', position=position)
        self.wait_until(result, f'{control_id} {position} result')

    def _scanner_row(self, key):
        """The scanner table row whose first byte is the physical key."""
        scanner = self._inputs['acceptance']['scanner']
        table = bytes(self.board.read_memory(scanner['base'], scanner['stride'] * SCANNER_ROWS))
        for row in range(SCANNER_ROWS):
            if table[row * scanner['stride']] == key:
                return row
        raise ValueError(f'The stock scanner table has no row for key {key}')

    def _accepted_by_scanner(self, apply, key, pressed, description, seconds, dial=False):
        """Apply an input, then run until its scanner row's debounced state is `pressed`.

        A policy that cannot observe the key-event entry (its code stops no core at an address)
        accepts on the scanner's own state: the same stock debounce, read after the entry ran.
        A command-dial detent has no scanner row (the dial poller reports it): it is accepted
        after DIAL_SETTLE_SECONDS, the measured end of the dial's drawn reaction, not observed."""
        if dial:
            apply()
            self._run_for(DIAL_SETTLE_SECONDS)
            return []
        scanner = self._inputs['acceptance']['scanner']
        address = (scanner['base'] + self._scanner_row(key) * scanner['stride']
                   + scanner['stable_offset'])
        apply()
        deadline = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
        while self.board.read_memory(address, 1)[0] != pressed:
            if self.board.virtual_ticks >= deadline:
                raise TimeoutError(f'The stock scanner did not accept {description} '
                                   f'(key {key}, state {pressed})')
            self._run(self._execution['step_instructions'])
        return []

    def _accepted(self, apply, key, pressed, description, seconds, *, observed='key_event', dial=False):
        """Apply an input, then observe the `observed` entry (the key-event entry, or the dial-event
        entry for a turn) until it receives (key, pressed)."""
        if self.board._native.execution_policy() != 'exact':
            return self._accepted_by_scanner(apply, key, pressed, description, seconds, dial)
        from fujimod._native.emulator import arm64_register
        native, address = self.board._native, self._key_handler(observed)
        located = self._observation[observed]
        registers = [arm64_register(name) for name in located['arguments']]
        cores = range(len(self.board.cpus) - 1)   # the A-class cores; the M4 runs no key path
        seen = []
        for core in cores:
            native.instruction_points(core, [address])
        try:
            apply()
            deadline = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
            while (key, pressed) not in seen:
                if self.board.virtual_ticks >= deadline:
                    raise TimeoutError(f'The stock scanner did not accept {description} '
                                       f'(key {key}, state {pressed}); key events: {seen}')
                self._run(self._execution['step_instructions'])
                while (event := native.instruction_event()) is not None:
                    core, pc = event
                    seen.append(tuple(native.reg_read(core, register) for register in registers))
                    native.instruction_resume(core, pc)
        finally:
            for core in cores:
                native.instruction_points(core, [])
        return seen

    def _key_handler(self, observed='key_event'):
        """The direct entry, or the located handler registered at runtime."""
        located = self._observation.get(observed)
        if isinstance(located, Mapping) and 'entry' in located:
            entry = located['entry']
            if type(entry) is int and entry > 0 and not {'pointer', 'handlers'} & located.keys():
                return entry
            raise ValueError('Invalid direct key-event entry')
        if (not isinstance(located, Mapping) or type(located.get('pointer')) is not int
                or not located.get('handlers')):
            raise ValueError(f'{self.catalog.data["body_id"]}: no located key-event entry')
        handler = int.from_bytes(bytes(self.board.read_memory(located['pointer'], 8)), 'little')
        if handler not in located['handlers']:
            raise ValueError(f'The key handler at {located["pointer"]:#x} is {handler:#x}, not a located '
                             'key-event handler (' + ', '.join(f'{item:#x}' for item in located['handlers']) + ')')
        return handler

    def _ring_position(self, position, edge, seconds):
        """Turn the lens aperture ring to a catalog position, first fitting a declared lens that
        has the stop when the fitted one does not. Accepted once the firmware's ring word
        (`inputs.lens_ring.word`) holds the stop the fitted lens reports."""
        ring = self._inputs['lens_ring']
        control = self._physical_control_document()['controls'][ring['control']]
        values = {item['id']: item['key']['value'] for item in control['behavior']['motion']['positions']}
        if position not in values:
            raise ValueError(f'No {self.catalog.data["body_id"]} aperture ring position {position}')
        if values[position]:
            self._fit_lens_with_stop(values[position], seconds)
        if edge is not None and self.guide is not None:
            index = self.guide.input(self._presentation(ring['control']), edge, self._seconds())
            if edge:
                self.input_index = index
        applied = self.board.virtual_ticks
        self.board.set_position(ring['control'], position)
        self._positions[ring['control']] = position
        word = ring['word']

        def accepted():
            stop = (self._lens_device().get('lens') or {}).get('aperture_ring')
            held = int.from_bytes(bytes(self.board.read_memory(word['address'], word['width'])), 'little')
            return stop is not None and (stop == 0) == (values[position] == 0) and held == stop
        self.wait_until(accepted, f'the firmware ring word at {position}', seconds=seconds)
        return applied

    def _fit_lens_with_stop(self, f_tenths, seconds):
        """Keep the fitted lens when its ring has the stop; otherwise take it off and fit the
        first declared lens (`inputs.lens_ring.lenses`) that has it, until the body has
        identified and initialized the new lens."""
        from tools import catalog_records

        def optics(part):
            model = catalog_records.part(part)['model']['interface']
            return model['name'], model['optics']

        def has_stop(part):
            _, lens = optics(part)
            return (lens['aperture_ring'] and round(lens['widest_f'][0] * 10) <= f_tenths
                    <= round(lens['smallest_f'] * 10))
        if has_stop(self._fitted_lens):
            return
        part = next((part for part in self._inputs['lens_ring']['lenses'] if has_stop(part)), None)
        if part is None:
            raise ValueError(f'No declared {self.catalog.data["body_id"]} lens has the ring stop F{f_tenths / 10:g}')
        name, _ = optics(part)
        if self.guide is not None:
            self.guide.input(f'Fit {name}', True, self._seconds())
        self.board.detach_lens()
        self.wait_until(lambda: not self.observe_lens()['present'], 'the body to see the lens removed',
                        seconds=seconds)
        self.board.attach_lens(catalog_records.part(part))
        self._fitted_lens = part
        self.wait_until(lambda: self.observe_lens()['initialized'] and self.observe_lens()['model'] == name,
                        f'the body to initialize {name}', seconds=max(seconds, 10))
        if self.guide is not None:
            self.guide.input(f'Fit {name}', False, self._seconds())

    def _held_position(self, dial, row, key, pressed, description):
        """A position already held: its scanner row's debounced state must already match, or,
        for a dial whose rows report moves only (`acceptance.position_state`), the firmware's
        word holding the current position's physical key."""
        held = self._inputs['acceptance'].get('position_state', {}).get(dial)
        if held is not None:
            current = int.from_bytes(bytes(self.board.read_memory(held['address'], 4)), 'little')
            if current != key:
                raise ValueError(f'The stock scanner does not hold {description} '
                                 f'(state word {held["address"]:#x} holds key {current}, expected {key})')
            return
        scanner = self._inputs['acceptance']['scanner']
        address = scanner['base'] + row * scanner['stride'] + scanner['stable_offset']
        state = self.board.read_memory(address, 1)[0]
        if state != pressed:
            raise ValueError(f'The stock scanner does not hold {description} '
                             f'(row {row} key {key} state {state}, expected {pressed})')

    def _shooting(self):
        """REC holds the UI mode, with the stock menu closed on a body that declares its menu flag
        (`observation.menu.active`): a Movie-mode menu keeps the REC UI mode."""
        if self.mode() != self.catalog.modes['record']:
            return False
        active = self._observation.get('menu', {}).get('active')
        return active is None or self._word(active) == active['closed']

    def return_to_shooting(self, *, fresh_frame=False):
        """Leave playback with PLAY (or a menu with BACK) until REC holds a drawn screen."""
        for _ in range(4):
            if self._shooting():
                break
            name = 'PLAY' if self.mode() == self.catalog.modes['play'] else 'BACK'
            self._key(name)
            try:
                self.wait_until(self._shooting, 'the REC screen', seconds=3)
            except TimeoutError:
                continue
        prior_frame = self.render_probe()['frame'] if fresh_frame else None
        self.wait_until(lambda: self._shooting() and self._drawn()
                        and (not fresh_frame or self._frame['sequence'] != prior_frame),
                        'a drawn REC screen', seconds=self._execution.get('drawn_rec_timeout_seconds', 5))

    # Camera actions

    def start_scene(self):
        """The declared virtual scene is on the sensor from power-on."""

    def prepare_still_capture(self):
        """Still capture reads the same declared scene; there is no other sensor input to select.
        The body is put in its still capture mode first."""
        self.select_capture_mode('still')

    # Native routes: how the body reaches a state, declared per body in `inputs.routes`.

    CAPTURE_MODES = dict(still=dict(control='still_movie_mode_dial', position='STILL'),
                         movie=dict(control='still_movie_mode_dial', position='MOVIE'))

    def _routes(self, name, default=None):
        return self._inputs.get('routes', {}).get(name, default)

    def fujimod_row_controls(self):
        """The focus stick presses from the first enabled row of the SHOOTING SETTING tab to its last row,
        FUJIMOD. UP wraps to it, unless the body declares how many DOWN presses reach it
        (`inputs.routes.fujimod_row`)."""
        route = self._routes('fujimod_row')
        return ['focus_stick.up'] if route is None else ['focus_stick.down'] * route['down']

    def select_menu_route(self, name, value):
        """Set a catalog menu value (`inputs.routes.NAME`, one of its `values`) through the stock menu
        with the physical keys, as the focus-mode route does; a value already stored takes no input."""
        route = self._routes(name)
        if route is None:
            raise ValueError(f'{self.catalog.data["body_id"]} declares no menu route {name}')
        if value not in route['values']:
            raise ValueError(f'{self.catalog.data["body_id"]} route {name} has no value {value}: '
                             + ', '.join(route['values']))
        self._step(('menu', name, value), lambda: self._select_menu_value(name, value))

    def _select_menu_value(self, name, value):
        route = self._routes(name)
        if self._word(route['setting']) != route['values'][value]:
            self._menu_value(route['route'], route['setting'], route['values'][value], name)

    def select_drive(self, name):
        """Choose a drive row (`inputs.routes.drive.values`) with the physical keys: the route's DRIVE key
        opens the stock list on the stored row, the stick moves by the difference of the rows in the
        route's `order`, and MENU/OK keeps it. A value already stored takes no input."""
        route = self._routes('drive')
        if route is None:
            raise ValueError(f'{self.catalog.data["body_id"]} declares no drive route')
        if name not in route['values']:
            raise ValueError(f'{self.catalog.data["body_id"]} drive route has no value {name}: '
                             + ', '.join(route['values']))
        stored = self._word(route['setting'])
        current = next((row for row, word in route['values'].items() if word == stored), None)
        if current is None:
            raise RuntimeError(f'The stock drive setting holds {stored}, outside the measured {list(route["values"])}')
        if current == name:
            return dict(name=name, value=stored, steps=0)
        steps = route['order'].index(name) - route['order'].index(current)
        keys, settle = self._menu_keys(), self._observation['menu']['settle_seconds']
        drive_key, drive_control = self._bound_key(route['key'])
        self.return_to_shooting()
        with self.guide.action() if self.guide is not None else nullcontext():
            self._key(drive_key, presentation=drive_control)
            self._run_for(settle)
            for _ in range(abs(steps)):
                control = 'selector_down_button' if steps > 0 else 'selector_up_button'
                self._key(keys[control], presentation=control)
                self._run_for(settle)
            self._key(keys['menu_ok_button'], presentation='menu_ok_button')
            self._run_for(settle)
        self.return_to_shooting()
        if self._word(route['setting']) != route['values'][name]:
            raise RuntimeError(f'The stock drive list did not keep {name} (store {self._word(route["setting"])})')
        result = dict(name=name, value=route['values'][name], steps=steps)
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(result, name='DRIVE'))
        return result

    def _step(self, label, perform, skipped=None):
        """Run one cacheable step, or restore the state a cached run left after it (see step_cache).
        The state after a step is saved when the next step begins, so a step whose result the guide
        rejected is not kept."""
        if self._step_cache is None:
            return perform()
        self._flush_step()
        chain = [*self._step_chain, list(label)]
        saved = self._step_cache.load(chain)
        if saved is not None:
            keyframe, state = saved
            from fujimod._native.emulator import Checkpoint
            self.board.restore_checkpoint(Checkpoint.from_bytes(keyframe))
            self._positions, self._menu_row = state['positions'], state['menu_row']
            self._menu_tab, self._menu_rows = state['menu_tab'], state['menu_rows']
            self._walkthrough_checkpoint_origin = state['origin']
            self._step_chain = chain
            self._cached_steps.append(list(label))
            self._frame = None
            self.return_to_shooting()
            return skipped
        result = perform()
        self._step_chain = chain
        from tools.walkthroughs.execution import checkpoint_origin
        self._pending_step = (chain, self.board.checkpoint(), dict(
            positions=dict(self._positions), menu_row=self._menu_row, menu_tab=self._menu_tab,
            menu_rows=deepcopy(self._menu_rows), origin=checkpoint_origin(self.execution_provenance())))
        return result

    def _flush_step(self):
        """Save the state after the last completed step, now that the guide went on past it."""
        if self._pending_step is None:
            return
        (chain, keyframe, state), self._pending_step = self._pending_step, None
        self._step_cache.save(chain, keyframe.to_bytes(), state)

    def menu_route_value(self, name):
        """The value name stored for a catalog menu route, or None for a stored word it does not list."""
        route = self._routes(name)
        stored = self._word(route['setting'])
        return next((key for key, word in route['values'].items() if word == stored), None)

    def settle(self, ticks):
        """Run the guest for `ticks` virtual ticks."""
        self._run_for(ticks / self.ticks_per_second)

    def zebra_lower_bound(self):
        """The lower zebra bound the display controller's image holds (`observation.zebra_lower_bound`)."""
        located = self._observation['zebra_lower_bound']
        return self._word(located) & located['mask']

    def mod_word(self, name):
        """The 32-bit word of a symbol of the installed mod build, read from guest memory."""
        rows = [row for row in self.inventory.manifest['symbols'] if row['name'] == name]
        if len(rows) != 1 or rows[0]['size'] != 4:
            raise ValueError(f'The installed mod build has no single 4-byte symbol {name}')
        return int.from_bytes(bytes(self.board.read_memory(int(rows[0]['address'], 16), 4)), 'little')

    def select_capture_mode(self, kind):
        """Put the body in its `still` or `movie` capture mode through the control the catalog routes
        it to (`inputs.routes.capture_mode`, by default the STILL/MOVIE lever), and return the control
        and the position held before. A control already at the position takes no input. A control the
        catalog does not bind as a position input cannot be moved: the call fails by name rather
        than assuming the mode."""
        routes = self._routes('capture_mode')
        if routes is not None and 'setting' in routes:
            return self._select_capture_mode_by_menu(routes, kind)
        if routes is None:
            if 'still_movie_mode_dial' not in self._inputs['positions'] and kind == 'still':
                # No declared route and no still/movie lever: no control leaves stills.
                return None, None
            routes = self.CAPTURE_MODES
        if kind not in routes:
            raise ValueError(f'{self.catalog.data["body_id"]}: no capture mode route for {kind}')
        control, position = routes[kind]['control'], routes[kind]['position']
        previous = self._positions.get(control)
        if previous != position:
            self._position(control, position)
        return control, previous

    CAPTURE_MODE_MENU = 'capture_mode_menu'

    def _select_capture_mode_by_menu(self, route, kind):
        """A body without a still/movie control chooses the capture mode in a stock list
        (`inputs.routes.capture_mode` with a `setting`): the `open` control shows the list with
        its cursor on the stored mode, the mode's `steps` control moves the cursor, and the stored setting
        follows the cursor, so the cursor is stepped until the setting holds the mode's value and
        `accept` closes the list. Returns CAPTURE_MODE_MENU and the mode held before (None for a
        stored value the route does not name)."""
        if kind not in route['values']:
            raise ValueError(f'{self.catalog.data["body_id"]}: no capture mode route for {kind}')
        stored = self._word(route['setting'])
        previous = next((name for name, value in route['values'].items() if value == stored), None)
        if stored == route['values'][kind]:
            return self.CAPTURE_MODE_MENU, previous
        bindings, record = self._menu_keys(), self.catalog.modes['record']
        with self.guide.action() if self.guide is not None else nullcontext():
            # The body does not take the list's control while it is still finishing a recording.
            self._run_for(route['ready_seconds'])
            self._key(bindings[route['open']], presentation=route['open'])
            self._run_for(route['settle_seconds'])
            for _ in range(route['max_steps']):
                if self._word(route['setting']) == route['values'][kind]:
                    break
                self._key(bindings[route['steps'][kind]], presentation=route['steps'][kind])
                self._run_for(route['settle_seconds'])
            else:
                raise RuntimeError(f'The stock capture mode list did not reach {kind} in '
                                   f'{route["max_steps"]} steps')
            self._key(bindings[route['accept']], presentation=route['accept'])
            self._run_for(route['settle_seconds'])
        if self._word(route['setting']) != route['values'][kind]:
            raise RuntimeError(f'The stock capture mode list did not keep {kind}')
        self.wait_until(lambda: self.mode() == record and self._drawn(), 'the drawn REC screen', seconds=5)
        return self.CAPTURE_MODE_MENU, previous

    def _restore_capture_mode(self, control, previous):
        """Put the capture mode control back where select_capture_mode found it."""
        if control is None or previous is None:
            return
        if control == self.CAPTURE_MODE_MENU:
            self.select_capture_mode(previous)
        elif previous != self._positions[control]:
            self._position(control, previous)

    def focus_modes(self):
        """The focus modes (mf, afs, afc) the body selects natively: the selector's positions, or the
        values of the body's focus-mode menu route."""
        route = self._routes('focus_mode')
        if route is not None:
            return list(route['values'])
        self._require_focus_selector()
        return super().focus_modes()

    def _require_focus_selector(self):
        if 'focus_mode_selector' not in self._inputs['positions']:
            raise ValueError(f'{self.catalog.data["body_id"]} has no focus selector position binding and no '
                             'inputs.routes.focus_mode menu route: no native route to a focus mode')

    def set_focus_mode(self, mode):
        """Select a focus mode natively: the selector at the mode's position, accepted by the stock
        scanner, or the menu list the catalog routes it to (`inputs.routes.focus_mode`)."""
        if mode not in FOCUS_POSITIONS:
            raise ValueError('Unsupported focus selector position: ' + str(mode))
        route = self._routes('focus_mode')
        if route is not None:
            if mode not in route['values']:
                raise ValueError(f'{self.catalog.data["body_id"]} has no stock focus mode {mode}')
            if self._word(route['setting']) != route['values'][mode]:
                self._menu_value(route['route'], route['setting'], route['values'][mode], 'FOCUS MODE')
            return
        self._require_focus_selector()
        if self._positions.get('focus_mode_selector') == FOCUS_POSITIONS[mode]:
            return
        self.set_input('focus_mode_selector', 'position', position=FOCUS_POSITIONS[mode])

    def _focus_mode(self):
        """The current focus mode name (mf, afs, afc) or None: the stored value of the body's
        focus-mode menu route, else the selector's position."""
        route = self._routes('focus_mode')
        if route is not None:
            stored = self._word(route['setting'])
            return next((name for name, value in route['values'].items() if value == stored), None)
        return {position: name for name, position in FOCUS_POSITIONS.items()}.get(
            self._positions.get('focus_mode_selector'))

    def half_press_shutter(self):
        """A half press in the selected focus mode, held until the stock AF posts its result.

        The AF result word (observation.focus_result) keeps the last evaluation, so this press
        must itself run the stock contrast evaluation (observation.lens.af_result.evaluation_entry)
        and post the AF result; otherwise the word says nothing about this press and the call
        fails. The result, the evaluation's focus target and the body's lens read-back after the
        final drive go to the report. Nothing is written."""
        located = self._observation['focus_result']
        mode = self._focus_mode()
        if mode not in ('afs', 'afc'):
            raise RuntimeError('A half press reports a stock AF result only in AF-S or AF-C')
        events, final, index = self._half_press_trace(mode)
        if not any(event['kind'] == 'evaluation' for event in events):
            raise RuntimeError('The half press did not run the stock AF evaluation')
        if not any(event['kind'] == 'result' and event['values']['x0'] == 0 for event in events):
            raise RuntimeError('The stock AF posted no result during the half press')
        kind = self._word(located)
        result = dict(native_inputs=[dict(control='shutter_button', stage='half_press', input_index=index)],
                      focus_mode=mode, result=kind, focused=kind in located['focused'],
                      target=self._word(located['target'], signed=True),
                      observed_position=final['focus_read_back'], unit='lens focus position units',
                      basis=located['basis'],
                      limits='The stock AF evaluated the emulator scene; the lens is the emulator model')
        if self.guide is not None:
            self.guide.report.setdefault('focus_result', []).append(result)
        return result

    # Lens

    def _lens_device(self):
        located = self._observation['lens']
        states = json.loads(self.board._native.device_states(located['device']))
        if len(states) != 1:
            raise RuntimeError(f'Expected one {self.catalog.data["body_id"]} X-mount lens connector')
        return states[0]

    def observe_lens(self):
        """The lens record the body stored at startup and the body's own focus read-back.

        Present: the identification store holds the record the body copied from the lens in
        its startup (lens code, and the registration bytes are not all 0xff). Initialized: the
        lens is powered and released, no motion is in flight, and the body holds the focus
        position of the lens's last focus report (family 0x21 or the focus state). The body
        reads the position during a move and takes the ready line's rise as its end, so that
        report can lie inside a move that has since ended. Read only."""
        located = self._observation['lens']
        store = located['identification']
        record = bytes(self.board.read_memory(store['address'], store['bytes']))
        start, end = store['registration']
        code = record[:store['code_bytes']].rstrip(b'\0')
        registered = any(byte != 0xff for byte in record[start:end])
        field = located['focus_position']
        body_position = int.from_bytes(bytes(self.board.read_memory(field['address'], field['width'])),
                                       'little', signed=True)
        device = self._lens_device()
        lens = device.get('lens') or {}
        # A released lens holds ready high only after every motion has ended, so the
        # focus motion's target is then its position.
        settled = bool(lens.get('ready_high'))
        wire = device['transport']['wire']['state']
        lens_position, reported = wire['focus']['target'], wire.get('reported_focus')
        shown = dict(present=bool(code) and registered,
                     initialized=bool(lens.get('powered')) and bool(lens.get('serving')) and settled
                     and body_position == reported,
                     lens_code=code.decode('ascii', 'replace'), registered=registered,
                     model=record[0x20:0x60].split(b'\0')[0].decode('ascii', 'replace'),
                     body_focus_position=body_position, reported_focus_position=reported,
                     lens_focus_position=lens_position,
                     lens=dict(lens), basis=located['basis'])
        if self.guide is not None:
            self.guide.report.setdefault('lens', []).append(shown)
        return shown

    def _lens_data(self, offset, size):
        """Bytes of the lens data the body stored from the lens catalog (configuration store)."""
        located = self._observation['lens']['data']
        base = int.from_bytes(bytes(self.board.read_memory(located['store_pointer'], 8)), 'little')
        return bytes(self.board.read_memory(base + offset, size))

    def _f_number(self, code):
        """F-number x 100 of an aperture code at the lens's zoom step, by the body's own tables
        (0x1537e4c: index u8 [0x734600 + 31z + c], F x 100 u16 [0x722530 + 2 index])."""
        located = self._observation['lens']['data']
        index = self._lens_data(located['aperture_index'] + 31 * located['zoom_step'] + code, 1)[0]
        if index == 0xff:
            raise RuntimeError(f'The lens catalog has no F-number for aperture code {code}')
        return int.from_bytes(self._lens_data(located['f_numbers'] + 2 * index, 2), 'little')

    # A press right after a mode dial change does nothing (X-M5 probe of 2026-12-08: the AE and AF
    # started only after the REC screen had settled), so a change to stills waits this long.
    STILL_SETTLE_SECONDS = 2.0

    def _enter_still_capture(self):
        """A half press drives the stock AE and AF only in the still capture mode: put the body there
        (a body that boots in movie, such as the X-M5 on its Vlog position, needs its mode dial moved)
        and let the REC screen settle when that changed the mode."""
        control, previous = self.select_capture_mode('still')
        if control == self.CAPTURE_MODE_MENU:
            changed = previous != 'still'
        else:
            changed = control is not None and previous != (
                self._routes('capture_mode') or self.CAPTURE_MODES)['still']['position']
        if changed:
            self._run_for(self.STILL_SETTLE_SECONDS)

    def _half_press_trace(self, mode, settle=0.3):
        """Hold S1 in a focus mode until the stock AF result is posted, release, and return the
        lens commands and the body's lens read-backs observed meanwhile (nothing is written)."""
        from fujimod._native.emulator import arm64_register
        located = self._observation['lens']
        points = {located['aperture_command']['entry']: 'aperture',
                  located['focus_commands']['target_entry']: 'focus',
                  located['focus_commands']['stop_entry']: 'focus-stop',
                  located['af_result']['entry']: 'result',
                  located['af_result']['evaluation_entry']: 'evaluation'}
        native, cores = self.board._native, range(len(self.board.cpus) - 1)
        registers = {name: arm64_register(name) for name in ('x0', 'x1', 'x2', 'x3')}
        events = []
        self._enter_still_capture()
        previous_mode = self._focus_mode()
        self.set_focus_mode(mode)
        input_index = None

        def run(seconds, stop=None):
            end = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
            while self.board.virtual_ticks < end:
                self._run(self._execution['step_instructions'])
                while (event := native.instruction_event()) is not None:
                    core, pc = event
                    values = {name: native.reg_read(core, register) for name, register in registers.items()}
                    events.append(dict(kind=points[pc], values=values, ticks=self.board.virtual_ticks,
                                       aperture_read_back=self._word(located['aperture_read_back']),
                                       focus_read_back=self._word(located['focus_position'], signed=True)))
                    native.instruction_resume(core, pc)
                if stop is not None and stop():
                    return
        for core in cores:
            native.instruction_points(core, list(points))
        try:
            with self.guide.action() if self.guide is not None else nullcontext():
                self._shutter(False, False)
                run(0.05)
                if self.guide is not None:
                    input_index = self.guide.input('shutter_button', True, self._seconds())
                self._shutter(True, False)
                run(located['af_result']['timeout_seconds'],
                    stop=lambda: any(e['kind'] == 'result' and e['values']['x0'] == 0 for e in events))
                self._shutter(False, False)
                if self.guide is not None:
                    self.guide.input('shutter_button', False, self._seconds())
                run(settle)
                final = dict(aperture_read_back=self._word(located['aperture_read_back']),
                             focus_read_back=self._word(located['focus_position'], signed=True))
        finally:
            for core in cores:
                native.instruction_points(core, [])
        if previous_mode is not None:
            self.set_focus_mode(previous_mode)
        return events, final, input_index

    def word(self, address):
        """Observe one 32-bit little-endian word from guest RAM, by address or symbol name."""
        if isinstance(address, str):
            address = self.symbols[address]
        return int.from_bytes(bytes(self.board.read_memory(address, 4)), 'little')

    def _menu_tree(self):
        tree = getattr(self, '_cached_menu_tree', None)
        if tree is None:
            from tools.bringup.reference_inputs import firmware_document
            facts = firmware_document(self.catalog.entry)
            tree = facts['facts']['menu_tree']['value']
            self._cached_menu_tree = tree
        return tree

    def address(self, name):
        if name in self.symbols:
            return self.symbols[name]
        tree = self._menu_tree()
        if name in tree['roles']:
            role_id = tree['roles'][name]
            for node in tree['nodes'].values():
                if node['node_index'] == role_id:
                    return node['address']
        return super().address(name)

    def menu(self):
        """Observe the active 64-bit XP5 menu cursor and its `struct fm_menu_node`."""
        self.check(dict(failure=self.board.failure))
        tree = self._menu_tree()
        cursor_addr = tree['cursor_address']
        pointer = int.from_bytes(bytes(self.board.read_memory(cursor_addr, 8)), 'little')
        cursor = int.from_bytes(bytes(self.board.read_memory(cursor_addr + tree['cursor_offset'], 4)), 'little')
        if not pointer:
            return dict(pointer=0, menu_id=0, type_code=0, setting_id=0, cursor=0,
                        raw_items=[], selected_item=None)
        raw = bytes(self.board.read_memory(pointer, 48))
        menu_id, type_code, setting_id, rows_per_page, flags_word = struct.unpack_from('<5I', raw, 0)
        parent_pointer, item_array, records_pointer = struct.unpack_from('<3Q', raw, 24)
        raw_items = []
        if item_array:
            for index in range(1024):
                entry = bytes(self.board.read_memory(item_array + index * 16, 16))
                key, child = struct.unpack_from('<I4xQ', entry, 0)  # struct fm_menu_row: key, reserved, child
                if key == 0x7ffffffe and child == 0:
                    break
                raw_items.append(dict(index=index, value=key, child_pointer=child))
        selected_item = raw_items[cursor] if 0 <= cursor < len(raw_items) else None
        return dict(pointer=pointer, menu_id=menu_id, type_code=type_code, setting_id=setting_id,
                    rows_per_page=rows_per_page, flags_word=flags_word, parent_pointer=parent_pointer,
                    item_array=item_array, records_pointer=records_pointer, cursor=cursor,
                    raw_items=raw_items, selected_item=selected_item)

    def _menu_control(self, name):
        if name == 'q':
            control, key = self._role('quick_menu')
            return key, control
        if name == 'back':
            control, key = self._role('back')
            return key, control
        if name in ('menu', 'ok'):
            return self._bound_key('menu_ok_button')
        pads = self._inputs.get('pads', {})
        if name in ('up', 'down', 'left', 'right') and 'focus_stick' in pads:
            return pads['focus_stick'][name], f'focus_stick.{name}'
        menu_keys = self._menu_keys()
        if name in menu_keys:
            return menu_keys[name], name
        raise ValueError(f'Unknown XP5 menu control {name}')

    def press(self, name, *, navigation=False, capture=True):
        key, control = self._menu_control(name)
        self._key(key, presentation=control)
        self.settle(round(DIAL_SETTLE_SECONDS * self.ticks_per_second))

    def hold_until(self, name, predicate):
        key, _control = self._menu_control(name)
        self.board.input(key, True, at=self.board.virtual_ticks)
        try:
            self.wait_until(lambda: predicate(self.menu()), f'held key {name}', seconds=5)
        finally:
            self.board.input(key, False, at=self.board.virtual_ticks)
        self.settle(round(DIAL_SETTLE_SECONDS * self.ticks_per_second))

    def until(self, name, predicate, limit=50):
        for _ in range(limit):
            if predicate(self.menu()):
                return
            self.press(name, navigation=True)
        raise AssertionError(f'Menu predicate did not match within {limit} presses of {name}')

    def select_q_tile(self, row, column):
        rows, columns = 4, 4
        if type(row) is not int or type(column) is not int or not 1 <= row <= rows or not 1 <= column <= columns:
            raise ValueError('Q position is outside the 4x4 grid')
        target = (row - 1) * columns + column - 1
        q_code = self._menu_tree()['roles']['quick_menu']
        edit_ptr = self.address('edit_quick_menu')
        for _ in range(rows + columns - 1):
            menu = self.menu()
            # The edit screen's rows hold each tile's item key; the cursor is the tile.
            if menu['pointer'] == edit_ptr or menu['menu_id'] == q_code:
                current = menu['cursor']
            else:
                raise ValueError('Open Q or EDIT/SAVE QUICK MENU before choosing a tile')
            if current == target:
                return
            if current // columns != target // columns:
                key = 'down' if current // columns < target // columns else 'up'
            else:
                key = 'right' if current % columns < target % columns else 'left'
            self.press(key, navigation=True)
        raise AssertionError('Could not select the requested Q tile')

    def dial(self, direction=1):
        if direction not in (-1, 1):
            raise ValueError('Dial direction must be -1 or 1')
        turns = self._inputs['turns']['rear_command_dial']
        key = turns['increase'] if direction > 0 else turns['decrease']
        self._key(key, presentation='rear_command_dial')
        self.settle(round(DIAL_SETTLE_SECONDS * self.ticks_per_second))

    def _read_cstr(self, address, limit=64):
        raw = bytes(self.board.read_memory(address, limit))
        return raw.split(b'\x00', 1)[0].decode('ascii', 'replace')

    def _q_action_slots(self):
        if 'FM_Projection_qActionCount' not in self.symbols or 'FM_Projection_qActions' not in self.symbols:
            return []
        count = self.word('FM_Projection_qActionCount')
        actions_addr = self.symbols['FM_Projection_qActions']
        names_addr = self.symbols.get('FM_modActionNames')
        actions_table = self.symbols.get('FM_modActions')
        label_off = ACTION_DECL_LABEL if actions_table else None
        if not names_addr:
            return []
        slots = []
        for slot in range(count):
            action_id = self.word(actions_addr + slot * 4)
            index = (action_id & 0xffff) - 0x3000
            name_ptr = int.from_bytes(bytes(self.board.read_memory(names_addr + index * 8, 8)), 'little')
            decl_name = self._read_cstr(name_ptr) if name_ptr else f'mod_q_{slot}'
            decl_label = None
            if actions_table and label_off is not None:
                decl_ptr = int.from_bytes(bytes(self.board.read_memory(actions_table + index * 8, 8)), 'little')
                label_ptr = int.from_bytes(bytes(self.board.read_memory(decl_ptr + label_off, 8)), 'little')
                if label_ptr:
                    decl_label = self._read_cstr(label_ptr)
            slots.append((slot, index, decl_name, decl_label))
        return slots

    def _q_item_label(self, name):
        items = getattr(self.inventory, 'items', None) or {}
        if name in items and items[name].get('label'):
            return items[name]['label']
        from fujimod.walkthroughs import ref
        from tools.walkthroughs.menu_labels import reference_route
        try:
            route = reference_route(self, ref(menu=name))
        except Exception:
            return None
        return route[-1] if route else None

    def _find_q_action_slot(self, name):
        target = name[:-5] if name.endswith('_item') else name
        slots = self._q_action_slots()
        for entry in slots:
            if entry[2] in (name, target):
                return entry
        label = self._q_item_label(name)
        if label:
            for entry in slots:
                if entry[3] == label:
                    return entry
        return None

    def q_assignment(self, tile):
        if not 0 <= tile < 16:
            raise ValueError('Q tile is outside the 4x4 grid')
        q_ptr = self.address('quick_menu')
        raw = bytes(self.board.read_memory(q_ptr, 48))
        item_array = struct.unpack_from('<Q', raw, 32)[0]
        entry = bytes(self.board.read_memory(item_array + tile * 16, 16))
        key, _child = struct.unpack_from('<I4xQ', entry, 0)
        if self.is_stock_q_key(key):
            return None
        slot = key - Q_ACTION_KEY_BASE
        for s, _index, decl_name, decl_label in self._q_action_slots():
            if s == slot:
                items = getattr(self.inventory, 'items', None) or {}
                candidate = f'{decl_name}_item'
                if candidate in self.symbols or candidate in items:
                    return candidate
                if decl_label:
                    for item_name, item_meta in items.items():
                        if item_meta.get('label') == decl_label:
                            return item_name
                return candidate
        return f'mod_q_{slot}'

    def q_tile_item(self, tile):
        """What stock draws a Q tile from: the tile's key and its own node, which names the item's
        setting and holds one row and one record per value. `title` and `values` are the text IDs
        of the title and of each value, from those records."""
        if not 0 <= tile < 16:
            raise ValueError('Q tile is outside the 4x4 grid')
        raw = bytes(self.board.read_memory(self.address('quick_menu'), 48))
        item_array = struct.unpack_from('<Q', raw, 32)[0]
        key, own = struct.unpack_from('<I4xQ', bytes(self.board.read_memory(item_array + tile * 16, 16)), 0)
        if not own:
            return dict(key=key, setting=None, title=None, values=[])
        node = bytes(self.board.read_memory(own, 48))
        rows, records = struct.unpack_from('<2Q', node, 32)
        values = []
        while rows and records and len(values) < 64:
            row_key = struct.unpack_from('<I', bytes(self.board.read_memory(rows + len(values) * 16, 4)))[0]
            if row_key == 0x7ffffffe:
                break
            record = bytes(self.board.read_memory(records + len(values) * MENU_RECORD_BYTES, 24))
            values.append(struct.unpack_from('<I', record, 16)[0])
        title = struct.unpack_from('<I', bytes(self.board.read_memory(records, 4)))[0] if records and values else None
        return dict(key=key, setting=struct.unpack_from('<i', node, 8)[0], title=title, values=values)

    def assignment_key(self, name, *, fn=False):
        found = self._find_q_action_slot(name)
        if found is not None:
            return Q_ACTION_KEY_BASE + found[0]
        raise ValueError(f'Unknown XP5 Q assignment item {name}')

    @staticmethod
    def is_stock_q_key(key):
        """Whether a Q tile or Q list key is stock's rather than a mod Q action's."""
        return key < Q_ACTION_KEY_BASE

    def q_preview(self, name):
        found = self._find_q_action_slot(name)
        if found is not None and 'FM_modActions' in self.symbols:
            actions_table = self.symbols['FM_modActions']
            value_off = ACTION_DECL_VALUE
            decl_ptr = int.from_bytes(bytes(self.board.read_memory(actions_table + found[1] * 8, 8)), 'little')
            val_ptr = int.from_bytes(bytes(self.board.read_memory(decl_ptr + value_off, 8)), 'little')
            return self.word(val_ptr)
        raise ValueError(f'Unknown XP5 Q preview item {name}')

    def _word(self, field, signed=False):
        return int.from_bytes(bytes(self.board.read_memory(field['address'], field['width'])), 'little',
                              signed=signed)

    @staticmethod
    def _paired(commands, final, read_back):
        """Each command with the body's read-back at the next command (or after the release)."""
        observed = [command[read_back] for command in commands[1:]] + [final[read_back]]
        return observed

    def _aperture_code(self, raw):
        """0x1537cd4: a raw code is c, or c + 31 (the alternate form) for c below the code count."""
        count = self._lens_data(self._observation['lens']['data']['aperture_code_count'], 1)[0]
        return raw - 31 if 31 <= raw < 31 + count else raw

    def exercise_lens_aperture(self):
        """A half press: the stock AE commands the lens aperture (0x15359e8, family 0x62 = code x 64)
        and the body reads the lens's aperture back (family 0x22 -> 0x221b994). Both are given as
        F-numbers x 100 through the body's lens tables; the native input is the shutter's S1."""
        located = self._observation['lens']
        events, final, index = self._half_press_trace(located['aperture_command']['focus_mode'])
        commands = [event for event in events if event['kind'] == 'aperture']
        if not commands:
            raise RuntimeError('The half press commanded no lens aperture')
        codes = [(command['values']['x1'] & 0xfff) >> 6 for command in commands]
        observed = [self._aperture_code(raw) for raw in self._paired(commands, final, 'aperture_read_back')]
        changed = dict(native_inputs=[dict(control='shutter_button', stage='half_press', input_index=index)],
                       commanded_codes=codes, observed_codes=observed,
                       commanded_positions=[self._f_number(code) for code in codes],
                       observed_positions=[self._f_number(code) for code in observed],
                       unit='F-number x 100', basis=located['basis_aperture'],
                       limits='The stock AE chose the apertures; the lens is the emulator model (no optics)')
        if self.guide is not None:
            self.guide.report.setdefault('lens_aperture', []).append(changed)
        return changed

    def exercise_lens_focus(self):
        """A half press in AF-S: the stock AF drives the lens focus (0x1535814 / 0x1535760) and the
        body reads the position back (family 0x21 -> 0x221b98c).

        0x1535814 puts x1 (speed) at request +0x0, x2 (target) at +0xa and x3 at +0x2 (lenscom
        0x13e5d4c, family 0x55 bit 0). x3 = 1 is a positioned move to x2; x3 = 0 is the contrast
        scan's sweep, a move at the x1 speed toward x2 (the end of the scan range) that the AF
        ends with its stop request (family 0x58, 0x1535968) or a new drive once it has seen the
        contrast peak, so the lens does not reach x2 then. 0x1535760 is always positioned (x1).
        Every drive is paired with the read-back at the next drive (or after the release);
        positioned drives are reported as commanded / observed positions, and each sweep must
        move the lens."""
        located = self._observation['lens']
        events, final, index = self._half_press_trace('afs')
        drives = []
        for event in events:
            if event['kind'] == 'focus':
                target, positioned = event['values']['x2'] & 0xffff, event['values']['x3'] & 0xff != 0
            elif event['kind'] == 'focus-stop':
                target, positioned = event['values']['x1'] & 0xffff, True
            else:
                continue
            drives.append(dict(event, target=target - 0x10000 if target & 0x8000 else target, positioned=positioned))
        if not drives:
            raise RuntimeError('The half press commanded no lens focus drive')
        reached = self._paired(drives, final, 'focus_read_back')
        positioned = [(drive, seen) for drive, seen in zip(drives, reached) if drive['positioned']]
        sweeps = [dict(speed=drive['values']['x1'] & 0xffff, start=drive['focus_read_back'], end=seen)
                  for drive, seen in zip(drives, reached) if not drive['positioned']]
        if not positioned:
            raise RuntimeError('The half press commanded no positioned lens focus drive')
        for sweep in sweeps:
            if sweep['end'] == sweep['start']:
                raise RuntimeError(f'A stock AF sweep did not move the lens: {sweep}')
        changed = dict(native_inputs=[dict(control='shutter_button', stage='half_press', input_index=index)],
                       commanded_positions=[drive['target'] for drive, _ in positioned],
                       observed_positions=[seen for _, seen in positioned],
                       sweeps=sweeps,
                       unit='lens focus position units', basis=located['basis_focus'],
                       limits='The stock AF chose the targets; the lens is the emulator model (no optics)')
        if self.guide is not None:
            self.guide.report.setdefault('lens_focus', []).append(changed)
        return changed

    def _photos(self):
        return self._inventory.poll()

    def _raw_recording(self):
        """The stock RAW recording word (observation.image_quality.raw); `jpeg_only` lists its JPEG-only
        values (default 0) and `raw_with_jpeg` its RAW+JPEG values."""
        field = self._observation['image_quality']['raw']
        return int.from_bytes(bytes(self.board.read_memory(field['address'], field['width'])), 'little')

    def _recorded(self):
        """The RAW recording a press saves with: the committed setting (observation.image_quality.store)
        where the body names one, else the RAW recording word, which can follow a list's cursor."""
        field = self._observation['image_quality'].get('store')
        if field is None:
            return self._raw_recording()
        return int.from_bytes(bytes(self.board.read_memory(field['address'], field['width'])), 'little')

    def _card_raws(self):
        """RAF files in the camera folders as the native FAT view lists them: card path -> bytes."""
        found = {}

        def walk(entries):
            for entry in entries:
                if entry['kind'] == 'directory':
                    walk(entry.get('children') or ())
                elif entry['path'].upper().startswith('/DCIM/') and entry['path'].upper().endswith('.RAF'):
                    found['C:' + entry['path']] = entry['bytes']
        walk(self._card_entries())
        return found

    def _quality(self):
        return self._word(self._observation['image_quality']['quality'])

    def _diagnostic_frame(self, name):
        """Save the newest LCD frame under the output folder (diagnosis only, not a screenshot)."""
        if self._frame is None:
            return None
        from PIL import Image
        frame = self._frame
        path = self.output / 'diagnostics' / f'{name}.png'
        path.parent.mkdir(parents=True, exist_ok=True)
        Image.frombytes('RGBA', (frame['width'], frame['height']), bytes(frame['rgba'])).convert('RGB').save(path)
        if self.guide is not None:
            self.guide.report.setdefault('diagnostic_frames', []).append(dict(
                name=name, path=str(path), sequence=frame['sequence'], virtual_ticks=self.board.virtual_ticks))
        return path

    def set_fine_raw(self):
        """IMAGE QUALITY to FINE+RAW through the stock menu: MENU (opens on IMAGE QUALITY SETTING),
        DOWN to IMAGE QUALITY, RIGHT into its list, DOWN until the stock store holds FINE+RAW (the
        store follows the list cursor), MENU/OK, BACK. Every step is checked in the stock store.

        The menu draws its reaction to a key in about 0.29 guest s (MENU's full-screen draw), so
        each navigation key is followed by 0.4 s, as in the route probe that reached FINE+RAW
        (scratch/lensaf m2..m5: keys 0.57 s apart). A key sent earlier can be lost, and RIGHT then
        opens the IMAGE SIZE list instead. The LCD frame after each step is kept for diagnosis."""
        located = self._observation['image_quality']
        if self._quality() == located['fine_raw'] and self._raw_recording() in located['raw']['raw_with_jpeg']:
            return dict(quality=self._quality(), raw_recording=self._raw_recording(), changed=False)
        if 'route' in located:
            passed = self._menu_value(located['route'], located['quality'], located['fine_raw'], 'IMAGE QUALITY')
            if self._raw_recording() not in located['raw']['raw_with_jpeg']:
                raise RuntimeError(f'The stock IMAGE QUALITY list reached FINE+RAW (quality {self._quality()}) '
                                   f'with RAW recording {self._raw_recording()}')
            result = dict(quality=self._quality(), raw_recording=self._raw_recording(), changed=True,
                          passed=passed)
            if self.guide is not None:
                self.guide.report.setdefault('stock_settings', []).append(dict(result, name='IMAGE QUALITY FINE+RAW'))
            return result
        self.return_to_shooting()
        if self._menu_row is not None:
            raise RuntimeError(f'The stock menu was left on {self._menu_row}; the IMAGE QUALITY route starts '
                               'from the power-on position')
        bindings = self._inputs['bindings']
        settle = 0.4
        self._menu_row = 'image-quality'
        try:
            with self.guide.action() if self.guide is not None else nullcontext():
                for step, name in enumerate(('menu_ok_button', 'selector_down_button', 'selector_right_button')):
                    self._key(bindings[name], presentation=name)
                    self._run_for(settle)
                    self._diagnostic_frame(f'fine-raw-{step}-{name}')
                for step in range(4):
                    if self._quality() == located['fine_raw']:
                        break
                    before = self._quality()
                    self._key(bindings['selector_down_button'], presentation='selector_down_button')
                    self.wait_until(lambda: self._quality() != before, 'the IMAGE QUALITY list cursor', seconds=1)
                    self._run_for(settle)
                    self._diagnostic_frame(f'fine-raw-list-{step}')
                if self._quality() != located['fine_raw'] or self._raw_recording() not in located['raw']['raw_with_jpeg']:
                    raise RuntimeError(f'The stock IMAGE QUALITY list did not reach FINE+RAW (quality '
                                       f'{self._quality()}, RAW recording {self._raw_recording()})')
                self._key(bindings['menu_ok_button'], presentation='menu_ok_button')
                self._run_for(settle)
                self._press_role('back')
            self.wait_until(lambda: self.mode() == self.catalog.modes['record'] and self._drawn(),
                            'a drawn REC screen after the menu', seconds=5)
        except Exception:
            self._diagnostic_frame('fine-raw-failure')
            raise
        result = dict(quality=self._quality(), raw_recording=self._raw_recording(), changed=True)
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(result, name='IMAGE QUALITY FINE+RAW'))
        return result

    def take_raw_photo(self):
        """FINE+RAW through the stock menu, then one full press; the RAF is read from the card."""
        setting = self.set_fine_raw()
        photo = self.take_photo()
        raw = photo.get('raw')
        if raw is None:
            raise RuntimeError('The FINE+RAW press saved no RAF')
        raw = dict(raw, jpeg=photo['path'], setting=setting)
        if self.guide is not None:
            self.guide.report.setdefault('raw_photos', []).append(raw)
        return raw

    def _take_burst(self, frames):
        """Hold S1+S2 until `frames` new JPEGs are on the card, release, then wait for the burst to drain:
        every frame the body committed before the release is saved, so the result may hold more than
        `frames`. JPEG-only recording; the burst's frames are counted from the card, not the shutter."""
        from tools.emulator.prepare.card import CardBusy, CardFiles, CardUnavailable, InvalidFile
        record = self.catalog.modes['record']
        if self._recorded() not in self._observation['image_quality']['raw'].get('jpeg_only', [0]):
            raise ValueError(f'{self.catalog.data["body_id"]} burst walkthroughs record JPEG only')
        before = None

        def baseline():
            nonlocal before
            try:
                before = dict(self._inventory.poll(strict=True))
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            return self.mode() == record and self._drawn()
        self.wait_until(baseline, 'REC with a complete card inventory', seconds=10)

        def new_photos(strict=False):
            return {path: value for path, value in self._inventory.poll(strict=strict).items() if path not in before}

        def held():
            try:
                return len(new_photos()) >= frames
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
        with self.guide.action() if self.guide is not None else nullcontext():
            self._shutter(False, False)
            self._run_for(0.05)
            index = self.guide.input('shutter_button', True, self._seconds()) if self.guide else None
            self._shutter(True, False)
            self._run_for(0.3)
            self._shutter(True, True)
            try:
                self.wait_until(held, f'{frames} burst JPEGs on the card', seconds=30 * frames,
                                instruction_limit=1 << 62)
            finally:
                self._shutter(False, False)
                if self.guide is not None:
                    self.guide.input('shutter_button', False, self._seconds())
        quiet = [None, 0]
        photos = {}

        def drained():
            nonlocal photos
            try:
                photos = new_photos(strict=True)
                busy = CardFiles.for_board(self._card).state()['busy']
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            if len(photos) != quiet[0]:
                quiet[:] = [len(photos), self.board.virtual_ticks]
            return (not busy and self.board.virtual_ticks - quiet[1] >= 3 * self.ticks_per_second
                    and self.mode() == record and self._drawn())
        self.wait_until(drained, 'the burst drained to the card', seconds=30 * frames, instruction_limit=1 << 62)
        # Releasing the shutter stops the burst: no frame appears on the card after the drain.
        self._run_for(BURST_RELEASED_SECONDS)
        after = new_photos(strict=True)
        if set(after) != set(photos):
            raise RuntimeError(f'The burst kept saving after the release: {len(photos)} photos at the drain, '
                               f'{len(after)} {BURST_RELEASED_SECONDS} guest s later')
        ordered = [dict(value, path=path, dimensions=tuple(value['dimensions'])) for path, value in sorted(photos.items())]
        if len(ordered) < frames:
            raise RuntimeError(f'The burst saved {len(ordered)} photos, fewer than the {frames} held for')
        if self.guide is not None:
            self.guide.report.setdefault('photos', []).append(dict(
                input_index=index, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks,
                files=[dict(photo, dimensions=list(photo['dimensions'])) for photo in ordered]))
        self._last_photo = ordered[-1]
        return dict(ordered[-1], photos=ordered)

    def take_photo(self, *, expected_count=1, hold_seconds=None, hold_frames=None):
        """A full press (S1, then S2) to one new JPEG on the card, then REC live view again.

        With the stock RAW recording setting at RAW+JPEG (observation.image_quality) the press
        must save exactly that JPEG and a complete RAF of the same name; the photo then carries
        the RAF as `raw`. In every other case a new RAF, or more than one new photo, is refused."""
        from tools.emulator.prepare.card import CardBusy, CardFiles, CardUnavailable, InvalidFile
        from tools.photo_files import photo_bytes
        if hold_frames is not None:
            if expected_count != hold_frames or hold_seconds is not None or hold_frames < 2:
                raise ValueError('A held burst declares hold_frames alone, equal to expected_count and at least 2')
            return self._take_burst(hold_frames)
        if expected_count != 1 or hold_seconds is not None:
            raise ValueError(f'{self.catalog.data["body_id"]} walkthroughs take single frames only')
        quality = self._observation['image_quality']['raw']
        recording = self._recorded()
        if recording not in [*quality.get('jpeg_only', [0]), *quality['raw_with_jpeg']]:
            raise ValueError(f'{self.catalog.data["body_id"]} walkthroughs record JPEG or RAW+JPEG only (RAW recording {recording})')
        pair = recording in quality['raw_with_jpeg']
        record = self.catalog.modes['record']
        before = raws_before = None

        def baseline():
            nonlocal before, raws_before
            try:
                before = dict(self._inventory.poll(strict=True))
                raws_before = self._card_raws()
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            return self.mode() == record and self._drawn()
        self.wait_until(baseline, 'REC with a complete card inventory', seconds=10)
        photos, raw = {}, None

        def saved():
            nonlocal photos, raw
            photos = {path: value for path, value in self._photos().items() if path not in before}
            if len(photos) > 1:
                raise RuntimeError('One full press saved more than one photo')
            try:
                raws = {path: size for path, size in self._card_raws().items() if path not in raws_before}
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            if raws and not pair:
                raise RuntimeError('A full press saved a RAF that the RAW recording setting does not select')
            if len(raws) > 1:
                raise RuntimeError('One full press saved more than one RAF')
            if len(photos) != 1:
                return False
            if not pair:
                return True
            # RAW+JPEG is one exposure, listed by its JPEG. The X-E5 completes the RAF first, and
            # until the JPEG is there the inventory lists the RAF as a RAW-only exposure.
            if not next(iter(photos)).upper().endswith('.JPG'):
                return False
            stem = next(iter(photos))[:-4].upper()
            if not raws or next(iter(raws))[:-4].upper() != stem:
                return False
            try:
                media = CardFiles.for_board(self._card)
                if media.state()['busy']:
                    return False
                path = next(iter(raws))
                payload, metadata = photo_bytes(media.medium(), path)
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            raw = dict(path=path, bytes=len(payload), width=metadata['width'], height=metadata['height'],
                       jpeg_width=metadata['jpeg_width'], jpeg_height=metadata['jpeg_height'])
            return True
        with self.guide.action() if self.guide is not None else nullcontext():
            # A clean press: both contacts released, S1, then S2, then release. The contacts
            # interrupt on their edges, so each must start released.
            self._shutter(False, False)
            self._run_for(0.05)
            index = self.guide.input('shutter_button', True, self._seconds()) if self.guide else None
            self._shutter(True, False)
            self._run_for(0.3)
            self._shutter(True, True)
            try:
                self._run_for(0.3)
            finally:
                self._shutter(False, False)
                if self.guide is not None:
                    self.guide.input('shutter_button', False, self._seconds())
            self.wait_until(saved, 'a new JPEG and RAF pair on the card' if pair else 'a new JPEG on the card',
                            seconds=20, instruction_limit=1 << 62)
            saved_at = self.board.virtual_ticks
            busy = (self._observation.get('menu') or {}).get('busy')
            has_osd = 'osd_layers' in (self._observation.get('playback') or {})
            self.wait_until(lambda: self.mode() == record and self._drawn() and self._frame_tick > saved_at
                            and (busy is None or self._word(busy) == busy.get('idle', 0))
                            and (not has_osd or any(self._osd_layers())),
                            'REC live view after the save', seconds=10)
        path, metadata = next(iter(photos.items()))
        photo = dict(metadata, path=path)
        photo['dimensions'] = tuple(photo['dimensions'])
        if raw is not None:
            photo['raw'] = raw
        if self.guide is not None:
            files = [dict(photo, dimensions=list(photo['dimensions']))] + ([dict(raw)] if raw else [])
            self.guide.report.setdefault('photos', []).append(dict(
                input_index=index, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks,
                raw_recording=recording, files=files))
        self._last_photo = photo
        return dict(photo, photos=[photo])

    def _decoder(self):
        states = json.loads(self.board._native.device_states(self._observation['jpeg_decoder']))
        if len(states) != 1:
            raise RuntimeError(f'Expected one {self.catalog.data["body_id"]} JPEG decoder')
        return states[0]

    def _decoded_stream(self, state):
        words = {int(key): value for key, value in state['words'].items()}
        address = words.get(0x14c, 0) << 32 | words.get(0x10c, 0)
        size = words.get(0x110, 0)
        if not address or not 0 < size <= 64 << 20:
            return None
        return bytes(self.board.read_memory(address, size)), address

    @staticmethod
    def _picture_summary(payload):
        """A small decode of a JPEG: mean level, the spread of its column means (a flat, black or
        noise picture has little), and the 64 x 43 RGB thumbnail used for comparisons."""
        import numpy as np
        from PIL import Image
        with Image.open(BytesIO(payload)) as image:
            image.draft('RGB', (image.width // 8, image.height // 8))
            small = np.asarray(image.convert('RGB').resize((64, 43)), dtype=np.float64)
        columns = small.mean(axis=(0, 2))
        return dict(mean=float(small.mean()), column_spread=float(columns.std()), pixels=small)

    def develop_raw_photo(self, raw):
        """Convert the recorded RAF in stock playback: PLAY shows the newest exposure, Q opens RAW
        CONVERSION (REFLECT SHOOTING COND.), Q creates, MENU/OK stores. The JPEG the camera saves
        must be a new complete file of the RAF's active size, and its picture must be the
        exposure's: compared with the JPEG the same press saved (mean difference at most 12 of
        255 on a 64 x 43 thumbnail), with the scene's column structure (spread at least 20) and not
        black (mean at least 20). Nothing is written to the guest."""
        from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile
        located = self._observation['raw_conversion']
        play = self.catalog.modes['play']
        before = dict(self._inventory.poll(strict=True))
        if self.mode() != play:
            with self.guide.action() if self.guide is not None else nullcontext():
                self._press_role('playback', hold_seconds=0.15)
            busy = (self._observation.get('menu') or {}).get('busy')
            self.wait_until(lambda: self.mode() == play
                            and (busy is None or self._word(busy) == busy.get('idle', 0)),
                            'stock playback', seconds=15, instruction_limit=1 << 62)
            self._run_for(located['settle_seconds'])
        try:
            with self.guide.action() if self.guide is not None else nullcontext():
                quick_menu, quick_menu_key = self._role('quick_menu')
                for step, (name, key) in enumerate(((quick_menu, quick_menu_key), (quick_menu, quick_menu_key),
                                                    ('menu_ok_button', self._inputs['bindings']['menu_ok_button']))):
                    self._key(key, presentation=name)
                    self._run_for(located['settle_seconds'] if step == 0 else located['create_seconds'] if step == 1
                                  else 0.2)
                    self._diagnostic_frame(f'raw-conversion-{step}-{name}')
            new = {}

            def saved():
                nonlocal new
                try:
                    new = {path: value for path, value in self._inventory.poll(strict=True).items() if path not in before}
                except (CardBusy, CardUnavailable, InvalidFile):
                    return False
                if len(new) > 1:
                    raise RuntimeError('RAW CONVERSION saved more than one file')
                return len(new) == 1
            self.wait_until(saved, 'the JPEG the camera converted from the RAF', seconds=located['save_seconds'],
                            instruction_limit=1 << 62)
        except Exception:
            self._diagnostic_frame('raw-conversion-failure')
            raise
        path, metadata = next(iter(new.items()))
        if not path.upper().endswith('.JPG'):
            raise RuntimeError(f'RAW CONVERSION saved {path}, not a JPEG')
        developed = self._picture_summary(self.card_file(path))
        reference = self._picture_summary(self.card_file(raw['jpeg']))
        difference = float(abs(developed['pixels'] - reference['pixels']).mean())
        photo = dict(metadata, path=path, width=metadata['width'], height=metadata['height'],
                     dimensions=tuple(metadata['dimensions']), source=raw['path'],
                     picture=dict(mean=developed['mean'], column_spread=developed['column_spread'],
                                  difference_from_capture_jpeg=difference))
        if self.guide is not None:
            self.guide.report.setdefault('raw_developments', []).append(dict(
                photo, dimensions=list(photo['dimensions']), basis=located['basis'],
                instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        if developed['mean'] < 20 or developed['column_spread'] < 20:
            raise RuntimeError(f'The converted JPEG does not show the scene: {photo["picture"]}')
        if difference > 12:
            raise RuntimeError(f'The converted JPEG differs from the exposure\'s JPEG: {photo["picture"]}')
        self._last_photo = photo
        return photo

    def enter_playback(self, photo):
        """PLAY (or, already in playback, RIGHT to the next file), then the JPEG decoder decodes
        bytes of exactly this card file in playback mode.

        The decoded stream is the whole file or one complete JPEG inside it (the EXIF thumbnail
        or preview); its range in the file and its own size are reported."""
        from PIL import Image
        if photo['path'].upper() not in {path.upper() for path in self._photos()}:
            raise ValueError('Requested photograph is not on the card')
        payload = self.card_file(photo['path'])
        play = self.catalog.modes['play']
        runs = self._decoder()['runs']
        with self.guide.action() if self.guide is not None else nullcontext():
            if self.mode() == play:
                # Already in playback (after RAW CONVERSION the camera stays on the source
                # exposure, and PLAY would return to REC): RIGHT shows the next, newer file, on
                # the selector or, on a body without one, the focus stick.
                if 'selector_right_button' in self._inputs['bindings']:
                    key, presentation = self._inputs['bindings']['selector_right_button'], 'selector_right_button'
                else:
                    key, presentation = self._inputs['pads']['focus_stick']['right'], 'focus_stick.right'
                self._key(key, presentation=presentation, hold_seconds=0.15)
            else:
                self._press_role('playback', hold_seconds=0.15)
        decoded = {}

        def displayed():
            if self.mode() != play:
                return False
            shown = self._decoded_photo(payload, after_runs=runs)
            decoded.update(shown or {})
            return shown is not None
        self.wait_until(displayed, 'stock playback decoding the captured JPEG', seconds=15)
        with Image.open(BytesIO(payload)) as image:
            dimensions = image.size
        shown = dict(path=photo['path'], dimensions=tuple(dimensions), decoder=decoded)
        if self.guide is not None:
            self.guide.report.setdefault('playback', []).append(dict(
                shown, dimensions=list(dimensions), instructions=self.board.instructions,
                virtual_ticks=self.board.virtual_ticks))
        return shown

    def _decoded_photo(self, payload, *, after_runs=-1):
        """The stock JPEG decoder's last complete stream when it lies inside `payload` (a card file)
        and the decoder ran more than `after_runs` times without an error, else None."""
        from PIL import Image
        state = self._decoder()
        if state['runs'] <= after_runs or state['status'] & ~0x10:
            return None
        stream = self._decoded_stream(state)
        if stream is None:
            return None
        data, address = stream
        offset = payload.find(data)
        if offset < 0 or not data.startswith(b'\xff\xd8') or not data.endswith(b'\xff\xd9'):
            return None
        with Image.open(BytesIO(data)) as image:
            return dict(stream=hex(address), stream_bytes=len(data), file_offset=offset,
                        runs=state['runs'], stream_dimensions=list(image.size))

    def _playback_page(self):
        """The stock playback page byte (UI_SETP_PLAY_LCDDISP; walkthrough.json observation.playback)."""
        field = self._observation['playback']['page']
        return int.from_bytes(bytes(self.board.read_memory(field['address'], field['width'])), 'little')

    def _osd_layers(self):
        """The rear LCD controller's OSD layer enables (+0x08 bits), read from its device state."""
        located = self._observation['playback']['osd_layers']
        states = json.loads(self.board._native.device_states(located['device']))
        registers = states[located['index']]['regs']
        return [bool(registers[located['register'] // 4] >> bit & 1) for bit in located['bits']]

    def _to_playback_page(self, name, tries=3):
        """DISP/BACK until the stock playback page byte holds `name`, still showing the captured photo."""
        photo = getattr(self, '_last_photo', None)
        if photo is None or self.mode() != self.catalog.modes['play']:
            raise RuntimeError('Playback pages require a captured photo in playback')
        target = self._observation['playback']['pages'][name]
        before = None if self._frame is None else self._frame['sequence']
        for _ in range(tries):
            page = self._playback_page()
            if page == target:
                break
            with self.guide.action() if self.guide is not None else nullcontext():
                self._press_role('back', hold_seconds=0.15)
                self.wait_until(lambda page=page: self._playback_page() != page,
                                'the next stock playback page', seconds=2)
        if self._playback_page() != target or self.mode() != self.catalog.modes['play']:
            raise RuntimeError(f'DISP/BACK did not reach the stock {name} playback page')
        return photo, target, before

    def _published_after(self, sequence):
        """The newest LCD frame once it is newer than `sequence` and 0.1 s passed without a newer one;
        the LCD publishes only changed frames, so this is the drawn page."""
        last = [None, self.board.virtual_ticks]

        def settled():
            if self._frame is None or (sequence is not None and self._frame['sequence'] <= sequence):
                return False
            if self._frame['sequence'] != last[0]:
                last[:] = self._frame['sequence'], self.board.virtual_ticks
            return self.board.virtual_ticks - last[1] >= 0.1e9
        self.wait_until(settled, 'an LCD frame of the playback page', seconds=5)
        import numpy as np
        rgba = np.frombuffer(bytes(self._frame['rgba']), np.uint8).reshape(-1, 4)
        visible = int((rgba[:, :3].max(axis=1) > 8).sum())
        return dict(frame_sequence=self._frame['sequence'], frame_tick=self._frame_tick,
                    width=self._frame['width'], height=self._frame['height'],
                    visible_pixels=visible, pixels=len(rgba))

    def show_photo_information_off(self):
        """DISP/BACK to the stock information-off playback page: the photo with both OSD layers off.

        The page byte selects the page; the rear LCD controller must then have both OSD layer
        enables clear, and a frame published after that holds the picture (over half the
        pixels not black)."""
        photo, page, before = self._to_playback_page('information_off')
        self.wait_until(lambda: not any(self._osd_layers()),
                        'the information-off page to turn the OSD layers off', seconds=5)
        frame = self._published_after(before)
        osd = self._osd_layers()
        shown = dict(path=photo['path'], page=page, osd_layers=osd, osd_group=any(osd),
                     photo_visible=frame['visible_pixels'] * 2 > frame['pixels'], **frame,
                     instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('photo_information_off', []).append(shown)
        return shown

    def show_photo_information(self):
        """DISP/BACK to the stock information page (histograms) of the photo in playback.

        The page byte selects the page with the OSD layers on; the JPEG decoder's last stream must
        still be bytes of the captured card file, and the dimensions are that file's."""
        from PIL import Image
        photo, page, before = self._to_playback_page('information')
        self.wait_until(lambda: any(self._osd_layers()), 'the information page OSD', seconds=5)
        payload = self.card_file(photo['path'])
        stream = self._decoded_stream(self._decoder())
        if stream is None or payload.find(stream[0]) < 0:
            raise RuntimeError('The information page does not show the captured JPEG')
        with Image.open(BytesIO(payload)) as image:
            dimensions = image.size
        frame = self._published_after(before)
        shown = dict(path=photo['path'], dimensions=list(dimensions), info_display=True, info_page=page,
                     osd_layers=self._osd_layers(), **frame,
                     instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('photo_information', []).append(shown)
        return dict(shown, dimensions=tuple(dimensions))

    # Movies

    def _movies(self):
        """Complete-listing movie files in the camera folders: card path -> bytes."""
        extension = self._observation['movie_extension']
        found = {}

        def walk(entries):
            for entry in entries:
                if entry['kind'] == 'directory':
                    walk(entry.get('children') or ())
                elif entry['path'].upper().startswith('/DCIM/') and entry['path'].upper().endswith(extension):
                    found['C:' + entry['path']] = entry['bytes']
        walk(self._card_entries())
        return found

    def take_movie(self, seconds=1):
        """The movie capture mode, a full press to start, `seconds` of recording, a full press to stop,
        then one new complete movie file on the SD card. The mode control returns to where it was.
        Recording starts some time after the press (with AF, when the search the press starts has
        ended, which depends on where the lens rests) and ends on the next whole second after the
        stop press. So where the body's facts name the encoder, the time counts from its first
        picture and the stop press comes half a second before `seconds` are full; elsewhere it
        counts from the start press.
        A body with no capture mode route and no STILL/MOVIE lever starts and stops from REC with
        `movie_recording_button`."""
        record = self.catalog.modes['record']
        rec_button = (self._routes('capture_mode') is None
                      and 'still_movie_mode_dial' not in self._inputs['positions'])
        if rec_button:
            rec_key, rec_pres = self._bound_key('movie_recording_button')
            control = previous = None
            self.wait_until(lambda: self.mode() == record and self._drawn(), 'the drawn REC screen', seconds=5)
        else:
            control, previous = self.select_capture_mode('movie')
            self.wait_until(lambda: self.mode() == record and self._drawn(), 'the drawn movie REC screen', seconds=5)
        before = self._movies()

        def shutter_press():
            self._shutter(True, False)
            self._run_for(0.1)
            self._shutter(True, True)
            self._run_for(0.2)
            self._shutter(False, False)

        encoder = 'codec' in self._observation.get('movie_playback', {})

        def record_for():
            if encoder:
                self.wait_until(lambda: (codec := self._codec()).get('recording') and codec.get('pictures', 0) >= 1,
                                'the first encoded movie picture', seconds=5, instruction_limit=1 << 62)
            started = self.board.virtual_ticks
            self._run_for(seconds - 0.5 if encoder and seconds > 0.5 else seconds)
            return started

        with self.guide.action() if self.guide is not None else nullcontext():
            if not rec_button:
                if self.guide is not None:
                    self.guide.input('shutter_button', True, self._seconds())
                shutter_press()
                started = record_for()
                shutter_press()
                if self.guide is not None:
                    self.guide.input('shutter_button', False, self._seconds())
            else:
                self._key(rec_key, presentation=rec_pres)
                started = record_for()
                self._key(rec_key, presentation=rec_pres)
        stopped = self.board.virtual_ticks
        movie = self.saved_movie(before)
        self._restore_capture_mode(control, previous)
        movie.update(recording_ticks=stopped - started)
        if self.guide is not None:
            self.guide.report.setdefault('movies', []).append(dict(
                movie, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        self._last_movie = movie
        return movie

    def saved_movie(self, before):
        """Wait for one new complete movie file beside the card's movies `before` and summarize it."""
        from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile
        movie = {}

        def saved():
            try:
                files = {path: size for path, size in self._movies().items() if path not in before}
            except (CardBusy, CardUnavailable, InvalidFile):
                return False
            if len(files) != 1:
                return False
            path = next(iter(files))
            try:
                with self.card_stream(path, files[path]) as stream:
                    summary = movie_summary(stream)
            except (CardBusy, CardUnavailable, InvalidFile, ValueError):
                return False
            movie.update(summary, path=path)
            return True
        self.wait_until(saved, 'a new complete movie file on the card', seconds=20, instruction_limit=1 << 62)
        return movie

    def observe_recorded_movie(self, movie):
        """Decode every video frame of the guest-written card file on the host."""
        with self.card_stream(movie['path'], movie['bytes']) as stream:
            shown = decode_movie(stream)
        if self.guide is not None:
            self.guide.report.setdefault('movie_decodes', []).append(dict(shown, path=movie['path']))
        return shown

    # Movie playback

    def _movie_state(self):
        """The stock movie playback state (walkthrough.json observation.movie_playback): the state
        ID word and the UI state-stack slot 0 descriptor must name the same state; else None."""
        located = self._observation['movie_playback']
        word = int.from_bytes(bytes(self.board.read_memory(located['state']['address'], 4)), 'little')
        slot = int.from_bytes(bytes(self.board.read_memory(located['descriptor']['address'], 8)), 'little')
        for name, value in located['states'].items():
            if word == value and slot == located['descriptor']['states'][name]:
                return name
        return None

    def _codec(self):
        states = json.loads(self.board._native.device_states(self._observation['movie_playback']['codec']))
        if len(states) != 1:
            raise RuntimeError(f'Expected one {self.catalog.data["body_id"]} video codec')
        state = states[0]
        return dict(state, words={int(key): value for key, value in state.get('words', {}).items()})

    def _movie_key(self, action, *, capture=True):
        """One focus-stick direction of the movie playback controls (observation.movie_playback.keys).
        Without `capture` the guide records the input but takes no screenshot after it: the
        screenshot wait (0.35 s or more while frames change) would let a 1 s movie play to its end
        before its playing state is read; the playing frames are in the recording either way."""
        direction = self._observation['movie_playback']['keys'][action]
        with self.guide.action(capture=capture) if self.guide is not None else nullcontext():
            self._key(self._inputs['pads']['focus_stick'][direction],
                      presentation='focus_stick.' + direction, hold_seconds=0.15)

    def _codec_stream(self, codec):
        """The bytes the codec has consumed in this decode session from the start of stream bank 0
        (at most 64 KiB): the play stream's first access units."""
        words = codec['words']
        located = self._observation['movie_playback']['stream']
        base = (codec['high'][located['high_index']] & 7) << 32 | words.get(located['bank0'], 0)
        size = min(codec.get('stream_position', 0), words.get(located['bank_size'], 0), 0x10000)
        if not words.get(located['bank0']) or size <= 0:
            return None
        return bytes(self.board.read_memory(base, size))

    @staticmethod
    def _stream_in_file(stream, payload, chunk=64):
        """True when a slice NAL of the Annex B stream appears in the movie file: the MOV stores
        the same NAL bytes behind length fields instead of start codes."""
        for nal in stream.split(b'\x00\x00\x01')[1:]:
            if nal and nal[0] & 31 in (1, 5) and len(nal) >= chunk + 16:
                return payload.find(nal[16:16 + chunk]) >= 0
        return False

    def _frame_picture(self, frame):
        """Mean and column spread of an LCD frame on a 64 x 43 thumbnail (as `_picture_summary`)."""
        import numpy as np
        from PIL import Image
        rgba = np.frombuffer(bytes(frame['rgba']), np.uint8).reshape(frame['height'], frame['width'], 4)
        small = np.asarray(Image.fromarray(np.ascontiguousarray(rgba[..., :3])).resize((64, 43)), dtype=np.float64)
        return dict(sequence=frame['sequence'], mean=float(small.mean()),
                    column_spread=float(small.mean(axis=(0, 2)).std()))

    @staticmethod
    def _shows_picture(summary):
        """A movie picture on the LCD: not black (mean at least 20) and not flat (column spread at
        least 20). A zero 4:2:0 picture is flat green, a black one is dark; neither passes."""
        return summary['mean'] >= 20 and summary['column_spread'] >= 20

    def _decode_steps(self, until, seconds, description, detail=None):
        """Run in steps until `until(decoded, displayed)` holds, counting the pictures the codec
        decodes (its decode counter, which wraps at twice the image banks) and the new LCD frames
        published while the movie plays. `seconds` is the guest-time limit. The steps are
        observation.movie_playback.step_instructions, a few ms of guest time, far less than the
        time of one picture, so the wrapping counter cannot skip a whole cycle. The count is a
        lower bound: pictures decoded before the first sample of the session are not counted."""
        located = self._observation['movie_playback']
        decoded, displayed = 0, []
        frame = None if self._frame is None else self._frame['sequence']
        codec = self._codec()
        counter = codec.get('decoded_pictures', 0)
        deadline = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
        while True:
            if until(decoded, displayed):
                return decoded, displayed, codec
            if self.board.virtual_ticks >= deadline:
                self._diagnostic_frame('movie-playback-timeout')
                brightest = max(displayed, key=lambda row: row['mean'], default=None)
                widest = max(displayed, key=lambda row: row['column_spread'], default=None)
                raise TimeoutError(f'{self.catalog.data["body_id"]} walkthrough timed out waiting for {description}: '
                                   f'{dict(self.state(), movie_state=self._movie_state(), decoded=decoded)}, '
                                   f'{len(displayed)} LCD frames while playing, brightest {brightest}, '
                                   f'widest spread {widest}{detail() if detail else ""}')
            self._run(located['step_instructions'])
            codec = self._codec()
            banks = codec['words'].get(located['image_banks'], 0) & 7
            now = codec.get('decoded_pictures', 0)
            if banks and codec.get('decoding'):
                decoded += (now - counter) % (2 * banks)
            counter = now
            if (self._frame is not None and self._frame['sequence'] != frame
                    and self._movie_state() == 'playing' and codec.get('decoding')):
                frame = self._frame['sequence']
                displayed.append(self._frame_picture(self._frame))

    def _movie_standby(self, seconds, description):
        """Wait for the stock standby screen of a movie: playback mode, state `standby`, the codec's
        first-frame session programmed (one image bank) and closed, and then 0.3 s without a new LCD
        frame. ui_mode turns 4 at once on PLAY, but the first-frame decode and the screen follow
        about 0.3-0.7 guest s later, and a focus-stick press before that is not acted on (strict
        probe, 2026-11-21)."""
        located = self._observation['movie_playback']
        play = self.catalog.modes['play']
        ready = [None, None]

        def standby():
            codec = self._codec()
            if not (self.mode() == play and self._movie_state() == 'standby' and not codec.get('decoding')
                    and codec['words'].get(located['image_banks'], 0) & 7 == 1):
                ready[:] = None, None
                return False
            sequence = None if self._frame is None else self._frame['sequence']
            if ready[0] is None or sequence != ready[0]:
                ready[:] = sequence, self.board.virtual_ticks
            return self.board.virtual_ticks - ready[1] >= 0.3e9
        self.wait_until(standby, description, seconds=seconds)

    def enter_movie_playback(self, movie):
        """PLAY to the stock playback standby screen of the newest file, then the focus stick DOWN
        plays it. Passes when the stock state is `playing`, the video codec decodes pictures from a
        stream whose slice bytes are bytes of exactly this card file, and an LCD frame published
        while it plays shows a picture (not black, not flat green)."""
        located = self._observation['movie_playback']
        if movie['path'].upper() not in {path.upper() for path in self._movies()}:
            raise ValueError('Requested movie is not on the card')
        payload = self.card_file(movie['path'])
        play = self.catalog.modes['play']
        if self.mode() != play:
            with self._input():
                self._press_role('playback', hold_seconds=0.15)
        self._movie_standby(located['standby_seconds'], 'the stock movie playback standby screen')
        self._movie_key('play', capture=False)
        self.wait_until(lambda: self._movie_state() == 'playing', 'stock movie playback to play', seconds=3,
                        step_instructions=located['step_instructions'])
        same_file = []

        def shown(decoded, displayed):
            if decoded and not same_file:
                stream = self._codec_stream(self._codec())
                if stream is not None and self._stream_in_file(stream, payload):
                    same_file.append(len(stream))
            return bool(same_file) and any(self._shows_picture(frame) for frame in displayed)
        decoded, displayed, _ = self._decode_steps(
            shown, located['play_seconds'], 'the movie playing from the card file',
            lambda: f', stream bytes found in the card file: {bool(same_file)}, '
                    f'host decode of the card file: {movie_pictures(payload)}')
        result = dict(path=movie['path'], decoded_frames=decoded, displayed_frames=len(displayed),
                      picture_frames=sum(map(self._shows_picture, displayed)),
                      frames=displayed, stream_checked_bytes=same_file[0], state=self._movie_state(),
                      instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='play'))
        return result

    def pause_movie_playback(self):
        """Focus stick DOWN while the movie plays: the stock state becomes `paused`, and over the
        hold (observation.movie_playback.hold_seconds) it stays paused and the codec decodes no
        new picture."""
        located = self._observation['movie_playback']
        if self.mode() != self.catalog.modes['play'] or self._movie_state() != 'playing':
            raise RuntimeError(f'Pause requires a movie that is playing: {self._movie_state()}')
        self._movie_key('pause')
        self.wait_until(lambda: self._movie_state() == 'paused', 'stock movie playback to pause', seconds=3)
        start = self._codec().get('decoded_pictures', 0)
        end = self.board.virtual_ticks + round(located['hold_seconds'] * self.ticks_per_second)
        while self.board.virtual_ticks < end:
            self._run(self._execution['step_instructions'])
            if self._movie_state() != 'paused' or self._codec().get('decoded_pictures', 0) != start:
                raise RuntimeError(f'The movie did not stay paused: {self._movie_state()}')
        result = dict(paused=True, state=self._movie_state(), hold_seconds=located['hold_seconds'],
                      instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='pause'))
        return result

    def stop_movie_playback(self):
        """Focus stick UP while the movie plays or is paused: stock playback returns to the
        standby screen (state `standby` in playback mode) and the codec closes its decode session."""
        located = self._observation['movie_playback']
        play = self.catalog.modes['play']
        if self.mode() != play or self._movie_state() not in ('playing', 'paused'):
            raise RuntimeError(f'Stop requires a movie that is playing or paused: {self._movie_state()}')
        self._movie_key('stop')
        self._movie_standby(located['standby_seconds'], 'stock movie playback to stop')
        result = dict(stopped=True, state=self._movie_state(),
                      instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault('movie_playback', []).append(dict(result, step='stop'))
        return result


def _movie_source(movie):
    """The seekable stream of a movie given as its bytes or as a stream, and its size in bytes."""
    source = BytesIO(movie) if isinstance(movie, (bytes, bytearray, memoryview)) else movie
    size = source.seek(0, 2)
    source.seek(0)
    return source, size


def movie_summary(movie):
    """Container facts of one complete movie file (its bytes, or a seekable stream over it):
    bytes, duration, frames and picture size."""
    import av
    payload, size = _movie_source(movie)
    try:
        with av.open(payload) as container:
            streams = [stream for stream in container.streams if stream.type == 'video']
            if len(streams) != 1:
                raise ValueError('A movie file must hold one video stream')
            stream = streams[0]
            duration = (float(stream.duration * stream.time_base) if stream.duration is not None
                        else container.duration / 1e6 if container.duration else 0.0)
            return dict(bytes=size, duration_seconds=duration, frames=int(stream.frames),
                        width=stream.codec_context.width, height=stream.codec_context.height,
                        codec=stream.codec_context.name)
    except av.error.FFmpegError as error:
        raise ValueError(f'Incomplete or invalid movie file: {error}') from error


def movie_pictures(payload):
    """Host decode of a movie file: frames, and how many show a picture by the LCD rule of
    `XP5Camera._shows_picture` (mean and column spread of a 64 x 43 RGB thumbnail at least 20),
    with the largest mean and spread. Tells a flat or black recording from a display fault."""
    import av
    import numpy as np
    rows = []
    with av.open(_movie_source(payload)[0]) as container:
        for frame in container.decode(video=0):
            small = np.asarray(frame.to_image().resize((64, 43)), dtype=np.float64)
            rows.append((float(small.mean()), float(small.mean(axis=(0, 2)).std())))
    return dict(frames=len(rows), picture_frames=sum(mean >= 20 and spread >= 20 for mean, spread in rows),
                max_mean=round(max((row[0] for row in rows), default=0), 1),
                max_column_spread=round(max((row[1] for row in rows), default=0), 1))


def decode_movie(payload):
    import av
    decoded, size = 0, None
    with av.open(_movie_source(payload)[0]) as container:
        for frame in container.decode(video=0):
            decoded += 1
            size = (frame.width, frame.height)
    return dict(decoded_frames=decoded, dimensions=size)
