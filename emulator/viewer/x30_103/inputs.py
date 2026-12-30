"""X30 1.03 body buttons through the stock ADC key scanner.

Each button is the located scanner record on its ADC channel (event numbers
from the facts' debug_keys, tools.bringup.locators.control_inputs). Pressed
levels are band midpoints of the configuration words the running firmware
compares against (facts cfgdata_location; firmware/x30/control-calibration.json
basis). Released is the channel's boot level, checked outside every band on
that channel, and each pressed level is checked outside every other band.
Only the external ADC sample changes; no guest memory writes.
"""
from __future__ import annotations

TICKS_PER_SECOND = 12_000_000
HOLD_TICKS = TICKS_PER_SECOND // 5          # 200 ms pressed
RELEASE_TICKS = TICKS_PER_SECOND // 2       # 500 ms released before sampling
# Viewer key -> stock scanner key name (debug_keys). FUNCTION is located too, but its
# default REC action reaches unmodeled MMIO 0xfff5102e (PC 0x1d75c00) and stops the strict board.
ALIASES = {'menu': 'EXE_M', 'ok': 'EXE_M', 'back': 'DISP_B', 'up': 'UP', 'down': 'DOWN',
           'left': 'LEFT', 'right': 'RIGHT', 'q': 'K_Q'}


def _power_inputs(board):
    from tools.emulator.prepare.board_inputs import PowerInputs
    matches = [device for device in board.devices if isinstance(device, PowerInputs)]
    if len(matches) != 1:
        raise ValueError('X30 buttons require exactly one PowerInputs client')
    return matches[0]


def _band(board, document, name, wires):
    """Pressed ADC interval from the stock configuration words, read now."""
    if len(wires) != 1 or wires[0].get('kind') != 'adc' or wires[0].get('conditions_unresolved'):
        raise ValueError(f'{name} requires one checked ADC input')
    wire = wires[0]
    interval = wire['interval']
    bounds = [interval['lower'], interval['upper']]
    if interval['kind'] == 'configuration_u16':
        location = document['facts']['cfgdata_location']['value']
        base = location['address']
        if location['kind'] == 'pointer':
            base = int.from_bytes(bytes(board.read_memory(base, 4, 0)), 'little')
        elif location['kind'] != 'direct':
            raise ValueError('Unknown calibration location')
        bounds = [int.from_bytes(bytes(board.read_memory(base + offset, 2, 0)), 'little') for offset in bounds]
    elif interval['kind'] != 'literal':
        raise ValueError('Unknown ADC interval kind')
    low, high = bounds
    if not 0 <= low <= high <= 1023:
        raise ValueError(f'{name} has an invalid 10-bit ADC interval: {bounds}')
    return dict(channel=wire['channel'], bounds=bounds, sample=(low + high) // 2)


class Buttons:
    def __init__(self, board):
        from tools.bringup.locators.corpus import Corpus
        from tools.bringup.locators.control_inputs import locate
        from .state import FIRMWARE_ID, selected
        _, document, _ = selected()
        self.board = board
        events = {row['name']: row['event'] for row in document['facts']['debug_keys']['value']}
        inputs = locate(Corpus(FIRMWARE_ID), document['facts']['debug_keys']['value']).by_event
        self.power = _power_inputs(board)
        names = sorted(set(ALIASES.values()))
        self.bands = {name: _band(board, document, name, inputs.get(events[name], [])) for name in names}
        channels = {band['channel'] for band in self.bands.values()}
        # Every located input sharing these channels constrains pressed and released levels.
        peers = [(event, wires[0]) for event, wires in inputs.items()
                 if any(wire.get('channel') in channels and wire.get('kind') == 'adc' for wire in wires)]
        if any(len(inputs[event]) != 1 or wire.get('via_callback') is not None or 'interval' not in wire
               for event, wire in peers):
            raise ValueError('Button channels share an input without a checked interval')
        rivals = {event: _band(board, document, str(event), [wire]) for event, wire in peers}
        self.released = {channel: self.power.adc_samples[channel] for channel in channels}
        for name, band in self.bands.items():
            for event, rival in rivals.items():
                if rival['channel'] != band['channel']:
                    continue
                if rival['bounds'][0] <= self.released[band['channel']] <= rival['bounds'][1]:
                    raise ValueError(f'ADC channel {band["channel"]} boot level asserts input {event}')
                if event != events[name] and rival['bounds'][0] <= band['sample'] <= rival['bounds'][1]:
                    raise ValueError(f'{name} pressed level also asserts input {event}')
        self.pressed = None
        self.history = []

    def _set(self, channel, value, source):
        samples = list(self.power.adc_samples)
        samples[channel] = value
        self.power.set_adc_samples(samples, source=source)

    def press(self, name):
        from tools.bringup.emulator_target import advance_ticks
        if name not in self.bands:
            raise ValueError('Unsupported X30 button: ' + name)
        band = self.bands[name]
        self.pressed = name
        try:
            self._set(band['channel'], band['sample'], f'viewer press {name}')
            advance_ticks(self.board, HOLD_TICKS)
        finally:
            self._set(band['channel'], self.released[band['channel']], f'viewer release {name}')
            self.pressed = None
        advance_ticks(self.board, RELEASE_TICKS)
        self.history = (self.history + [dict(key=name, sample=band['sample'], channel=band['channel'],
                                             instructions=self.board.instructions)])[-8:]

    def navigation(self, ready):
        return dict(keys=sorted(self.bands), aliases=dict(ALIASES), ready=ready, can_input=ready,
                    can_save_checkpoint=self.pressed is None, render_supported=False,
                    adc_samples=list(self.power.adc_samples), pressed=self.pressed,
                    inputs_released=self.pressed is None, recent_presses=list(self.history))
