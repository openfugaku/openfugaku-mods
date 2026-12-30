"""Passive witnesses for completed stock UILIB page construction.

overlay_receive_event returns at 0x19d77d0, after dispatch and callbacks.
Periodic redraws can keep UILIB runnable instead of parked on its queue.
A matching return plus drained rendering is distinct from an early token
acknowledgment. Object-bank reset retires the preceding construction.
"""
from .render import FIELDS

RETURN, RESET = 0x19d77d0, 0x1b38324
WORDS = {RETURN: bytes.fromhex('1888bde8'), RESET: bytes.fromhex('70082de9')}
CONTEXT = ('sender_token', 'consumer_token', 'packet_token', 'sender_command',
           'copied_command', 'menu_pointer', 'cursor', 'subcursor', 'current_page', 'ui_mode')
SCENE_CONTEXT = tuple(name for name in CONTEXT if name not in ('packet_token', 'copied_command'))
TOKENLESS_COMMANDS = (0x3000, 0x8000)
RENDER_WORK = ('batch_busy', 'batch_callback', 'commands_dirty', 'display_pending',
               'render_transition_active')


def queues_drained(probe):
    return (not probe['ui_pending'] and not probe['ui_busy']
            and all(probe['tasks'][task]['status'] == 0x12 for task in ('main_ui', 'keytimer')))


class OverlayConstruction:
    def __init__(self, board):
        self.board, self.returned = board, None

    def arm(self, probes):
        for address, expected in WORDS.items():
            if bytes(self.board.read_memory(address, 4, 0)) != expected:
                raise ValueError(f'Overlay observation instruction differs at {address:#x}')
            for alias in (0, 0x40000000):
                probes.setdefault(address + alias, [])

    def hit(self, address):
        address &= 0x3fffffff
        if address == RESET:
            self.returned = None
        elif address == RETURN:
            ranges = [FIELDS[name] for name in CONTEXT]
            values = self.board.read_memory_many(ranges, cpu_id=0)
            if len(values) != len(ranges) or any(len(value) != size for value, (_, size) in zip(values, ranges)):
                raise ValueError('Truncated overlay construction observation')
            returned = dict(zip(CONTEXT, (int.from_bytes(value, 'little') for value in values)))
            # Posted callbacks and animation notifications reuse the scene.
            # Their return must neither invent nor erase its construction
            # witness. A new object-bank construction still retires it.
            if returned['packet_token'] == 0 and returned['copied_command'] in TOKENLESS_COMMANDS:
                return
            if (returned['sender_token'] != 0
                    and returned['sender_token'] == returned['consumer_token'] == returned['packet_token']
                    and returned['sender_command'] == returned['copied_command']):
                self.returned = returned | dict(instructions=self.board.instructions,
                    virtual_ticks=self.board.virtual_ticks)

    def ready(self, probe):
        returned = self.returned
        return bool(returned is not None and queues_drained(probe)
            and probe['sender_token'] != 0
            and probe['sender_token'] == probe['consumer_token']
            and (probe['packet_token'] == probe['sender_token']
                 and probe['sender_command'] == probe['copied_command']
                 or probe['packet_token'] == 0 and probe['copied_command'] in TOKENLESS_COMMANDS)
            and all(probe[name] == returned[name] for name in SCENE_CONTEXT)
            and not any(probe[name] for name in RENDER_WORK))

    def receipt(self):
        return None if self.returned is None else {
            name: self.returned[name] for name in (*CONTEXT, 'instructions', 'virtual_ticks')}
