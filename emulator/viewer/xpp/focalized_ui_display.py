"""Focalized UI's page ownership on X-Processor Pro bodies, read from guest RAM.

The XPP root (decomp/mods/focalized-ui/xpp/root.c) opens one page over stock's menu and
draws it through the XPP GL layer. It owns the display while the page is open
(``xpp_focal_open``) and not hidden for a stock screen (``xpp_focal_hidden``). Addresses come from the build's symbol table."""
import ctypes


class RootProbe(ctypes.Structure):
    """The leading fields of struct FM_XppFocalProbe (xpp/root.c), through ``hidden``."""
    _fields_ = [(name, ctypes.c_uint32) for name in (
        'registered opens closes active error focused '
        'key_events last_key last_phase last_mode '
        'last_press_serial last_press_key last_press_phase '
        'last_release_serial last_release_key last_release_phase '
        'control_events last_control_serial last_control_key last_control_phase '
        'last_control_consumed '
        'last_control_press_serial last_control_press_key '
        'last_control_press_phase last_control_press_consumed '
        'last_control_release_serial last_control_release_key '
        'last_control_release_phase last_control_release_consumed '
        'closed_consumed sound_returns step_open root_steps '
        'language_id key_results last_consumed '
        'quick_menu_consumed capture_passes playback_passes '
        'stock_opened stock_closed_first stock_screens hidden').split()]


class RuntimeStatus(ctypes.Structure):
    """struct FM_FocalHostStatus (lib/focal-host/include/fm_focal_host_frame.h): the host's change counters."""
    _fields_ = [(name, ctypes.c_uint32) for name in 'laid_out requested presented last_input'.split()]


class XppFocalizedUIDisplay:
    SYMBOLS = ('FM_XppFocal_probe', 'xpp_focal_open', 'xpp_focal_hidden', 'FM_FocalHostStatus')

    def __init__(self, symbols):
        missing = [name for name in self.SYMBOLS if name not in symbols]
        if missing:
            raise ValueError('Focalized UI build lacks XPP display symbols: ' + ', '.join(missing))
        self.symbols = {name: int(symbols[name]) for name in self.SYMBOLS}

    @classmethod
    def from_symbols(cls, symbols):
        """The reader for a build that links the XPP root, else None."""
        return cls(symbols) if 'FM_XppFocal_probe' in symbols else None

    def _read(self, board, name, kind):
        return kind.from_buffer_copy(bytes(board.read_memory(self.symbols[name], ctypes.sizeof(kind))))

    def _word(self, board, name):
        return int.from_bytes(bytes(board.read_memory(self.symbols[name], 4)), 'little')

    def probe(self, board):
        return self._read(board, 'FM_XppFocal_probe', RootProbe)

    def status(self, board):
        """Laid out, requested and presented counters and the last input's change."""
        return self._read(board, 'FM_FocalHostStatus', RuntimeStatus)

    def owns_display(self, board):
        """The page is open and not hidden for a stock screen."""
        return self._word(board, 'xpp_focal_open') != 0 and self._word(board, 'xpp_focal_hidden') == 0
