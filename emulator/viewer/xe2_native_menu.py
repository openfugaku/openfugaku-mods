"""Native menu and display observations for X-E2 4.11 and X-E2S 1.11."""
from contextlib import nullcontext
from functools import cached_property

from emulator.viewer.menu_rows import row_statuses
from tools.focalized_ui.host_status import host_word

from .native_menu import NativeMenuCamera
from .x70_110.focalized_ui_display import FocalizedUIDisplay
from .x70_110.focalized_ui_menu import (
    Q_PAGE_ASSIGNMENT,
    Q_PAGE_CHOICES,
    FocalizedUIMenu,
)


class Xe2NativeMenuCamera(NativeMenuCamera):
    # The stock focus guide boots with the recipe's lens on the mount: without one S1
    # commits no result. Every other stock guide keeps the empty mount it had. The lens
    # and focus-ring guides have no observation of a mounted lens yet.
    LENS_LINK_PROFILE = {'inputs': 'stock-lens'}
    LENS_LINK_GUIDES = ('focus',)

    def __init__(self, inventory, output, *, catalog, card_files=None, board_profile=None, settings_capture=None,
                 camera_settings=None, access_point=None, phone=None, shared_boot=True,
                 face_result_profile=None, sd_card=None, data_cache_timing=False, lens=None,
                 data_cache_checked=()):
        """`shared_boot` is `Camera.open`'s option. This camera boots its own board
        for every guide, so a guide that needs its own cold boot already has one."""
        if catalog.firmware_id not in ('xe2-411', 'xe2s-111'):
            raise ValueError('X-E2 shooting observer requires X-E2 4.11 or X-E2S 1.11')
        super().__init__(inventory, output, catalog=catalog, card_files=card_files,
                         board_profile=board_profile, settings_capture=settings_capture,
                         camera_settings=camera_settings, access_point=access_point, phone=phone,
                         face_result_profile=face_result_profile,
                         sd_card=sd_card, data_cache_timing=data_cache_timing, lens=lens,
                         data_cache_checked=data_cache_checked)

    def _initialize(self, inventory, output, catalog):
        super()._initialize(inventory, output, catalog)
        self.focalized_ui_display = FocalizedUIDisplay.from_build(inventory.build, inventory.manifest)
        if self.focalized_ui_display is not None:
            self.focalized_ui_menu = FocalizedUIMenu(self.symbols, inventory.action_choice_owners)

    def passive_setting_value(self, setting_id):
        if self.catalog.firmware_id != 'xe2s-111':
            return None
        from .xe2s_111.setting_observation import current_value, PROFILE_FIELDS
        return current_value(self.board, setting_id) if setting_id in PROFILE_FIELDS else None

    def ui_page_state(self):
        from tools.bringup.state_value import read_field

        return dict(ui_mode=read_field(self.board.read_memory, self.plan, 'ui_mode'),
                    current_page=self._screen())

    def media_ownership(self, frame):
        from .x70_110.media_ownership import observe

        return observe(self, frame)

    def menu_active(self):
        ui = self.focalized_ui_menu
        # Stock's menu-active word stays clear while the Focalized Q app owns Q.
        return ((ui is not None and ui.open(self.board))
                or self._focalized_q_screen() is not None or super().menu_active())

    def _focalized_q_screen(self):
        ui = self.focalized_ui_menu
        if ui is None or not ui.q_observed() or not ui.native_q(self.board):
            return None
        screen = ui.q_screen(self.board, pointer=self.address('edit_quick_menu'),
                             grid=self.catalog.grid)
        if screen is not None:
            return screen
        return self._focalized_q_tiles(ui)

    def menu(self):
        q_screen = self._focalized_q_screen()
        if q_screen is not None:
            return q_screen
        ui = self.focalized_ui_menu
        if ui is not None and ui.open(self.board):
            screen = ui.describe(self.board)
            if screen is not None:
                self._focalized_screen = screen
            if getattr(self, '_focalized_screen', None) is not None:
                return self._focalized_screen.model()
        else:
            self._focalized_screen = None
        return super().menu()

    def _scroll_menu_key(self, key):
        if self._focalized_q_screen() is not None:
            return self._focalized_q_navigate(key)
        ui = self.focalized_ui_menu
        if ui is None or not ui.open(self.board):
            return super()._scroll_menu_key(key)
        previous = host_word(self, 'last_input')
        with self.guide.action(navigation=True, capture=False), self._input():
            self._record_key_contact(key)
            # Layout can finish before the menu seals its observation.
            # Navigation needs the new cursor before sending another key.
            # A rail move can switch stock's root page after the GL menu has
            # taken the key; stock drops input until that switch is presented
            # and idle.
            # Word reads first: describe() reads the whole published page.
            self.wait_until(lambda: not ui.open(self.board)
                            or (host_word(self, 'last_input') != previous
                                and host_word(self, 'presented') == host_word(self, 'requested')
                                and self.render_probe()['ui_idle']
                                and ui.laid_out(self.board) and ui.describe(self.board) is not None),
                            'Focalized menu input: ' + key, track_frames=False)

    def _focalized_q_navigate(self, key):
        """Move inside the GL Q app, whose pages keep stock's Q cursor fixed."""
        def position():
            menu = self.menu()
            return menu['identity'], menu['cursor']
        before = position()
        with self.guide.action(navigation=True, capture=False), self._input():
            self._record_key_contact(key)
            self.wait_until(lambda: position() != before, 'Q page navigation after ' + key,
                            track_frames=False)

    def _enter_focalized_root(self, role):
        ui = self.focalized_ui_menu
        if ui is None or self.word('x70_menu_style_selected') != 5:
            return False
        root = self.address(role)
        if not ui.open(self.board) and not ui.entering(self.board):
            if super().menu_is_open():
                return False
            # MENU waits for Focalized UI to start, as a person waits for
            # the camera during start-up.
            from tools.walkthroughs.waits import wait_focalized_ui_started
            wait_focalized_ui_started(self)
            if super().menu_is_open():
                return False
            self.press('menu', navigation=True, capture=False)
        for _ in range(24):
            page = self.wait_until(lambda: ui.describe(self.board), 'Focalized menu publication',
                                   track_frames=False)
            if page.popup or page.editor or page.depth > 1:
                if not ui.popup_leaving(self.board):
                    self._scroll_menu_key('back')
                else:
                    self.wait_until(lambda: not ui.popup_leaving(self.board),
                                    'Focalized menu picker closes', track_frames=False)
            elif page.node == root:
                if page.rail:
                    self._scroll_menu_key('right')
                return True
            else:
                self._scroll_menu_key('up' if page.rail else 'left')
        raise RuntimeError('Could not reach Focalized menu root: ' + role)

    def _select_relocated_menu_record(self, name):
        if self.focalized_ui_menu is None or not isinstance(name, str) or name not in self.symbols:
            return False
        address = self.symbols[name]
        if address not in self.inventory.items:
            return False
        from tools.walkthroughs.menu_labels import select_relocated_record
        return select_relocated_record(self, address)

    def select_menu_item(self, name):
        if not self._select_relocated_menu_record(name):
            return super().select_menu_item(name)

    def open_menu_item(self, name):
        if not self._select_relocated_menu_record(name):
            return super().open_menu_item(name)
        self._activate_menu_row(self.menu()['selected_item']['child_pointer'] or None)

    def shooting_menu(self):
        if not self._enter_focalized_root('shooting'):
            return super().shooting_menu()

    def setup_menu(self):
        if not self._enter_focalized_root('setup'):
            return super().setup_menu()

    def return_to_shooting(self):
        ui = self.focalized_ui_menu
        if ui is not None:
            for _ in range(16):
                if ui.open(self.board):
                    self._scroll_menu_key('back')
                    continue
                if not ui.native_q(self.board):
                    break
                page = ui.q_page(self.board)
                if page in (Q_PAGE_ASSIGNMENT, Q_PAGE_CHOICES):
                    self._focalized_q_navigate('back')
                    self.wait_until(lambda: ui.q_page(self.board) != page,
                                    'Q assignment page back to its tiles',
                                    seconds=15, track_frames=False)
                    continue
                self.press('back', navigation=True, capture=False)
                self.wait_until(lambda: not ui.native_q(self.board),
                                'closed Q before shooting', seconds=15, track_frames=False)
            else:
                raise RuntimeError('Could not leave the Focalized menu or Q')
        return super().return_to_shooting()

    def restart_dark_live_view(self, rejection):
        """Restart stock's auto exposure when it has collapsed to the sensor floor.

        EMULATOR WORKAROUND, not a camera behavior. After the focus selector moves,
        the X-E2S 1.11 emulator's stock auto exposure can ramp 9.99 ms -> 21 us (the
        sensor floor) and stay there until a key press restarts it. It reproduces on
        an image holding only the SD boot runtime, so no mod causes it; the mechanism
        is not found. One MENU open and close restarts the ramp. A scene that is
        still dark once the exposure is back is rejected as before. Returns whether the
        key presses were made, so the capture runs again."""
        if self.catalog.firmware_id != 'xe2s-111':
            return False
        exposure = self._live_exposure()
        now = self.board.virtual_ticks
        restarts = self.guide.report.setdefault('exposure_restarts', []) if self.guide is not None else []
        if (exposure is None or exposure > 5e-4 or len(restarts) >= 4
                or restarts and now - restarts[-1]['ticks'] < 5 * 12_000_000):
            return False
        restarts.append(dict(ticks=now, seconds=self._seconds(), exposure_seconds=exposure, rejection=str(rejection)[:120]))
        contacts = self._contacts()
        menu_key = self._key_control('menu')
        # Before the recording starts (the scene wait that opens a guide) there is no
        # input bookkeeping to extend. A capture inside an input (the shutter's
        # post-shot capture) restarts within that input.
        recording = self.guide is not None and 'option_commits' in self.guide.report
        with self._held_input() if recording else nullcontext():
            for _ in range(2):
                contacts.press(menu_key, deadline=self.board.virtual_ticks + 36_000_000)
                contacts.release(menu_key, deadline=self.board.virtual_ticks + 36_000_000)
                self.wait_until(lambda: self.render_probe()['ui_idle'], 'MENU consumed', seconds=10)
        return True

    def _live_exposure(self):
        """The sensor's physical exposure in seconds for the latest live-view frame."""
        import json
        live = json.loads(self.board.native.frame_state('live_frames'))
        return ((live.get('physical_exposure') or {}).get('exposure') or {}).get('seconds')

    def _still_capture_native_owner(self, setting):
        """Find the actual linked wrapped choice, without depending on its name."""
        items = [item for item in self.inventory.items.values()
                 if item.get('choice_capacity')
                 and not any(field in item for field in ('native', 'inline', 'stock_node'))]
        if not items:
            return None
        constant = self.inventory.constant
        offset = constant('FM_MenuItem_native_transaction_offset')
        size = constant('FM_MenuNativeTransaction_size')
        fields = {name: constant('FM_MenuNativeTransaction_' + name + '_offset')
                  for name in ('owner', 'setting', 'key_limit')}
        wrapped = constant('FM_MenuNativeTransaction_wrapped_stock')
        item_size = self.inventory.menu.get('item_size')
        if (type(offset) is not int or type(size) is not int
                or offset < 0 or offset % 4 or size < 12
                or type(item_size) is not int or item_size <= 0 or offset + size > item_size
                or any(type(value) is not int or value < 0 or value % 4
                       or value + 4 > size for value in fields.values())
                or len(set(fields.values())) != 3
                # Current compiler enum is MOD_RAM0/WRAPPED_STOCK1/STAGED_STOCK2.
                or type(wrapped) is not int or wrapped != 1):
            raise ValueError('X-E2 capture native transaction layout differs')
        owners = []
        for item in items:
            base = item['address'] + offset
            values = {name: self.word(base + field) for name, field in fields.items()}
            if values['setting'] != setting:
                continue
            if values['owner'] != wrapped or values['key_limit'] != 0:
                raise ValueError('X-E2 SHOOT WITHOUT LENS wrapped native owner differs')
            owners.append(item)
        if len(owners) > 1:
            raise ValueError('X-E2 SHOOT WITHOUT LENS has duplicate declared owners')
        return owners[0] if owners else None

    def prepare_movie_capture(self):
        """The movie boot mounts no lens: stock starts no recording until SHOOT WITHOUT LENS is ON."""
        with self.guide.step('Allow shooting without a lens'):
            self.prepare_still_capture()

    def prepare_still_capture(self):
        """Enable the declared lensless sensor through the offered native setting."""
        from fujimod.walkthroughs import ref
        from tools.walkthroughs.menu_labels import new_style, open_value, select_reference
        from .native_setting_observation import NativeSettingObservation
        super().prepare_still_capture()
        setting, enabled, blank = 171, 0, 0x7ffffffd
        stock = self._menu_references().stock
        source = stock.nodes[stock.row(stock.pointer(1), 10)['child']]
        native_keys = tuple(row['key'] for row in source['rows'])
        if (source['setting'] != setting or native_keys != (0, 1)
                or any(row['child'] for row in source['rows'])):
            raise ValueError('X-E2 SHOOT WITHOUT LENS native source mapping differs')
        owner = self._still_capture_native_owner(setting)
        item = ref(menu=owner['name']) if owner else ref(menu=1, key=10)

        def popup():
            menu = self.menu()
            if owner is None:
                expected_id = setting
                expected_keys = native_keys
            else:
                expected_id = self.setting_id(owner)
                expected_node = self._nodes().get(owner['address'])
                if not expected_node or menu['pointer'] != expected_node:
                    raise ValueError('X-E2 SHOOT WITHOUT LENS wrapped popup owner differs')
                expected_keys = tuple(range(len(native_keys)))
            if menu['setting_id'] != expected_id:
                raise ValueError('X-E2 SHOOT WITHOUT LENS native setting differs')
            actual = tuple(row['value'] for row in menu['raw_items']
                           if row['value'] != blank)
            # This body is pinned to original keys0/1. Refuse a filtered/reordered
            # popup instead of inferring a new mapping from its selected value.
            if actual != expected_keys:
                raise ValueError('X-E2 SHOOT WITHOUT LENS popup key mapping differs')
            target = native_keys.index(enabled) if owner else enabled
            statuses = row_statuses(menu)
            if statuses.get(target, 3) >= 2:
                raise ValueError('X-E2 SHOOT WITHOUT LENS enabled choice is unavailable')
            return menu, target

        name = 'ui_setting_current_value'
        observation = NativeSettingObservation.attach(self, queries={name: [(setting,)]})
        try:
            # Focalized UI lists mod rows whose keys repeat stock's (halation and
            # COLOR CHROME both use 10), so a stock key cannot name a row of
            # its list. The placed row is reached by the labels the tree publishes.
            arranged = owner is None and new_style(self)
            row = select_reference(self, item) if arranged else self.select_menu_item(item)
            mark = observation.mark()
            if arranged:
                open_value(self, item, row=row)
            else:
                self.open_menu_item(item)
            menu, target = popup()
            before = menu['selected_item']['value']
            native_before = observation.value(name, (setting,), after=mark)
            if (native_before not in native_keys or before not in (0, 1)
                    or native_before != (native_keys[before] if owner else before)):
                raise ValueError('X-E2 SHOOT WITHOUT LENS native baseline mapping differs')
            self.until('up', lambda menu: menu['selected_item']['value'] == target, 3)
            self.press('menu')
            # Fresh entry+return after SET and physical reopen. The passive
            # observer never invokes a getter or substitutes a saved result.
            mark = observation.mark()
            if arranged:
                open_value(self, item)
            else:
                self.open_menu_item(item)
            menu, reopened = popup()
            native_after = observation.value(name, (setting,), after=mark)
            if menu['selected_item']['value'] != reopened or native_after != enabled:
                raise RuntimeError('X-E2 SHOOT WITHOUT LENS native commit did not persist')
            self.guide.report.setdefault('capture_preparations', []).append(dict(
                setting_id=setting, before=before, after=enabled,
                native_before=native_before, native_after=native_after,
                native_keys=list(native_keys), popup_setting_id=menu['setting_id'],
                declaration=owner['name'] if owner else None,
                basis='Physical menu SET/reopen and fresh original native getter return; declared lensless sensor input'))
            self.press('menu')
            self.return_to_shooting()
        finally:
            observation.close()

    @cached_property
    def clean_playback_pages(self):
        from tools.bringup.locators.corpus import Corpus
        from tools.bringup.locators.menu_layout import enum_names
        names = enum_names(Corpus(self.catalog.firmware_id), 'UILIB_SUB_SCR_PLAYINFO')
        return frozenset(names[name] for name in (
            'UILIB_SUB_SCR_PLAYSTART_OSDOFF_LCD_H',
            'UILIB_SUB_SCR_PLAYSTART_OSDOFF43_LCD_H',
            'UILIB_SUB_SCR_PLAYMODE_OSDOFF_LCD_H',
            'UILIB_SUB_SCR_PLAYMODE_OSDOFF43_LCD_H'))

    def display_composition_state(self, probe, *, allow_current_osd_composition=False):
        """Qualify clean REC, Focalized UI's REC shooting display, or the
        actual decoded still in clean playback."""
        from .live_view import pages
        page = probe['current_page']
        if self.menu_is_open():
            return None
        if probe.get('ui_mode') == self.catalog.modes['record']:
            if (recording := super().display_composition_state(probe)) is not None:
                return recording
            if allow_current_osd_composition and self._focalized_shooting_display_presented():
                return dict(owner='focalized-ui', current_page=page)
            display_mode = self.word(self._photos['display']['address'])
            if (display_mode in self._photos['display']['levels']['info_off']
                    and pages(self.catalog.firmware_id).get(page) == 'UILIB_SUB_SCR_RECMODE_OSDOFF'):
                return dict(display_mode=display_mode, current_page=page)
            return None
        if (probe.get('ui_mode') != self.catalog.modes['play']
                or page not in self.clean_playback_pages):
            return None
        photo = getattr(self, '_last_photo', None)
        if photo is None:
            return None
        bound = self._bound_photo()
        if (bound is None
                or bound[0].replace('\\', '/').upper() != photo['path'].upper()
                or bound[1] != tuple(photo['dimensions'])):
            return None
        from tools.walkthroughs.photos import playback_consumer
        if playback_consumer(self, photo) is None:
            return None
        return dict(current_page=page, photo_path=photo['path'])

    def _focalized_shooting_display_presented(self):
        """Focalized UI draws the REC shooting display from stock's captured
        items. While its GL session owns the display, stock skips rendering
        the scene it covers, so no finished stock OSD exists; Focal's
        asset-ready presentation stands for it."""
        from .x70_110.focalized_ui_display import GL_RUNNING

        display = self.focalized_ui_display
        return (display is not None and display.owns_display(self.board)
                and display.session_state(self.board) == GL_RUNNING
                and display.frame_count(self.board) > 0
                and not display.assets_pending(self.board))

    def show_photo_information_off(self):
        """Reach and observe the captured JPEG on a stock OSD-off playback page."""
        from io import BytesIO
        from PIL import Image

        photo = getattr(self, '_last_photo', None)
        if photo is None or self.render_probe()['ui_mode'] != self.catalog.modes['play']:
            raise RuntimeError('The information-off page requires a captured photo in playback')
        screens = self._photos['playback']['screens']
        clean = self.clean_playback_pages
        seen = set()
        for _ in range(len(screens) + 1):
            page = self._screen()
            if page in clean:
                break
            if page in seen:
                raise RuntimeError('DISP/BACK cycled without reaching clean playback')
            seen.add(page)
            self.press('back', screens=screens, capture=False)
            self.wait_until(lambda previous=page: self._screen() != previous
                            and self._screen() in screens,
                            'a stock playback display page', seconds=15)
        else:
            raise RuntimeError('DISP/BACK did not reach clean playback')

        frame = self._capture(allow_selection_change=True, screens=clean)
        probe = self.render_probe()
        composition = self.display_composition_state(probe)
        if composition is None or composition['current_page'] != self._screen():
            raise RuntimeError('Clean playback has no current decoded photo composition')
        shown = self.observe_playback(photo)
        with Image.open(BytesIO(frame.png())) as image:
            rgb = image.convert('RGB')
            pixels = rgb.width * rgb.height
            visible = sum(any(channel > 8 for channel in rgb.getpixel((x, y)))
                          for y in range(rgb.height) for x in range(rgb.width))
        shown.update(page=self._screen(), drawn=self._screen(), osd_group=False,
                     osd_basis='Stock OSDOFF playback sub-screen',
                     visible_pixels=visible, pixels=pixels,
                     visible_fraction=visible / pixels,
                     photo_visible=visible * 2 > pixels)
        self.guide.report.setdefault('photo_information_off', []).append(shown)
        return shown
