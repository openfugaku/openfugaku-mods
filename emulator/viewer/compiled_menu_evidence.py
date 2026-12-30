"""Passive compiled-menu evidence shared by native walkthrough adapters.

Observers record real CPU callback arguments. They never execute a callback,
change guest memory or authorize a modeled peripheral.
"""
from fujimod.emulator import registers
from contextlib import contextmanager

from decomp.tools.mod_menu_control_rows import place_of as control_place
from tools.focalized_ui import observation
from .probe_table import ProbeTable, code_address


class CompiledMenuEvidence:
    @contextmanager
    def pause_menu_probes(self, *, retain=(), observe_heap=True):
        """Suspend menu probes, retaining explicitly owned transfer observations."""
        handler = self.board.instruction_observer
        if handler is not None and handler != self._breakpoint:
            raise RuntimeError('Cannot suspend another instruction observer')
        permanent = getattr(self, '_session_allocations', None) if observe_heap else None
        points=tuple(sorted({code_address(point) for point in
                             (*retain, *(permanent.probes if permanent else ()))}))
        if points and (handler is None or not set(points)<=self._probes.keys()):
            raise ValueError('Retained instruction points require an active owned observer')
        previous=getattr(self,'_paused_probe_points',None)
        self._paused_probe_points=points
        self.board.instruction_observer = handler if points else None
        for core in (0, 1):
            self.board._native.instruction_points(core, list(points))
        try:
            yield
        finally:
            self.board.instruction_observer = handler
            if previous is not None:
                previous = tuple(sorted((set(previous) & self._probes.keys()) |
                                        {code_address(point) for point in (permanent.probes if permanent else ())}))
            if handler is not None:
                for core in (0, 1):
                    self.board._native.instruction_points(core,
                        sorted(self._probes) if previous is None else list(previous))
            if previous is None:
                del self._paused_probe_points
            else:
                self._paused_probe_points=previous

    def _choice_commit(self, cpu):
        """Observe the accepted commit callback, never the staging/preview path."""
        item = self._option_bindings.get(cpu.reg_read(registers.R0))
        self._record_choice_commit(item, cpu.reg_read(registers.R1))

    def _binding_apply_commit(self, cpu):
        """Observe a validated binding choice as the rows' shared writer takes it."""
        contract = self._binding_apply_contract
        place = cpu.reg_read(registers.R0)
        option = cpu.reg_read(registers.R1)
        row = contract['controls'].get(place)
        if row is None:
            raise RuntimeError('Binding apply callback received an unlinked control ID')
        # A button row's own choices add the other buttons it can act as.
        item = self.inventory.items[row['choice_owner']]
        count = max(contract['count'], item['choice_count'])
        if not 0 <= option < count:
            raise RuntimeError('Binding apply callback received an unlinked choice index')
        self._record_choice_commit(item, option, count=count,
                                   native_callback=hex(cpu.reg_read(registers.PC)),
                                   control=row['control'],
                                   row_owner=self.inventory.items[row['row_owner']]['identity'])


    def _focalized_ui_applied(self, cpu):
        """Focalized UI's tree menu applied something through a row's action
        (Focalized_MenuObservation_applied: the row's node, action, then option's
        key, or FM_ACTION_NONE for a command). The reader names what tools
        record of it: a record's command, a record's option by its place
        among the action's options, or a key of one of stock's own choice
        tables by stock's node."""
        resolver = self.__dict__.get('_menu_observation_resolver')
        if resolver is None:
            resolver = self._menu_observation_resolver = observation.Resolver(
                self.board, self.symbols, self.inventory.action_choice_owners)
        # The menu calls this between two parts of one publication.
        seen = observation.read_observation(self.board, self.symbols, stable=False)
        if seen is None:
            raise RuntimeError('Focalized UI applied an action while it wrote its observation')
        applied = observation.applied(
            seen, resolver, node=cpu.reg_read(registers.R0),
            action=cpu.reg_read(registers.R1), key=cpu.reg_read(registers.R2),
            listed=lambda record: (self.inventory.items.get(record) or {}).get('choice_count'))
        if applied is None:
            return
        if applied.kind == observation.APPLY_UNREPORTED:
            action = cpu.reg_read(registers.R1)
            owner = resolver.action_choice_owners.get(action)
            key = cpu.reg_read(registers.R2)
            stock_node = self._focal_fn_stock_node(action)
            if stock_node is not None and key != observation.FM_ACTION_NONE:
                # A FUNCTION picker in place of stock's Fn view: its computed
                # row has no stock node, but the Fn press named and checked
                # the view whose table it lists. The key must be one it shows.
                keys = list(seen.option_keys[:max(0, min(seen.options_listed,
                                                         len(seen.option_keys)))])
                if (seen.picker_action != action or seen.options_listed != seen.option_count
                        or key not in keys):
                    raise observation.UncoveredScreen(
                        'Fn picker applied a key it did not present: '
                        f'action={action:#x} key={key:#x} picker={seen.picker_action:#x} '
                        f'listed={seen.options_listed} count={seen.option_count} keys={keys}')
                self._record_stock_choice(stock_node, key)
                return
            if owner is not None and key != observation.FM_ACTION_NONE:
                listed = seen.options_listed
                keys = list(seen.option_keys[:max(0, min(listed, len(seen.option_keys)))])
                identity = (self.inventory.items.get(owner) or {}).get('identity', hex(owner))
                raise observation.UncoveredScreen(
                    'accepted declared choice was not correlated to a presented option: '
                    f'action={action:#x} owner={identity} key={key:#x} '
                    f'node={cpu.reg_read(registers.R0):#x} picker={seen.picker_node:#x} '
                    f'options={seen.options_kind} listed={seen.options_listed} '
                    f'count={seen.option_count} keys={keys}')
            return
        if applied.kind == observation.APPLY_STOCK_OPTION:
            self._record_stock_choice(applied.node, applied.key)
            return
        item = self.inventory.items.get(applied.record)
        if applied.kind == observation.APPLY_COMMAND:
            if item:
                self._cover('menu', item['address'], callback=hex(cpu.reg_read(registers.PC)))
            return
        if item and item['address'] in getattr(self, '_binding_apply_covered_owners', set()):
            # The shared accepted writer can report the same choice on the
            # stock menu path. Suppress only when that callback actually
            # recorded this option during this input; the tree-menu path
            # commits through this publication instead.
            if any(candidate['item'] == item['identity']
                   and candidate['option'] == applied.place
                   and candidate['input_index'] == self.input_index
                   for candidate in self._option_candidates):
                return
        if applied.place is None:
            # Only camera code lists this action's options, and they are not
            # presented: nothing read here says where the key stands among them.
            raise observation.UncoveredScreen(
                'an applied option whose options are not presented: record 0x%x, key %d'
                % (applied.record, applied.key))
        self._record_choice_commit(item, applied.place)


    def _focal_fn_stock_node(self, action):
        """The stock choice node whose table the Focalized UI FUNCTION picker
        of `action` lists in place of stock's Fn view, or None. Targets that
        open such pickers from Fn name it."""
        return None


    def _focalized_ui_stock_choice_commit(self, cpu):
        """Focalized UI's Fn sheet commits a stock choice table's key through its
        stock setting (Focalized_menuCommitStockChoice)."""
        self._record_stock_choice(cpu.reg_read(registers.R0), cpu.reg_read(registers.R2))


    def _focalized_ui_q_commit(self, cpu):
        """Focalized UI's Quick Menu writes the focused tile's stock setting as the
        dial turns (Focalized_qAdjust). Stock's own Quick Menu, whose cursor is
        active, commits when it closes; NativeChoiceObserver records that."""
        if self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active']):
            return
        menu = getattr(self, '_native_input_menu', None)
        if not menu or menu['menu_id'] != self.catalog.grid['menu_code']:
            return
        node = (menu.get('selected_item') or {}).get('child_pointer')
        row = self.inventory.native_by_node.get(node)
        setting, key = cpu.reg_read(registers.R0), cpu.reg_read(registers.R1)
        # A write to another setting follows from the choice; it is not the choice.
        if row and row['setting'] == setting and key in row['keys']:
            self._record_stock_choice(node, key)
            self._cover('q', row['canonical'], native_node=node, native_setting=setting)


    def _record_stock_choice(self, node, key):
        """A stock choice table's key, recorded for the setting declared on its node."""
        from tools.walkthroughs.native_settings import option
        row = self.inventory.native_by_node.get(node)
        if row is None:
            return
        self._record_choice_commit(self.inventory.items.get(row['canonical']), option(row, key),
                                   count=len(row['keys']), native_node=node, native_key=key)


    def _qfn_choice_commit(self, cpu):
        context = cpu.reg_read(registers.R0)
        if context not in self._qfn_option_bindings:
            # A mod enrolls its rows in the boot's background phase, which can
            # run after the probes were armed: read the bindings again.
            layout = self.inventory.qfn
            for index in range(self.word(layout['used'])):
                binding = self.word(layout['bindings'] + 4*index)
                items = self.inventory.qfn_items(self.word(binding + layout['owner']))
                setting = self.word(binding + layout['setting'])
                if items and all(item['choice_capacity'] for item in items) and setting:
                    self._qfn_option_bindings.setdefault(
                        self.word(setting + layout['setting_context']), items)
        for item in self._qfn_option_bindings.get(context, []):
            self._record_choice_commit(item, cpu.reg_read(registers.R1),
                                       native_callback=cpu.reg_read(registers.PC))


    def _record_choice_commit(self, item, option, count=None, **evidence):
        if not item or not self.guide._recording or not self._input_scope or self.input_index is None:
            return
        if not 0 <= option < (item['choice_count'] if count is None else count):
            raise RuntimeError('Native commit is outside the linked choice inventory')
        self._option_candidates.append(dict(item=item['identity'], option=option,
            input_index=self.input_index, instructions=self.board.instructions,
            fixture_count=len(self.guide.report['fixtures']), **evidence))

    def _focalized_q_tiles(self, ui):
        """Q's live tiles page, with the assignments stock's Q editor exposes."""
        from fujimod.walkthroughs.menu import menu_model
        from .stock_menu import descriptor

        grid = self.catalog.grid
        menus = self.catalog.data['menus']
        roots = self.symbols[menus['roots_symbol']]
        pointer = self.word(roots + 4 * grid['menu_code'])
        rows = (descriptor(self.board.read_memory, pointer, self.catalog.menu_layout,
                           root_count=menus['root_count'])['raw_items']
                if pointer else [])
        focus = ui.q_focus(self.board)
        return menu_model(dict(
            pointer=pointer, identity=('q-grid',), menu_id=grid['menu_code'],
            screen_kind='grid', owner='focalized-ui', columns=grid['columns'],
            cursor=focus, focus='rows', raw_items=rows,
            item_statuses=[0] * len(rows),
            visible_indices=[row['index'] for row in rows],
            wraps_navigation=False))

    def _arm_native_choices(self):
        """Observe stock choices only after the checked updater accepts them."""
        from .native_choice import NativeChoiceObserver
        self._native_choices = NativeChoiceObserver(self)
        for address in self._native_choices.addresses:
            self._probes.setdefault(address, [])


    def _option_identity(self, item):
        """The commit identity of the declared item named `item`."""
        return self.inventory.items[self.symbols[item]]['identity']

    def verify_option(self, item, option, verify):
        """Run an illustrated postcondition test for the latest native commit.

        `verify(camera, guide)` must assert the option's downstream effects and
        produce new guide steps. Exceptions poison the run even if caught.
        """
        guide = self.guide
        if guide._preparing:
            verify(self, guide)
            return
        try:
            if not guide._recording or guide._inside_step or self._input_scope:
                raise RuntimeError('Option verification requires a recorded walkthrough boundary')
            identity = self._option_identity(item)
            commits = guide.report['option_commits']
            matches = [i for i, event in enumerate(commits) if event['item'] == identity]
            if (type(option) is not int or not matches
                    or commits[matches[-1]]['option'] != option):
                raise ValueError('Option verification requires a matching native commit')
            commit_index = matches[-1]
            fixture_count = commits[commit_index]['fixture_count']
            if any('passed' in fixture for fixture in guide.report['fixtures'][fixture_count:]):
                raise ValueError('Option postconditions cannot use setup interventions')
            start = len(guide.report['steps'])
            instructions = self.board.instructions
            verify(self, guide)
            if any('passed' in fixture for fixture in guide.report['fixtures'][fixture_count:]):
                raise ValueError('Option postconditions cannot use setup interventions')
            if len(guide.report['steps']) <= start:
                raise ValueError('Option verification requires illustrated postconditions')
            if any(event['item'] == identity for event in commits[commit_index+1:]):
                raise ValueError('Option changed during its postcondition test')
            guide.report['option_checks'].append(dict(commit_index=commit_index,
                step_start=start, step_end=len(guide.report['steps']),
                instructions_start=instructions, instructions_end=self.board.instructions,
                fixture_count=len(guide.report['fixtures'])))
        except BaseException as error:
            guide._failures.append(error)
            raise

    def verify_unchanged_singleton(self, item, option, input_index, verify):
        """Verify a sole choice that stock accepts without calling its apply hook."""
        guide = self.guide
        if guide._preparing:
            verify(self, guide)
            return
        try:
            if not guide._recording or guide._inside_step or self._input_scope:
                raise RuntimeError('Singleton verification requires a recorded walkthrough boundary')
            entry = self.inventory.items[self.symbols[item]]
            inputs = guide.report['inputs']
            if (entry['choice_count'] != 1 or option != 0 or type(input_index) is not int
                    or not 0 <= input_index < len(inputs)
                    or inputs[input_index].get('name') != 'menu_ok_button'
                    or inputs[input_index].get('pressed') is not True
                    or inputs[input_index].get('fixture') is not False
                    or any(event['item'] == entry['identity'] for event in guide.report['option_commits'])):
                raise ValueError('Unchanged singleton requires a real OK input and no native commit')
            start = len(guide.report['steps'])
            instructions = self.board.instructions
            fixtures = len(guide.report['fixtures'])
            verify(self, guide)
            if (len(guide.report['steps']) <= start
                    or any('passed' in fixture for fixture in guide.report['fixtures'][fixtures:])):
                raise ValueError('Singleton verification requires illustrated, intervention-free postconditions')
            guide.report.setdefault('option_singletons', []).append(dict(
                item=entry['identity'], option=0, input_index=input_index,
                step_start=start, step_end=len(guide.report['steps']),
                instructions_start=instructions, instructions_end=self.board.instructions,
                fixture_count=len(guide.report['fixtures'])))
        except BaseException as error:
            guide._failures.append(error)
            raise


    def _nodes(self):
        if 'x70_menu_item_count' not in self.symbols:
            return {}
        count = self.word('x70_menu_item_count')
        if count > len(self.inventory.items):
            raise RuntimeError('Invalid runtime menu declaration count')
        return {self.word(self.symbols['x70_menu_items']+4*i):
                self.symbols['x70_menu_nodes']+self.inventory.menu['node_size']*i for i in range(count)}


    def _q_values(self):
        from tools.walkthroughs.native_settings import q_values
        result = q_values(self)
        layout = self.inventory.qfn
        if not layout or self.word(layout['session']) != self.catalog.data['observation']['q_display_session']:
            return result
        count = self.word(layout['used'])
        if count > layout['capacity']:
            raise RuntimeError('Invalid Q/Fn binding count')
        for index in range(count):
            if self.board.read_memory(layout['active']+index, 1, 0) != b'\1':
                continue
            binding = self.word(layout['bindings']+4*index)
            owner = self.word(binding+layout['owner'])
            items = self.inventory.qfn_items(owner)
            for address in ([item['address'] for item in items] or [owner]):
                result[address] = self.word(layout['staged']+4*index)
        return result


    def _cover(self, surface, owner, **evidence):
        item = self.inventory.items.get(owner)
        if item and surface in item['surfaces'] and self.input_index is not None:
            self.guide.interaction(surface, item['identity'], input_index=self.input_index,
                                   instructions=self.board.instructions, **evidence)


    def _breakpoint(self, cpu, core, address):
        for callback in tuple(getattr(self,'_observation_probes',{}).get(address,())):
            callback(cpu)
        if self._input_scope and self.input_index is not None:
            if observer := getattr(self, '_native_choices', None):
                observer.hit(cpu, core, address)
            for callback in self._probes.get(address, ()):
                callback(cpu)


    def _opening(self, cpu):
        owner = cpu.reg_read(registers.R0)
        if owner in self.inventory.items:
            self._candidates.add(owner)


    def _callback(self, cpu, item, surface):
        event = cpu.reg_read(registers.R1)
        if cpu.reg_read(registers.R0) == item['address'] and (surface == 'fn' or event in self.catalog.data['observation']['activation_events']):
            self._cover(surface, item['address'], callback=hex(cpu.reg_read(registers.PC)))


    def _compiled_slots(self, name, width=4):
        size = self.inventory.symbol_sizes.get(name, 0)
        if size <= 0 or size % width:
            raise ValueError('Native Fn observation lacks one compiled slot array: '+name)
        return size//width


    def _fn_assignment(self, cpu):
        """Observe the stock controller requesting a physical Fn assignment.

        Choice buttons use this native getter rather than the trigger-only
        button helper. Explicit pickers do not request a native Fn slot.
        """
        if not self._input_scope or not self.inventory.qfn or cpu.reg_read(registers.R1):
            return
        base = self.word(self.symbols['ui_qfn_fn_assignment_node']+
                         self.catalog.menu_layout.fields['setting_id'])
        slot = cpu.reg_read(registers.R0)-base
        buttons = self._compiled_slots('field_offsets',2)
        if buttons>self._compiled_slots('assigned'):
            raise ValueError('Native Fn selectors exceed compiled assignment storage')
        if not 0<=slot<buttons:
            return
        binding = self.word(self.symbols['assigned']+4*slot)
        if binding:
            owner = self.word(binding+self.inventory.qfn['owner'])
            self._fn_candidates.update(item['address'] for item in self.inventory.qfn_items(owner))


    def _cover_fn_popup(self, menu):
        layout = self.inventory.qfn
        observed = self.catalog.data['observation']
        if (not layout or menu['menu_id']!=observed['fn_popup_menu']
                or self.word(layout['session'])!=observed['fn_assignment_session']):
            return
        for owner in self._fn_candidates:
            if self.qfn_setting_id(self.inventory.items[owner])==menu['setting_id']:
                self._cover('fn',owner,menu_pointer=menu['pointer'],setting_id=menu['setting_id'])


    def _fn_trigger(self, cpu):
        """Observe the binding framework's native Fn trigger activation.

        This is a passive CPU probe. Unlocked physical buttons are not Fn
        slots; reads, timer messages and assignment changes earn nothing.
        """
        if not self._input_scope or not self.inventory.qfn:
            return
        controls, buttons = self._compiled_slots('fujimod_bindings'), self._compiled_slots('field_offsets',2)
        if buttons>self._compiled_slots('assigned'):
            raise ValueError('Native Fn selectors exceed compiled assignment storage')
        slot = cpu.reg_read(registers.R0)
        if not controls <= slot < controls + buttons:
            return
        binding = cpu.reg_read(registers.R2)
        if not binding:
            return
        layout = self.inventory.qfn
        owner = self.word(binding + layout['owner'])
        item = self.inventory.items.get(owner)
        if item and item['fn_action'] and not self.word(binding + layout['choices']):
            self._trigger_candidate = (owner, slot - controls, cpu.reg_read(registers.R1))


    def _trigger_phase(self, cpu):
        item = self._trigger_bindings.get(cpu.reg_read(registers.R0))
        if not self._input_scope or not item or cpu.reg_read(registers.R1) != 0:
            return
        candidate = self._trigger_candidate
        if candidate and candidate[0] == item['address'] and candidate[2] == cpu.reg_read(registers.R2):
            self._trigger_candidate = None
            self._cover('fn', item['address'], callback=hex(cpu.reg_read(registers.PC)),
                        native_button=candidate[1], key=candidate[2])


    def _built(self, address):
        """Whether boot built the mod menu declaration at address. item_indices
        holds each declaration's node index plus one; zero means never built.
        A declaration outside the item table must be a stock word hook target.
        It has no item_indices slot; the binding capacity check in arm_menu_evidence proves the boot build."""
        start = self.symbols['__x70_menu_items_start']
        ordinal, rest = divmod(address - start, self.inventory.menu['item_size'])
        if rest or not 0 <= ordinal < self.inventory.symbol_sizes['item_indices'] // 4:
            if any(word['kind'] == 'word' and int(word['new'], 0) == address
                   for word in self.inventory.manifest['words']):
                return True
            raise ValueError(f'Choice declaration is outside the linked item table: {address:#x}')
        return self.word(self.symbols['item_indices'] + 4*ordinal) != 0

    def _qfn_owners(self):
        """Declarations owning a live Q/Fn binding. The binding table is written only
        after registration checks pass, so each owner is a proven registration."""
        layout = self.inventory.qfn
        if not layout:
            return set()
        return {item['address'] for index in range(self.word(layout['used']))
                for item in self.inventory.qfn_items(
                    self.word(self.word(layout['bindings'] + 4*index) + layout['owner']))}

    def wait_for_menu_session_cleanup(self):
        """Let native frame callbacks settle the closing Focalized UI session."""
        heap = getattr(self, '_session_heap', None)
        if heap is not None and heap.awaiting_close:
            from .x70_110.focalized_ui_menu import FOCALIZED_SESSION_CLOSED
            phase = self.symbols.get('Focalized_sessionPhase')
            if phase is not None and self.word(phase) == FOCALIZED_SESSION_CLOSED:
                heap.finish_closed()
            if not heap.awaiting_close:
                return
            self.wait_until(lambda: not heap.awaiting_close, 'Focalized UI heap after close', seconds=15)

    def _session_heap_state(self):
        observer = getattr(self, '_session_allocations', None)
        heap = getattr(self, '_session_heap', None)
        return (heap.snapshot(), observer.pending_snapshot()) if observer and heap else None

    def _attach_session_heap(self, state=None):
        if 'Focalized_sessionGo' not in self.symbols:
            return
        from .session_allocations import SessionAllocations
        from .session_heap import SessionHeap
        self.__dict__.setdefault('_observation_probes', ProbeTable())
        self._session_heap = SessionHeap(self)
        self._session_allocations = SessionAllocations.attach(self)
        self._session_allocations.listener = self._session_heap.observe
        if state is not None:
            self._session_heap.restore(state[0])
            self._session_allocations.restore_pending(state[1])

    def arm_menu_evidence(self):
        guide = self.guide
        state = self.__dict__.pop('_restored_session_heap', None)
        if previous := self.__dict__.pop('_session_allocations', None):
            if state is None:
                state = (self._session_heap.snapshot(), previous.pending_snapshot())
            previous.close()
        self._probes = ProbeTable()
        self._option_candidates = []
        self._option_bindings = {}
        self._binding_apply_contract = None
        self._binding_apply_covered_owners = set()
        self._qfn_option_bindings = {}
        self._trigger_bindings = {}
        self._trigger_candidate = None
        guide.report['option_commits'] = []
        guide.report['option_checks'] = []
        self._screen_input = None
        def probe(name, callback):
            if name in self.symbols:
                self._probes.setdefault(self.symbols[name], []).append(callback)
        probe('x70_menu_internal_prepare_open', self._opening)
        probe('x70_qfn_fn_assignment_read', self._fn_assignment)
        probe('bindings_button_start', self._fn_trigger)
        probe('Focalized_MenuObservation_applied', self._focalized_ui_applied)
        probe('Focalized_menuCommitStockChoice', self._focalized_ui_stock_choice_commit)
        if 'Focalized_qAdjust' in self.symbols:
            probe('ui_apply_setting', self._focalized_ui_q_commit)
        if 'x70_menu_status' in self.symbols:
            value = self.word(self.symbols['x70_menu_status'])
            if value:
                raise ValueError(f'Mod menu library refused items at boot: x70_menu_status={value:#x}')
        for status in ('x70_qfn_actions_status', 'x70_qfn_native_status'):
            if status in self.symbols and self.word(self.symbols[status]):
                raise ValueError(f'Native action enrollment failed at boot: {status}={self.word(self.symbols[status]):#x}')
        unbuilt = []
        qfn_owners = self._qfn_owners()
        binding_apply_rows = [row.get('accepted_apply') for row in self.inventory.binding_choices.values()
                              if row.get('accepted_apply') is not None]
        if len(binding_apply_rows) > 1:
            raise ValueError('Compiled binding apply metadata is ambiguous')
        binding_apply = binding_apply_rows[0] if binding_apply_rows else None
        covered_binding_owners = set()
        if binding_apply is not None:
            callback = binding_apply['callback']
            if not callback:
                raise ValueError('Compiled binding apply metadata is ambiguous')
            owner_item = self.inventory.items.get(binding_apply['function_owner'])
            if owner_item is None:
                raise ValueError('Compiled binding apply function owner is absent')
            controls = {}
            for row in binding_apply['controls']:
                place = control_place(row['function_item'])
                if place in controls:
                    raise ValueError('Compiled binding apply repeats a control')
                if row['row_owner'] not in self.inventory.items or row['choice_owner'] not in self.inventory.items:
                    raise ValueError('Compiled binding apply owner is absent')
                controls[place] = row
                covered_binding_owners.update((row['row_owner'], row['choice_owner']))
            covered_binding_owners.add(binding_apply['function_owner'])
            self._binding_apply_contract = dict(controls=controls, count=owner_item['choice_count'])
            self._binding_apply_covered_owners = covered_binding_owners
            self._probes.setdefault(callback, []).append(self._binding_apply_commit)
        for item in self.inventory.items.values():
            if not item['choice_capacity'] or 'native' in item or 'inline' in item:
                continue
            if not self._built(item['address']):
                # Page children are built only with their page. X30 never opens
                # its bindings page (no position rows), so these declarations
                # have no live binding to compare.
                parent = self.inventory.items.get(item['parent_item'])
                if parent and not self._built(parent['address']):
                    unbuilt.append(item['identity'])
                    continue
                # Parentless Q/Fn declarations build a standalone popup at registration,
                # so item_indices stays zero. The live Q/Fn binding owned by the
                # declaration is the proof; the Q/Fn loop below checks its commit callbacks.
                if not parent and item['address'] in qfn_owners:
                    continue
                raise ValueError('Choice item was not built at boot: '+item['identity'])
            binding = item['binding']
            layout = self.inventory.binding
            runtime = self.word(binding + layout['capacity'])
            if runtime != item['choice_capacity']:
                raise ValueError(f'Runtime choice capacity {runtime} differs from linked inventory '
                                 f'{item["choice_capacity"]}: {item["identity"]} (binding {binding:#x})')
            apply = self.word(binding + layout['apply'])
            if not apply:
                raise ValueError('Choice item lacks a native commit callback: '+item['identity'])
            if item['address'] in covered_binding_owners:
                continue
            self._option_bindings[binding] = item
            if self._choice_commit not in self._probes.setdefault(apply, []):
                self._probes[apply].append(self._choice_commit)
        guide.report['unbuilt_choices'] = sorted(unbuilt)
        if layout := self.inventory.qfn:
            for index in range(self.word(layout['used'])):
                binding = self.word(layout['bindings'] + 4*index)
                owner = self.word(binding + layout['owner'])
                items = self.inventory.qfn_items(owner)
                item = self.inventory.items.get(owner)  # legacy trigger context
                phase = self.word(binding + layout['trigger_phase'])
                if item and phase:
                    setting = self.word(binding + layout['setting'])
                    context = self.word(setting + layout['setting_context'])
                    self._trigger_bindings[context] = item
                    if self._trigger_phase not in self._probes.setdefault(phase, []):
                        self._probes[phase].append(self._trigger_phase)
                if not items or not all(item['choice_capacity'] for item in items):
                    continue
                setting = self.word(binding + layout['setting'])
                context = self.word(setting + layout['setting_context'])
                apply = self.word(setting + layout['setting_apply'])
                if not context or not apply:
                    raise ValueError('Q/Fn choice lacks its committed setting callback: '+items[0]['identity'])
                self._qfn_option_bindings[context] = items
                if self._qfn_choice_commit not in self._probes.setdefault(apply, []):
                    self._probes[apply].append(self._qfn_choice_commit)
        if self.inventory.native_settings and not getattr(self, '_stock_menu_commands', False):
            self._arm_native_choices()
        from tools.walkthroughs.canvas_inline import callback as inline_callback
        inline_callbacks = {}
        for row in self.inventory.inline_choices.values():
            inline_callbacks.setdefault(row['callback'], []).append(row)
        for address, rows in inline_callbacks.items():
            self._probes.setdefault(address, []).append(
                lambda cpu, rows=rows: inline_callback(self, cpu, rows))
        for item in self.inventory.items.values():
            for field, surface in (('activate', 'menu'), ('fn_action', 'fn')):
                if item[field]:
                    self._probes.setdefault(item[field], []).append(
                        lambda cpu, item=item, surface=surface: self._callback(cpu, item, surface))
        self.board.instruction_observer = self._breakpoint
        for core in (0, 1):
            self.board._native.instruction_points(core, sorted(self._probes))
        self._attach_session_heap(state)

    def qfn_setting_id(self, item):
        owner = self.inventory.qfn_owner(item)
        if owner == item['address']:
            return self.setting_id(item)
        declared = self.inventory.qfn_action_bindings[owner]
        binding = declared['binding']
        layout = self.inventory.qfn
        if self.word(binding + layout['owner']) != owner:
            raise ValueError('Declared native action receiver is not registered')
        choices = self.word(binding + layout['choices'])
        if not choices:
            raise ValueError('Declared native action has no choice node')
        return self.word(choices + self.catalog.menu_layout.fields['setting_id'])

    def assignment_key(self, name, *, fn=False):
        layout = self.inventory.qfn
        menu = self.menu()
        is_fn = fn or menu['pointer'] == self.symbols['x70_qfn_native_assignment_node']
        owners = []
        for index in range(self.word(layout['used'])):
            binding = self.word(layout['bindings']+4*index)
            if not self.word(binding+layout['assignments']) & (2 if is_fn else 1):
                continue
            if not is_fn and not self.word(binding+layout['choices']):
                continue
            owners.append(self.word(binding+layout['owner']))
        target = self.inventory.qfn_named_owner(name)
        if target in owners:
            # qfn.c assigns code_count + enrollment index on each surface.
            # Fn presentation may insert a binding beside a stock row, so
            # row positions cannot identify its key. The generated keys are
            # the contiguous suffix above the stock code range, even when
            # their displayed rows move.
            keys = sorted(row['value'] for row in menu['raw_items'])
            generated = keys[-len(owners):]
            if (len(keys) != len(set(keys)) or len(generated) != len(owners)
                    or generated != list(range(generated[0], generated[0]+len(owners)))):
                raise ValueError('Native assignment keys do not match enrollment')
            return generated[owners.index(target)]
        raise ValueError('No native assignment for '+name)


    # The function-button interface of the shared guides. X-Processor Pro bodies implement it
    # over lib/menu/xpp (emulator.viewer.xpp.function_button).

    @property
    def function_assignment_node(self):
        """The Fn value list a held Fn button opens. lib/resources replaces stock's when linked."""
        return (self.symbols.get('x70_qfn_native_assignment_node')
                or self.catalog.stock_symbols()['ui_qfn_fn_assignment_node'])

    def menu_header(self, node):
        """The (menu code, setting) a stock menu node declares."""
        fields = self.catalog.menu_layout.fields
        return self.word(node + fields['menu_id']), self.word(node + fields['setting_id'])

    def function_assigned(self, name):
        """Whether the physical Fn button is assigned to the declared row."""
        binding = self.word(self.symbols['assigned'] + 4 * self.function_button_selector)
        return bool(binding) and (self.word(binding + self.inventory.qfn['owner'])
                                  == self.inventory.qfn_named_owner(name))

    def function_picker(self, name):
        """The view the Fn button opens; lib/resources presents every assigned row in one."""
        del name
        return self.symbols['x70_qfn_fn_view']

    def function_shows(self, name):
        """The open picker edits the declared row's setting."""
        return (self.menu()['setting_id']
                == self.qfn_setting_id(self.inventory.items[self.symbols[name]]))

    def q_assignment(self, tile):
        if not 0 <= tile < self.catalog.grid['rows'] * self.catalog.grid['columns']:
            raise ValueError('Q tile is outside the catalog grid')
        binding = self.word(self.symbols['q_assigned']+4*tile)
        if not binding:
            return None
        owner = self.word(binding+self.inventory.qfn['owner'])
        items = self.inventory.qfn_items(owner)
        if len(items) == 1:
            return items[0]['name']
        return self.inventory.qfn_action_bindings[owner]['name']


    def q_preview(self, name):
        return self._q_values()[self.symbols[name]]
