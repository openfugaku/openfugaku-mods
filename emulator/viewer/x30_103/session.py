"""X30 1.03 warm REC viewer session with ADC button input."""
from __future__ import annotations

import copy

from emulator.viewer.scanout_session import WarmScanoutSession


def compact_board_state(board):
    from .state import ui_state
    return {'instructions': board.instructions, 'virtual_ticks': board.virtual_ticks,
            'entry': board.entry, 'failure': copy.deepcopy(board.failure), 'quiescent': board.quiescent,
            'ui': ui_state(board), 'rec_initialization_idle': None,
            'devices': [board.scanout_state()], 'events': copy.deepcopy(board.event_log[-12:])}


class X30MenuSession(WarmScanoutSession):
    """Owner thread serializes key/run/restore calls (single-threaded HTTPServer)."""
    def __init__(self, board, output=None, *, options=None):
        from emulator.viewer_support import for_firmware
        from .inputs import Buttons
        super().__init__(board, output, viewer=for_firmware('x30-103'), options=options)
        self.buttons = Buttons(board)
        self.modified = any(event.get('name') == 'Verified mod image at loader handoff'
                            for event in board.event_log)

    def sample(self, pixels=True, *, diagnostics=True):
        from .state import selected
        state = super().sample(pixels, diagnostics=diagnostics)
        if self.checkpoint is None and state['ui']['rec_ready'] and self.execution_error is None:
            # Restore target for strict stops: the first idle REC boundary.
            self.save_checkpoint()
            state['resume_checkpoint'] = {'present': True, 'metadata': self.checkpoint_metadata}
        entry = selected()[0]
        ui = state['ui']
        ready = state['failure'] is None and self.execution_error is None and not ui['busy']
        state['navigation'] = self.buttons.navigation(ready)
        state['firmware'] = dict(filename=entry['source']['filename'], model='X30',
                                 version='1.03', modified=self.modified, sha256=entry['source']['sha256'],
                                 can_replace=False)
        state['firmware_sha256'] = entry['source']['sha256']
        return state

    def key(self, options):
        if not isinstance(options, dict) or set(options) - {'key', 'render'} or not isinstance(options.get('key'), str):
            raise ValueError('Key requests take {"key": name}')
        from .inputs import ALIASES
        name = ALIASES.get(options['key'], options['key'])
        if self.execution_error is not None:
            raise ValueError('Restore the saved checkpoint or start a new process after the strict stop')
        try:
            self.buttons.press(name)
        except RuntimeError as error:
            from emulator.hardware import exception_details
            self.execution_error = exception_details(error, self.board)
        return self.sample()

    def checkpoint_current(self, options):
        if options:
            raise ValueError('Checkpoint takes no options')
        self.save_checkpoint()
        return self.sample()
