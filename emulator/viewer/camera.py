"""Body-independent walkthrough API, selected through checked catalog definitions.

Body adapters own execution, native observation and physical input protocols.
Menu navigation here uses catalog roles and observed state, never a body ID.
"""


from contextlib import contextmanager


class Camera:
    focalized_ui_menu = None
    focalized_ui_display = None

    @property
    def photo_store(self):
        """One decoded host copy of each photograph observed by this session."""
        from tools.walkthroughs.photo_evidence import PhotoStore
        store = self.__dict__.get('_photo_store')
        if store is None:
            store = self._photo_store = PhotoStore()
        return store

    @property
    def function_button_selector(self):
        """Native assignment slot for the adapter's physical Fn control."""
        return self.catalog.data['observation']['fn_selector']

    def setting_names(self):
        """Stock setting ids by their located menu setting names."""
        from tools.bringup.reference_inputs import firmware_document
        facts = firmware_document(self.catalog.entry, root=self.catalog.root)['facts']
        return facts['menu_setting_names']['value']

    def setting_name(self, name):
        """The stock setting id a located menu setting name maps to."""
        return self.setting_names()[name]

    def passive_setting_value(self, setting_id):
        """A setting read from RAM without a guest call, where the body declares one."""
        return None

    def display_composition_state(self, probe, *, allow_current_osd_composition=False):
        """A body may qualify a REC frame without a current finished OSD buffer."""
        return None

    def menu_active(self):
        """The menu owner has an active navigation session."""
        return bool(self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']))

    def menu_is_open(self):
        return self.menu_active()

    def capture_q_menu(self):
        """Capture a settled Q frame while permitting only active-Q rebases."""
        def q_menu_active():
            return (self.menu_is_open()
                    and self.menu()['menu_id'] == self.catalog.grid['menu_code'])

        if not q_menu_active():
            raise RuntimeError('Q-menu capture requires the native Q menu to be active')
        frame = self._capture(allow_selection_change=True, selection_guard=q_menu_active)
        if not q_menu_active():
            raise RuntimeError('Native Q menu closed while reading its screenshot')
        from tools.walkthroughs.screens import record_screen
        record_screen(self, frame)
        return frame

    def set_scene_rgb(self, width, height, rgb, **light):
        """Put an RGB radiance picture of `width` x `height` pixels on the sensor; `light` is the
        board's (`white_luminance`)."""
        return self.board.set_scene_rgb(width, height, rgb, **light)

    def render_wait_probe(self):
        """Observe a stock display wait during another native operation."""
        return self.render_probe()

    def configuration_byte(self, index):
        """Observe a native configuration byte through its located RAM base."""
        if type(index) is not int or index < 0:
            raise ValueError('Configuration index must be a nonnegative integer')
        location = self.catalog.configuration_location
        base = location['address']
        if location['kind'] == 'pointer':
            base = self.word(base)
            if not base:
                raise ValueError('Native configuration RAM is not initialized')
        return self.board.read_memory(base + index, 1, 0)[0]

    def execution_provenance(self):
        from tools.walkthroughs.execution import observe
        record = observe(self.board)
        if origin := getattr(self, '_walkthrough_checkpoint_origin', None):
            from copy import deepcopy
            current = record['started_from']['ancestry']
            record['started_from'] = deepcopy(origin)
            record['started_from']['ancestry'].extend(row for row in current
                if row not in record['started_from']['ancestry'])
        return record

    def menu(self):
        from .stock_menu import current_menu
        self.check(dict(failure=self.board.failure,execution_error=self.session.execution_error))
        from fujimod.walkthroughs.menu import menu_model
        return menu_model(current_menu(self.board.read_memory,
            self.catalog.cursor_address(self.symbols),
            self.catalog.cursor_layout,self.catalog.menu_layout,
            root_count=self.catalog.data['menus']['root_count']))

    def menu_row(self, index):
        """The owner's current row label and checkbox state, outside predicates."""
        from tools.walkthroughs.menu_rows import menu_row
        return menu_row(self, index)

    def _native_menu_row(self, menu, index):
        raise ValueError('Native menu row presentation is unavailable for this camera')

    def _shown_menu_rows(self, rows):
        """The lib/menu rows among `rows` that show now. A camera that only
        reads guest memory cannot run a row's visibility callback, so it
        names none."""
        return []

    def _mod_menu_label(self, item):
        """A lib/menu row's label: its compiled text, without the computed
        text a camera that only reads guest memory cannot ask for."""
        return item['label_text']

    @classmethod
    def open(cls, inventory, output, *, card_files=None, board_profile=None, settings_capture=None,
             camera_settings=None, access_point=None, phone=None, ota_release=False, shared_boot=True,
             sd_card=None, stock_start=None, face_result_profile=None, data_cache_timing=False, lens=None,
             data_cache_checked=()):
        catalog = inventory.camera_catalog
        stock_sd = catalog.data['profile']['kind'] == 'stock_sd'
        if stock_sd != (stock_start is not None):
            raise ValueError('Stock SD walkthrough requires a device selector and startup directory'
                             if stock_sd else 'This walkthrough profile has no stock SD startup selection')
        if stock_sd and inventory.manifest['mode'] != 'stock':
            raise ValueError('Stock SD walkthrough requires a stock inventory')
        catalog.profile  # Verify the body/processor/firmware graph before construction.
        implementation = catalog.implementation('camera')
        if not isinstance(implementation, type) or not issubclass(implementation, cls) or implementation is cls:
            raise ValueError('Catalog camera must implement the Camera contract')
        options = dict(catalog=catalog, card_files=card_files,
                       board_profile=board_profile, settings_capture=settings_capture)
        if stock_sd:
            options['stock_start'] = stock_start
        if camera_settings is not None:
            options['camera_settings'] = camera_settings
        if access_point is not None:
            options['access_point'] = access_point
        if phone is not None:
            options['phone'] = phone
        if ota_release:
            options['ota_release'] = True
        if not shared_boot:
            # Guides whose evidence is the cold boot itself boot their own camera.
            options['shared_boot'] = False
        if sd_card is not None:
            options['sd_card'] = sd_card
        if data_cache_timing:
            options['data_cache_timing'] = True
        if data_cache_checked:
            # Physical (begin, end) ranges: tools/walkthroughs/data_cache.py.
            options['data_cache_checked'] = tuple(data_cache_checked)
        if face_result_profile is not None:
            options['face_result_profile'] = face_result_profile
        if lens is not None:
            options['lens'] = lens
        camera = implementation(inventory, output, **options)
        from fujimod import perf
        perf.attach_board(camera.board)
        return camera

    def address(self, name):
        return self.catalog.address(name, self.symbols)

    def member_offset(self, struct, member):
        """A linked C struct member's byte offset from this build's DWARF."""
        return self.inventory.member_offset(struct, member)

    def _wait_menu(self, predicate):
        """Observe readiness after input; never spend a fixed settling delay."""
        from tools.walkthroughs.waits import wait_until
        def ready():
            state = self.check(self.session.sample(False))
            return state if predicate(state) else None
        return wait_until(self, ready, 'menu ready after input',
            instruction_limit=self.catalog.data['execution']['max_render_instructions'])

    def open_function_picker(self, pointer, control=None):
        """Press the physical Fn button, or the bound `control`, and await its
        native choice view."""
        self.press('fn') if control is None else self.tap_control(control)
        def ready():
            menu = self.menu()
            return (self.menu_active()
                    and menu['pointer'] == pointer and menu['selected_item'] is not None
                    and bool(menu['raw_items']))
        self.wait_until(ready, 'native function picker rows and cursor')
        self._capture(allow_selection_change=True)
        assert ready(), 'Native function picker changed during rendering'

    def select_button_dial_menu(self):
        from fujimod.walkthroughs import ref
        self.select_menu_item(ref(menu=self.catalog.data['menus']['roles']['button_dial']))

    def select_q_tile(self, row, column):
        """Highlight a one-based Q grid position without wrapping rows."""
        rows, columns = self.catalog.grid['rows'], self.catalog.grid['columns']
        if type(row) is not int or type(column) is not int or not 1 <= row <= rows or not 1 <= column <= columns:
            raise ValueError('Q position is outside the catalog grid')
        self._settle_q()
        if not self.menu_active():
            raise ValueError('Open Q or EDIT/SAVE QUICK MENU before choosing a tile')
        target = (row - 1) * columns + column - 1
        moved = False
        for _ in range(rows + columns - 1):
            menu = self.menu()
            if menu['pointer'] == self.address('edit_quick_menu'):
                current = menu['selected_item']['value']
            elif menu['menu_id'] == self.catalog.grid['menu_code']:
                current = menu['cursor']
            else:
                raise ValueError('Open Q or EDIT/SAVE QUICK MENU before choosing a tile')
            if current == target:
                if moved:
                    self._navigation_destination()
                return
            if not 0 <= current < rows * columns:
                raise ValueError('Q cursor is outside its catalog grid')
            if current // columns != target // columns:
                key = 'down' if current // columns < target // columns else 'up'
            else:
                key = 'right' if current % columns < target % columns else 'left'
            self._navigate_menu_key(key)
            moved = True
        raise AssertionError('Could not select the requested Q tile')

    def _settle_q(self):
        """The X100T's Q finishes opening after the press returns and then
        puts its cursor on tile 0: wait until the menu and cursor hold still."""
        advance = getattr(self, 'advance', None)
        # A camera without an emulator session (a scripted test camera) has no time to let pass.
        if advance is None or getattr(self, 'session', None) is None:
            return
        def state():
            if not self.menu_active():
                return None
            menu = self.menu()
            return menu['pointer'], menu.get('cursor'), (menu['selected_item'] or {}).get('value')
        previous = state()
        for _ in range(50):
            advance(20_000_000)
            current = state()
            if current is not None and current == previous:
                return
            previous = current

    def _navigate_menu_key(self, key):
        self.press(key, navigation=True)

    def _menu_references(self):
        if not hasattr(self, '_references'):
            from .menu_references import MenuReferences
            self._references = MenuReferences(self)
        return self._references

    def menu_reference(self, reference):
        """Describe a reference at its displayed location without UI input."""
        return self._menu_references().describe(reference)

    def select_menu_item(self, name):
        from fujimod.walkthroughs.text import MenuReference
        if isinstance(name, MenuReference):
            return self._menu_references().select(name)
        item = self.inventory.items[self.symbols[name]]
        nodes = self._nodes()
        if item['parent_item']:
            parent = self.inventory.items[item['parent_item']]
            # A closed menu leaves its last node in the cursor.
            active = self.menu_active()
            if (not active or item['parent_item'] not in nodes
                    or self.menu()['pointer'] != nodes[item['parent_item']]):
                if parent['parent_item'] or parent['parent']:
                    self.open_menu_item(parent['name'])
                else:
                    self._open_shared_page(item['parent_item'])
        else:
            references = self._menu_references()
            node = references.stock.nodes.get(item['parent'])
            if node is None:
                raise ValueError('Unsupported declared menu root')
            route = self.catalog.root_routes.get(node['code'])
            if route is None:
                # A bound stock submenu: reach it through its stock opening row.
                active = self.menu_active()
                if not active or self.menu()['pointer'] != item['parent']:
                    references._enter_node(item['parent'])
            else:
                active = self.menu_active()
                entered = None
                if not active or self.menu()['pointer'] != item['parent']:
                    entered = self.enter_menu_list(route)
                first_tab = self.catalog.page_tabs.get(node['code'])
                menu = self.menu()
                visible = [row['index'] for row, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3]
                target = next((row['index'] for row in menu['raw_items'] if row['value'] == item['key']), None)
                if target is None:
                    raise ValueError(f'Menu entry is unavailable: key {item["key"]:#x} in {menu["pointer"]:#x}; '
                                     f'the open list offers {[hex(row["value"]) for row in menu["raw_items"]]}')
                page = visible.index(target) // menu['rows_per_page']
                # A page without its own tab scrolls from the last visible tab
                # before it; when that is the tab just entered, entering it
                # again would only repeat the same entry.
                if (first_tab is not None and visible.index(menu['cursor']) // menu['rows_per_page'] != page
                        and (entered is None or self._rail_tab(entered, first_tab + page)
                             != entered['selected_item']['value'])):
                    self._select_tab(first_tab + page)
        from tools.walkthroughs.navigation import select_value
        select_value(self, item['key'])

    def _open_shared_page(self, page):
        """Open a standalone page through a shown row that names it with
        open_page. Rows under a page this build lacks are skipped; a row its
        visibility callback hides is absent from its parent's list."""
        nodes = self._nodes()
        openers = [item for item in self.inventory.items.values() if item['open_page'] == page
                   and (item['parent_item'] in nodes if item['parent_item'] else item['parent'])]
        failure = ValueError('No shown row opens the requested page')
        for opener in openers:
            try:
                return self.open_menu_item(opener['name'])
            except ValueError as error:
                failure = error
        raise failure

    def menu_matches(self, pointer):
        """Passive destination observation, without advancing execution."""
        return self.menu()['pointer'] == pointer

    def _canvas_screen(self):
        """The mod canvas on the display: its linked host and published screen."""
        canvas = getattr(self.inventory, 'canvas', None)
        if not canvas:
            return None
        host = self.word(canvas['live_host'])
        screen = self.word(canvas['live_screen'])
        if not host or not screen:
            return None
        entry = self.inventory.canvas_hosts.get(host)
        screen_id = self.word(screen + canvas['id'])
        if entry is None or screen_id not in entry['screens']:
            raise RuntimeError('Canvas screen is outside the linked screen inventory')
        return dict(host=host, identity=entry['identity'], screen=screen_id)

    @contextmanager
    def _focalized_ui_navigation(self, *, capture=True):
        """Nested route selection optionally illustrates its final destination."""
        depth = getattr(self, '_focalized_ui_navigation_depth', 0)
        self._focalized_ui_navigation_depth = depth + 1
        try:
            yield
        finally:
            self._focalized_ui_navigation_depth = depth
        if not depth and capture:
            self._capture(allow_selection_change=True)

    def _navigation_destination(self):
        if not getattr(self, '_focalized_ui_navigation_depth', 0):
            self._capture(allow_selection_change=True)

    def _activate_menu_row(self, destination):
        # Grids and hosted pages use RIGHT for their own focus movement.
        menu = self.menu()
        screen = menu.get('screen_kind')
        key = 'ok' if (screen == 'grid' or menu.get('owner') == 'focalized-ui'
                       and (screen == 'full_page' or not destination)) else 'right'
        self.press(key, navigation=True, capture=False)
        if destination:
            def reached():
                if self.menu_matches(destination):
                    return True
                # Focalized UI computes some pages from the menu tree. They are
                # none of stock's nodes: the row has opened once another page shows.
                shown = self.menu()
                return (shown.get('owner') == 'focalized-ui' and not shown['pointer']
                        and shown.get('identity') != menu.get('identity'))
            self.wait_until(reached, 'the activated menu destination')
        self._navigation_destination()

    def open_menu_item(self, name):
        from fujimod.walkthroughs.text import MenuReference
        if isinstance(name, MenuReference):
            return self._menu_references().open(name)
        self.select_menu_item(name)
        item = self.inventory.items[self.symbols[name]]
        nodes = self._nodes()
        self._activate_menu_row(nodes[item['open_page'] or item['address']])

    def enter_menu_root(self, route):
        entry = route['entry']
        enter = getattr(self, entry, None)
        if not callable(enter) or entry.startswith('_') or entry == 'enter_menu_root':
            raise ValueError('Unsupported catalog root entry method: '+entry)
        enter()
        if 'tab' in route:
            self._select_tab(route['tab'])

    def enter_menu_list(self, route):
        """Open a root list before selecting one of its rows."""
        self.enter_menu_root(route)


    def focus_modes(self):
        """The focus modes (mf, afs, afc) this body selects natively: those of its focus selector."""
        names = dict(M='mf', S='afs', C='afc')
        return [names[pose['id']] for pose in self.control_positions('focus_mode_selector')
                if pose['id'] in names]

    def select_capture_mode(self, kind):
        """Put the body in its `still` or `movie` capture mode. Adapters whose body has a still/movie
        control route to it through their catalog; the other adapters enter the mode inside their
        own capture workflows, so there is nothing to select here."""

    def prepare_movie_capture(self):
        """Native setup, in its own guide steps, that a body needs before its movie-record
        control starts a recording. Most bodies record from the shooting screen as booted."""

    def prepare_still_capture(self):
        """Confirm the selected external sensor before any native capture setup."""
        if not self.board._sensor_inputs:
            raise ValueError('Still capture requires a selected sensor input recipe')
