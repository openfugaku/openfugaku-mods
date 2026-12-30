"""Observe X70 mod allocator calls during one emulator session.

The observer records CPU arguments and return values. It does not instrument or
replace allocator implementations, and it never writes guest memory.

The graphics allocator's hook also replaces stock call sites. Its fallback call
to stock runs in mod code, so ownership comes from the hook's caller: buffers
that stock's own resource helpers request are not mod allocations.
"""

from fujimod.emulator import registers


ALLOCATORS = {
    'FM_GLContext_graphicsAllocate': 'graphics_owner',
    'x70_malloc': 'allocate',
    'x70_calloc': 'allocate_zeroed',
    'x70_free': 'free',
    'x70_spare_memory_reserve': 'reserve',
    'x70_spare_memory_reserve_cached': 'reserve_cached',
    'x70_spare_memory_release': 'release',
    'Focalized_sessionOpenMenu': 'candidate',
    'Focalized_sessionRequestStockEntry': 'candidate',
    'Focalized_sessionGo': 'transition',
    'Focalized_sessionKeepsWarm': 'warm_policy',
    'Focalized_sessionMounted': 'warm_mounted',
    'Focalized_overlayShown': 'overlay_shown',
    'Focalized_shootingLayerShown': 'shooting_layer',
    'FM_FocalHost_stockFrame': 'stock_frame',
    'FM_FocalHost_framePresented': 'warm_frame',
    'note_frame_complete': 'footer_frame',
}

OWNER_CONTEXTS = {'x70_screen_cache_present'}


def _condition(condition, cpsr):
    n, z, c, v = ((cpsr >> bit) & 1 for bit in (31, 30, 29, 28))
    return (z == 1, z == 0, c == 1, c == 0, n == 1, n == 0,
            v == 1, v == 0, c == 1 and z == 0, c == 0 or z == 1,
            n == v, n != v, z == 0 and n == v, z == 1 or n != v,
            True)[condition]


class SessionAllocations:
    """Passive allocator call recorder attached to a camera's breakpoint map.

    Call :meth:`attach` after the camera has armed its normal breakpoint
    observer. The returned ``probes`` can be passed to
    ``camera.pause_menu_probes(retain=observer.probes)`` when allocator events
    must continue to be recorded through a probe-suspension scope.
    """

    def __init__(self, camera):
        self.camera = camera
        self.events = []
        self.listener = None
        self._entries = {}
        self._call_sites = {}
        self._entry_callbacks = {}
        self._returns = {}
        self._pending = []
        self._added_probe_keys = set()
        self._active = False
        self._code_ranges = None

    @property
    def probes(self):
        """Sorted instruction points needed to observe these calls."""
        return tuple(sorted(self._entries.keys() | self._returns.keys()))

    @classmethod
    def attach(cls, camera):
        observer = cls(camera)
        observer.arm()
        return observer

    def arm(self):
        if self._active:
            raise RuntimeError('Allocator observer is already armed')
        camera = self.camera
        if getattr(camera.board, 'instruction_observer', None) != camera._breakpoint:
            raise RuntimeError('Allocator observation requires the camera breakpoint observer')
        if not hasattr(camera, '_probes') or not hasattr(camera, '_observation_probes'):
            raise TypeError('Camera does not expose compiled observation probes')

        inventory = getattr(camera, 'inventory', None)
        if inventory is not None:
            self._code_ranges = [(int(region['address'], 0) + section['offset'],
                                  int(region['address'], 0) + section['offset'] + section['size'])
                                 for region in inventory.manifest['regions']
                                 for section in region.get('sections', ())
                                 if section['name'].startswith('.text') and section['size']]
            if not self._code_ranges:
                raise ValueError('Mod allocator observation requires executable mod ranges')

        for name, operation in ALLOCATORS.items():
            address = camera.symbols.get(name)
            if address is None:
                continue
            address = int(address)
            self._entries[address] = (name, operation)
            if address not in camera._probes:
                camera._probes[address] = []
                self._added_probe_keys.add(address)
            callback = lambda cpu, entry_pc=address: self._entry(cpu, entry_pc)
            self._entry_callbacks[address] = callback
            camera._observation_probes.setdefault(address, []).append(callback)

        for name in OWNER_CONTEXTS:
            address = camera.symbols.get(name)
            if address is None:
                continue
            address = int(address)
            self._entries[address] = (name, 'owner_context')
            if address not in camera._probes:
                camera._probes[address] = []
                self._added_probe_keys.add(address)
            callback = lambda cpu, entry_pc=address: self._entry(cpu, entry_pc)
            self._entry_callbacks[address] = callback
            camera._observation_probes.setdefault(address, []).append(callback)

        from .mod_allocator_calls import allocator_calls
        stock = {name: camera.symbols.get(name) for name in
                 ('graphics_allocate_locked', 'graphics_release_heap_address',
                  'malloc', 'calloc', 'realloc', 'free')}
        sites = allocator_calls(camera.inventory.build / 'mods.elf', stock,
                                exclude=('x70_malloc', 'x70_calloc', 'x70_free', 'release_memory')) if any(stock.values()) else {}
        operations = {'graphics_allocate_locked': 'graphics_allocate',
                      'graphics_release_heap_address': 'graphics_free',
                      'malloc': 'direct_allocate', 'calloc': 'direct_zeroed',
                      'realloc': 'direct_reallocate', 'free': 'direct_free'}
        for address, (name, tail, condition) in sites.items():
            operation = operations[name]
            self._entries[address] = (name, operation)
            self._call_sites[address] = (tail, condition)
            if address not in camera._probes:
                camera._probes[address] = []
                self._added_probe_keys.add(address)
            callback = lambda cpu, entry_pc=address: self._entry(cpu, entry_pc)
            self._entry_callbacks[address] = callback
            camera._observation_probes.setdefault(address, []).append(callback)

        if not self._entries:
            raise ValueError('Camera build exposes no X70 allocator symbols')
        self._active = True
        self._refresh_points()
        return self

    def close(self):
        if not self._active:
            return
        camera = self.camera
        for address in self._entries:
            callbacks = camera._observation_probes.get(address, [])
            callback = self._entry_callbacks[address]
            if callback in callbacks:
                callbacks.remove(callback)
            if not callbacks:
                camera._observation_probes.pop(address, None)
        for address, callback in self._returns.items():
            callbacks = camera._observation_probes.get(address, [])
            if callback in callbacks:
                callbacks.remove(callback)
            if not callbacks:
                camera._observation_probes.pop(address, None)
        for address in self._added_probe_keys:
            if not camera._probes.get(address) and not camera._observation_probes.get(address):
                camera._probes.pop(address, None)
        self._returns.clear()
        self._pending.clear()
        self._active = False
        self._refresh_points()

    def _refresh_points(self):
        camera = self.camera
        paused = getattr(camera, '_paused_probe_points', None)
        points = sorted(camera._probes) if paused is None else sorted(paused)
        for core in (0, 1):
            camera.board.native.instruction_points(core, points)

    def _emit(self, event):
        if self.listener is None:
            self.events.append(event)
        else:
            self.listener(event)

    def _entry(self, cpu, entry):
        # Entries keep the probed address: a Thumb function's is odd.
        name, operation = self._entries[entry]
        call_site = self._call_sites.get(entry)
        pc = int(entry) & ~1
        if call_site is not None and not _condition(call_site[1], int(cpu.reg_read(registers.CPSR))):
            return
        lr = (pc + 4 if call_site is not None and not call_site[0]
              else int(cpu.reg_read(registers.LR)) & ~1)
        args = [int(cpu.reg_read(register)) for register in
                (registers.R0, registers.R1, registers.R2, registers.R3)]
        core = self._core(cpu)
        if operation == 'graphics_owner':
            # The graphics allocator's hook replaces stock call sites too. The
            # wrapper's fallback call to stock sits in mod code, so the entry's
            # caller, not the fallback's return address, decides whether this
            # is a mod allocation. Stock's own image buffers are not ours.
            mod_caller = self._code_ranges is None or any(
                start <= lr < end for start, end in self._code_ranges)
            self._pending.append(dict(name=name, operation=operation, pc=pc,
                                      return_pc=lr, core=core, args=args,
                                      delegated=False, graphics_owner=True,
                                      mod_caller=mod_caller))
            self._watch_return(lr)
            return
        if self._code_ranges is not None and not any(start <= lr < end for start, end in self._code_ranges):
            # The entry is also reachable from stock callers. They are not
            # mod allocations, so leave them unobserved. The graphics wrapper
            # above is the exception: its caller decides ownership for the
            # stock fallback inside it.
            return
        # x70_calloc delegates storage to x70_malloc. Keep the malloc frame for
        # stack matching, but report the returned allocation only at calloc.
        delegated = (name == 'x70_malloc' and any(
            row['core'] == core and row['name'] == 'x70_calloc'
            for row in reversed(self._pending)))
        graphics = next((row for row in reversed(self._pending)
                         if row['core'] == core and row.get('graphics_owner')), None)
        owned = graphics['mod_caller'] if graphics is not None else True
        frame = dict(name=name, operation=operation, pc=pc, return_pc=lr,
                     core=core, args=args, delegated=delegated, owned=owned)
        if operation == 'owner_context':
            frame['owner'] = args[0]
            frame['context'] = True
        elif name == 'x70_malloc':
            owner = next((row['owner'] for row in reversed(self._pending)
                          if row['core'] == core and row.get('context')
                          and row['name'] == 'x70_screen_cache_present'), None)
            if owner is not None:
                frame['owner'] = owner
        self._pending.append(frame)
        if not delegated and operation != 'owner_context' and frame.get('owned', True):
            event = dict(kind='enter', allocator=name, operation=operation,
                         pc=pc, return_pc=lr, args=args, core=core,
                         tick=getattr(self.camera.board, 'virtual_ticks', None))
            if 'owner' in frame:
                event['owner'] = frame['owner']
            self._emit(event)
        self._watch_return(lr)

    def _watch_return(self, lr):
        if lr in self._returns:
            return
        callback = lambda returned_cpu, return_pc=lr: self._return(returned_cpu, return_pc)
        self._returns[lr] = callback
        if lr not in self.camera._probes:
            self.camera._probes[lr] = []
            self._added_probe_keys.add(lr)
        self.camera._observation_probes.setdefault(lr, []).append(callback)
        if (paused := getattr(self.camera, '_paused_probe_points', None)) is not None:
            self.camera._paused_probe_points = tuple(sorted(set(paused) | {lr}))
        self._refresh_points()

    def pending_snapshot(self):
        return [dict(frame) for frame in self._pending]

    def restore_pending(self, frames):
        if self._pending:
            raise RuntimeError('Cannot replace active allocator observations')
        self._pending = [dict(frame) for frame in frames]
        for frame in self._pending:
            self._watch_return(frame['return_pc'])

    def _return(self, cpu, return_pc):
        core = self._core(cpu)
        index = next((i for i in range(len(self._pending) - 1, -1, -1)
                      if self._pending[i]['core'] == core
                      and self._pending[i]['return_pc'] == return_pc), None)
        if index is None:
            return
        frame = self._pending.pop(index)
        if (not frame['delegated'] and not frame.get('context')
                and not frame.get('graphics_owner') and frame.get('owned', True)):
            event = dict(kind='return', allocator=frame['name'],
                         operation=frame['operation'], pc=frame['pc'],
                         return_pc=return_pc, core=core, args=frame['args'],
                         result=int(cpu.reg_read(registers.R0)),
                         tick=getattr(self.camera.board, 'virtual_ticks', None))
            if 'owner' in frame:
                event['owner'] = frame['owner']
            self._emit(event)
        if not any(row['return_pc'] == return_pc for row in self._pending):
            callback = self._returns.pop(return_pc)
            callbacks = self.camera._observation_probes.get(return_pc, [])
            if callback in callbacks:
                callbacks.remove(callback)
            if not callbacks:
                self.camera._observation_probes.pop(return_pc, None)
            if (return_pc in self._added_probe_keys and not self.camera._probes.get(return_pc)
                    and not self.camera._observation_probes.get(return_pc)):
                self.camera._probes.pop(return_pc, None)
                self._added_probe_keys.remove(return_pc)
            if (return_pc not in self.camera._probes and
                    (paused := getattr(self.camera, '_paused_probe_points', None)) is not None):
                self.camera._paused_probe_points = tuple(point for point in paused
                                                         if point != return_pc)
            self._refresh_points()

    def _core(self, cpu):
        for core, candidate in enumerate(self.camera.board.cpus):
            if cpu is candidate:
                return core
        raise RuntimeError('Breakpoint CPU is not one of the board CPU objects')
