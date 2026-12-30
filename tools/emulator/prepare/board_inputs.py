"""Declared EXR II board inputs and stopped-runtime input clients.

These objects prepare checked constructor data and expose explicit host inputs.
They own no MMIO registers, shifters, timers, IRQ policy or checkpoint state.
"""
import json
from dataclasses import dataclass
from .serial_contracts import panel_parameters

ABSENT_HOT_SHOE_FLASH_PROFILE = 'absent-hot-shoe-flash-fixed-low-miso'


@dataclass(frozen=True)
class PanelWords:
    endpoint: int
    framing: tuple
    received: int
    words: tuple


def additional_panel_routes(panels):
    """Validate further write-only panels: (transport, ((port, pin, level), ...))."""
    routes = []
    for panel in panels or ():
        transport, selection = tuple(panel['transport']), tuple(tuple(row) for row in panel['selection'])
        if (len(transport) != 2 or any(type(v) is not int or not 0 <= v <= 0xffffffff for v in transport)
                or transport[0] & 1):
            raise ValueError('Panel transport requires control/configuration words without a busy bit')
        if (not selection or any(len(row) != 3 or any(type(v) is not int for v in row)
                                 or not 0 <= row[0] < 18 or not 0 <= row[1] < 16 or row[2] not in (0, 1)
                                 for row in selection)
                or len({row[:2] for row in selection}) != len(selection)):
            raise ValueError('Panel selection requires distinct GPIO pins with explicit levels')
        routes.append((transport, selection))
    return tuple(routes)


class PowerInputs:
    clock_seconds_2000 = None
    clock_started_tick = 0
    # endpoint, configuration, select/other GPIO levels, read permitted.
    # None for the other level admits unknown/inactive but never asserted low.
    _spi_routes = ((0, 0x30004, (12, 3, 0, 11, 3, None), False),
                   (9, 6, (12, 3, 0, 11, 3, None), True))
    _panel_contract = ((0xe0, 6), (11, 3, 0, 12, 3, 1), (16, 15, 7), 1)
    _mcu_registers = (9, 0x60, 0x50)
    _spi_status_registers = ()
    _transfer_ticks = 4
    _spi0_contract = ((0xc0, 0x30, 0), (11, 2, 0), (11, 2, 0), 10)

    def __init__(self, board, *, boot_reply=0, packet=None, adc_samples=None, usb_connected=False,
                 profile_name='zero inputs / valid protocol framing', spi0_input_profile=None,
                 spi_endpoints=None, mcu_registers=None, spi_status_registers=None,
                 panel_contract=None, transfer_ticks=None, spi0_contract=None,
                 clock_seconds_2000=None, fixed_spi_inputs=(), additional_panels=()):
        from .serial_contracts import validate_fixed_inputs
        self._fixed_spi_inputs = validate_fixed_inputs(fixed_spi_inputs)
        self._additional_panels = additional_panel_routes(additional_panels)
        if spi_endpoints is not None:
            if (type(spi_endpoints) is not tuple or not spi_endpoints
                    or any(type(row) is not tuple or len(row) != 5 for row in spi_endpoints)):
                raise ValueError('SPI endpoints require immutable route/register records')
            for endpoint, configuration, selection, readable, values in spi_endpoints:
                if (type(endpoint) is not int or not 0 <= endpoint <= 255
                        or type(configuration) is not int or not 0 <= configuration <= 0xffffffff
                        or type(selection) is not tuple or len(selection) != 6
                        or any(type(selection[n]) is not int or not 0 <= selection[n] < 18 for n in (0, 3))
                        or any(type(selection[n]) is not int or not 0 <= selection[n] < 16 for n in (1, 4))
                        or type(selection[2]) is not int or selection[2] not in (0, 1)
                        or (selection[5] is not None and (type(selection[5]) is not int or selection[5] not in (0, 1)))
                        or type(readable) is not bool
                        or selection[:2] == selection[3:5]
                        or type(values) is not tuple or not values
                        or any(type(pair) is not tuple or len(pair) != 2
                               or type(pair[0]) is not int or not 0 <= pair[0] <= 0x7f
                               or type(pair[1]) is not int or not 0 <= pair[1] <= 0xffff for pair in values)
                        or len({pair[0] for pair in values}) != len(values)):
                    raise ValueError('Invalid SPI endpoint route/register contract')
            if (len({row[0] for row in spi_endpoints}) != len(spi_endpoints)
                    or len({(row[1], row[2]) for row in spi_endpoints}) != len(spi_endpoints)):
                raise ValueError('SPI endpoint identities/routes must be unique')
            self._spi_routes = tuple(row[:4] for row in spi_endpoints)
            if mcu_registers is None:
                raise ValueError('Explicit SPI endpoints require explicit MCU packet register placement')
        if mcu_registers is not None:
            if (type(mcu_registers) is not tuple or len(mcu_registers) != 3
                    or any(type(v) is not int for v in mcu_registers)
                    or not (0 <= mcu_registers[0] <= 255 and 0 <= mcu_registers[1] <= 0x7f
                            and 0 <= mcu_registers[2] <= 0x70)
                    or mcu_registers[2] <= mcu_registers[1] < mcu_registers[2] + 16):
                raise ValueError('Invalid MCU packet register placement')
            self._mcu_registers = mcu_registers
        if isinstance(panel_contract, list):  # From a board profile's JSON power inputs.
            panel_contract = tuple(tuple(v) if isinstance(v, list) else v for v in panel_contract)
        if panel_contract is not None:
            if type(panel_contract) is not tuple or len(panel_contract) != 4:
                raise ValueError('Invalid panel contract')
            panel_parameters(*panel_contract[:3])
            if type(panel_contract[3]) is not int or not 0 <= panel_contract[3] <= 255:
                raise ValueError('Invalid panel endpoint identifier')
            self._panel_contract = panel_contract
        if transfer_ticks is not None:
            if type(transfer_ticks) is not int or not 1 <= transfer_ticks < 1 << 64:
                raise ValueError('SPI/ADC transfer delay must be positive and bounded')
            self._transfer_ticks = transfer_ticks
        if spi0_contract is not None:
            if (type(spi0_contract) is not tuple or len(spi0_contract) != 4
                    or type(spi0_contract[0]) is not tuple or len(spi0_contract[0]) != 3
                    or any(type(v) is not int or not 0 <= v <= 0xffffffff for v in spi0_contract[0])
                    or spi0_contract[0][0] & 1 or spi0_contract[0][2] != 0
                    or any(type(row) is not tuple or len(row) != 3
                           or any(type(v) is not int for v in row)
                           or not (0 <= row[0] < (18 if index == 1 else 16)
                                   and 0 <= row[1] < 16 and row[2] in (0, 1))
                           for index, row in enumerate(spi0_contract[1:3], 1))
                    or type(spi0_contract[3]) is not int or not 0 <= spi0_contract[3] <= 255):
                raise ValueError('Invalid SPI0 fixed-line transport contract')
            self._spi0_contract = spi0_contract
        self.board = board
        if spi0_input_profile not in (None, ABSENT_HOT_SHOE_FLASH_PROFILE):
            raise ValueError('Unknown SPI0 electrical input profile')
        self.spi0_input_profile = spi0_input_profile
        self.profile_name = str(profile_name)
        if (clock_seconds_2000 is not None and
                (type(clock_seconds_2000) is not int or not 0 <= clock_seconds_2000 < 0x5fee6600)):
            raise ValueError('RTC input must be seconds since 2000-01-01 and before the firmware limit')
        if clock_seconds_2000 is not None:
            self.clock_seconds_2000 = clock_seconds_2000
            self.clock_started_tick = board.virtual_ticks
        self.boot_reply = int(boot_reply)
        self.packet = bytes(packet) if packet is not None else bytes(14)+bytes((0xaa, 0x56))
        self.adc_samples = tuple(adc_samples) if adc_samples is not None else (0,)*12
        # The peripheral can contain invalid battery-backed state after power
        # loss. Validate the wire extent, leaving its contents to firmware.
        if (not 0 <= self.boot_reply <= 0xffff or len(self.packet) != 16 or
                len(self.adc_samples) != 12 or
                any(not 0 <= int(v) <= 0xffff for v in self.adc_samples)):
            raise ValueError('Invalid secondary-loader board profile')
        if not isinstance(usb_connected, bool):
            raise ValueError('USB presence fixture must be boolean')
        self.usb_connected = usb_connected
        # Keep endpoints separate: the shared SPI1/GPIO12/3 path does not
        # prove a shared peripheral/reset bank. The recovered bus settings
        # distinguish endpoint0 calibrated writes from endpoint9 power/MCU.
        self._initial_spi_registers = {
            0: {x: 0 for x in range(0x30) if x not in (2, 0x11, 0x14, 0x15, 0x16)},
            9: {address: 0 for address in
                              (0x41, 0x42, 0x43, 0x44, 0x45, 0x46,
                               0x49, 0x4a, 0x4b, 0x4c, 0x4e,
                               *range(0x50, 0x60), 0x60, 0x68, 0x69, 0x6a)},
        }
        if spi_endpoints is not None:
            self._initial_spi_registers = {row[0]: dict(row[4]) for row in spi_endpoints}
        endpoint, reply_register, packet_start = self._mcu_registers
        if (endpoint not in self._initial_spi_registers
                or any(register not in self._initial_spi_registers[endpoint]
                       for register in (reply_register, *range(packet_start, packet_start + 16)))):
            raise ValueError('MCU packet registers must be admitted by the selected endpoint map')
        self._initial_spi_registers[endpoint][reply_register] = self.boot_reply
        if spi_status_registers is not None:
            if (type(spi_status_registers) is not tuple
                    or any(type(row) is not tuple or len(row) != 2
                           or any(type(value) is not int for value in row)
                           or row[0] not in self._initial_spi_registers
                           or row[1] not in self._initial_spi_registers[row[0]]
                           for row in spi_status_registers)
                    or len(set(spi_status_registers)) != len(spi_status_registers)):
                raise ValueError('SPI status inputs require unique declared endpoint/register pairs')
            self._spi_status_registers = spi_status_registers
        for index, byte in enumerate(self.packet):
            self._initial_spi_registers[endpoint][packet_start+index] = byte
        self.board.record('Secondary board reply fixtures', boot_reply=hex(self.boot_reply),
                          packet_hex=self.packet.hex(), adc_samples=list(self.adc_samples),
                          usb_connected=usb_connected,
                          profile_name=self.profile_name,
                          provenance='synthetic protocol fixtures; no early hardware replies captured')
        if self.spi0_input_profile is not None:
            self.board.record('SPI0 electrical input fixture', profile=self.spi0_input_profile,
                              miso_level=0, shift_ticks=self._transfer_ticks,
                              provenance='explicit synthetic absent-hot-shoe-flash input; no physical SPI0 capture',
                              limits='endpoint10 byte transport only; external device effects and timing unmeasured')

    def set_adc_samples(self, samples, *, source):
        samples = tuple(samples)
        if (len(samples) != 12 or any(type(value) is not int or not 0 <= value <= 0xffff for value in samples)
                or not isinstance(source, str) or not source):
            raise ValueError('External ADC input requires12 bounded samples and its source')
        self.adc_samples = samples
        self.board.record('External ADC input', samples=list(samples), source=source,
                          basis='explicit scenario input; no firmware RAM write')

    def set_mcu_status(self, value, *, source):
        if type(value) is not int or not 0 <= value <= 255 or not isinstance(source, str) or not source:
            raise ValueError('External MCU status requires a byte and its source')
        endpoint, register, _ = self._mcu_registers
        board = getattr(self, '_serial_owner', None)
        if board is None:
            raise RuntimeError('External MCU status input requires a constructed shared-runtime board')
        if board._running or board._context is not None:
            raise RuntimeError('External MCU status input requires a paused runtime board')
        board._native.serial_status_input('serial_spi1', board._serial_register_routes[endpoint], register, value)
        self.board.record('External MCU status input', endpoint=endpoint, register=hex(register),
                          value=value, source=source, basis='explicit peripheral input; loader saved RAM remains untouched')

    def bind(self, owner):
        self._serial_owner = owner

    def serial_registers(self, endpoint):
        """Read the authoritative native endpoint without advancing time."""
        owner = getattr(self, '_serial_owner', None)
        if owner is None:
            return dict(self._initial_spi_registers[endpoint])
        state = json.loads(owner._native.serial_state('serial_spi1'))
        route = owner._serial_register_routes[endpoint]
        return dict(state['channels'][route]['part']['registers'])

    @property
    def adc_samples(self):
        native = getattr(self, '_adc_native', None)
        return self._adc_samples if native is None else tuple(native.adc_samples('adc'))

    @adc_samples.setter
    def adc_samples(self, samples):
        samples = tuple(samples)
        if len(samples) != 12 or any(type(v) is not int or not 0 <= v <= 0xffff for v in samples):
            raise ValueError('ADC inputs require 12 bounded integer samples')
        native = getattr(self, '_adc_native', None)
        if native is None:
            self._adc_samples = samples
        else:
            native.set_adc_samples('adc', list(samples))

    @property
    def panel_words(self):
        """Observe completed panel words in the native serial controller."""
        owner = getattr(self, '_serial_owner', None)
        if owner is None or owner._native is None:
            return None
        state = json.loads(owner._native.serial_state('serial_spi1'))
        channel = state['channels'][len(self._spi_routes)]
        words = channel['part']['words']
        _, _, framing, endpoint = self._panel_contract
        def decode(word):
            result = dict(word=hex(word))
            if framing[1] is not None:
                result.update(command_data=word >> framing[1] & 1, byte=word >> framing[2] & 255)
            return result
        return PanelWords(endpoint, framing, channel['part']['received'], tuple(decode(word) for word in words))


class BootInputs:
    """Boot straps and physical GPIO inputs backed by the native GPIO node."""
    def __init__(self, board, *, boot_source=1, boot_gpio=0xc00, gpio_inputs=None,
                 profile_name='inferred boot straps / CARD and K_PLAY released',
                 clock48_settle_ticks=2):
        if type(clock48_settle_ticks) is not int or not 1 <= clock48_settle_ticks < 1 << 64:
            raise ValueError('Clock48 settle delay requires positive bounded virtual ticks')
        if type(boot_source) is not int or not 0 <= boot_source <= 0xffffffff:
            raise ValueError('Boot source requires a 32-bit strap word')
        self.board, self.boot_source = board, boot_source
        self.clock48_settle_ticks = clock48_settle_ticks
        self.profile_name = str(profile_name)
        inputs = {0: boot_gpio, 2: 0x200, 12: 0x80}
        inputs.update(gpio_inputs or {})
        if any(type(port) is not int or not 0 <= port < 16 or type(word) is not int
               or not 0 <= word <= 0xffffffff for port, word in inputs.items()):
            raise ValueError('GPIO inputs require ports 0..15 and 32-bit words')
        self._initial_gpio = inputs
        self._serial_owner = None
        board.record('Boot input fixtures', boot_source=boot_source,
                     profile_name=self.profile_name, gpio_inputs=inputs,
                     clock48_settle_ticks=clock48_settle_ticks)

    def bind(self, owner):
        self._serial_owner = owner

    @property
    def gpio_inputs(self):
        if self._serial_owner is None or self._serial_owner._native is None:
            return dict(self._initial_gpio)
        return dict(enumerate(self._serial_owner._native.gpio_input_levels('serial_gpio')))

    def gpio_input_pin(self, port, pin):
        if not 0 <= port < 16 or not 0 <= pin < 16:
            raise ValueError('Invalid GPIO input pad')
        owner = self._serial_owner
        if owner is not None and owner._context is not None:
            return int(owner._context.gpio_level('serial_gpio', port, pin))
        if owner is not None and owner._native is not None:
            return int(owner._native.gpio_level('serial_gpio', port, pin))
        return self._initial_gpio.get(port, 0) >> pin & 1

    def gpio_output_pin(self, port, pin):
        if not 0 <= port < 18 or not 0 <= pin < 16:
            raise ValueError('Invalid GPIO output pad')
        owner = self._serial_owner
        if owner is None or owner._native is None:
            return None
        if owner._context is not None:
            value = owner._context.gpio_output('serial_gpio', port, pin)
            return None if value is None else int(value)
        state = json.loads(owner._native.gpio_pad_state('serial_gpio', port, pin))
        return state['latch']

    def set_gpio_input_pin(self, port, pin, level, *, source):
        if (type(port) is not int or not 0 <= port < 16 or type(pin) is not int or not 0 <= pin < 16
                or type(level) is not int or level not in (0, 1) or not isinstance(source, str) or not source):
            raise ValueError('GPIO input requires a valid pad, binary level and source')
        owner = self._serial_owner
        if owner is None or owner._native is None:
            word = self._initial_gpio.get(port, 0)
            self._initial_gpio[port] = word & ~(1 << pin) | level << pin
        elif owner._context is not None:
            owner._context.gpio_input('serial_gpio', port, pin, bool(level))
        else:
            owner._native.gpio_input('serial_gpio', port, pin, bool(level))
