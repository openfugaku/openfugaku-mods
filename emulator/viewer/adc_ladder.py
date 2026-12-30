"""ADC button ladders declared by a walkthrough catalog's ``inputs.adc``.

Two declarations exist, both 12-bit (0..4095) and both driven only through the
external ADC sample:

* the flat form is one channel::

    {"channel": 3, "rest": 4088, "levels": {"up": 0},
     "hold_instructions": 100000000, "basis": "..."}

* the channel form (X-T3 5.11, X-T30 2.01) is one object per channel, listing
  every scanner band the body resolves, plus the 12-entry sample baseline::

    {"channels": {"5": {"kind": "buttons", "rest": 4095,
                        "levels": {"EXE_M": 232}, "bands": {"EXE_M": [0, 465]}}},
     "samples": [0, 2418, ...], "neutral_window": [3524, 4095],
     "hold_instructions": 100000000, "basis": "..."}

A channel may also list ``alternates`` (a second pressed level of a callback
row that asserts on either rung) and ``unclaimed`` spare bands.

A ``dial`` channel is a positional control: each level is one detent, no rest,
and ``idle`` is the baseline sample, the detent the board's reset inputs hold.
A position input moves the channel to a detent's level and leaves it there.

A press sets every channel whose ``levels`` names the bound key, so a key
declared on two channels (the X-T30 focus-stick press is a ch9 and ch5
conjunction) moves both at once, and releases each channel back to its
baseline sample. Band values are inclusive.

Construction validates the declaration: bands ascend inside 0..4095, every
level lies in its own band and outside every other claimed band on the same
channel, and the baseline releases every band except bands that only assert
through a conjunction whose other terms are released.
"""
from __future__ import annotations
from collections.abc import Mapping

LIMIT = 4095


def _plain(value):
    """A mutable copy of a thawed catalog value (mappings and sequences frozen)."""
    if isinstance(value, Mapping):
        return {str(key): _plain(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [_plain(item) for item in value]
    return value


def _sample(value, what):
    if type(value) is not int or not 0 <= value <= LIMIT:
        raise ValueError(f'ADC ladder {what} requires a 12-bit sample')
    return value


def _channel(value, what='channel'):
    if type(value) is not int:
        if not isinstance(value, str) or not value.isdigit():
            raise ValueError(f'ADC ladder {what} requires a channel number')
        value = int(value)
    if not 0 <= value < 12:
        raise ValueError(f'ADC ladder {what} requires a channel 0..11')
    return value


def _bands(value, what):
    if not isinstance(value, dict):
        raise ValueError(f'ADC ladder {what} requires bands')
    bands = {}
    for key, interval in value.items():
        if not isinstance(key, str) or not key or not isinstance(interval, (list, tuple)) or len(interval) != 2:
            raise ValueError(f'ADC ladder {what} band {key!r} requires [lower, upper]')
        low, high = (_sample(bound, f'{what} band {key!r}') for bound in interval)
        if low > high:
            raise ValueError(f'ADC ladder {what} band {key!r} is not ascending')
        bands[key] = [low, high]
    return bands


def _levels(value, what):
    if value is None:
        return {}
    if not isinstance(value, dict):
        raise ValueError(f'ADC ladder {what} requires levels')
    return {str(key): _sample(level, f'{what} {key!r}') for key, level in value.items()}


class AdcLadder:
    """A parsed and checked ``inputs.adc`` declaration."""

    def __init__(self, declaration):
        if not isinstance(declaration, Mapping) or not declaration:
            raise ValueError('ADC ladder requires a declaration')
        declaration = self.declaration = _plain(declaration)
        hold = declaration.get('hold_instructions')
        if type(hold) is not int or hold <= 0:
            raise ValueError('ADC ladder requires positive hold_instructions')
        self.hold_instructions = hold
        if 'channels' in declaration:
            self.flat = False
            self.samples = self._samples(declaration)
            self.channels = {_channel(number): self._channel(number, channel)
                             for number, channel in declaration['channels'].items()}
            self.neutral_window = self._window(declaration)
            self._check_channels()
        else:
            self.flat = True
            channel = _channel(declaration.get('channel'))
            rest = _sample(declaration.get('rest'), 'rest')
            levels = declaration.get('levels')
            if not isinstance(levels, dict) or not levels:
                raise ValueError('ADC ladder requires levels')
            levels = {str(key): _sample(level, f'level {key!r}') for key, level in levels.items()}
            self.samples = {channel: rest}
            self.channels = {channel: dict(kind='buttons', rest=rest, idle=None,
                                           levels=levels, bands={}, alternates={}, unclaimed={})}
            self.neutral_window = None
            self._check_flat()

    # Declaration parsing

    def _samples(self, declaration):
        values = declaration.get('samples')
        if not isinstance(values, list) or len(values) != 12:
            raise ValueError('ADC ladder channels require the 12-channel sample baseline')
        return {index: _sample(value, f'sample {index}') for index, value in enumerate(values)}

    def _window(self, declaration):
        window = declaration.get('neutral_window')
        if window is None:
            return None
        if not isinstance(window, (list, tuple)) or len(window) != 2:
            raise ValueError('ADC ladder neutral_window requires [lower, upper]')
        low, high = (_sample(bound, 'neutral_window') for bound in window)
        if low > high:
            raise ValueError('ADC ladder neutral_window is not ascending')
        return [low, high]

    def _channel(self, number, channel):
        if not isinstance(channel, dict):
            raise ValueError(f'ADC ladder channel {number} requires an object')
        levels = channel.get('levels')
        if not isinstance(levels, dict) or not levels:
            raise ValueError(f'ADC ladder channel {number} requires levels')
        rest = channel.get('rest')
        idle = channel.get('idle')
        return dict(
            kind=str(channel.get('kind') or 'buttons'),
            rest=None if rest is None else _sample(rest, f'channel {number} rest'),
            idle=None if idle is None else _sample(idle, f'channel {number} idle'),
            levels={str(key): _sample(level, f'channel {number} level {key!r}')
                    for key, level in levels.items()},
            bands=_bands(channel.get('bands') or {}, f'channel {number}'),
            alternates=_levels(channel.get('alternates'), f'channel {number} alternate'),
            unclaimed=_bands(channel.get('unclaimed') or {}, f'channel {number} unclaimed'))

    # Checks

    def _check_flat(self):
        ((channel, state),) = self.channels.items()
        if state['rest'] is None:
            raise ValueError('ADC ladder requires a rest sample')
        for key, level in state['levels'].items():
            if level >= state['rest']:
                raise ValueError(f'ADC ladder level {key!r} is not below rest')

    def _check_channels(self):
        for number, state in self.channels.items():
            sample = self.samples[number]
            if state['kind'] == 'dial' and (state['rest'] is not None or state['idle'] is None):
                raise ValueError(f'ADC dial channel {number} requires an idle sample and no rest')
            if state['rest'] is not None and state['rest'] != sample:
                raise ValueError(f'ADC channel {number} rest differs from its sample baseline')
            if state['idle'] is not None and state['idle'] != sample:
                raise ValueError(f'ADC channel {number} idle differs from its sample baseline')
            if state['rest'] is not None and self.neutral_window is not None:
                low, high = self.neutral_window
                if not low <= sample <= high:
                    raise ValueError(f'ADC channel {number} baseline is outside the neutral window')
            for key, level in state['levels'].items():
                own = state['bands'].get(key)
                if own is None:
                    raise ValueError(f'ADC channel {number} level {key!r} has no band')
                if not own[0] <= level <= own[1]:
                    raise ValueError(f'ADC channel {number} level {key!r} is outside its band')
                for name, band in state['bands'].items():
                    if name != key and band[0] <= level <= band[1]:
                        raise ValueError(f'ADC channel {number} level {key!r} also asserts {name!r}')
            for key, level in state['alternates'].items():
                if key not in state['levels']:
                    raise ValueError(f'ADC channel {number} alternate {key!r} has no primary level')
                for name, band in state['bands'].items():
                    if band[0] <= level <= band[1]:
                        raise ValueError(f'ADC channel {number} alternate {key!r} asserts {name!r}')
        self._check_baseline()

    def _check_baseline(self):
        conjunctions = self.conjunctions()
        for number, state in self.channels.items():
            sample = self.samples[number]
            for key, band in state['bands'].items():
                if not band[0] <= sample <= band[1]:
                    continue
                if state['levels'].get(key) == sample:
                    continue    # a dial rests on a detent, so its baseline is that rung
                if key in conjunctions and self._conjunction_released(key, number):
                    continue
                raise ValueError(f'ADC channel {number} baseline asserts {key!r}')

    def conjunctions(self):
        """Keys a press must move on more than one channel (row 63's stick press)."""
        owners = {}
        for number, state in self.channels.items():
            for key in state['levels']:
                owners.setdefault(key, []).append(number)
        return {key: sorted(channels) for key, channels in owners.items() if len(channels) > 1}

    def _conjunction_released(self, key, pressed):
        owners = [number for number, state in self.channels.items() if key in state['levels']]
        for number in owners:
            if number == pressed:
                continue
            state, sample = self.channels[number], self.samples[number]
            band = state['bands'].get(key)
            if band is not None and band[0] <= sample <= band[1]:
                return False
        return True

    # Consumers

    def baseline(self):
        """The channel sample each released input rests at."""
        return dict(self.samples)

    def keys(self):
        """Every level name the declaration lists (bound keys in the channel form)."""
        return {key for state in self.channels.values() for key in state['levels']}

    def detent(self, key):
        """(channel, sample) of the dial detent named `key`, or raise KeyError."""
        found = [(number, state['levels'][key]) for number, state in self.channels.items()
                 if state['kind'] == 'dial' and key in state['levels']]
        if len(found) != 1:
            raise KeyError(key)
        return found[0]

    def detent_at(self, channel, sample):
        """The detent of dial `channel` whose band holds `sample`, or None (an unclaimed band)."""
        state = self.channels.get(channel)
        if state is None or state['kind'] != 'dial':
            raise KeyError(channel)
        held = [key for key, (low, high) in state['bands'].items() if low <= sample <= high]
        return held[0] if held else None

    def presses(self, control, bindings):
        """Channels and samples a control's press sets, or raise KeyError."""
        if self.flat:
            ((channel, state),) = self.channels.items()
            return {channel: state['levels'][control]}
        key = bindings[control]
        presses = {number: state['levels'][key]
                   for number, state in self.channels.items() if key in state['levels']}
        if not presses:
            raise KeyError(control)
        return presses
