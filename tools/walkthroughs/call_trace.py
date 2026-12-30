"""Record which stock functions call given routines, per labeled screen state.

Pairing a body's callers to the X70's by code shape fails where the bodies
build the same screen differently. The callers can be paired by behavior
instead: drive both bodies through the same labeled states (REC display
levels, Q, menus) and record, in each state, which function called each
traced routine. A caller is resolved to its containing function through the
body's exported corpus (main unit and overlays); a body without one reports
the address of the call.

    with CallTrace(camera, {'grid_landscape': 0x1aa4f78}) as trace:
        trace.label('rec standard')
        camera.press('back')
        ...
    trace.report()  # {label: {routine: {caller_entry: count}}}

Observation only: the probes record registers and never change execution.
"""
import bisect
from collections import Counter, defaultdict

from tools import firmware_registry as registry
from emulator.viewer.probe_table import ProbeTable


class FunctionIndex:
    """Containing function of an address, from a body's exported corpus if it has one."""

    def __init__(self, firmware):
        entry = registry.load(firmware)
        tables = []
        if 'corpus' in entry['paths']:
            root = registry.path(entry, 'corpus')
            tables = [root / 'functions.tsv', *sorted((root / 'overlays').glob('*/functions.tsv'))]
        spans = []
        for table in tables:
            if not table.is_file():
                continue
            rows = table.read_text().splitlines()
            header = rows[0].split('\t')
            for line in rows[1:]:
                row = dict(zip(header, line.split('\t')))
                entry = int(row['entry'], 16)
                for item in row['body_ranges'].split(','):
                    low, high = (int(value, 16) for value in item.split('-'))
                    spans.append((low, high, entry, row['name']))
        spans.sort()
        self.spans = spans
        self.starts = [span[0] for span in spans]

    def containing(self, address):
        index = bisect.bisect_right(self.starts, address) - 1
        if index >= 0:
            low, high, entry, name = self.spans[index]
            if low <= address <= high:
                return entry, name
        return None, None


class CallTrace:
    def __init__(self, camera, routines):
        self.camera = camera
        self.routines = {int(address) & ~1: name for name, address in routines.items()}
        self.index = FunctionIndex(camera.catalog.entry['id'])
        self.current = 'start'
        self.calls = defaultdict(lambda: defaultdict(Counter))
        self.names = {}
        self._callbacks = []

    def label(self, name):
        self.current = name

    def _hit(self, cpu, routine):
        from fujimod.emulator import registers
        site = (int(cpu.reg_read(registers.LR)) & ~1) - 4
        entry, name = self.index.containing(site)
        key = entry if entry is not None else site
        self.names[key] = name or f'site_{site:08x}'
        self.calls[self.current][self.routines[routine]][key] += 1

    def __enter__(self):
        camera = self.camera
        if not hasattr(camera, '_observation_probes'):
            camera._observation_probes = ProbeTable()
        for address in self.routines:
            callback = lambda cpu, address=address: self._hit(cpu, address)
            camera._probes.setdefault(address, [])
            camera._observation_probes.setdefault(address, []).append(callback)
            self._callbacks.append((address, callback))
        if camera.board.instruction_observer is None:
            camera.board.instruction_observer = camera._breakpoint
        self._refresh()
        return self

    def __exit__(self, *exc):
        camera = self.camera
        for address, callback in self._callbacks:
            callbacks = camera._observation_probes.get(address, [])
            if callback in callbacks:
                callbacks.remove(callback)
            if not callbacks:
                camera._observation_probes.pop(address, None)
                if not camera._probes.get(address):
                    camera._probes.pop(address, None)
        self._refresh()
        return False

    def _refresh(self):
        for core in (0, 1):
            self.camera.board.native.instruction_points(core, sorted(self.camera._probes))

    def report(self):
        """{label: {routine: [{caller, name, calls}]}} with callers sorted by address."""
        return {label: {routine: [dict(caller=f'0x{key:08x}', name=self.names[key], calls=count)
                                  for key, count in sorted(callers.items())]
                        for routine, callers in routines.items()}
                for label, routines in self.calls.items()}
