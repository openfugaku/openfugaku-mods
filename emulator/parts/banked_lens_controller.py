"""Bank/register/10-bit lens transport with finite physical axis clocks.

Register1/2 form a 20-bit quantity in 1/32 encoder units; registerF bit9
strobes motion and bit6 selects negative travel. The focus home vane is at
relative position8. These are explicit unmeasured mechanical/clock inputs.
No firmware RAM, caller, command-history signature or uploaded code is read.
"""
from emulator.hardware import UnsupportedDevice
from emulator.pulse_devices import PulseOutputs
from .lens_controllers import FiniteLensAxes


class BankedLensController(FiniteLensAxes):
    def __init__(self, board, **parameters):
        super().__init__(board, **parameters)
        self.monitor_edges = 0

    def transmit(self, core, word):
        if core != self.irq_cpu or type(word) is not int or not 0 <= word < 65536:
            raise UnsupportedDevice('Banked lens transport requires a completed CPU0 sixteen-bit word')
        self.tick(self.board)
        self._retain(core, word)
        address, data = word & 0xfc00, word & 0x3ff
        bank = word >> 14
        self.registers[address] = data
        if address == 0xd800 and data & 1:
            if 'focus' in self.pending:
                self._stop('focus')
                # A physical stop settles and drives the axis completion line.
                self._begin('focus', 0, 1, 14)
            return
        if bank not in (0, 1) or address & 0x3fff != 0x3c00 or not data & 0x200:
            return
        axis = 'focus' if bank == 0 else 'iris'
        if axis in self.pending:
            raise UnsupportedDevice('Banked lens axis strobed before its previous motion/stop completed')
        quantity = self.registers.get((bank << 14) + 0x400, 0) | self.registers.get((bank << 14) + 0x800, 0) << 10
        if quantity % 32:
            raise UnsupportedDevice('Banked lens quantity is not an integral encoder step')
        self._begin(axis, quantity // 32, -1 if data & 0x40 else 1, 14 if bank == 0 else 12)

    def tick(self, board):
        before = self.position['focus']
        changed = super().tick(board)
        edges = abs(self.position['focus'] - before)
        if edges:
            previous = self.monitor_edges
            self.monitor_edges = previous + edges
            count = self.monitor_edges // 4 - previous // 4
            if count and self.pulses.enabled & 1:
                self.pulses.add_counter_edges(0, count, source=PulseOutputs.COUNTER_LENS_PROFILE)
        return changed

    def snapshot(self):
        return dict(super().snapshot(), monitor_edges=self.monitor_edges)
