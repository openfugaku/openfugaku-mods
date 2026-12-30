"""Bounded serial-audio control registers used by X70 startup.

The subsystem identification is software-derived: the same banks appear as
DMA FIFO endpoints in the stock AUDIO code. This implements only the control
read/modify/write sequence observed at 0x983008, not an audio data path.
"""
from ..hardware import UnsupportedDevice


class SerialAudioControlRegisters:
    BASES = (0xfffa0000, 0xfffa1000)
    CONTROL_MASK = 0x01030000

    def __init__(self, board):
        self.board = board
        # Reset control zero is a fixture, not a camera register capture.
        self.controls = [0, 0]
        self.writes = [0, 0]

    @classmethod
    def contains(cls, address, size):
        return size > 0 and any(base <= address and address+size <= base+0x1000
                                for base in cls.BASES)

    def mmio_ranges(self):
        """Declared superset of the start addresses contains() accepts."""
        return tuple((base, base+0x1000) for base in self.BASES)

    @classmethod
    def _bank(cls, address, size):
        if size != 4 or address & 3:
            raise UnsupportedDevice(f'Serial-audio control requires aligned words: {address:#x}/{size}')
        for bank, base in enumerate(cls.BASES):
            if address == base+4:
                return bank
        raise UnsupportedDevice(f'Unmodeled serial-audio register {address:#x}')

    def read(self, cpu_id, address, size):
        from .. import audio_transfer_control
        handled,value=audio_transfer_control.access(self,'read',cpu_id,address,size)
        if handled:return value
        return self.controls[self._bank(address, size)]

    def write(self, cpu_id, address, size, value):
        from .. import audio_transfer_control
        handled,_=audio_transfer_control.access(self,'write',cpu_id,address,size,value)
        if handled:return
        bank = self._bank(address, size)
        if not 0 <= value <= 0xffffffff or value & ~self.CONTROL_MASK:
            raise UnsupportedDevice(f'Unmodeled serial-audio control bits {address:#x}={value:#x}')
        if value & 0x30000 == 0x30000:
            raise UnsupportedDevice('Unobserved serial-audio mode field 3')
        self.controls[bank] = value
        self.writes[bank] += 1
        self.board.record('Serial-audio control write', cpu=cpu_id, bank=bank,
                          address=hex(address), value=hex(value),
                          provenance='Stock control RMW retained; no FIFO, DMA or IRQ completion modeled')

    def snapshot(self):
        return {'device': type(self).__name__,
                'banks': [{'base': hex(base), 'control': hex(control), 'writes': writes}
                          for base, control, writes in zip(self.BASES, self.controls, self.writes)],
                'transfer_control': getattr(self, 'transfer', None),
                'limits': ['Initial control zero is an explicit simulation fixture.',
                           'Audio identification follows AUDIO task references and FIFO DMA endpoints; exact hardware naming is unverified.',
                           'Only +4 control bits16..17 and24 are retained; enable bit0 and other fields fail.',
                           'No audio samples, serial timing, FIFO, DMA or IRQ completion is generated.']}
