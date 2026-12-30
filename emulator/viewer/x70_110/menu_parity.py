"""X70 drivers for stock-derived menu intents, using native controls only."""
from contextlib import contextmanager

from fujimod.walkthroughs import ref
from emulator.viewer.menu_rows import row_statuses
from tools.focalized_ui.host_status import host_word
from tools.focalized_ui.stock_flow import resolve_stock_flow
from tools.walkthroughs.menu_style import choose, saved
from tools.walkthroughs.navigation import select_value


class X70MenuParity:
    def __init__(self, camera, facts):
        self.camera, self.facts = camera, facts
        self.panel_context = None
        self.stock_flow = resolve_stock_flow(facts['protocol']['stock_flow'])

    def stock_menus(self):
        return self.camera._menu_references().stock

    def roots(self):
        return self.facts['roots']

    def prepare_media(self):
        c = self.camera
        c.set_focus_mode('mf')
        self.photo = c.take_photo()
        c.set_focus_mode('afs')

    def menu_open(self):
        # Camera.menu_is_open also qualifies root-menu pixels for illustrated
        # guides. Behavioral parity uses the controller, independently of paint.
        return self.camera.menu_active() or self.panel_context is not None and not self.idle_view()

    def record_idle(self):
        c, idle = self.camera, self.facts['protocol']['record_idle']
        state = int.from_bytes(c.board.read_memory(idle['address'], idle['width']), 'little')
        return (state == idle['value'] and c.word(c.catalog.data['observation']['system_mode'])
                == idle['system_mode'])

    def idle_view(self):
        c, probe = self.camera, self.camera.render_probe()
        if c.menu_active():
            return False
        if probe['ui_mode'] == c.catalog.modes['record']:
            return self.record_idle()
        return (probe['ui_mode'] == c.catalog.modes['play']
                and probe['current_page'] in self.facts['protocol']['playback_idle_pages'])

    def screen_marker(self):
        c, probe = self.camera, self.camera.render_probe()
        description = c.focalized_ui_menu.describe(c.board)
        return (c.menu()['pointer'], probe['current_page'], probe['ui_mode'],
                c.menu_active(), None if description is None else
                (description.node, description.popup, description.editor))

    def new_panel(self, before, screen):
        after = self.screen_marker()
        ancestors = {step['menu'] for step in screen['chain']}
        return (after != before and not (after[3] and after[0] in ancestors)
                and not self.idle_view())

    @contextmanager
    def checkpoint(self):
        c = self.camera
        panel_context = self.panel_context
        with c.pause_menu_probes():
            saved_state = c.board.checkpoint()
        try:
            yield
        finally:
            c.session._close_remote()
            if c._remote_camera is not None:
                c._remote_camera.close()
                c._remote_camera = None
            with c.pause_menu_probes():
                c.board.restore_checkpoint(saved_state)
            c.board.failure = None
            c.session = c._menu_session(c.board, c._session_options)
            c.session._advance = c._advance
            for name in ('_references', '_focalized_ui_published', '_qualified_capture',
                         '_last_osd_diagnostic', '_playback_transfers', '_focalized_ui_root_hint'):
                c.__dict__.pop(name, None)
            c._input_packet, c._input_scope = None, False
            c.arm_menu_evidence()
            self.panel_context = panel_context

    def select_style(self, style):
        c = self.camera
        choose(c, c.guide, style)
        c.return_to_shooting()
        generation = self.facts['style']['generation']
        if c.word(c.symbols[generation['symbol']] + generation['offset']):
            saved(c, style)

    def open_root(self, root):
        c = self.camera
        self.panel_context = None
        pointer = c._menu_references().stock.roots[root['stock_menu']]
        if self.menu_open() and c.menu()['pointer'] == pointer and c.menu().get('focus') != 'tabs':
            return
        if self.menu_open() or c.render_probe()['ui_mode'] != c.catalog.modes['record']:
            c.return_to_shooting()
        if root['entry'] == 'playback':
            from tools.walkthroughs.photos import playback_consumer
            c._observe_playback_transfers()
            self.perform(dict(kind='key', name='play'))
            observation = self.facts['playback']
            def decoded():
                pointer = c.word(observation['record_pointer'])
                if not pointer:
                    return False
                path = bytes(c.board.read_memory(pointer + observation['path_offset'],
                    observation['path_bytes'])).split(b'\0', 1)[0].decode('ascii').replace('\\', '/')
                return (path.upper() == self.photo['path'].upper()
                        and playback_consumer(c, self.photo) is not None)
            c.wait_until(decoded, 'native playback consumer for the saved photograph', seconds=15,
                         track_frames=False)
            self.perform(dict(kind='key', name='menu'))
        else:
            c.enter_menu_list(c.catalog.root_routes[root['stock_menu']])
            self.settle()

    def reach(self, root, screen):
        self.open_root(root)
        via = None
        menus = self.camera._menu_references().stock
        for occurrence in screen['chain']:
            reference = ref(menu=menus.nodes[occurrence['menu']]['code'], key=occurrence['key'], via=via)
            try:
                with self.camera._focalized_ui_navigation(capture=False):
                    self.camera._menu_references().open(reference,
                        activate=lambda: self.perform(dict(kind='key', name='ok')))
            except ValueError:
                # Absence from the currently visible page cannot veto semantic
                # navigation. Only report native unavailability after the
                # driver's selection attempt reached the intended parent.
                menu = self.camera.menu()
                statuses = row_statuses(menu)
                if menu['pointer'] == occurrence['menu'] and statuses.get(occurrence['key'], 3) >= 2:
                    return dict(available=False, status=statuses.get(occurrence['key'], 3),
                                node=occurrence['menu'], key=occurrence['key'])
                raise
            via = reference
        self.panel_context = screen if screen.get('action_screen') else None
        return dict(available=True)

    def availability(self, screen):
        if screen['node'] in self.facts['editor_nodes']:
            # Editor fields are semantic values, not a list of stock row IDs.
            # Native editors can retain their opener's menu descriptor.
            return {name: 0 for name in self.read_editor(screen)}
        menu = self.camera.menu()
        return {str(row['value']): status for row, status in zip(menu['raw_items'], menu['item_statuses'])}

    def current_key(self):
        row = self.camera.menu().get('selected_item')
        return None if row is None else row['value']

    def select_choice(self, screen, value):
        # Both styles choose a native stock key using their own observed layout.
        with self.camera._focalized_ui_navigation(capture=False):
            select_value(self.camera, value)

    def accept_choice(self, screen, value):
        self.perform(dict(kind='key', name='ok'))
        return dict(setting=screen['setting'], value=value)

    def ready(self):
        c = self.camera
        protocol = self.facts['protocol']
        phase = c.word(protocol['phase'])
        if phase in protocol['pending_phases']:
            return False
        if phase == protocol['open_phase']:
            revisions = [host_word(c, field) for field in ('laid_out', 'requested', 'presented')]
            return (c.word(protocol['input_read']) == c.word(protocol['input_write'])
                    and revisions[0] != 0 and len(set(revisions)) == 1)
        if phase == protocol['stock_phase']:
            flow = self.stock_flow.read(c)
            if flow in self.stock_flow.pending:
                return False
            if flow in self.stock_flow.entered:
                return True
            p = c.render_probe()
            return p['current_page'] not in protocol['root_pages'] or p['menu_pointer'] not in protocol['root_nodes']
        return True

    def settle(self):
        c = self.camera
        from .input_readiness import record_parameters_pending
        def completed():
            if not self.ready():
                return False
            probe = c.render_probe()
            if not probe['ui_idle']:
                return False
            if c.focalized_ui_display is not None and c.focalized_ui_display.owns_display(c.board):
                return True
            # C_MENU can deactivate before UILIB replaces its old page.
            # A closed menu must drain native REC APIs even on that stale page.
            return not (probe['ui_mode'] == c.catalog.modes['record']
                and (probe['current_page'] in c._shooting_pages()
                     or (self.panel_context is None and not c.menu_active()))
                and (record_parameters_pending(c.board) or not c.menu_active() and not self.record_idle()))
        c.wait_until(completed,
                     'completed menu intent with idle native input/UI tasks',
                     seconds=15, track_frames=False)

    def perform(self, action):
        c = self.camera
        if action['kind'] == 'key':
            c.press(action['name'], navigation=True, capture=False)
        elif action['kind'] == 'half_press':
            with c.guide.action(capture=False), c._input():
                stage = c._shutter_stages()
                stage('half_press')
                stage('released')
        elif action['kind'] == 'turn':
            with c.guide.action(capture=False), c._input():
                c.turn_control(action['control'], action['steps'])
        elif action['kind'] == 'press_control':
            with c.guide.action(capture=False), c._input():
                c._tap(action['control'])
        elif action['kind'] == 'position':
            with c.guide.action(capture=False), c._input():
                c.set_input(action['control'], 'position', position=action['position'], edge=True)
                c.guide.input(action['control'], False, c._seconds())
        else:
            raise ValueError('Unsupported mapped X70 input: ' + action['kind'])
        self.settle()

    def input_outcome(self, action, screen):
        editor = any(spec['node'] == screen['node'] for spec in self.facts.get('editors', []))
        if editor:
            self.focus_editor_field(screen, self.editor_spec(screen)['probe_field'])
            values = self.read_editor(screen)
        before = self.logical_state()['selection']
        before_page = self.camera.render_probe()['current_page']
        self.perform(action)
        if (before['active'] and not self.menu_open()
                and action['id'] in self.facts['exit_inputs']):
            self.wait_exit()
        after = self.logical_state()['selection']
        if before['active'] and not after['active']:
            effect = 'menu-closed'
        elif before['active'] != after['active']:
            effect = 'menu-opened'
        elif (before.get('node') != after.get('node')
              or before_page != self.camera.render_probe()['current_page']):
            effect = 'screen-changed'
        elif before.get('key') != after.get('key') or before.get('focus') != after.get('focus'):
            effect = 'selection-changed'
        else:
            effect = 'unchanged'
        outcome = dict(active=after['active'], effect=effect)
        if editor and after['active'] and self.editor_open(screen):
            after_values = self.read_editor(screen)
            outcome = dict(active=True, values=after_values,
                           effect='value-changed' if values != after_values else 'unchanged')
        elif editor and after['active']:
            outcome = dict(active=True, effect='screen-changed')
        return outcome

    def editor_spec(self, screen):
        matches = [spec for spec in self.facts['editors'] if spec['node'] == screen['node']]
        if len(matches) != 1:
            raise ValueError('No unique passive editor map for stock screen')
        return matches[0]

    def editor_open(self, screen):
        c = self.camera
        description = c.focalized_ui_menu.describe(c.board)
        if description is not None:
            layout = self.editor_spec(screen)['gl']
            return (description.editor
                    and description.editor_definition == c.symbols[layout['definition_symbol']])
        return c.render_probe()['current_page'] in self.editor_spec(screen)['native_pages']

    def editor_values(self, screen):
        c, spec = self.camera, self.editor_spec(screen)
        description = c.focalized_ui_menu.describe(c.board)
        if description is not None and description.editor:
            layout = spec['gl']
            if description.editor_definition != c.symbols[layout['definition_symbol']]:
                raise ValueError('Observed GL editor is a different editor')
            fields = description.rows[:description.count]
            if any(not row.has_value or row.key != i for i, row in enumerate(fields)):
                raise ValueError('Observed GL editor has an invalid field description')
            values = [row.current_value for row in fields]
            if layout['format'] == 'date':
                order = values[layout['format_index']]
                indices = layout['date_indices'][order]
                result = {name: values[index] for name, index in zip(('year', 'month', 'day'), indices)}
                result.update(hour=values[layout['hour_index']] % 12 + 12 * values[layout['ampm_index']],
                              minute=values[layout['minute_index']])
                target_cursor = indices[0]
            else:
                result = {name: values[index] for name, index in layout['fields'].items()}
                target_cursor = layout['fields'][spec['probe_field']]
            return result, description.cursor, target_cursor
        layout = spec['native']
        pointer = c.word(layout['pointer_symbol'])
        result = {name: int.from_bytes(c.board.read_memory(field.get('address', pointer + field.get('offset', 0)), field['width']),
                                      'little') for name, field in layout['fields'].items()}
        cursor = int.from_bytes(c.board.read_memory(pointer + layout['cursor_offset'],
            layout['cursor_width']), 'little') % layout['cursor_modulo']
        return result, cursor, layout['probe_cursor']

    def read_editor(self, screen):
        if not self.editor_open(screen):
            raise ValueError('The requested native editor is not open')
        return self.editor_values(screen)[0]

    def focus_editor_field(self, screen, field):
        if field != self.editor_spec(screen)['probe_field']:
            raise ValueError('Unmapped semantic editor field: ' + field)
        for _ in range(16):
            _, cursor, target = self.editor_values(screen)
            if cursor == target:
                return
            # Stock starts DATE/TIME on its format selector (5), physically
            # before year (0). Iterate the editor's native next-field action;
            # numeric field IDs do not describe physical navigation order.
            self.perform(dict(kind='key', name='right'))
        raise AssertionError('Native input did not focus the intended editor field')

    def edit_field(self, screen, field, value):
        self.focus_editor_field(screen, field)
        for _ in range(64):
            current = self.read_editor(screen)[field]
            if current == value:
                self.perform(dict(kind='key', name='ok'))
                return dict(field=field, value=value)
            self.perform(dict(kind='key', name='up' if current < value else 'down'))
        raise AssertionError('Native editor did not reach the intended value')

    def exit_menu(self, method):
        if method['kind'] == 'half_press':
            self.perform(method)
        else:
            for _ in range(32):
                if not self.menu_open():
                    break
                self.perform(method)
            else:
                raise AssertionError('BACK did not close the native menu')
        self.wait_exit()
        self.settle()
        return dict(active=self.menu_open())

    def wait_exit(self):
        self.camera.wait_until(lambda: not self.menu_open() and self.idle_view() and
            self.camera.focalized_ui_menu.closed(self.camera.board), 'native menu exit to an idle view',
            seconds=15, track_frames=False)

    def reopen(self, screen, key):
        self.select_choice(screen, key)
        self.exit_menu(self.facts['exit_methods'][0])
        self.perform(dict(kind='key', name='menu'))
        self.camera.wait_until(self.menu_open, 'reopened menu before reading cursor memory',
                               seconds=15, track_frames=False)
        self.settle()
        return self.logical_state()['selection']

    def diagnostic(self):
        c = self.camera
        words = {name: c.word(name) for name in self.facts['protocol']['diagnostic_symbols']}
        words[self.stock_flow.symbol] = self.stock_flow.read(c)
        return dict(render=c.render_probe(), protocol=words)

    def logical_state(self):
        """Project observed rail coordinates to native tab identities."""
        c = self.camera
        if not self.menu_open():
            return dict(selection=dict(active=False), availability=[])
        menu = c.menu()
        description = c.focalized_ui_menu.describe(c.board)
        selected = menu.get('selected_item') or {}
        if description is not None and description.rail:
            keys = self.facts['tabs']['gl_keys_by_count'][str(description.tab_count)]
            selection = dict(active=True, focus='tabs', node='tabs', key=keys[description.tab])
            available = [[key, 0] for key in keys]
        elif menu['pointer'] in self.facts['tabs']['native_nodes']:
            selection = dict(active=True, focus='tabs', node='tabs', key=selected.get('value'))
            available = [[row['value'], status] for row, status in
                         zip(menu['raw_items'], menu['item_statuses']) if status != 3]
        else:
            selection = dict(active=True, focus=menu.get('focus'), node=menu['pointer'],
                             key=selected.get('value'), setting=menu.get('setting_id'))
            available = [[row['value'], status] for row, status in
                         zip(menu['raw_items'], menu['item_statuses']) if status != 3]
        return dict(selection=selection, availability=sorted(available))
