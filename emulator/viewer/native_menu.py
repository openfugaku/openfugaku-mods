"""Native menu walkthroughs over checked physical inputs and a verified image.

Firmware locations are passive host observations. The adapter supplies external
ADC/GPIO levels and initial media; it never calls a guest setting/menu handler.
Unsupported electrical inputs refuse and retain their failing requirements.
"""
import asyncio
import json
import struct
from collections.abc import Mapping
from contextlib import contextmanager
from copy import deepcopy
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path
from tools.bringup.state_value import read_field

from .compiled_menu_evidence import CompiledMenuEvidence
from .fixed_lens import FixedLens
from .native_movie import NativeMovieWorkflow
from .tab_rail import TabRailCamera
from .scanout_session import WarmScanoutSession
from .catalog_viewer import CatalogViewer
from .frame_memory import MemoryFrames
from .probe_table import ProbeTable

TICKS_PER_SECOND=12_000_000
CAPTURE_TIMEOUT_TICKS=30*TICKS_PER_SECOND
OBSERVATION_INTERVAL_TICKS=TICKS_PER_SECOND//1000
# Stock pages that take the movie stop button during recording (located names).
MOVIE_RECORDING_SCENES=frozenset(('UILIB_SUB_SCR_MOVIEREC','UILIB_SUB_SCR_MOVIEREC_EVF_H',
    'UILIB_SUB_SCR_MOVIEREC_STILL'))


@dataclass(frozen=True)
class MenuKeyframe:
    board: object
    native: object
    execution: dict
    frames: dict
    input_display_frame: int
    heap_state: tuple | None = None


def stock_playback_plane(camera, shown):
    """Read the picture the stock display saved state programs for this window.

    Some stock playback pages draw once, while they open, and publish no later
    display wait, so no composition frame is ever available for them. The
    saved display state is the firmware's own record of the main-image window,
    the raster address and the clip, and it holds the decoded photograph; the
    playback consumer has already proved which file the decoder wrote."""
    from tools.walkthroughs.framing.memory import main_image
    result = dict(pixels=0, visible=0, photo_visible=False, extra={}, reason=None)
    try:
        plane = main_image(camera, pixels=True)
    except ValueError as error:
        result.update(reason=str(error), saved=selected_display_words(camera))
        return result
    if plane is None or plane.rgb is None:
        result.update(reason='The stock display saved state holds no main image for this output',
                      saved=selected_display_words(camera))
        return result
    state, rgb = plane.state, plane.rgb
    window = tuple(state['window_size'])
    result.update(main_image=state)
    if (rgb.shape[1], rgb.shape[0]) != window:
        result.update(reason=f'The main image raster {rgb.shape[1]}x{rgb.shape[0]} '
                             f'does not fill its window {window[0]}x{window[1]}')
        return result
    visible = int((rgb.max(axis=2) > 8).sum())
    pixels = int(rgb.shape[0] * rgb.shape[1])
    result.update(pixels=pixels, visible=visible, photo_visible=visible * 2 > pixels,
                  extra=dict(main_image=state, playback_dimensions=shown['dimensions'],
                             photo_visible=visible * 2 > pixels))
    return result


def selected_display_words(camera):
    """The saved display registers for the selected output, as diagnosis."""
    memory = camera.osd_memory
    output = getattr(camera, '_selected_output', 'lcd')
    if output == 'hdmi' and not memory.hdmi_selected():
        return dict(output=output, selected=False)
    instance = memory.lcd_instance() if output == 'lcd' else 0
    if instance is None:
        return dict(output=output, instance=None)
    address = memory.layout.display_saved_bank + instance * 0x1a4
    raw = memory.raw(address, 0x50)
    words = struct.unpack('<20I', raw)
    return dict(output=output, instance=instance, address=hex(address),
                words=[hex(word) for word in words])


def _configuration_storage_profile(board_profile):
    """Extract an explicit complete-bank input without changing transport inputs."""
    if board_profile is None:
        return None, None
    if not isinstance(board_profile, dict) or not board_profile:
        raise ValueError('Native walkthrough board profile must be a dictionary')
    unknown = set(board_profile) - {'transport', 'inputs', 'configuration_storage'}
    if unknown:
        raise ValueError('Unknown native walkthrough board profile fields: ' + ', '.join(sorted(unknown)))
    selection = dict(board_profile)
    storage = selection.pop('configuration_storage', None)
    if 'configuration_storage' in board_profile and storage not in ('complete-settings-bank', 'firmware-fixed-backup-bank'):
        raise ValueError('Unknown configuration storage fixture')
    return selection or None, storage


class NativeMenuCamera(FixedLens,NativeMovieWorkflow,CompiledMenuEvidence,TabRailCamera):
    def __init__(self,inventory,output,*,catalog,card_files=None,board_profile=None,settings_capture=None,
                 camera_settings=None,access_point=None,phone=None,face_result_profile=None,sd_card=None,
                 data_cache_timing=False, lens=None,
                 data_cache_checked=()):
        if settings_capture is not None:
            raise ValueError('Saved camera settings are declared for X70 walkthroughs only')
        board_profile, configuration_storage = _configuration_storage_profile(board_profile)
        transport_profile_id = option_overlay_id = None
        movie_recording = board_profile == {'inputs': 'movie-recording'}
        stock_lens = board_profile == {'inputs': 'stock-lens'}
        if stock_lens and (board_profile != getattr(self, 'LENS_LINK_PROFILE', None) or inventory.manifest['mode'] != 'stock'):
            raise ValueError('This native menu catalog has no checked stock lens boot')
        # Every body's camera has its HDMI display, unplugged at power-on.
        if board_profile is not None and not movie_recording and not stock_lens and board_profile != {'inputs': 'hdmi'}:
            from tools.bringup.emulator_target import RECIPES
            recipe = RECIPES.get(catalog.firmware_id)
            if board_profile == {'transport': 'usb'}:
                if recipe is None or recipe.usb_transport_id is None:
                    raise ValueError('This native menu catalog has no checked USB transport recipe')
                transport_profile_id = recipe.usb_transport_id
            elif board_profile == {'inputs': 'still-capture'}:
                if recipe is None or recipe.still_option_overlay_id is None:
                    raise ValueError('This native menu catalog has no checked still-capture input recipe')
                option_overlay_id = recipe.still_option_overlay_id
            elif board_profile == {'inputs': 'ordinary-still'}:
                if recipe is None or recipe.ordinary_still_option_overlay_id is None:
                    raise ValueError('This native menu catalog has no checked ordinary still input recipe')
                option_overlay_id = recipe.ordinary_still_option_overlay_id
            else:
                raise ValueError('Native menu walkthroughs require a checked alternate input recipe')
        self._initialize(inventory, output, catalog)
        self._boot_selection = dict(transport_profile_id=transport_profile_id, option_overlay_id=option_overlay_id)
        if movie_recording:
            self._boot_selection['movie_recording'] = True
        if stock_lens:
            self._boot_selection['stock_lens'] = True
        if camera_settings:
            # A guide's @camera_settings: stored before reset, no menu input.
            self._boot_selection['camera_settings'] = dict(camera_settings)
        if configuration_storage is not None:
            self._boot_selection['configuration_storage'] = configuration_storage
        if lens is not None:
            # A guide's @mounted_lens: the catalog lens part on the mount at reset.
            self._boot_selection['lens'] = lens
        if access_point is not None:
            # A guide's @access_point: the virtual network the modeled Wi-Fi joins.
            self._boot_selection['access_point'] = dict(access_point)
        if phone is not None:
            # A guide's @phone: the virtual phone that joins the camera's own network.
            self._boot_selection['phone'] = dict(phone)
        if inventory.manifest['mode'] == 'stock':
            # A stock walkthrough boots with a blank SD card inserted, as the
            # X70's builder run does; stock capture and playback use it.
            self._boot_selection['card_present'] = True
        if face_result_profile is not None:
            self._boot_selection['face_result_profile'] = face_result_profile
        if sd_card is not None:
            # A guide's @sd_card_transfer: the modeled card's speed.
            if set(sd_card) != {'transfer_ticks'}:
                raise ValueError('Native walkthroughs declare only the SD card transfer timing')
            self._boot_selection['card_transfer_ticks'] = sd_card['transfer_ticks']
        if data_cache_timing:
            # A guide's @data_cache_timing: L1D fills cost virtual time.
            self._boot_selection['data_cache_timing'] = True
        if data_cache_checked:
            # The mods' cached storage (tools/walkthroughs/data_cache.py): cross-core stale or dirty lines refuse.
            self._boot_selection['data_cache_checked'] = tuple(data_cache_checked)
        self.board, self.boot_run = self._boot_native_board(card_files=card_files)
        self.fixtures = [dict(description='Strict REC boot inputs ('+inventory.manifest['mode']+')',
            evidence=self.boot_run,limits='Explicit loader RAM input; ROM copying bypassed. Physical timings are declared emulator inputs.')]
        self._initialize_board()

    def _initialize(self, inventory, output, catalog):
        from emulator.boards.profile import thaw

        if inventory.manifest['mode'] not in ('image', 'stock'):
            raise ValueError('Native walkthroughs require image or stock mode')
        # Located stock addresses the build need not link (X30 compiles no Q/Fn
        # C ABI, so menu_cursor is unlinked); a linked symbol must agree.
        located=dict(catalog.data.get('addresses',{}))
        if any(name in inventory.symbols and inventory.symbols[name]!=address for name,address in located.items()):
            raise ValueError('Linked stock symbol differs from the walkthrough catalog')
        # Passive stock views must not depend on which imports a mod uses: the
        # catalog's checked stock names, as the X70 walkthrough reads them.
        source=catalog.data.get('symbols')
        stock=catalog.stock_symbols() if isinstance(source,Mapping) and 'fact' in source else {}
        self.inventory,self.catalog,self.symbols=inventory,catalog,{
            **getattr(catalog,'paired_symbols',{}),**stock,**located,**inventory.symbols}
        self.viewer=CatalogViewer(catalog)
        self.output=Path(output);self.document=thaw(catalog.facts);self.plan=thaw(catalog.data['boot']['probe_plan'])
        self.guide = None

    def _initialize_board(self):
        from emulator.boards.profile import construction_state

        self.options=construction_state(self.board._factory_options)
        self._memory_session()
        if self.catalog.data['inputs'].get('encoder')is not None:
            encoder=self._encoder()
            self.fixtures.append(dict(description='Declared external command encoder contacts',
                control=encoder,native_direction=self.encoder_direction,
                binding=self.encoder_binding,phase_ticks=self.encoder_phase_ticks))
        self.guide=None;self._closed=False;self._base=None;self._prepared=False;self._originals=None
        self._input_scope=False;self.input_index=None;self._screen_input=None

    @classmethod
    def from_booted_board(cls, inventory, output, board):
        """Attach native walkthrough input and display handling to a release boot at REC."""
        catalog = inventory.camera_catalog
        if inventory.manifest['mode'] != 'image' or board.firmware_id != catalog.firmware_id:
            raise ValueError('Expected the booted walkthrough release image')
        camera = cls.__new__(cls)
        camera._initialize(inventory, output, catalog)
        camera.board = board
        camera.fixtures = [dict(description='Existing SD boot v2 release board at REC')]
        camera._initialize_board()
        return camera

    def _boot_native_board(self, *, card_files=None, cold_observer=None, on_progress=None):
        from tools.bringup.strict_rec import boot
        if 'Focalized_sessionGo' in self.symbols:
            if previous := self.__dict__.pop('_session_allocations', None):
                previous.close()
            previous_cold_observer = cold_observer

            def cold_observer(board):
                if previous_cold_observer is not None:
                    previous_cold_observer(board)
                # The warm menu can allocate during strict startup. Begin
                # tracking on the fresh board before its first instruction.
                self.board = board
                self._probes = ProbeTable()
                self._observation_probes = ProbeTable()
                self._input_scope = False
                self.input_index = None
                self.__dict__.pop('_restored_session_heap', None)
                self.__dict__.pop('_playback_transfers', None)
                board.instruction_observer = self._breakpoint
                self._attach_session_heap()

        run={}
        try:
            board=asyncio.run(boot(self.document,self.plan,run,
                image_build=self.inventory.build if self.inventory.manifest['mode']=='image' else None,
                stock_card=self.inventory.manifest['mode']=='stock',card_files=card_files,
                instruction_limit=self.catalog.data['boot']['image']['budget'],
                cold_observer=cold_observer,on_progress=on_progress,**self._boot_selection))
        except Exception as error:
            run.setdefault('boot_failure', dict(exception_type=type(error).__name__, message=str(error)))
            try:
                self.output.mkdir(parents=True, exist_ok=True)
                (self.output / 'boot-failure.json').write_text(
                    json.dumps(run, indent=2, default=str) + '\n')
            except Exception as receipt_error:
                error.add_note('Boot failure receipt could not be written: ' + str(receipt_error))
            raise
        run['recording_scheduler_quantum']=board.quantum
        self._scope_scanner_context(board)
        return board,run

    def _scope_scanner_context(self,board):
        """Guest calls on an image build of a body with a known scanner callback word (X100T)
        run in that body's own scanner context. Subclasses that scope it themselves override."""
        from emulator.testbed import scanner_context
        firmware_id=getattr(self.catalog,'firmware_id',None)
        if self.inventory.manifest['mode']!='image' or firmware_id not in scanner_context.CALLBACK_WORDS:
            return
        mod_symbols=self.document.get('facts',{}).get('mod_symbols')
        if mod_symbols is None:
            return
        board.scoped_scanner_context=scanner_context.scoped(
            firmware_id,mod_symbols['value']['symbols'],self.inventory.manifest,self.catalog.root)

    def power_cycle(self, *, card_present=None, card_medium=None, reinsert_sd_card=False, on_progress=None):
        """Run checked OFF inputs, then cold boot with retained native media.

        card_present and card_medium change only the external SD after native OFF.
        reinsert_sd_card cycles the contacts on the existing medium after OFF.
        on_progress(board) observes the cold boot about every million instructions.
        This is a declared guide fixture, not a physical switch qualification.
        The firmware-specific OFF recipe records its electrical assumptions.
        """
        if (self.inventory.manifest['mode']!='image' or self.guide is None
                or self.guide._recording):
            raise ValueError('Power cycling requires a declared image-mode guide fixture')
        if reinsert_sd_card and (card_present is not None or card_medium is not None):
            raise ValueError('Reinserting the existing SD card cannot change its presence or medium')
        from tools.bringup.strict_rec import stock_power_off
        from tools.emulator.prepare.card import CardFiles,retain_card_media
        from tools.raw_exposure.remote import connect_controls
        from tools.walkthroughs.execution import checked
        from emulator.boards.profile import construction_state
        old=self.board;guide=self.guide
        before=checked(self.execution_provenance())
        controls=json.loads(old.native.control_state())
        positions={row['id']:controls['positions'][row['id']] for row in controls['inputs']
                   if 'initial' in row and row['id']!='power_switch'}
        contacts=deepcopy(self.contact_inputs.events)
        old.instruction_observer=None
        for core in (0,1):old.native.instruction_points(core,[])
        shutdown=stock_power_off(old,self.document,on_progress=lambda board:None,
                                 words=self.inventory.manifest.get('words',()))
        card=CardFiles.for_board(old)
        if card.state()['busy'] or (old.nand is not None and old.nand.state()['busy']):
            raise RuntimeError('Native shutdown left persistent media busy')
        card_before=card.state()
        if reinsert_sd_card:
            if not card_before['present']:
                raise RuntimeError('Reinsertion requires an inserted SD card')
            card.set_inserted(False)
            if card.state()['present']:
                raise RuntimeError('SD card contacts did not report removal')
            card.set_inserted(True)
            if not card.state()['present']:
                raise RuntimeError('SD card contacts did not report reinsertion')
        if card_present is not None:card.set_inserted(card_present)
        elapsed=old.virtual_ticks-self._start_tick
        commits,checks=guide.report['option_commits'],guide.report['option_checks']
        cold_media={}
        def retained(fresh):
            retain_card_media(old,fresh)
            if card_medium is not None:
                state=card.state()
                CardFiles.for_board(fresh).retain(card_medium,state['present'],state['protected'])
            old.retain_persistent_media(fresh)
            connect_controls(fresh,initial_positions=positions)
            cold_media.update(instructions=fresh.instructions,virtual_ticks=fresh.virtual_ticks,
                card=CardFiles.for_board(fresh).state())
        self.board,self.boot_run=self._boot_native_board(cold_observer=retained,on_progress=on_progress)
        self.options=construction_state(self.board._factory_options)
        self._memory_session()
        for name in ('contact_inputs','_contact_driver_report','_scene_fixture',
                     '_playback_transfers','_last_photo','_movie_playback','_references',
                     '_walkthrough_checkpoint_origin'):
            self.__dict__.pop(name,None)
        # Keep the original preboot baseline for independent walkthroughs;
        # a replacement card belongs only to this power-cycle branch.
        if not hasattr(self, '_session_allocations'):
            self._probes = ProbeTable()
        self._candidates=set();self._fn_candidates=set()
        self._start_tick=-elapsed;self._last_recording_sample=-1
        self._sample=self.session.sample
        self.session.sample=lambda pixels=True,**kwargs:self._session_state(pixels,**kwargs)
        self._contacts()
        self.start_scene()
        self._prepare_scene()
        # The cold boot's first REC frames come before stock's UI task is
        # idle; stock consumes a key pressed then (on X-E2 4.11 MENU opened
        # no menu until about 1.5 s later), so input waits for it.
        self.wait_until(lambda:self.render_probe()['ui_idle'],'stock UI idle after the cold boot',
                        seconds=5,track_frames=False)
        self.arm_menu_evidence()
        guide.report['option_commits'],guide.report['option_checks']=commits,checks
        guide.report.setdefault('power_cycles',[]).append(dict(
            before=before,shutdown=shutdown,after=checked(self.execution_provenance()),
            boot=self.boot_run,control_positions=positions,previous_contact_inputs=contacts,
            card_contacts=dict(before=card_before,after=cold_media['card']),cold_media=cold_media,
            card_replaced=card_medium is not None,
            storage=('Declared replacement SD with retained native NAND before first instruction'
                if card_medium is not None else 'Retained native SD and NAND media before first instruction; no files replaced'),
            limits='Checked emulator OFF GPIO/MCU inputs; physical switch association and timing unmeasured'))


    def _memory_session(self):
        self._frame_readiness = {}
        # A new board has its own display timeline. Resume restores the saved
        # threshold after creating its session; a cold boot starts at zero.
        self._input_display_frame = 0
        self.__dict__.pop('_qualified_capture', None)
        # Each body supplies a checked RAM map. Unknown maps remain failing
        # requirements rather than using emulator device/output observations.
        firmware = self.catalog.firmware_id
        if firmware == 'x70-110':
            from .x70_110.render import osd_memory, read_render_state
        elif firmware == 'xm1-150':
            from .xm1_150.render import osd_memory, read_render_state
        else:
            from .located_memory import LocatedMenuMemory
            located=LocatedMenuMemory(self.board,self.catalog,self.symbols)
            self.osd_memory,self.render_probe=located.memory,located.probe
        if firmware in ('x70-110','xm1-150'):
            self.osd_memory = osd_memory(self.board)
            self.render_probe = lambda: read_render_state(self.board)
        self.session = WarmScanoutSession(self.board, None, viewer=self.viewer,
            frame_format='png', frame_source=MemoryFrames(self.osd_memory),
            state_reader=self._memory_state)

    def record_page_state(self):
        """The displayed REC page by its native UI role, whether or not it shows the sensor image."""
        from .live_view import pages, scene_off_modes
        probe = self.render_probe()
        display_mode = self.word(self._display_setting['address'])
        firmware = self.catalog.firmware_id
        if (probe['ui_mode'] != self.catalog.modes['record']
                or display_mode in scene_off_modes(firmware)):
            return None
        page_name = pages(firmware).get(probe['current_page'])
        if page_name is None:
            return None
        return dict(ui_mode=probe['ui_mode'], current_page=probe['current_page'],
                    display_mode=display_mode, page_name=page_name)

    def live_view_state(self):
        """The displayed REC page when it shows the sensor image, for scene checks."""
        from .live_view import presents_scene
        state = self.record_page_state()
        return state if state is not None and presents_scene(state['page_name']) else None

    def still_capture_in_progress(self, page_name):
        # X-E2 4.11 can retire live view on FOCUSLOCK during the S2 release,
        # before the ISP start. Half-press focus lock alone still needs a scene.
        shutter_page = (page_name.startswith('UILIB_SUB_SCR_RECS1START') or
                        page_name == 'UILIB_SUB_SCR_FOCUSLOCK')
        return bool(getattr(self, '_still_capture_starts', ()) or
                    (getattr(self, '_full_shutter_acknowledged', False) and shutter_page))

    @contextmanager
    def _observe_still_capture(self, still_starts):
        self._still_capture_starts = still_starts
        try:
            yield
        finally:
            self._still_capture_starts = ()
            self._full_shutter_acknowledged = False

    def playback_transition_pending(self):
        return read_field(self.board.read_memory, self.plan, 'pending_ui_mode') == self.plan['ui_modes']['play']

    def shooting_display(self):
        """Whether the native display currently presents the shooting scene."""
        return self.live_view_state() is not None

    def _shooting_pages(self):
        from .live_view import shooting_pages
        return shooting_pages(self.catalog.firmware_id)

    def display_composition_state(self, probe, *, allow_current_osd_composition=False):
        """Qualify the native display composition while stock records a movie.

        On X30 1.03 the stock OSD display wait (0x542e4) stays pending for the
        whole recording (REC parameter request, category-two bit 9), so no
        finished OSD buffer exists until the save. The located movie-REC pages
        UILIB_SUB_SCR_MOVIEREC, _EVF_H and _STILL (MOVIE_RECORDING_SCENES, the
        pages that own the movie stop button) present the recording scene, as
        X70's adapter qualifies its clean REC presentations without an OSD frame.
        Only in REC mode, on those pages, with no menu open.

        The information-off display level retires the OSD group entirely: its
        REC page is the OSDOFF scene, which never publishes a finished OSD
        buffer. Qualify that composition from scanout, as the X-E2S adapter
        does, so an information-off shooting view still captures."""
        from .live_view import pages
        page = probe['current_page']
        if (probe.get('ui_mode') != self.catalog.modes['record'] or self.menu_is_open()):
            return None
        page_name = pages(self.catalog.firmware_id).get(page)
        if page_name == 'UILIB_SUB_SCR_RECMODE_OSDOFF':
            photos = self.catalog.data['observation'].get('photos')
            if photos is not None:
                display_mode = self.word(photos['display']['address'])
                if display_mode in photos['display']['levels'].get('info_off', ()):
                    return dict(display_mode=display_mode, current_page=page)
        if page_name not in MOVIE_RECORDING_SCENES:
            return None
        return dict(current_page=page, page_name=page_name)

    def _rec_state(self):
        from hashlib import sha256
        from tools.bringup.ui_readiness import state
        controls=self.document['facts']['remote_menu']['value']
        addresses=dict(ui_mode=self.plan['ui_mode'],system_mode=self.plan['system_mode'],
            cursor=self.plan['menu_cursor'],menu_active=controls['menu_active_address'],
            menu_node=controls['menu_node_address'],pending_mode=controls['pending_mode_address'])
        value={name:read_field(self.board.read_memory,self.plan,
            'pending_ui_mode' if name=='pending_mode' else name,address=address)
            for name,address in addresses.items()}
        identity=all(sha256(bytes(self.board.read_memory(row['address'],row['size']))).hexdigest()==row['sha256']
            for row in self.document['facts']['identity_checks']['value'])
        instance=self.osd_memory.lcd_instance()
        buffer=None if instance is None else self.osd_memory.describe_buffer(instance)
        return value | dict(readiness=state(self.board.read_memory,self.plan['ui_readiness']),
            identity_ready=identity,graphics_active=buffer is not None and buffer['source']==buffer['rendered_source'])

    def _memory_state(self,board):
        from tools.bringup.strict_rec import ready
        value=self._rec_state()
        return dict(instructions=board.instructions,virtual_ticks=board.virtual_ticks,
            failure=deepcopy(board.failure),ui=dict(mode=value['ui_mode'],pending=value['pending_mode'],
                busy=int(value['readiness']['pending']),cursor=value['cursor'],menu_active=value['menu_active']),
            rec_initialization_idle=ready(value,self.plan))

    @property
    def render_budget(self):return self.catalog.data['execution']['max_render_instructions']

    @staticmethod
    def check(state):
        if state.get('failure') or state.get('execution_error'):
            raise RuntimeError(str(state.get('failure') or state['execution_error']))
        return state

    def word(self,address):
        if isinstance(address,str):address=self.symbols[address]
        return int.from_bytes(self.board.read_memory(address,4,0),'little')

    def _mod_menu_label(self, item):
        from .x70_110.menu_rows import computed_menu_label
        return computed_menu_label(self, item)

    def _native_menu_row(self, menu, index):
        """A lib/menu row in a stock-owned list: the item its declaration names,
        or else the item x70_menu_items registers for the row's child node."""
        try:
            return self._declared_menu_row(menu, index)
        except ValueError:
            return self._registered_menu_row(menu, index)

    def _declared_menu_row(self, menu, index):
        """A lib/menu row's label from its declaration: the item that names
        this stock menu and row key, or the row of a page this build's menu
        nodes place on the screen. Only a computed row's label executes its
        provider."""
        result = dict(menu['raw_items'][index])
        pages = {address for address, node in self._nodes().items() if node == menu['pointer']}
        matches = [item for item in self.inventory.items.values() if item['key'] == result['value']
                   and (item['parent'] == menu['pointer'] or item['parent_item'] in pages)]
        if len(matches) != 1:
            raise ValueError('Native row has no single declared lib/menu item')
        result.update(label=self._mod_menu_label(matches[0]), checked=None)
        return result

    def _registered_menu_row(self,menu,index):
        """A lib/menu row in a stock-owned list: its label as the linked item declares it.

        As x70_menu_row_item does on the camera, the row's child node is an
        entry of x70_menu_nodes and the same index of x70_menu_items names its
        item. Stock rows and rows of no registered item refuse."""
        row=dict(menu['raw_items'][index])
        child=row.get('child_pointer') or 0
        names=('x70_menu_nodes','x70_menu_items','x70_menu_item_count')
        if not child or not all(name in self.symbols for name in names):
            raise ValueError('Row is not a lib/menu item')
        size=self.catalog.data['menus']['layout']['size']
        offset=child-self.symbols['x70_menu_nodes']
        if offset<0 or offset%size or offset//size>=self.word('x70_menu_item_count'):
            raise ValueError('Row is not a lib/menu item')
        entry=self.inventory.items.get(self.word(self.symbols['x70_menu_items']+4*(offset//size)))
        if not entry or not entry.get('label_text'):
            raise ValueError('Row is not a labelled lib/menu item')
        row.update(label=entry['label_text'],checked=None)
        return row

    def setting_id(self,item):
        return item['native']['setting'] if 'native' in item else self.word(item['binding']+self.inventory.menu['binding_id'])

    def start_recording(self,guide):
        self.guide=guide;self._closed=False;self._start_tick=self.board.virtual_ticks
        self._last_recording_sample=-1
        if hasattr(self,'contact_inputs'):
            self.contact_inputs.events=[]
            if hasattr(self.contact_inputs,'diagnostics'):
                self.contact_inputs.diagnostics={"last_interrupted_transition":None}
        self._contact_driver_report=None
        if keys := getattr(self, '_stock_menu_keys', None):
            guide.report['contact_inputs'] = keys.events
        else:
            self._contacts()
        self._candidates=set();self._fn_candidates=set();self._pressed=None
        guide.report['fixtures'].extend(self.fixtures);guide.report['profile']=self.options
        guide.report['limits']='Native RuntimeBoard execution and stock OSD bytes from guest RAM; external electrical inputs are declared, not camera measurements.'
        self.start_scene()
        if not self._prepared:self._prepare_scene()
        self.arm_menu_evidence()
        for core in (0,1):self.board._native.instruction_points(core,sorted(self._probes))
        self.board.instruction_observer=self._breakpoint
        self._sample=self.session.sample
        self.session.sample=lambda pixels=True,**kwargs:self._session_state(pixels,**kwargs)
        # The shared base is the first recording's boot state. A power cycle
        # drops it; a later recording on the cycled board must not become the
        # cold boot that sibling roots resume.
        if not self._prepared:self._base=self.checkpoint();self._prepared=True

    def _session_state(self,pixels=True,**kwargs):
        from tools.bringup.ui_readiness import state
        value=self._sample(False,**kwargs)
        self._sample_recording()
        value['ui'].update(pending=read_field(self.board.read_memory,self.plan,'pending_ui_mode'),busy=int(state(self.board.read_memory,self.plan['ui_readiness'])['pending']))
        value['navigation']=dict(current_menu=self.menu(),ready=True)
        return value

    def _seconds(self):return (self.board.virtual_ticks-self._start_tick)/TICKS_PER_SECOND

    def _sample_recording(self, force=False):
        from tools.walkthroughs.display import sample_memory_recording
        if not getattr(self, '_stock_menu_commands', False) or self.menu_active():
            sample_memory_recording(self, force=force)
        if observer := getattr(self, '_input_observer', None):
            observer()

    @contextmanager
    def observe_input(self, predicate):
        """Sample a passive probe during native input and its wait continuations."""
        if getattr(self, '_input_observer', None) is not None:
            raise RuntimeError('Nested input observation')
        self._input_observer = predicate
        try:
            yield
        finally:
            self._input_observer = None

    def begin_segment(self):
        self._start_tick=self.board.virtual_ticks
        self._last_recording_sample=-1
        if getattr(self, '_stock_menu_commands', False) and not self.menu_active():
            return  # The first menu step supplies the starting frame.
        # _capture records the settled frame at its actual guest time. It can
        # advance beyond the segment start while the native batch completes.
        self.capture()

    def advance(self,instructions,*,until_tick=None):
        from tools.walkthroughs.waits import wait_until
        from tools.walkthroughs.display import observe_memory_frames
        deadline=self.board.virtual_ticks+TICKS_PER_SECOND if until_tick is None else until_tick
        end=self.board.instructions+instructions
        def complete():
            observe_memory_frames(self)
            return self.board.instructions>=end or self.board.virtual_ticks>=deadline
        wait_until(self, complete, 'bounded native continuation', instruction_limit=instructions, deadline=deadline)

    def _contact_wait(self,predicate,deadline):
        from tools.walkthroughs.waits import wait_until
        wait_until(self,predicate,'native contact input acknowledgment',deadline=deadline)

    def advance_ticks(self,ticks):
        """Run the camera for `ticks` of guest time with no input."""
        target=self.board.virtual_ticks+ticks
        self.wait_until(lambda:self.board.virtual_ticks>=target, 'declared native input time',
            seconds=ticks/TICKS_PER_SECOND+1, until_tick=target)

    @contextmanager
    def _held_input(self):
        """Continue the input already held, or hold a new one.

        For key presses that a capture inside an input makes on its own
        behalf: they belong to that input (a shutter's post-shot capture),
        not to a second one."""
        if self._input_scope:
            yield
        else:
            with self._input():
                yield

    @contextmanager
    def _input(self):
        if self._input_scope:raise RuntimeError('Nested native walkthrough input')
        self._input_scope=True;self._native_input_menu=self.menu()
        # The same page and cursor can survive a close/reopen. A completed
        # frame from before this input cannot prove its displayed result.
        for finished in self._frame_readiness.values():
            finished.clear()
        # Likewise a presented frame from before this input cannot settle it.
        from tools.walkthroughs.display import presented_frames
        self._input_display_frame=presented_frames(self,getattr(self,'_selected_output','lcd'))
        self._candidates.clear();self._fn_candidates.clear();self._option_candidates=[];self._inline_candidates={};self._trigger_candidate=None
        before=self._q_values()
        try:
            yield
            from tools.walkthroughs.canvas_inline import finish_input
            finish_input(self)
            from tools.walkthroughs.native_settings import native_value_address
            for candidate in self._option_candidates:
                if 'native_value_address' in candidate and self.word(native_value_address(self, candidate['native_value_address'], candidate.get('native_setting'))) != candidate['native_value']:
                    raise RuntimeError('Native stock accepted setting did not reach its committed value')
                if 'native_surface' in candidate:
                    if candidate['input_index'] != self.input_index:
                        raise RuntimeError('Native stock choice belongs to a different input')
                    owner = next((address for address, item in self.inventory.items.items()
                                  if item['identity'] == candidate['item']), None)
                    if owner is None:
                        raise RuntimeError('Native stock choice has no declared menu owner')
                    self._cover(candidate['native_surface'], owner,
                                native_node=candidate['native_node'],
                                native_setting=candidate['native_setting'])
            self.guide.report['option_commits'].extend(self._option_candidates)
            for owner,value in self._q_values().items():
                if owner in before and value!=before[owner]:
                    self._cover('q',owner,before=before[owner],after=value)
            node=self.menu()['pointer'];previous_node=self._native_input_menu['pointer']
            # Entering a page covers its declaration; an alias row also
            # covers the page it opens.
            entered=set()
            if node!=previous_node:
                # Native Fn activation entering a stock Fn picker covers its
                # canonical setting, as on the X70 adapter.
                native=self.inventory.native_by_node.get(node)
                if native and native['surface_name']=='fn':
                    self._cover('fn',native['canonical'],menu_pointer=node,setting_id=native['setting'])
                for owner,item in self.inventory.items.items():
                    if item.get('stock_node')==node:self._cover('menu',owner,menu_pointer=node)
            nodes=self._nodes() if node!=previous_node or self._candidates else {}
            for owner,pointer in nodes.items():
                if pointer==node and node!=previous_node:
                    self._cover('menu',owner,menu_pointer=node);entered.add(owner)
            for owner in self._candidates:
                item=self.inventory.items[owner]
                target=item['open_page'] or owner
                if nodes.get(target)==node:
                    self._cover('menu',owner,node=node)
                    if target!=owner:self._cover('menu',target,node=node)
            self._cover_fn_popup(self.menu())
            if self.input_index is not None:self._screen_input=dict(index=self.input_index,fixture_count=len(self.guide.report['fixtures']))
        finally:
            self._input_scope=False;self.input_index=None

    def _resolved_input_firmware(self):
        firmware_id=self.catalog.firmware_id
        if getattr(self,'_input_firmware_id',None)!=firmware_id:
            from fujimod.emulator.catalog import resolve_firmware
            self._input_firmware=resolve_firmware(firmware_id)
            self._input_firmware_id=firmware_id
            self._key_control_bindings={}
        return self._input_firmware

    def _key_control(self, name):
        from tools.raw_exposure.remote import control_for_key
        bindings=self.catalog.data['inputs']['bindings']
        key=bindings[name]
        resolved=self._resolved_input_firmware()
        cache=self._key_control_bindings
        if name not in cache:
            cache[name]=control_for_key(resolved,key)
        return cache[name]

    def press(self,name,*,navigation=False,screens=None,capture=True,consumed=None):
        if self.guide is None:raise RuntimeError('Native input requires an active recording')
        closing_q=(name=='q' and (self.menu_is_open() and
            self.menu()['menu_id']==self.catalog.grid['menu_code']
            or self.inventory.qfn and self.word(self.inventory.qfn['session'])==
                self.catalog.data['observation']['q_display_session']))
        if closing_q and screens is None:screens=self._shooting_pages()
        deferred_capture = capture and closing_q
        applying = self._focalized_ui_applying() if name == 'menu' else None
        with self.guide.action(navigation=navigation,capture=capture):
            # As on X70, the input lasts until stock consumes it. X30 Q commits
            # on the key release, which stock can take after the contact ack.
            with self._input():
                self._record_key_contact(name)
                if applying is not None:
                    self.wait_until(applying,'Focalized UI option applied',seconds=15)
                if closing_q:
                    self.wait_until(lambda:(not self.inventory.qfn or
                        not self.word(self.inventory.qfn['session']))
                        and self._shooting_return_ready(),
                        'native Q commit and UI consumption')
                if capture and not deferred_capture:
                    self._capture(allow_selection_change=True,screens=screens)
                if not capture and consumed is not None:
                    # A key whose effect keeps stock busy (an interval run of
                    # exposures longer than its interval) names that effect.
                    self.wait_until(consumed,'native key effect')
                elif not capture:
                    last={}
                    def idle():
                        probe=last['probe']=self.render_probe()
                        return probe['ui_idle'] or probe.get('alert_only',False)
                    self.wait_until(idle,'native key UI consumption')
                    if not last['probe']['ui_idle']:
                        # A key that enters REC can raise a stock operation alert (X30 without a
                        # card: 3000 ms, 0x10a91d8). Its timer blocks REC admission, so the next
                        # input waits for the alert's own callback.
                        self.wait_until(lambda:self.render_probe()['ui_idle'],'stock operation alert display')
            if capture:
                if deferred_capture:
                    self._capture(allow_selection_change=True,screens=screens)
                current=self.menu()
                print(f"Native input {name}: menu={current['menu_id']} row={current['cursor']} instructions={self.board.instructions}",flush=True)

    def _focalized_ui_applying(self):
        """With Focalized UI's options focused on a choosable option other than
        the current one, MENU/OK applies it, and the apply can outlast the list
        on screen (film-grain SIZE LARGE rebuilds its grain): the predicate for
        the menu's applied count moving on, or None. A shortcut picker (DRIVE)
        closes the session in the same step that applies, so the count is read
        from the publication whatever the session phase."""
        from tools.focalized_ui.observation import FM_ACTION_NONE, read_observation
        menu=self.focalized_ui_menu
        seen=None if menu is None else menu.observed(self.board)
        if (seen is None or not seen.picker or seen.picker_key in (seen.picker_current,FM_ACTION_NONE)
                or not 0<=seen.option_index<len(seen.option_allowed)
                or not seen.option_allowed[seen.option_index]):
            return None
        count=seen.applied_count
        def applied():
            now=read_observation(self.board,menu.symbols)
            return now is not None and now.applied_count!=count
        return applied

    def press_and_wait(self,name,predicate,description,*,seconds=3):
        """Send one key and wait, without a capture, until `predicate()` holds:
        the same contract as the X70 camera's, for the commit or change the
        key causes (the key's contact stays recorded as the guide's input)."""
        if self.guide is None:raise RuntimeError('Native input requires an active recording')
        with self.guide.action(capture=False):
            with self._input():
                self._record_key_contact(name)
                self.wait_until(predicate,description,seconds=seconds)

    def start_movie_recording(self, predicate, description, seconds):
        """Start a recording with one observed press of the body's
        movie-record binding, then wait until ``predicate`` holds."""
        self._record_key_contact('movie_record_button')
        self.wait_until(predicate, description, seconds=seconds)

    def movie_record_input(self):
        """The input scope of a movie-record button press."""
        if 'movie_record_button' not in self.catalog.data['inputs']['bindings']:
            raise NotImplementedError(f'{self.catalog.firmware_id}: the walkthrough catalog binds no '
                                      'movie_record_button input')
        return self._input()

    def _record_key_contact(self,name):
        key=self._key_control(name)
        self.input_index=self.guide.input(key,True,self._seconds())
        if keys := getattr(self, '_stock_menu_keys', None):
            binding = self.catalog.data['inputs']['bindings'][name]
            self._input_ready(key, self.board.virtual_ticks + 36_000_000)
            try:
                keys.set_key(binding, True)
                self.wait_until(lambda: keys.scanner_observed(binding, True),
                                'physical menu key press: ' + binding)
            finally:
                if keys.pressed is not None:
                    keys.set_key(binding, False)
            self.wait_until(lambda: keys.scanner_observed(binding, False),
                            'physical menu key release: ' + binding)
        else:
            contacts=self._contacts()
            contacts.press(key,deadline=self.board.virtual_ticks+36_000_000)
            contacts.release(key,deadline=self.board.virtual_ticks+36_000_000)
        self.guide.input(key,False,self._seconds())
        return key

    def press_cursor(self,name,*,before,capture=True):
        """Send one native key pulse and wait for its same-menu cursor move."""
        if self.guide is None:raise RuntimeError('Native input requires an active recording')
        if not isinstance(before,dict):raise ValueError('Native cursor step lacks a menu snapshot')
        pointer,cursor=before.get('pointer'),before.get('cursor')
        if type(pointer)is not int or type(cursor)is not int:
            raise ValueError('Native cursor step lacks a concrete menu pointer/cursor')
        with self.guide.action(navigation=True,capture=capture):
            with self._input():
                self._record_key_contact(name)
                started_instructions=self.board.instructions
                started_ticks=self.board.virtual_ticks
                observed={}
                def moved():
                    current=self.menu()
                    if current.get('pointer')!=pointer:
                        raise RuntimeError('Native cursor key left its original menu')
                    if current.get('cursor')==cursor:return None
                    selected=current.get('selected_item')
                    if not isinstance(selected,dict) or 'value' not in selected:
                        raise ValueError('Moved native cursor has no selected row value')
                    observed.update(menu=current,selected_value=selected['value'])
                    return True
                self.wait_until(moved,'native Fn-choice cursor move: '+name,
                    seconds=3,instruction_limit=self.render_budget)
                self.guide.report.setdefault('native_cursor_moves',[]).append(dict(
                    key=name,pointer=pointer,from_cursor=cursor,
                    to_cursor=observed['menu']['cursor'],
                    selected_value=observed['selected_value'],input_index=self.input_index,
                    wait_start_instructions=started_instructions,
                    wait_start_tick=started_ticks,instructions=self.board.instructions,
                    virtual_ticks=self.board.virtual_ticks))
                result=observed['menu']
        return result

    def tap_control(self,name,*,navigation=False):
        """Tap a physical control; tapping a turning control pushes its press contact."""
        bindings=self.catalog.data['inputs']['bindings']
        return self.press(name if name in bindings or name+'.press' not in bindings else name+'.press',
                          navigation=navigation)

    def move_position(self,identifier,index):
        positions=self._resolved_input_firmware()['physical_controls']['controls'][identifier]['positions']
        position=positions[index]['id']
        with self.guide.action():
            with self._input():
                name=identifier
                self.input_index=self.guide.input(name,True,self._seconds())
                self._contacts().position(identifier,position,deadline=self.board.virtual_ticks+36_000_000)
                self.guide.input(name,False,self._seconds())
                self._capture(allow_selection_change=True)

    def set_control_position(self, identifier, position, result):
        """Move a declared control and observe the native result before capture."""
        if self._contacts()._control_state()['positions'][identifier] == position:
            self.wait_until(result, f'{identifier} {position} result')
            return
        with self._input():
            self.input_index = self.guide.input(identifier, True, self._seconds())
            self._contacts().position(identifier, position, deadline=self.board.virtual_ticks + 36_000_000)
            self.wait_until(result, f'{identifier} {position} result')
            self.guide.input(identifier, False, self._seconds())

    def physical_controls(self):
        """The body catalog's physical controls, over the connected contact panel."""
        self._contacts()
        return self._resolved_input_firmware()['physical_controls']['controls']

    def control_positions(self, control_id):
        """The body catalog's positions of a positional control, in order."""
        return [dict(id=item['id'], label=item.get('label') or item['id'])
                for item in self.physical_controls()[control_id]['positions']]

    @staticmethod
    def _presentation(control_id, steps=None):
        if steps:
            return control_id + ('.increase' if steps > 0 else '.decrease')
        return control_id

    def set_input(self, control_id, state, *, edge=None, position=None, steps=None):
        """Apply one contact input, recording ``edge`` as the X70 adapter does.

        Returns the guest tick at which the input applied, as the X70 adapter does."""
        contacts=self._contacts()
        if edge is not None:
            index=self.guide.input(self._presentation(control_id, steps), edge, self._seconds())
            if edge:self.input_index=index
        applied=self.board.virtual_ticks
        deadline=applied+36_000_000
        if state=='pressed':contacts.press(control_id,deadline=deadline)
        elif state=='released':contacts.release(control_id,deadline=deadline)
        elif state=='turn':contacts.turn(control_id,steps,deadline=deadline)
        elif state=='position':contacts.position(control_id,position,deadline=deadline)
        else:raise ValueError('Unknown contact input state: '+state)
        return applied

    def control_position(self, control_id):
        return self._contacts()._control_state()['positions'][control_id]

    def _settle_exposure(self):
        """Use the same six-second scene exposure fixture as the X70 adapter."""
        target = self.board.virtual_ticks + 6 * TICKS_PER_SECOND
        self.wait_until(lambda: self.board.virtual_ticks >= target, 'REC auto exposure settling',
                        seconds=7, until_tick=target)

    def _encoder(self):
        contract=self.catalog.data['inputs'].get('encoder')
        if contract is None:raise ValueError('This body lacks a checked command encoder input')
        if not hasattr(self,'encoder_control'):
            controls=self.document['facts']['controls']['value']['controls']
            candidates=[]
            for identifier,row in controls.items():
                actions=row.get('actions',{})
                increase=actions.get('increase',{}).get('keys',[])
                decrease=actions.get('decrease',{}).get('keys',[])
                if contract['positive'] in increase and contract['negative'] in decrease:
                    candidates.append((identifier,1))
                elif contract['positive'] in decrease and contract['negative'] in increase:
                    candidates.append((identifier,-1))
            if len(candidates)!=1:raise ValueError('Command directions do not select one located rotary control')
            identifier,direction=candidates[0]
            from tools.raw_exposure.remote import connect_controls
            graph=json.loads(self.board._native.input_graph())
            driver=connect_controls(self.board)
            matches=[row for row in driver['interfaces']
                     if row['kind']=='rotary' and row['id']==identifier]
            if len(matches)!=1:
                raise ValueError('Command control lacks a checked native rotary binding')
            binding=matches[0]
            nodes=[node for node in graph['devices']['nodes'] if node['name']==binding['node']
                and node['model']['kind']=='encoder']
            if len(nodes)!=1:raise ValueError('Command control does not select one native encoder profile')
            phase_ticks=nodes[0]['model']['options'].get('phase_ticks')
            if type(phase_ticks)is not int or phase_ticks<=0:
                raise ValueError('Selected native encoder profile lacks checked phase timing')
            self.encoder_control=identifier
            self.encoder_direction=direction
            self.encoder_binding=binding
            self.encoder_phase_ticks=phase_ticks
        return self.encoder_control

    def turn_control(self,control_id,steps,result=None,*,attempts=1,seconds=3):
        """Turn the encoder by `steps` detents, one decoder pulse each; with
        `result`, wait until it holds, repeating a turn the stock decoder spent
        without acting up to `attempts`."""
        for attempt in range(attempts):
            self._turn_control_once(control_id,steps)
            if result is None:break
            try:
                self.wait_until(result,f'{control_id} turn result',seconds=seconds)
                break
            except (AssertionError,RuntimeError):
                if attempt+1==attempts:raise

    def _turn_control_once(self,control_id,steps):
        encoder=self._encoder()
        if control_id not in ('command_control',encoder) or type(steps)is not int or not steps:
            raise ValueError('Native rotary input requires a checked control and detents')
        if abs(steps)>1:
            for _ in range(abs(steps)):self._turn_control_once(control_id,1 if steps>0 else -1)
            return
        # Keep command_control as the shared logical dial. X30 exposes the
        # selected physical encoder by its body-specific control name instead.
        direction=steps*self.encoder_direction if control_id=='command_control' else steps
        name=encoder+('.increase' if direction>0 else '.decrease')
        self.input_index=self.guide.input(name,True,self._seconds())
        self._contacts().turn(encoder,direction,deadline=self.board.virtual_ticks+36_000_000)
        self.guide.input(name,False,self._seconds())

    def dial(self,direction=1):
        if type(direction)is not int or direction not in (-1,1):raise ValueError('Dial direction must be -1 or 1')
        with self.guide.action():
            with self._input():
                self.turn_control('command_control',direction)
                self._capture(allow_selection_change=True)

    def hold_key(self,name,seconds):
        """Hold a physical key for `seconds` of camera time, then release it, without a capture."""
        if type(seconds) not in (int,float) or seconds<=0:
            raise ValueError('A held key requires a positive duration')
        contacts=self._contacts()
        key=self._key_control(name)
        with self.guide.action(capture=False):
            with self._input():
                self.input_index=self.guide.input(key,True,self._seconds())
                contacts.press(key,deadline=self.board.virtual_ticks+36_000_000)
                try:
                    until=self.board.virtual_ticks+round(seconds*TICKS_PER_SECOND)
                    self.wait_until(lambda:self.board.virtual_ticks>=until,'held key: '+name,
                                    seconds=seconds+1,until_tick=until,track_frames=False)
                finally:
                    contacts.release(key,deadline=self.board.virtual_ticks+36_000_000)
                    self.guide.input(key,False,self._seconds())

    def hold_until(self,name,predicate):
        contacts=self._contacts()
        key=self._key_control(name)
        with self.guide.action():
            with self._input():
                self.input_index=self.guide.input(key,True,self._seconds())
                contacts.press(key,deadline=self.board.virtual_ticks+36_000_000)
                try:
                    self.wait_until(lambda: predicate(self.menu()), 'native held key destination: '+name)
                finally:
                    contacts.release(key,deadline=self.board.virtual_ticks+36_000_000)
                    self.guide.input(key,False,self._seconds())
                self._capture(allow_selection_change=True)

    def _shutter_stages(self):
        """Record one physical press across the native shutter contact stages."""
        contacts=self._contacts()
        pressed=False
        def stage(name):
            nonlocal pressed
            deadline=self.board.virtual_ticks+36_000_000
            if name=='released':
                contacts.release('shutter_button',deadline=deadline)
                self.guide.input('shutter_button',False,self._seconds())
            else:
                if not pressed:
                    self.input_index=self.guide.input('shutter_button',True,self._seconds())
                    pressed=True
                contacts.stage('shutter_button',name,deadline=deadline)
                if name == 'full_press':
                    self._full_shutter_acknowledged = True
        return stage

    def half_press_shutter(self,*,capture=True):
        """Hold the located S1 contact through stock debounce without taking a shot.

        A caller whose next step photographs the same screen passes False,
        so the press does not spend a frame on it."""
        session=self.inventory.qfn['session'] if self.inventory.qfn else None
        # Either owner of Q: stock's cursor stays inactive while Focalized UI draws it.
        q_return=self.menu_active() and self.menu()['menu_id']==self.catalog.grid['menu_code']
        stage=self._shutter_stages()
        with self.guide.action(capture=capture):
            with self._input():
                stage('half_press')
                try:
                    if q_return:
                        # S1 closes Q asynchronously; hold until its staged session ends.
                        self.wait_until(lambda:not self.menu_active() and not (session and self.word(session)),
                            'Q shutter return and staged commit')
                finally:
                    stage('released')
            self._capture(allow_selection_change=True,screens=self._shooting_pages())

    def acquire_focus(self):
        """Hold S1 until stock's autofocus verdict for this press is in focus, then release."""
        from .focus_verdict import hold_until_focused
        with self.guide.action():
            with self._input():
                verdict=hold_until_focused(self)
            self._capture(allow_selection_change=True)
        return verdict

    def hold_half_press_shutter(self,seconds):
        """Hold S1 for the requested camera time, then release and capture."""
        if type(seconds) not in (int,float) or seconds<=0:
            raise ValueError('A held half-press requires a positive duration')
        stage=self._shutter_stages()
        with self.guide.action():
            with self._input():
                stage('half_press')
                try:
                    until=self.board.virtual_ticks+int(seconds*TICKS_PER_SECOND)
                    self.wait_until(lambda:self.board.virtual_ticks>=until,'held half-press',
                                    seconds=seconds+1,until_tick=until)
                finally:
                    stage('released')
            self._capture(allow_selection_change=True)

    @property
    def _photos(self):
        photos=self.catalog.data['observation'].get('photos')
        if photos is None:raise ValueError('This body lacks located photo and playback observations')
        return photos

    @property
    def _display_setting(self):
        menu = self.catalog.data['observation'].get('menu')
        return menu['display'] if menu is not None else self._photos['display']

    @property
    def playback_ui_mode(self):
        return self.catalog.modes['play']

    def _contact_ack_count(self):
        """Queue acknowledgments the contact driver has recorded for this session."""
        contacts=getattr(self,'contact_inputs',None) or getattr(self, '_stock_menu_keys', None)
        return 0 if contacts is None else len(contacts.events)

    def prepare_stock_menu_commands(self):
        """Scope a guide to mod commands on stock pages and their native keys."""
        self._stock_menu_commands = True
        roles = ('menu', 'ok', 'back', 'up', 'down', 'left', 'right')
        installed = json.loads(self.board.native.control_state())['inputs']
        available = {row['id'] for row in installed if row['supported']}
        if all(self._key_control(role).partition('.')[0] in available for role in roles):
            return
        from emulator.testbed.body_keys import BodyKeys
        from tools.bringup.physical_keys import adc_input, with_scanner_controls

        bindings = {self.catalog.data['inputs']['bindings'][role] for role in roles}
        document = with_scanner_controls(self.document, self.plan, keys=bindings)
        self._stock_menu_keys = BodyKeys(self.board, document, {key: key for key in bindings},
                                        resolve_adc=adc_input)

    def _contacts(self):
        if not hasattr(self,'contact_inputs'):
            from emulator.testbed.contact_inputs import ContactInputs
            from tools.raw_exposure.remote import connect_controls
            driver=connect_controls(self.board)
            self.contact_inputs=ContactInputs(self.board,driver=driver,
                ready=self._input_ready,advance=self.advance_ticks,until=self._contact_wait)
        if self.guide is not None:
            report=self.guide.report
            if getattr(self,'_contact_driver_report',None) is not report:
                report['contact_driver']=deepcopy(self.contact_inputs.spec)
                self._contact_driver_report=report
            if report.get('contact_inputs') is not self.contact_inputs.events:
                report['contact_inputs']=self.contact_inputs.events
            if (hasattr(self.contact_inputs,'diagnostics')
                    and report.get('contact_diagnostics') is not self.contact_inputs.diagnostics):
                report['contact_diagnostics']=self.contact_inputs.diagnostics
        return self.contact_inputs

    def _input_ready(self,identifier,deadline):
        from tools.bringup.ui_readiness import state
        from .live_view import pages
        def ready():
            if self.word(self.plan['pending_ui_mode']):return False
            # Stock MOVIEREC, MOVIEREC_EVF_H and MOVIEREC_STILL take input while a
            # REC parameter request stays pending for the whole recording (X30
            # category-two bit 9, X-E2S category_two 512), as on X70
            # (tools/raw_exposure/remote.py parameter_independent_inputs).
            if (self.word(self.plan['ui_mode'])==self.catalog.modes['record']
                    and pages(self.catalog.firmware_id).get(self.render_probe()['current_page'])
                        in MOVIE_RECORDING_SCENES):
                return True
            return not state(self.board.read_memory,self.plan['ui_readiness'])['pending']
        self.wait_until(ready,'stock input readiness: '+identifier,
            seconds=max(0,deadline-self.board.virtual_ticks)/TICKS_PER_SECOND)

    def _breakpoint(self,cpu,core,address):
        if transfers:=getattr(self,'_playback_transfers',None):transfers.hit(address)
        super()._breakpoint(cpu,core,address)

    def _observe_playback_transfers(self):
        from .playback_transfers import PlaybackTransfers
        if not hasattr(self,'_playback_transfers'):
            self._playback_transfers=PlaybackTransfers(self.board,self._photos['transfers'])
        self._playback_transfers.arm(self._probes)
        for core in (0,1):self.board._native.instruction_points(core,sorted(self._probes))

    def _prepare_scene(self):
        from tools.bringup.ui_readiness import state
        from tools.walkthroughs.scene import wait_for_scene
        def ready():
            return (self.word(self.plan['ui_mode'])==self.catalog.modes['record']
                and not self.word(self.plan['pending_ui_mode'])
                and not state(self.board.read_memory,self.plan['ui_readiness'])['pending'])
        # A body whose display_composition_state qualifies another owner's
        # REC presentation (Focalized UI's shooting display) passes it here.
        wait_for_scene(self,ready,deadline=self.board.virtual_ticks+CAPTURE_TIMEOUT_TICKS,
                       allow_current_osd_composition=True)

    def start_scene(self):
        """Supply the declared default scene to the sensor input once per board."""
        if not hasattr(self,'_scene_fixture'):
            from tools import firmware_registry
            from tools.emulator_workflow.scene import asset_digest, load_scene
            asset,selection=load_scene(self.board,firmware_registry.ROOT/self.catalog.data['scene']['asset'])
            kind='RAF' if asset.suffix.lower()=='.raf' else 'RGB'
            self._scene_fixture=dict(description=f'Default {kind} scene shared with the web app',
                asset=self.catalog.data['scene']['asset'],sha256=asset_digest(asset),
                **selection,limits=f'Declared external {kind} input; native sensor, ISP, statistics and DMA laws')
        fixtures=self.fixtures if self.guide is None else self.guide.report['fixtures']
        fixtures.append(deepcopy(self._scene_fixture))

    @contextmanager
    def display_output(self,output):
        """Select the stock OSD memory source; no guest setting changes.

        The viewfinder shares display engine 0 with HDMI; select it only while
        the eye sensor has moved stock's output there."""
        if output not in ('lcd','hdmi','viewfinder'):raise ValueError('Walkthrough output must be lcd, hdmi or viewfinder')
        previous=getattr(self,'_selected_output','lcd')
        self._selected_output=output
        try:yield
        finally:self._selected_output=previous

    def connect_hdmi(self):
        with self.guide.fixture('Declared 1080p60 HDMI display; cable unplugged during boot'):
            self.guide.report['fixtures'][-1].update(
                limits='Declared HPD, EDID and body cable contact inputs; no physical HDMI transmission claim')
        with self.guide.step('Connect HDMI for live shooting'),self._input():
            self.input_index=self.guide.input('hdmi',True,self._seconds())
            self.board.set_hdmi_connected(True,source='walkthrough HDMI cable input')
            self.check_hdmi(live=True)
            self.guide.input('hdmi',False,self._seconds())

    def check_hdmi(self,*,live):
        import numpy as np
        from emulator.scanout import register_banks
        def mirrored():
            registers=register_banks(self.board)[0]
            required={0,0x10,0x1c,0x20,0x24,0x28,0x2c,0x30,0xd4,0xd8,0xdc}
            if not required<=registers.keys():return None
            if not registers.get(0,0)&1 or not registers.get(0x2c,0)&0x3fffffff:return None
            for layer in self.board.scanout_state()['instances'][0]['graphics']:
                enabled=[channel for channel in layer['channels'] if channel['enabled']]
                if enabled and (0xe0+layer['layer']*4 not in registers
                        or any(not channel['configured'] for channel in enabled)):return None
            hdmi=self.board.scanout(0,diagnostics=True,png=True)
            lcd=self.board.scanout(1,diagnostics=True)
            if hdmi is None or lcd is None:return None
            if (hdmi.state['width'],hdmi.state['height'])!=(720,480):return None
            if live and not hdmi.state.get('main',{}).get('source'):return None
            if not hdmi.state.get('graphics') or not np.array_equal(hdmi.rgb,lcd.rgb):return None
            return hdmi
        frame=self.wait_until(mirrored,'native HDMI mirror presentation',seconds=15)
        assert self.word('hdmi_rec_enabled')==1
        assert self.word(self.symbols['hdmi_rec_follow_log']+16)==1
        assert np.ptp(frame.rgb.astype(np.int16))>32
        path=self.output/('hdmi-live.png' if live else 'hdmi-menu.png')
        path.write_bytes(frame.png)
        self.guide.report.setdefault('display_observations',[]).append(dict(
            output='hdmi',instance=0,width=720,height=480,
            main=frame.state.get('main'),graphics=frame.state['graphics'],
            limits='Native guest-programmed HDMI mixer and RAM, matching the LCD; physical link unqualified'))
        return frame

    def _screen(self):
        from .located_memory import read_screen
        return read_screen(self.catalog, self.board.read_memory)

    def _shooting(self):
        return (self.check(self.session.sample(False))['ui']['mode']==self.catalog.modes['record']
                and not self.word(self.document['facts']['remote_menu']['value']['menu_active_address']))

    def shooting_display(self):
        """Whether stock's current overlay scene is a REC page."""
        from .live_view import pages
        name=pages(self.catalog.firmware_id).get(self.render_probe()['current_page'],'')
        return name.startswith(('UILIB_SUB_SCR_RECSTART','UILIB_SUB_SCR_RECMODE','UILIB_SUB_SCR_RECS1START'))

    def set_focus_mode(self,mode):
        """Move the physical focus selector; the located stock focus mode must follow."""
        focus=self._photos['focus']
        if mode not in focus['modes']:raise ValueError('Unknown focus mode: '+str(mode))
        position=self.catalog.data['inputs']['focus_positions'][mode]
        contacts=self._contacts()
        name='focus_mode_selector'
        with self.guide.action(navigation=True):
            with self._input():
                self.input_index=self.guide.input(name,True,self._seconds())
                contacts.position('focus_mode_selector',position,deadline=self.board.virtual_ticks+36_000_000)
                self.wait_until(lambda:self.word(focus['address'])in focus['modes'][mode],
                    'physical focus selector '+position)
                self.guide.input(name,False,self._seconds())
                self._capture(allow_selection_change=True)

    def queue_key(self,name):
        """Close and open a key's contact now, without waiting for readiness or for stock to
        read either edge."""
        self._contacts().pulse(self._key_control(name))

    def tap_physical(self,identifier,*,navigation=False,screens=None):
        """Pulse a body control through the native contact driver and stock debounce."""
        contacts=self._contacts()
        name=identifier
        with self.guide.action(navigation=navigation):
            with self._input():
                self.input_index=self.guide.input(name,True,self._seconds())
                contacts.press(identifier,deadline=self.board.virtual_ticks+36_000_000)
                try:
                    pass
                finally:
                    contacts.release(identifier,deadline=self.board.virtual_ticks+36_000_000)
                    self.guide.input(name,False,self._seconds())
                self._capture(allow_selection_change=True,screens=screens)

    def expose_frame(self):
        """One full press that starts a stock still capture whose JPEG is not
        saved by the press itself (a MULTIPLE EXPOSURE frame)."""
        from .playback_transfers import capture_commands
        from .shutter import physical_shutter
        self.wait_until(lambda:all(task['status']==0x12
            for task in self.render_probe()['tasks'].values()),
            'native UI and graphics queues drained before shutter',seconds=15)
        with (
            self.pause_menu_probes(),
            capture_commands(self, start_probe=self._photos.get('still_start'),
                             encoder_probe=self._photos.get('jpeg_start')) as still_starts,
            self._observe_still_capture(still_starts),
        ):
            # The action's final frame can advance through the delayed ISP
            # START. Keep the native instruction observer active during it.
            with self._input(), self.guide.action():
                started=physical_shutter(self.board,self._shutter_stages(),self.word,self.wait_until,
                    self._photos['capture'],after_half=still_starts.clear,
                    completed_capture=lambda:dict(still_start=still_starts[0]) if still_starts else None)
                # The next live view overlays the first image after the review.
                self.wait_until(lambda:self.render_probe()['ui_idle'],'stock review after the frame',seconds=30)
        return started

    def take_raw_photo(self):
        """Commit stock RAW-only image quality and capture one RAF."""
        from tools.walkthroughs.developed_effects import quality_row
        from tools.walkthroughs.input_settings import input_setting
        from tools.walkthroughs.navigation import select_value

        item = quality_row(self)
        setting_id = self.document['facts']['menu_setting_names']['value']['UI_SETP_QUALITY']
        # The stock IMAGE QUALITY rows are FINE, NORMAL, FINE+RAW, NORMAL+RAW
        # and RAW (keys 0..4); ccd_raw below confirms the committed choice.
        raw_value = 4
        self.open_menu_item(item)
        menu = self.menu()
        if menu['setting_id'] != setting_id:
            raise ValueError('IMAGE QUALITY native setting differs')
        before = menu['selected_item']['value']
        select_value(self, raw_value)
        self.press('menu')
        self.open_menu_item(item)
        menu = self.menu()
        committed = menu['selected_item']['value']
        if menu['setting_id'] != setting_id or committed != raw_value:
            raise RuntimeError('IMAGE QUALITY native commit did not persist')
        self.press('menu')
        self.return_to_shooting()

        # Stock ccd_raw is 1 for a standalone RAF and 2 for RAW+JPEG.
        ccd_raw = input_setting(self, 'ccd_raw')
        if ccd_raw != 1:
            raise RuntimeError(f'IMAGE QUALITY did not commit RAW-only mode: {ccd_raw}')
        quality = dict(setting_id=setting_id, before=before, key=committed, ccd_raw=ccd_raw)
        self.guide.report.setdefault('stock_settings', []).append(
            dict(quality, name='UI_SETP_QUALITY'))

        photo = self.take_photo(expected_count=1)
        if (not photo['path'].endswith('.RAF')
                or not any(preview['kind'] == 'raf-preview' for preview in photo['previews'])):
            raise RuntimeError('The RAW-only exposure did not write a standalone RAF')
        raw = dict(photo, quality=quality)
        self.guide.report.setdefault('raw_photos', []).append(raw)
        return raw

    def develop_raw_photo(self, raw):
        """Develop the captured RAF through the stock playback menu."""
        from tools.walkthroughs.navigation import select_value
        from tools.walkthroughs.photos import PhotoInventory, playback_consumer
        from tools.walkthroughs.text_entry import drawn_texts

        inventory = PhotoInventory(self.board, self.photo_store)
        before = inventory.poll(strict=True)
        path = raw['path']
        if not path.endswith('.RAF'):
            raise ValueError('RAW conversion requires a captured RAF')
        # RAW+JPEG occupies one playback entry and displays its paired JPEG.
        shown = before.get(path[:-4] + '.JPG')
        if shown is None:
            if path not in before:
                raise ValueError('RAW conversion requires the captured RAF on the SD card')
            shown = raw
            preview, = (entry for entry in raw['previews'] if entry['kind'] == 'raf-preview')
            shown_dimensions = preview['width'], preview['height']
        else:
            shown_dimensions = shown['width'], shown['height']
        self._observe_playback_transfers()
        self.tap_physical('playback_button', screens=self._photos['playback']['screens'])
        playback = {}

        def raw_playback_ready():
            bound = self._bound_photo()
            if bound is None:
                return False
            native_path, dimensions = bound
            path = native_path.replace('\\', '/')
            if path.upper() != shown['path'].upper() or dimensions != shown_dimensions:
                return False
            consumer = playback_consumer(self, shown)
            if consumer is None:
                return False
            consumer.pop('full_resolution')
            playback.update(path=path, native_path=native_path, dimensions=dimensions, **consumer)
            return True

        self.wait_until(raw_playback_ready, 'the RAW exposure and its decoded playback image', seconds=30)
        self.guide.report['raw_conversion_playback'] = playback

        stock = self._menu_references().stock
        setting = self.document['facts']['menu_setting_names']['value']['UI_SETP_PLAY_RAWDEVELOP']
        with self.guide.action():
            self.press('menu', navigation=True)
            parent = self.menu()['pointer']
            routes = [(row['key'], stock.nodes[row['child']])
                      for row in stock.nodes[parent]['rows']
                      if row['child'] in stock.nodes
                      and stock.nodes[row['child']]['setting'] == setting
                      and stock.nodes[row['child']]['rows']]
            if len(routes) != 1:
                raise RuntimeError('Stock playback menu lacks a unique RAW CONVERSION row')
            key, page = routes[0]
            select_value(self, key)
            self._activate_menu_row(page['pointer'])
            self.guide.report['raw_conversion_route'] = dict(
                parent=hex(parent), key=key, page=hex(page['pointer']), setting=setting)
            self.press('q')
            self.wait_until(lambda: any('STORE' in label for label in drawn_texts(self)),
                            'the stock RAW CONVERSION STORE preview', seconds=30)

        def developed_jpeg():
            photos = inventory.poll()
            added = photos.keys() - before.keys()
            if len(added) > 1 or any(not path.endswith('.JPG') for path in added):
                raise RuntimeError(f'RAW conversion produced unexpected files: {sorted(added)}')
            return bool(added) and before.keys() <= photos.keys()

        # MENU/OK stores the conversion. Stock saves the JPEG after the key is
        # consumed and only then closes RAW CONVERSION, so the store's result
        # is presented once both have happened.
        with self.guide.action():
            self.press('menu', capture=False)
            self.wait_until(developed_jpeg, 'one converted JPEG on drained SD media', seconds=30,
                            track_frames=False, max_run_instructions=300_000,
                            ignored_devices=(self.board.native_storage_nodes['sd-host'],))
            self.wait_until(lambda: not self.menu_is_open() or self.menu()['pointer'] != page['pointer'],
                            'RAW CONVERSION closed after STORE', seconds=15)
        photos = inventory.poll(strict=True)
        developed, = photos.keys() - before.keys()
        photo = photos[developed]
        self.guide.report.setdefault('raw_developments', []).append(
            dict(raw=raw['path'], photo=photo, playback=playback,
                 basis='Stock RAW CONVERSION preview and STORE on the recorded RAF'))

        # The shared playback entry starts in REC and presses the physical PLAY button.
        if self.render_probe()['ui_mode'] == self.catalog.modes['play']:
            self.tap_physical('playback_button', navigation=True, screens=self._shooting_pages())
            self.wait_until(self._shooting_return_ready, 'REC after RAW conversion', seconds=15)
        return photo

    def take_photo(self,*,expected_count=1,hold_seconds=None,hold_frames=None):
        """S1/S2 through the native contacts, followed by real FAT/JPEG validation."""
        from .playback_transfers import capture_commands
        from .shutter import physical_shutter
        from tools.walkthroughs.photos import PhotoInventory, completed_capture_photos
        from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile
        if type(expected_count)is not int or not 1<=expected_count<=5:
            raise ValueError('A shutter workflow requires one to five photos')
        if expected_count>1 and hold_seconds is None and hold_frames is None:
            raise ValueError('Burst and bracketing workflows must declare hold_seconds or hold_frames')
        if hold_frames is not None and self._photos.get('still_start') is None:
            raise ValueError('Holding for burst frames requires the located still START')
        # A displayed REC frame can precede consumption of the last graphics
        # command after a selector change. Do not send S1 across that transition.
        self.wait_until(lambda:all(task['status']==0x12
            for task in self.render_probe()['tasks'].values()),
            'native UI and graphics queues drained before shutter',seconds=15)
        inventory=PhotoInventory(self.board,self.photo_store)
        before=None
        def baseline():
            nonlocal before
            try:before=inventory.poll(strict=True)
            except (CardBusy,CardUnavailable,InvalidFile):return False
            return True
        self.wait_until(baseline,'complete JPEG inventory on drained SD media',seconds=15)
        contacts=self._contacts()
        name='shutter_button'
        inputs = []
        snapshot = None
        if expected_count > 1 and 'film_users' in self.symbols:
            from tools.bringup.still_film_inputs import layout
            snapshot = layout(self.catalog.firmware_id)
        def observe_still_input():
            from hashlib import sha256
            number = len(self.guide.report.get('capture_commands', [])) + 1
            name = f'captures/{number:03}/still-{len(inputs)+1:02}-options.bin'
            path = self.output/name
            path.parent.mkdir(parents=True, exist_ok=True)
            options = bytes(self.board.inspect_memory(snapshot.options, snapshot.snapshot_bytes, 0))
            path.write_bytes(options)
            source = self.board.native.device_buffer('exr2-isp-still-processor', 'raw-input')
            inputs.append(dict(options_file=name, options_sha256=sha256(options).hexdigest(),
                               raw_sha256=sha256(source).hexdigest()))
        self.guide.report.setdefault('capture_still_inputs', []).append(inputs)
        # Acquisition needs transfer probes, not the menu's choice observers.
        with self.guide.action(),self._input(),self.pause_menu_probes(),capture_commands(self,
                start_probe=self._photos.get('still_start'), encoder_probe=self._photos.get('jpeg_start'),
                on_start=observe_still_input if snapshot is not None else None) as still_starts, \
                self._observe_still_capture(still_starts):
            self.input_index=shutter_input=self.guide.input(name,True,self._seconds())
            try:
                def stage(name):
                    if name=='released':
                        contacts.release('shutter_button',deadline=self.board.virtual_ticks+36_000_000)
                    else:
                        contacts.stage('shutter_button',name,deadline=self.board.virtual_ticks+36_000_000)
                        if name == 'full_press':
                            self._full_shutter_acknowledged = True
                with self._capture_start_diagnostic() as diagnostic:
                    started=physical_shutter(self.board,stage,self.word,self.wait_until,
                        self._photos['capture'],hold_seconds=hold_seconds,
                        hold_until=None if hold_frames is None else lambda:still_starts.reached(hold_frames),
                        after_half=still_starts.clear,
                        completed_capture=lambda:dict(still_start=still_starts[0]) if still_starts else None,
                        capture_diagnostic=diagnostic)
                self.guide.report.setdefault('capture_starts',[]).append(dict(started,
                    instructions=self.board.instructions,virtual_ticks=self.board.virtual_ticks))
            finally:
                self.guide.input(name,False,self._seconds())
            photos={}
            def completed():
                nonlocal photos
                # A burst saves one JPEG per still START. The X-E2S has already
                # committed the next frame when the START that ends the hold
                # arrives, so count STARTs rather than the requested frames.
                count=expected_count if hold_frames is None else len(still_starts)
                result=completed_capture_photos(self,inventory,before,count)
                if result is None:return False
                photos=result
                return True
            # REC can return to idle while the card is still being written. A
            # watch on the SD host wakes on every step of that transfer; check
            # the card at a bounded continuation instead, as the X70 does.
            # Each burst frame runs every still pass, so each gets 15 s.
            self.wait_until(completed,'new guest-written JPEG on drained SD media',
                seconds=15*max(1,len(still_starts)),
                track_frames=False,max_run_instructions=300_000,
                ignored_devices=(self.board.native_storage_nodes['sd-host'],))
            self._capture(allow_selection_change=True)
            self.wait_until(completed,'exact captured photo set after native rendering',seconds=15)
        ordered=list(photos.values())
        self._last_photo=ordered[-1]
        self.guide.report.setdefault('photos',[]).append(dict(input_index=shutter_input,
            instructions=self.board.instructions,virtual_ticks=self.board.virtual_ticks,files=ordered))
        return dict(self._last_photo,photos=ordered)

    def _bound_photo(self):
        playback=self._photos['playback']
        record=self.word(playback['record'])
        if not record:return None
        native=bytes(self.board.read_memory(record+playback['path'],64,0)).split(b'\0',1)[0]
        dimensions=tuple(struct.unpack('<H',self.board.read_memory(record+playback[name],2,0))[0]
                         for name in ('width','height'))
        return native.decode('ascii',errors='replace'),dimensions

    def enter_playback(self,photo):
        from tools.emulator.prepare.card import CardBusy
        from tools.walkthroughs.photos import playback_consumer, saved_photos

        def inventory_ready():
            try:
                entries = saved_photos(self.board, strict=True, store=self.photo_store)
            except CardBusy:
                return False
            return (entries,)

        # A preceding setting commit can still be writing when REC is ready.
        entries, = self.wait_until(inventory_ready, 'photo inventory after the SD transaction',
                                   seconds=15, track_frames=False)
        photos = {entry['path'].upper(): entry for entry in entries.values()}
        if photo['path'].upper()not in photos:raise ValueError('Requested photograph is not on the card')
        self._observe_playback_transfers()
        screens=self._photos['playback']['screens']
        current=None;previous_path=None
        def displayed():
            nonlocal current
            bound=self._bound_photo()
            if bound is None:return False
            path=bound[0].replace('\\','/').upper()
            entry=photos.get(path)
            if entry is None or path==previous_path or playback_consumer(self,entry)is None:return False
            current=entry
            return True
        try:
            self.tap_physical('playback_button',screens=screens)
            # PLAY opens the newest or previously viewed file. Traverse the
            # native DCF ring with LEFT, proving each decoded display first.
            for _ in range(len(photos)):
                self.wait_until(displayed,'stock playback decoding the selected JPEG',seconds=15)
                if current['path'].upper()==photo['path'].upper():break
                previous_path=current['path'].upper()
                # The decoded photo can display while the INFO page's work is
                # still queued; a LEFT sent then is dropped (X-E2S Film BKT).
                self.wait_until(lambda:all(task['status']==0x12
                    for task in self.render_probe()['tasks'].values()),
                    'native UI and graphics queues drained before playback navigation',seconds=15)
                self.press('left',navigation=True,screens=screens)
            else:
                raise RuntimeError('Native playback did not reach the requested photograph')
        except RuntimeError:
            from copy import deepcopy
            self.guide.report['playback_failure']=dict(photo=photo,
                native_registers={kind:[node[0] for node in json.loads(self.board.native.device_states(kind))]
                    for kind in ('exr2-jpeg-decoder','exr2-isp-warp')},
                transfers=deepcopy(dict(decoder=vars(self._playback_transfers.decoder),
                    resize=vars(self._playback_transfers.resize))),screen=self._screen())
            raise
        self._last_photo=photo
        return self.observe_playback(photo)

    def observe_playback(self,photo):
        """Read the current native photo consumer without advancing execution."""
        from tools.walkthroughs.photos import playback_consumer
        consumer=playback_consumer(self,photo)
        if consumer is None:raise RuntimeError('Playback is not displaying the captured JPEG')
        bound=self._bound_photo()
        if bound is None:raise RuntimeError('Playback has no bound photo record')
        native_path,dimensions=bound
        path=native_path.replace('\\','/')
        if path.upper()!=photo['path'].upper()or dimensions!=tuple(photo['dimensions']):
            raise RuntimeError(f'Playback record differs from captured JPEG: {path}, {dimensions}')
        return dict(path=path,native_path=native_path,dimensions=dimensions,**consumer)

    def photo_information_screen(self):
        """The stock photo-information screen now shown in playback, or None."""
        return {value:name for name,value in self._photos['playback']['info_screens'].items()}.get(self._screen())

    def show_photo_information(self):
        from tools.walkthroughs.photos import playback_consumer
        if not hasattr(self,'_last_photo'):raise RuntimeError('Photo information requires a captured photo in playback')
        playback=self._photos['playback']
        info={value:name for name,value in playback['info_screens'].items()}
        page=self._screen()
        seen={page}
        for _ in range(len(playback['screens'])+1):
            if page not in info:
                previous=page
                # A rendered old page does not acknowledge this key. Wait for
                # the native page transition before sending another contact.
                # PLAYMODE can be intermediate and has no final OSD to capture.
                self.press('back',screens=playback['screens'],capture=False)
                self.wait_until(lambda:self._screen()!=previous and self._screen()in playback['screens'],
                    'native playback display page',seconds=15)
                page=self._screen()
            if page in info:
                # The OSD publication can precede the thumbnail's scanout; wait
                # for the same decoder/scaler/byte provenance as playback entry.
                self.wait_until(lambda:playback_consumer(self,self._last_photo)is not None,
                    'photo-information display of the captured JPEG',seconds=15)
                shown=self.observe_playback(self._last_photo)
                osd=self.word(playback['info']['pointer'])
                if not osd:raise RuntimeError('Photo information has no published metadata')
                dimensions=tuple(struct.unpack('<H',self.board.read_memory(osd+playback['info'][name],2,0))[0]
                                 for name in ('width','height'))
                if dimensions!=tuple(shown['dimensions']):
                    raise RuntimeError('Photo-information dimensions differ from the bound photo')
                shown.update(info_display=True,info_page=page,info_screen=info[page],dimensions=dimensions)
                self.guide.report.setdefault('photo_information',[]).append(shown)
                return shown
            if page in seen:break
            seen.add(page)
        raise RuntimeError('DISP/BACK did not publish a native photo-information screen')

    @cached_property
    def clean_playback_pages(self):
        """The stock OSDOFF playback sub-screens this firmware publishes."""
        from tools.bringup.locators.corpus import Corpus
        from tools.bringup.locators.menu_layout import enum_names
        names=enum_names(Corpus(self.catalog.firmware_id),'UILIB_SUB_SCR_PLAYINFO')
        return frozenset(names[name] for name in (
            'UILIB_SUB_SCR_PLAYSTART_OSDOFF_LCD_H',
            'UILIB_SUB_SCR_PLAYSTART_OSDOFF43_LCD_H',
            'UILIB_SUB_SCR_PLAYMODE_OSDOFF_LCD_H',
            'UILIB_SUB_SCR_PLAYMODE_OSDOFF43_LCD_H'))

    def show_photo_information_off(self):
        """DISP/BACK to a stock OSDOFF playback page still showing the picture.

        The clean pages are the stock OSDOFF sub-screens: the firmware leaves the
        decoded photo on the video layer and stops drawing the OSD group, so the
        published frame is the picture alone. The visible-pixel fraction proves
        the picture, not a cleared screen."""
        from io import BytesIO
        from PIL import Image
        photo=getattr(self,'_last_photo',None)
        if photo is None or self.render_probe()['ui_mode']!=self.catalog.modes['play']:
            raise RuntimeError('The information-off page requires a captured photo in playback')
        screens=self._photos['playback']['screens']
        clean=self.clean_playback_pages
        seen=set()
        for _ in range(len(screens)+1):
            page=self._screen()
            if page in clean:break
            if page in seen:raise RuntimeError('DISP/BACK cycled without reaching clean playback')
            seen.add(page)
            self.press('back',screens=screens,capture=False)
            self.wait_until(lambda previous=page:self._screen()!=previous and self._screen()in screens,
                'a stock playback display page',seconds=15)
        else:raise RuntimeError('DISP/BACK did not reach clean playback')
        page=self._screen()
        shown=self.observe_playback(photo)
        basis='Stock OSDOFF playback sub-screen'
        try:
            frame=self._capture(allow_selection_change=True,screens=clean)
            with Image.open(BytesIO(frame.png())) as image:
                rgb=image.convert('RGB')
                pixels=rgb.width*rgb.height
                data=rgb.tobytes()
            visible=sum(1 for index in range(0,len(data),3) if max(data[index:index+3])>8)
        except RuntimeError:
            # A stock playback page draws once, as it opens. A body whose page
            # publishes no later display wait never composes a frame, so the
            # picture is proven from the stock display saved state instead.
            # Any other capture failure keeps its own cause.
            diagnostic=getattr(self,'_last_osd_diagnostic',None) or {}
            reason=str((diagnostic.get('frame') or {}).get('reason',''))
            if diagnostic.get('fallback') is None and not reason.startswith('No first display-wait boundary'):
                raise
            plane=stock_playback_plane(self,shown)
            self.guide.report.setdefault('information_off_plane',[]).append(plane)
            if not plane['pixels']:
                raise
            visible,pixels=plane['visible'],plane['pixels']
            shown.update(plane['extra'])
            basis+='; the page publishes no later display wait, so the stock display saved state holds the picture'
        shown.update(page=page,osd_group=False,
            osd_basis=basis,
            visible_pixels=visible,pixels=pixels,visible_fraction=visible/pixels,
            photo_visible=visible*2>pixels)
        self.guide.report.setdefault('photo_information_off',[]).append(shown)
        return shown

    def display_levels(self):
        """The body's shooting display levels, in DISP/BACK order from standard."""
        return list(self._display_setting['levels'])

    def display_level(self):
        """The shooting display level the stock UI selected."""
        display = self._display_setting
        native = self.word(display['address'])
        return next((level for level, modes in display['levels'].items() if native in modes), None)

    def set_display_level(self,level):
        """Press DISP/BACK until the located stock display mode matches the request."""
        display=self._display_setting
        if level not in display['levels']:raise ValueError('Unknown shooting display level: '+str(level))
        if not self._shooting():raise RuntimeError('Display level requires shooting view with the menu closed')
        for _ in range(8):
            if self.display_level() == level:
                self._capture(allow_selection_change=True)
                self.guide.report.setdefault('display_levels',[]).append(dict(
                    level=level,native_mode=self.word(display['address'])))
                return
            self.press('back',navigation=True,capture=False)
        raise AssertionError('DISP/BACK did not select native display level '+level)

    def _scroll_menu_key(self,key):
        if self.guide is None:raise RuntimeError('Native input requires an active recording')
        def position(probe):
            return (probe['menu_pointer'],probe['cursor'],probe.get('subcursor'),probe['ui_mode'],
                self.word(self.symbols['menu_cursor']+self.inventory.menu['cursor_active']))
        before=position(self.render_probe())
        def consumed():
            probe=self.render_probe()
            return probe['ui_idle'] and position(probe)!=before
        with self.guide.action(navigation=True,capture=False),self._input():
            self._record_key_contact(key)
            self.wait_until(consumed,'native scroll consumption: '+key)
        self.check(self.session.sample(False))

    def until(self,key,predicate,limit=50,*,cursor_wait=False):
        moved=False
        for _ in range(limit):
            before=self.menu()
            if predicate(before):break
            if cursor_wait:self.press_cursor(key,before=before,capture=False)
            else:self._scroll_menu_key(key)
            moved=True
        if not predicate(self.menu()):raise AssertionError(f'Native navigation exhausted {limit} {key} inputs: {self.menu()}')
        if moved:self._navigation_destination()

    def _wait_menu(self,predicate):
        def ready():
            state=self.check(self.session.sample(False))
            return state if predicate(state) else None
        return self.wait_until(ready,'menu ready after input',
            instruction_limit=self.catalog.data['execution']['max_render_instructions'])

    @contextmanager
    def _capture_start_diagnostic(self):
        """Observe the X-E2S stock start path without changing shutter acceptance."""
        if self.catalog.firmware_id != 'xe2s-111':
            yield None
            return
        from .xe2s_111.capture_start import CaptureStartDiagnostic
        diagnostic=CaptureStartDiagnostic(self)
        diagnostic.arm()
        try:
            yield diagnostic
        finally:
            diagnostic.close()

    @contextmanager
    def observe_input(self,predicate):
        """Retain passive evidence while native input contacts run.

        Same contract as the X70 remote waits: every input wait calls predicate()
        inside its own read set before it evaluates its condition, so the observer's
        reads subscribe that wait's next continuation."""
        if getattr(self,'_input_observer',None) is not None:raise RuntimeError('Nested input observation')
        self._input_observer=predicate
        try:yield
        finally:self._input_observer=None

    def wait_until(self,predicate,description,*,seconds=3,until_tick=None,instruction_limit=1<<63,
                   track_frames=True,max_run_instructions=None,ignored_devices=()):
        from tools.walkthroughs.waits import wait_until
        observe=getattr(self,'_input_observer',None)
        def observed():
            if observe is not None:observe()
            return predicate()
        try:
            return wait_until(self, observed, description, instruction_limit=instruction_limit,
                deadline=self.board.virtual_ticks+round(seconds*TICKS_PER_SECOND), until_tick=until_tick,
                track_frames=track_frames, max_run_instructions=max_run_instructions,
                ignored_devices=ignored_devices)
        except TimeoutError:
            from tools.bringup.ui_readiness import transition_state
            from .capture_start import timeout_diagnostic
            lifecycle=self.catalog.data['observation']['record_input']
            details=dict(description=description,instructions=self.board.instructions,
                virtual_ticks=self.board.virtual_ticks,
                modes={name:read_field(self.board.read_memory,self.plan,name)for name in ('ui_mode','system_mode','pending_ui_mode')},
                readiness=transition_state(self.board.read_memory,self.plan['ui_readiness']),
                record_input=int.from_bytes(self.board.read_memory(lifecycle['state_address'],lifecycle['state_width']),'little'),
                runtime=json.loads(self.board.native.observation()))
            capture_start=timeout_diagnostic()
            if capture_start is not None:
                details['capture_start']=capture_start
            self.output.mkdir(parents=True,exist_ok=True)
            (self.output/'wait-stall.json').write_text(json.dumps(details,indent=2)+'\n')
            raise RuntimeError('Native wait did not complete: '+description+'; see wait-stall.json')

    def _shooting_return_ready(self):
        from tools.bringup.ui_readiness import transition_state
        value=self._rec_state()
        # REC's parameter predicate permits output preparation requests.
        # A following mode-entry key must wait for those completions too.
        value['readiness']=transition_state(self.board.read_memory,self.plan['ui_readiness'])
        lifecycle=self.catalog.data['observation']['record_input']
        current=int.from_bytes(self.board.read_memory(lifecycle['state_address'],lifecycle['state_width']), 'little')
        # Information-off can disable the OSD after Fn closes. Its
        # checked live page is still REC; boot's active-OSD gate is not
        # a runtime requirement. Keep mode, identity and completion gates.
        # REC parameters can settle while VGLIB's delayed redraw is queued.
        # A display client that owns the panel shows its own frames in either
        # of stock's buffers, not necessarily the one stock counts as rendered.
        presented=(value['graphics_active'] or self.record_page_state() is not None
            or self._client_panel_shown())
        return (value['ui_mode']==self.plan['ui_modes']['rec'] and value['system_mode']==1
            and not value['menu_active'] and not value['pending_mode']
            and not value['readiness']['pending'] and value['identity_ready']
            and presented and current in lifecycle['states']
            and all(task['status'] == 0x12 for task in self.render_probe()['tasks'].values()))

    def _client_panel_shown(self):
        display=getattr(self,'focalized_ui_display',None)
        if display is None or not display.owns_display(self.board):return False
        instance=self.osd_memory.lcd_instance()
        state=self.board.scanout_state()['instances'][instance or 1]
        return any(channel['enabled'] and channel['configured']
            for layer in state['graphics'] for channel in layer['channels'])

    def return_to_shooting(self):
        active=lambda:self.word(self.document['facts']['remote_menu']['value']['menu_active_address'])
        for _ in range(20):
            if self._shooting_return_ready():return
            if not active():
                # A confirmed choice can hand its page back to the stock menu
                # after the key settles (X-E2 Focalized UI: RECMENU reopens
                # ~17M instructions later). Wait for REC or that menu.
                self.wait_until(lambda:self._shooting_return_ready() or active(),
                                'initialized REC return',seconds=15)
                if not active():return
            # X30 can close Q asynchronously after saving a recipe. Let that
            # queued UI work drain before BACK, or the key can reach REC.
            self.wait_until(lambda:self.render_probe()['ui_idle'],
                            'native UI idle before REC return BACK')
            if self._shooting_return_ready():return
            if active():self.press('back',navigation=True,capture=False)
        raise RuntimeError('Shooting menu did not return to REC after BACK')

    def _selection(self):
        base=self.catalog.cursor_address(self.symbols);fields=self.catalog.cursor_layout.fields
        pointer=self.word(base+fields['pointer'])
        return pointer,self.word(base+fields['cursor'])if pointer else None

    def _capture(self,*,allow_selection_change=False,screens=None,selection_guard=None,pixels=None):
        from tools.walkthroughs.display import (SettledDisplay, selected_memory_frame,
                                                memory_frame_tracker, settled_scanout_frame)
        menu=self.menu();context=menu['pointer'],menu['cursor'];start=self.board.instructions
        finished=memory_frame_tracker(self)
        ui, gl = self.focalized_ui_menu, self.focalized_ui_display
        settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
        # Stock pages that publish no further display wait (REC after a RAW
        # redraw) complete through the settled scanout instead. That needs the
        # checked VGLIB request queue; bodies without it keep requiring a wait.
        from .vglib_memory import VglibMemory
        stock_settles = isinstance(getattr(self, 'osd_memory', None), VglibMemory)
        def restart_settling():
            nonlocal settled
            settled = SettledDisplay(getattr(self, '_input_display_frame', 0))
        gl_selection = None
        rejected_frame=None
        scene_rejection=None
        pixel_check=(self.catalog.implementation('frame_pixels')
            if 'frame_pixels' in self.catalog.data['implementations'] else None)
        deadline=self.board.virtual_ticks+CAPTURE_TIMEOUT_TICKS
        def capture_rejection(reason, **evidence):
            diagnostic=getattr(self,'_last_osd_diagnostic',None)
            if diagnostic is None:
                diagnostic=dict(phase='selected-frame-capture',output=getattr(self,'_selected_output','lcd'))
                self._last_osd_diagnostic=diagnostic
            diagnostic['capture_rejection']=dict(reason=reason,**evidence)
        output_name=getattr(self,'_selected_output','lcd')
        def settled_stock_frame(qualify_osd,probe):
            """The presented scanout once stock rendering has drained and its
            graphics stayed unchanged for the settled frames after the input."""
            vglib=probe['tasks']['vglib']['status']
            requests=self.osd_memory.display_requests()
            if vglib!=0x12 or requests or finished.wait is not None and finished.wait.waiting:
                # A queued or running VGLIB publication can still change the
                # screen; frames shown before it completes cannot settle it.
                restart_settling()
                capture_rejection('VGLIB has a display publication in flight.',
                    vglib_status=vglib,display_requests=len(requests))
                return None
            if not probe['ui_idle']:
                # UI timer work can wake between display frames. Keep the
                # pixel history; acceptance still needs drained UI work.
                settled.observe(self,output_name)
                capture_rejection('Native UI work is pending.',settled_display=settled.metadata(output_name))
                return None
            candidate=settled_scanout_frame(self,settled,output_name,qualify_osd=qualify_osd)
            if candidate is None:
                capture_rejection('The display has not settled after the input.',
                    settled_display=settled.metadata(output_name))
                return None
            candidate['frame_memory']=dict(completion='native-settled-scanout',
                **{key:value for key,value in settled.metadata(output_name).items() if key!='graphics'})
            return candidate
        def ready():
            nonlocal menu, context, rejected_frame, scene_rejection, gl_selection
            if selection_guard is not None and not selection_guard():
                raise RuntimeError('Native menu left its required screenshot context')
            if ui is not None and ui.entering(self.board):
                return None
            if gl is not None and gl.owns_display(self.board):
                if ui.pending(self.board) or ui.native_q_pending(self.board) or gl.assets_pending(self.board):
                    return None
                if ui.open(self.board) and (not ui.laid_out(self.board)
                        or ui.popup_state(self.board) not in ('open', 'closed')
                        or ui.describe(self.board) is None):
                    # A dismissing picker is still visible while the page
                    # underneath already owns its selection.
                    return None
                shown = self.menu()
                selection = shown['pointer'], shown['cursor']
                if gl_selection is not None and selection != gl_selection and not allow_selection_change:
                    raise RuntimeError('Focalized menu changed while reading its screenshot')
                gl_selection = selection
                output = getattr(self, '_selected_output', 'lcd')
                from tools.walkthroughs.scene import MissingScene
                try:
                    frame = settled_scanout_frame(self, settled, output)
                except MissingScene as error:
                    # Stock restarts its auto exposure from the minimum after a
                    # display transition in the first seconds of live view, so a
                    # scanout can still be black while the exposure ramps back.
                    # Keep waiting, as the stock-display branch does, and fail
                    # with the rejection if the ramp never ends.
                    scene_rejection = error
                    return None
                if frame is None or (pixels is not None and not pixels(frame['png'])):
                    return None
                if self.guide is not None:
                    self.guide.report.setdefault('captures', []).append(dict(
                        frame_memory=frame['frame_memory'], selection_pixels=None,
                        menu_pointer=selection[0], cursor=selection[1], instructions=self.board.instructions,
                        virtual_ticks=self.board.virtual_ticks, output=output, output_metadata=frame['metadata']))
                    self.guide.frame(frame['frame'], self._seconds())
                return frame['frame']
            now=self._selection()
            if now!=context:
                if not allow_selection_change:raise RuntimeError('Native menu changed while reading its screenshot')
                menu,context=self.menu(),now
                finished.clear()
                restart_settling()
            self.check(dict(failure=self.board.failure,execution_error=self.session.execution_error))
            if screens is not None and self._screen() not in screens:
                finished.clear()
                restart_settling()
                capture_rejection('The capture is waiting for a requested native screen.',
                    observed_screen=self._screen(),expected_screens=list(screens))
                return None
            selection_pixels=None
            osd_checked=False
            def qualify_osd(candidate):
                nonlocal rejected_frame, selection_pixels, osd_checked
                osd_checked=True
                selection_pixels=None if pixel_check is None else pixel_check(self,candidate['png'])
                if selection_pixels is not None and not selection_pixels['passed']:
                    rejected_frame=dict(selected=candidate,instructions=self.board.instructions,
                        virtual_ticks=self.board.virtual_ticks,pixels=selection_pixels)
                    capture_rejection('The selected frame failed its checked pixel qualification.',
                        pixels=selection_pixels)
                    return False
                if pixels is not None and not pixels(candidate['png']):
                    rejected_frame=dict(selected=candidate,instructions=self.board.instructions,
                        virtual_ticks=self.board.virtual_ticks)
                    capture_rejection('The completed frame has not reached the required pixel result.')
                    return False
                return True
            # Qualify the published overlay itself. Scene pixels behind a
            # translucent menu are not selection markers.
            from tools.walkthroughs.scene import MissingScene
            # The guest is paused for this whole evaluation: the selected-frame
            # read, its REC composition fallback and the settled-scanout
            # fallback share one task-state read. VglibMemory.observe still
            # rereads it after the frame bytes to reject a torn read.
            probe=self.render_probe()
            try:
                frame=selected_memory_frame(self,finished,initial_probe=probe,qualify_osd=qualify_osd)
            except MissingScene as error:
                scene_rejection=error
                capture_rejection('The shooting display has not presented its sensor scene.',error=str(error))
                return None
            if frame is not None and not osd_checked and not qualify_osd(frame):
                frame=None
            if frame is None and stock_settles:
                try:
                    frame=settled_stock_frame(qualify_osd,probe)
                except MissingScene as error:
                    scene_rejection=error
                    capture_rejection('The shooting display has not presented its sensor scene.',error=str(error))
                    return None
            if frame is not None and (frame['context'][0] != now[0]
                    or now[0] and frame['context'][1] != now[1]):
                finished.clear()
                restart_settling()
                capture_rejection('The completed frame context does not match the current menu selection.',
                    frame_context=list(frame['context']),selection=list(now))
                frame=None
            if frame is not None:
                if frame['frame_memory'].get('completion') == 'stock-display-wait':
                    finished.accept(frame['context'])
                captured=frame['frame']
                if self.guide is not None:
                    metadata=frame['metadata']
                    canvas = self._canvas_screen()
                    self.guide.report.setdefault('captures',[]).append(dict(
                        frame_memory=frame['frame_memory'],selection_pixels=selection_pixels,
                        menu_pointer=menu['pointer'],cursor=menu['cursor'],instructions=self.board.instructions,
                        canvas_host=None if canvas is None else canvas['host'],
                        canvas_identity=None if canvas is None else canvas['identity'],
                        canvas_screen=None if canvas is None else canvas['screen'],
                        virtual_ticks=self.board.virtual_ticks,output=metadata['output'],output_metadata=metadata))
                    self.guide.frame(captured,self._seconds())
                return captured
            return None
        from tools.walkthroughs.waits import wait_until
        from tools.walkthroughs.errors import WalkthroughTimeLimit
        def write_render_stall(interruption=None):
            last_observation=getattr(self,'_last_osd_diagnostic',None)
            details=dict(menu={key:menu.get(key)for key in ('menu_id','pointer','cursor')},
                instructions=self.board.instructions,virtual_ticks=self.board.virtual_ticks,
                limits=dict(instructions=self.render_budget,ticks=CAPTURE_TIMEOUT_TICKS),
                firmware=(last_observation or {}).get('probe') if interruption is not None else self.render_probe(),
                previous_wait=None if finished.wait is None else finished.wait.wait.receipt(),
                last_checked_osd=last_observation,settled_display=settled.metadata(output_name))
            if interruption is not None:
                details['interruption']=dict(type=type(interruption).__name__,message=str(interruption))
            if rejected_frame is not None:
                from tools.walkthroughs.display import save_rejected_frame
                details['rejected_frame']=save_rejected_frame(self,rejected_frame)
                details['selection_pixels_rejection']=rejected_frame.get('pixels')
            self.output.mkdir(parents=True,exist_ok=True)
            (self.output/'render-stall.json').write_text(json.dumps(details,indent=2)+'\n')
        try:
            captured = wait_until(self, ready, 'native selected OSD frame', instruction_limit=self.render_budget,
                                  deadline=deadline, track_frames=False)
        except TimeoutError:
            write_render_stall()
        except WalkthroughTimeLimit as error:
            write_render_stall(error)
            raise
        else:
            # Captures read guest RAM, not the scanout session, so refresh
            # session.state (the UI state guides read) at this boundary.
            getattr(self, '_sample', self.session.sample)(False)
            return captured
        if scene_rejection is not None:
            restart=getattr(self,'restart_dark_live_view',None)
            if restart is not None and restart(scene_rejection):
                return self._capture(allow_selection_change=allow_selection_change,screens=screens,
                    selection_guard=selection_guard,pixels=pixels)
            raise scene_rejection
        raise RuntimeError('Native menu did not finish a stock OSD memory frame; see render-stall.json')

    def capture(self,*,pixels=None):
        try:
            frame=self._capture() if pixels is None else self._capture(pixels=pixels)
        except RuntimeError:
            # A stock page that draws once and never redraws publishes no
            # display wait to capture. Its picture is still on the display.
            plane=self._main_image_frame()
            if plane is None:
                raise
            frame=plane
        from tools.walkthroughs.screens import record_screen
        record_screen(self,frame)
        return frame

    def _main_image_frame(self):
        """The stock display saved state as a frame, for a page that never redraws."""
        diagnostic=getattr(self,'_last_osd_diagnostic',None) or {}
        reason=str((diagnostic.get('frame') or {}).get('reason',''))
        if diagnostic.get('fallback') is None and not reason.startswith('No first display-wait boundary'):
            return None
        from io import BytesIO
        from fujimod.recording import Frame
        from PIL import Image
        from tools.walkthroughs.framing.memory import main_image
        plane=main_image(self,pixels=True)
        if plane is None or plane.rgb is None:
            return None
        buffer=BytesIO()
        Image.fromarray(plane.rgb).save(buffer,format='PNG')
        return Frame.from_png(buffer.getvalue())

    def _canvas_screen(self):
        if self.word(self.document['facts']['remote_menu']['value']['menu_active_address']):
            return None
        return super()._canvas_screen()

    def _walkthrough_screens(self):
        ui = self.focalized_ui_menu
        focalized = ui is not None and ui.open(self.board)
        if not focalized:
            if canvas := self._canvas_screen():
                from tools.walkthroughs.canvas_inline import screens as inline_screens
                host, screen = canvas['host'], canvas['screen']
                return self.menu(), [('canvas', canvas['identity'], screen),
                                     *inline_screens(self, host, screen)]
            if not self.word(self.document['facts']['remote_menu']['value']['menu_active_address']):
                return None
        menu=self.menu();observed=[]
        from .dialog_memory import owned_review
        if not focalized and owned_review(self) is not None:return menu,observed
        nodes=self._nodes()
        from tools.walkthroughs.screens import hidden_rows
        observed.extend(hidden_rows(self,menu,nodes))
        if focalized or menu.get('owner') == 'focalized-ui':
            indices = menu['visible_indices']
        else:
            visible = [row['index'] for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3]
            indices = []
            width = menu['rows_per_page']
            if width and menu['cursor'] in visible:
                page = visible.index(menu['cursor']) // width
                indices = visible[page * width:(page + 1) * width]
        shown = {row['value'] for row in menu['raw_items'] if row['index'] in indices}
        for owner,item in self.inventory.items.items():
            parent=item.get('parent') or nodes.get(item.get('parent_item'))
            if parent==menu['pointer'] and item['key'] in shown and ('row',item['identity'],0)in self.inventory.screen_requirements:
                observed.append(('row',item['identity'],0))
            selected=menu.get('selected_item')
            if item['choice_capacity']and selected is None:continue
            choice=selected['value'] if selected and item['choice_capacity'] else 0
            native=item.get('native')
            if native:
                if native['node']!=menu['pointer']or native['surface_name']=='q':continue
                from tools.walkthroughs.native_settings import option
                choice=option(native,choice)
            fn=(not focalized and not native and self.inventory.qfn and
                self.word(self.inventory.qfn['session'])==self.catalog.data['observation']['fn_assignment_session']
                and self.setting_id(item)==menu['setting_id'])
            if (nodes.get(owner)==menu['pointer']or item.get('stock_node')==menu['pointer']or fn)and ('menu',item['identity'],choice)in self.inventory.screen_requirements:
                observed.append(('menu',item['identity'],choice))
        if not focalized and menu['menu_id']==self.catalog.grid['menu_code']:
            observed.extend(('q',self.inventory.items[owner]['identity'],value)for owner,value in self._q_values().items()
                if ('q',self.inventory.items[owner]['identity'],value)in self.inventory.screen_requirements)
        return menu,observed

    @property
    def base(self):return self._base

    def checkpoint(self):
        from tools.walkthroughs.execution import checked
        with self.pause_menu_probes(observe_heap=False):
            execution=deepcopy(checked(self.execution_provenance()))
            return MenuKeyframe(self.board, self.board.checkpoint(), execution,
                deepcopy(getattr(self, '_frame_readiness', {})),
                getattr(self, '_input_display_frame', 0), self._session_heap_state())

    def resume(self,snapshot,output):
        if not self._closed:raise RuntimeError('Stop the native recording before resuming')
        from tools.walkthroughs.execution import checkpoint_origin
        origin=checkpoint_origin(snapshot.execution)
        self.board=snapshot.board
        self.board.restore_checkpoint(snapshot.native);self._walkthrough_checkpoint_origin=origin
        self._restored_session_heap = snapshot.heap_state
        self.photo_store.invalidate()
        self.output=Path(output);self.guide=None;self._closed=False
        self._memory_session()
        self._frame_readiness=deepcopy(snapshot.frames)
        self._input_display_frame=snapshot.input_display_frame
        for name in ('keys','encoder','physical','_playback_transfers','_last_photo',
                     'contact_inputs','_contact_driver_report','_references','_movie_playback'):
            self.__dict__.pop(name,None)
        return self

    def card_file(self,path):
        from tools.emulator.prepare.card import CardFiles
        return CardFiles.for_board(self.board).read(path)

    def stop_recording(self):
        if self._closed:return
        self._closed=True
        for core in (0,1):self.board._native.instruction_points(core,[])
        self.board.instruction_observer=None
        if hasattr(self,'_sample'):self.session.sample=self._sample
