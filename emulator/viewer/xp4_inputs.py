"""Resolved X-Processor Pro physical inputs: GPIO pads and endless command dials.

The X-T30 2.01 catalog declares the two input groups its ADC ladder does not
carry. Both are parsed and checked here so the walkthrough adapter never treats
an unchecked catalog value as an electrical fact:

* ``inputs.gpio`` is the scanner's direct pad table. A pad is ``port<<16|pin``
  into the XP4 GPIO block (``0xfff41000``, bank stride 64, data register
  ``+0x14``); ``active_level`` and ``idle`` are the asserted and released
  levels, and ``debug_key`` is the catalog binding name the pad answers.
* ``inputs.dials`` describes the endless command dials. They are
  countdown-timer quadrature, not ADC and not GPIO: each dial is one timer
  channel pair. ``countdown_dials`` is the declaration the XP4 board model
  consumes when the walkthrough constructs it.

A body whose catalog control IDs already give each bound key its GPIO contact
declares ``inputs.gpio`` as ``{"kind": "catalog_control_ids"}`` instead of a
pad table; ``catalog_pads`` resolves the pads from the catalog
(``tools.bringup.gpio_remote``) and the idle words from the board's declared
GPIO levels, so no contact is copied into the walkthrough catalog.

``inputs.switches`` describes positional switches the scanner reads as a
group of GPIO pads (``GpioSwitches``): each position is a set of held levels.

Only declared pads, switches and dials are legal inputs; anything else refuses.
"""
from collections.abc import Mapping

CATALOG_KIND = 'catalog_control_ids'

BANKS = 16
BANK_STRIDE = 64
DATA_REGISTER = 0x14
BASE = 0xfff41000


def _plain(value):
    if isinstance(value, Mapping):
        return {str(key): _plain(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [_plain(item) for item in value]
    return value


def _int(value, what, *, low=0, high=None):
    if type(value) is not int or value < low or (high is not None and value > high):
        raise ValueError(f'Input {what} requires an integer'
                         + (f' in {low}..{high}' if high is not None else f' >= {low}'))
    return value


def catalog_pads(firmware_id, keys, levels):
    """An ``xp4_gpio`` declaration for the debug keys `keys` from the firmware's catalog control IDs.

    Each key's contact is its scanner row's GPIO pad (`gpio_remote.key_contacts`, which refuses a key
    without exactly one); a released key reads the opposite of its pressed level. `levels` are the
    sixteen GPIO port words the board declares at reset."""
    from tools.bringup.gpio_remote import key_contacts
    contacts = key_contacts(firmware_id, sorted(set(keys)))
    pins = [dict(port=port, pin=pin, active_level=active, idle=int(not active), debug_key=key)
            for key, (port, pin, active) in sorted(contacts.items())]
    if len(levels) != BANKS:
        raise ValueError('Catalog GPIO keys require sixteen declared port words')
    held = [pin['debug_key'] for pin in pins if (levels[pin['port']] >> pin['pin']) & 1 != pin['idle']]
    if held:
        raise ValueError(f'The declared GPIO levels hold {", ".join(held)} at reset')
    return dict(kind='xp4_gpio', base=hex(BASE), bank_stride=BANK_STRIDE, data_register=hex(DATA_REGISTER),
                banks=BANKS, pins=pins, levels=list(levels))


def _pad(value, what):
    if (not isinstance(value, Mapping) or type(value.get('port')) is not int
            or type(value.get('pin')) is not int
            or not 0 <= value['port'] < BANKS or not 0 <= value['pin'] < 16):
        raise ValueError(f'GPIO input {what} requires a port 0..15 and a pin 0..15')
    return value['port'], value['pin']


class GpioPads:
    """A parsed and checked ``inputs.gpio`` declaration."""

    def __init__(self, declaration):
        if not isinstance(declaration, Mapping) or not declaration:
            raise ValueError('GPIO input requires a declaration')
        declaration = self.declaration = _plain(declaration)
        if declaration.get('kind') != 'xp4_gpio':
            raise ValueError('GPIO input requires the xp4_gpio kind')
        base = declaration.get('base')
        if not isinstance(base, str) or int(base, 0) != BASE:
            raise ValueError(f'GPIO input requires base 0x{BASE:x}')
        if declaration.get('bank_stride') != BANK_STRIDE or declaration.get('banks') != BANKS \
                or int(declaration.get('data_register', '0x0'), 0) != DATA_REGISTER:
            raise ValueError('GPIO input requires the XP4 bank stride, bank count and data register')
        pins = declaration.get('pins')
        if not isinstance(pins, list) or not pins:
            raise ValueError('GPIO input requires pads')
        levels = declaration.get('levels')
        if (not isinstance(levels, list) or len(levels) != BANKS
                or any(type(word) is not int or not 0 <= word <= 0xffff for word in levels)):
            raise ValueError('GPIO input requires sixteen 16-bit idle words')
        self.pins, self.by_key = {}, {}
        for index, pin in enumerate(pins):
            port, number = _pad(pin, f'pad {index}')
            if (port, number) in self.pins:
                raise ValueError(f'GPIO input repeats pad {port}.{number}')
            if type(pin.get('active_level')) is not bool:
                raise ValueError(f'GPIO input pad {port}.{number} requires active_level')
            if pin.get('idle') not in (0, 1) or type(pin['idle']) is not int:
                raise ValueError(f'GPIO input pad {port}.{number} requires idle 0 or 1')
            if pin['idle'] == int(pin['active_level']):
                raise ValueError(f'GPIO input pad {port}.{number} idle equals its active level')
            key = pin.get('debug_key')
            if key is not None and (not isinstance(key, str) or not key):
                raise ValueError(f'GPIO input pad {port}.{number} has an invalid binding key')
            if key is not None:
                if key in self.by_key:
                    raise ValueError(f'GPIO input repeats binding key {key}')
                self.by_key[key] = pin
            self.pins[(port, number)] = pin
        self.levels = {pad: (levels[pad[0]] >> pad[1]) & 1 for pad in self.pins}
        self.interrupts = declaration.get('interrupts') or {}
        if not isinstance(self.interrupts, Mapping):
            raise ValueError('GPIO input interrupts must be an object')

    def idle(self):
        """The declared idle level of every pad, as (port, pin, high) triples."""
        return [(port, number, bool(pin['idle'])) for (port, number), pin in self.pins.items()]

    def press(self, key):
        """The pad a catalog binding holds, or None when the binding is not a GPIO key."""
        pin = self.by_key.get(key)
        if pin is None:
            return None
        return dict(key=key, port=pin['port'], pin=pin['pin'],
                    active=bool(pin['active_level']), idle=bool(pin['idle']),
                    connection_id=pin.get('connection_id'), row=pin.get('row'),
                    event=pin.get('event'), control=pin.get('control'))


class GpioSwitches:
    """A parsed and checked ``inputs.switches`` declaration: positional switches read as a group of GPIO pads.

    Each switch names its pads (``port``, ``pin``) and, per catalog debug key, the pad levels that hold the
    switch at that key's position. A switch is never pressed and released: a position's levels stay held."""

    def __init__(self, declaration):
        if not isinstance(declaration, Mapping) or not declaration:
            raise ValueError('Switch input requires a declaration')
        self.declaration = _plain(declaration)
        self.switches = {}
        used = set()
        for control, row in self.declaration.items():
            if not isinstance(row, Mapping) or not isinstance(row.get('pads'), list) or not row['pads']:
                raise ValueError(f'Switch {control} requires pads')
            pads = [_pad(pad, f'{control} pad {index}') for index, pad in enumerate(row['pads'])]
            if len(set(pads)) != len(pads) or used & set(pads):
                raise ValueError(f'Switch {control} repeats a pad')
            used |= set(pads)
            levels = row.get('levels')
            if not isinstance(levels, Mapping) or not levels:
                raise ValueError(f'Switch {control} requires position levels')
            for key, held in levels.items():
                if (not isinstance(held, list) or len(held) != len(pads)
                        or any(type(level) is not bool for level in held)):
                    raise ValueError(f'Switch {control} position {key} requires one boolean level per pad')
            if len({tuple(held) for held in levels.values()}) != len(levels):
                raise ValueError(f'Switch {control} repeats position levels')
            self.switches[control] = (pads, {key: tuple(held) for key, held in levels.items()})

    def contacts(self, control, key):
        """The (port, pin, high) levels that hold `control` at debug key `key`; KeyError for an undeclared one."""
        pads, levels = self.switches[control]
        return [(port, pin, high) for (port, pin), high in zip(pads, levels[key])]

    def keys(self, control):
        """The debug keys `control` declares levels for."""
        return set(self.switches[control][1])

    def key_at(self, control, words):
        """The debug key whose levels the sixteen GPIO port words `words` hold for `control`, or None."""
        pads, levels = self.switches[control]
        held = tuple(bool((words[port] >> pin) & 1) for port, pin in pads)
        return next((key for key, wanted in levels.items() if wanted == held), None)


class CommandDials:
    """A parsed and checked ``inputs.dials`` declaration for endless dials."""

    def __init__(self, declaration):
        if not isinstance(declaration, Mapping) or not declaration:
            raise ValueError('Dial input requires a declaration')
        declaration = self.declaration = _plain(declaration)
        command = declaration.get('command_dials')
        if not isinstance(command, Mapping):
            raise ValueError('Dial input requires command_dials')
        if command.get('mechanism') != 'countdown_timer_quadrature':
            raise ValueError('Command dials require the countdown timer quadrature mechanism')
        rows = command.get('dials')
        if not isinstance(rows, list) or not rows:
            raise ValueError('Command dials require dial rows')
        self.dials = {}
        channels = set()
        for row in rows:
            if not isinstance(row, Mapping) or not isinstance(row.get('control'), str) or not row['control']:
                raise ValueError('Command dial requires a named control')
            if row['control'] in self.dials:
                raise ValueError('Command dial repeats control ' + row['control'])
            channel = _int(row.get('channel'), f'{row["control"]} channel', high=15)
            if channel in channels:
                raise ValueError('Command dial repeats channel ' + str(channel))
            channels.add(channel)
            _int(row.get('phase_ticks', 0), f'{row["control"]} phase_ticks', low=1)
            _int(row.get('rest_phase', 0), f'{row["control"]} rest_phase', high=3)
            for field in ('increase_key', 'decrease_key'):
                if field in row:
                    _int(row[field], f'{row["control"]} {field}', high=0xffff)
            self.dials[row['control']] = row
        countdown = declaration.get('countdown_dials')
        if countdown is not None:
            self._check_countdown(countdown)

    def _check_countdown(self, countdown):
        if not isinstance(countdown, Mapping) or not isinstance(countdown.get('dials'), list):
            raise ValueError('countdown_dials requires dial rows')
        declared = {row['control']: row for row in countdown['dials'] if isinstance(row, Mapping)}
        if set(declared) != set(self.dials):
            raise ValueError('countdown_dials must name exactly the command dials')
        for control, row in declared.items():
            if row.get('channel') != self.dials[control]['channel']:
                raise ValueError('countdown_dials channel differs from the command dial: ' + control)
            if row.get('phase_ticks') != self.dials[control].get('phase_ticks'):
                raise ValueError('countdown_dials phase_ticks differs from the command dial: ' + control)
            if row.get('rest_phase') != self.dials[control].get('rest_phase', 0):
                raise ValueError('countdown_dials rest_phase differs from the command dial: ' + control)

    def dial(self, control):
        row = self.dials.get(control)
        if row is None:
            raise KeyError(control)
        return row

    def countdown_declaration(self):
        """The declaration the XP4 board model consumes at construction."""
        countdown = self.declaration.get('countdown_dials')
        if countdown is None:
            return None
        return dict(basis=countdown.get('basis', ''),
                    dials=[dict(control=row['control'], channel=row['channel'],
                                phase_ticks=row['phase_ticks'], rest_phase=row.get('rest_phase', 0))
                           for row in countdown['dials']])
