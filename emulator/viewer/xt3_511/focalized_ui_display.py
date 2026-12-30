"""Focalized UI's page ownership and health on the X-T3, read from guest RAM.

The X-T3 has no overlay host or GL compositor: the root registers one runtime app directly
(decomp/mods/focalized-ui/xt3_root.c), so ownership is the root's `active` flag. Addresses come from the
build's symbol table."""
from typing import NamedTuple

import ctypes


class RootProbe(ctypes.Structure):
    """struct Focalized_Xt3RootProbe (xt3_root.c)."""
    _fields_ = [(name, ctypes.c_uint32) for name in
                ('registered opens closes active error key_events last_key last_phase steps '
                 'gl_state show_tries open_result shown').split()]


class RuntimeStatus(ctypes.Structure):
    """struct FM_FocalHostStatus (lib/focal-host/include/fm_focal_host_frame.h): the host's change counters."""
    _fields_ = [(name, ctypes.c_uint32) for name in 'laid_out requested presented last_input'.split()]


class Health(NamedTuple):
    """What a menu walk asserts after every step."""
    active: bool
    error: int
    unfit_on_screen: int
    blank_layer_overflows: int


class Xt3FocalizedUIDisplay:
    SYMBOLS = ('Focalized_xt3RootProbe', 'FM_FocalHostStatus', 'Focal_unfitLabelsLastBuild',
               'FM_FocalRenderer_blankLayerOverflows')

    def __init__(self, symbols):
        missing = [name for name in self.SYMBOLS if name not in symbols]
        if missing:
            raise ValueError('Focalized UI build lacks X-T3 display symbols: ' + ', '.join(missing))
        self.symbols = {name: int(symbols[name]) for name in self.SYMBOLS}

    @classmethod
    def from_symbols(cls, symbols):
        """The reader for a build that links the X-T3 root, else None."""
        return cls(symbols) if 'Focalized_xt3RootProbe' in symbols else None

    def _read(self, board, name, kind):
        return kind.from_buffer_copy(bytes(board.read_memory(self.symbols[name], ctypes.sizeof(kind))))

    def _word(self, board, name):
        return int.from_bytes(board.read_memory(self.symbols[name], 4), 'little')

    def probe(self, board):
        return self._read(board, 'Focalized_xt3RootProbe', RootProbe)

    def status(self, board):
        """Laid out, requested and presented counters and the last input's change."""
        return self._read(board, 'FM_FocalHostStatus', RuntimeStatus)

    def owns_display(self, board):
        """The root page (menu or Q) is open and drawing."""
        return self.probe(board).active == 1

    def health(self, board):
        probe = self.probe(board)
        return Health(probe.active == 1, probe.error, self._word(board, 'Focal_unfitLabelsLastBuild'),
                      self._word(board, 'FM_FocalRenderer_blankLayerOverflows'))
