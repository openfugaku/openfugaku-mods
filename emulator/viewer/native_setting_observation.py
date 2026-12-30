"""Passive scalar setting returns from naturally executed native functions."""
from fujimod.emulator import registers
from .probe_table import ProbeTable

ARITY = {'ui_setting_current_value': 1, 'x70_settings_availability_stock': 2}
ARG_REGISTERS = (registers.R0, registers.R1)


class NativeSettingObservation:
    def __init__(self, camera, queries):
        self.camera, self.board = camera, camera.board
        self.queries = {name: frozenset(tuple(args) for args in values)
                        for name, values in queries.items()}
        if not self.queries or set(self.queries) - ARITY.keys():
            raise ValueError('Only declared native scalar setting functions may be observed')
        for name, values in self.queries.items():
            if not values or any(len(args) != ARITY[name] or any(
                    type(value) is not int or not 0 <= value <= 0xffffffff for value in args)
                    for args in values):
                raise ValueError('Invalid exact scalar query arguments')
            if not camera.symbols.get(name):
                raise ValueError('Missing checked scalar function: ' + name)
        self.events, self.pending = [], []
        self._callbacks, self._added = {}, set()
        self._sequence, self._active = 0, False

    @classmethod
    def attach(cls, camera, queries):
        observer = cls(camera, queries)
        if camera.board.instruction_observer != camera._breakpoint:
            raise RuntimeError('Requires the active camera observation dispatcher')
        camera.__dict__.setdefault("_observation_probes", ProbeTable())
        observer._active = True
        try:
            for name in observer.queries:
                pc = int(camera.symbols[name]) & ~1
                observer._add(pc, lambda cpu, name=name: observer._entry(cpu, name))
        except BaseException:
            observer.close()
            raise
        return observer

    def _check(self):
        if not self._active or self.camera.board is not self.board:
            raise RuntimeError('Scalar observer is closed or belongs to a previous board')

    def _core(self, cpu):
        for core, candidate in enumerate(self.board.cpus):
            if candidate is cpu:
                return core
        raise RuntimeError('Scalar observation CPU does not belong to board')

    def _refresh(self):
        paused = getattr(self.camera, '_paused_probe_points', None)
        points = sorted(self.camera._probes if paused is None else paused)
        for core in (0, 1):
            self.board.native.instruction_points(core, points)

    def _add(self, pc, callback):
        if pc not in self.camera._probes:
            self.camera._probes[pc] = []
            self._added.add(pc)
        self.camera._observation_probes.setdefault(pc, []).append(callback)
        self._callbacks.setdefault(pc, []).append(callback)
        if (paused := getattr(self.camera, '_paused_probe_points', None)) is not None:
            self.camera._paused_probe_points = tuple(sorted(set(paused) | {pc}))
        self._refresh()

    def _entry(self, cpu, name):
        self._check()
        args = tuple(int(cpu.reg_read(r)) for r in ARG_REGISTERS[:ARITY[name]])
        if args not in self.queries[name]:
            return
        lr = int(cpu.reg_read(registers.LR)) & ~1
        if not lr:
            raise RuntimeError('Native scalar call has no return address')
        self._sequence += 1
        self.pending.append(dict(function=name, args=args, lr=lr,
            sp=int(cpu.reg_read(registers.SP)), core=self._core(cpu), entered=self._sequence))
        # One return dispatcher per address, including addresses also used as entries.
        if not any(getattr(callback, '_scalar_return', False)
                   for callback in self._callbacks.get(lr, ())):
            def returned(current_cpu, pc=lr):
                self._return(current_cpu, pc)
            returned._scalar_return = True
            self._add(lr, returned)

    def _return(self, cpu, pc):
        self._check()
        core, sp = self._core(cpu), int(cpu.reg_read(registers.SP))
        match = next((i for i in range(len(self.pending)-1, -1, -1)
            if (self.pending[i]['lr'], self.pending[i]['sp'], self.pending[i]['core'])
            == (pc, sp, core)), None)
        if match is None:
            return
        frame = self.pending.pop(match)
        self._sequence += 1
        self.events.append(dict(frame, returned=self._sequence,
            result=int(cpu.reg_read(registers.R0)), instructions=self.board.instructions))

    def mark(self):
        self._check()
        return (self.board, self._sequence)

    def value(self, name, args, *, after):
        self._check()
        if after[0] is not self.board or type(after[1]) is not int:
            raise RuntimeError('Scalar freshness mark belongs to another board')
        if name not in self.queries or tuple(args) not in self.queries[name]:
            raise ValueError('Scalar query was not enrolled')
        matches = [event for event in self.events if event['function'] == name
                   and event['args'] == tuple(args) and event['entered'] > after[1]]
        if not matches:
            raise RuntimeError('Missing fresh completed native scalar return: ' + name + repr(tuple(args)))
        latest = matches[-1]
        if any(frame['function'] == name and frame['args'] == tuple(args)
               and frame['entered'] > latest['entered'] for frame in self.pending):
            raise RuntimeError('Latest native scalar call is still pending')
        return latest['result']

    def close(self):
        if not self._active:
            return
        for pc, callbacks in self._callbacks.items():
            existing = self.camera._observation_probes.get(pc, [])
            for callback in callbacks:
                if callback in existing:
                    existing.remove(callback)
            if not existing:
                self.camera._observation_probes.pop(pc, None)
            if pc in self._added and not self.camera._probes.get(pc) and not existing:
                self.camera._probes.pop(pc, None)
                if (paused := getattr(self.camera, '_paused_probe_points', None)) is not None:
                    self.camera._paused_probe_points = tuple(p for p in paused if p != pc)
        self._active = False
        self._refresh()
