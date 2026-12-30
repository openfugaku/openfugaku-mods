"""X-A3 2.22 stock menu session."""
from __future__ import annotations
from emulator.viewer.scanout_session import WarmScanoutSession
from .inputs import MenuInputs, KEY_NAMES, ALIASES


class Xa3MenuSession(WarmScanoutSession):
    def __init__(self, board, output=None, *, options=None, frame_format='rgb', **kwargs):
        from emulator.viewer_support import for_firmware
        super().__init__(board, output, viewer=for_firmware('xa3-222'), options=options, frame_format=frame_format)
        self.inputs = MenuInputs(board)

    def sample(self, pixels=True, *, diagnostics=True):
        state = super().sample(pixels, diagnostics=diagnostics)
        ready = state['failure'] is None and self.execution_error is None
        from .inputs import current_menu
        cur_menu = current_menu(self.board)
        cur_menu['cursor'] = int.from_bytes(self.board.read_memory(0xc120ef4c, 4), 'little')
        state['navigation'] = {
            'ready': ready,
            'can_input': ready,
            'supported': True,
            'keys': list(KEY_NAMES),
            'aliases': dict(ALIASES),
            'can_save_checkpoint': True,
            'current_menu': cur_menu,
        }
        state['display']['frame_count'] = getattr(self.board, 'frame_sequence', 0)
        state['firmware'] = {
            'filename': 'FWUP0011.DAT',
            'model': 'X-A3',
            'version': '2.22',
            'modified': False,
            'can_replace': False,
        }
        return state

    def press(self, key, **kwargs):
        self.inputs.press(key)
        return self.sample(pixels=True)

    def key(self, options):
        if not isinstance(options, dict) or 'key' not in options:
            raise ValueError('Key requests require a key name')
        return self.press(options['key'])
