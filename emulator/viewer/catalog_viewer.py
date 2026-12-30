"""Passive scanout diagnostics selected by a checked menu capability catalog."""
from copy import deepcopy


class CatalogViewer:
    def __init__(self, catalog):
        self.document = catalog.facts
        self.plan = catalog.data['boot']['probe_plan']

    def compact_board_state(self, board):
        from tools.bringup.strict_rec import ready, state
        value = state(board, self.document, self.plan)
        return dict(instructions=board.instructions, virtual_ticks=board.virtual_ticks,
            failure=deepcopy(board.failure), quiescent=board.quiescent,
            ui=dict(mode=value['ui_mode'], pending=value['pending_mode'],
                busy=int(value['readiness']['pending']), cursor=value['cursor'],
                menu_active=value['menu_active']),
            rec_initialization_idle=ready(value, self.plan))
