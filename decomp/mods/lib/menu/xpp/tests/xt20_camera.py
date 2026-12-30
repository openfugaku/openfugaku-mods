"""An X-T20 on the strict graph board, for tests that press its controls and read its menus. The
caller names the SD card files to boot.

Two emulator gaps are bridged explicitly (integration checklist): the sub-CPU wake
(external line 2) that lets the key poll read the ADC words, and pre-boot Fn
assignments. Presses write the poll counter at each press and release, and every
FUNCx is set to IMAGE SIZE (stored 4) after REC, so the AE-L press reaches fn_button_press.
"""
import json
import struct

from tools import firmware_registry as registry

FIRMWARE = 'xt20-211'
MOD = registry.ROOT / 'decomp/mods/aspect-ratio'
MENU_TARGET = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
MOD_FUNCTION_KEY = int(MENU_TARGET['menu_layout']['capacity']['fn_q_key_max'], 0)

POLL_COUNTER = 0xfdb034          # set to 8 by the line-2 handler 0xc8b998
FUNC_SET = 0x6b                  # FUNC1..8_SET, bank offsets +0x6b..+0x72
BANKS = (0x114c36c, 0xfd30a0, 0x11d5d80)   # bank 0, mirror, canonical block
IMAGE_SIZE = 4
AE_L = 5                         # INFO +0x82b4 of the channel-4 key below: the AE-L button (Fn list row 5, AE-L BUTTON SETTING)
PRESETS = ['17:6', '65:24', '2.35:1', '16:9', '3:2', '4:3', '5:4', '7:6', '1:1']
PRESET_RATIOS = [(17, 6), (65, 24), (47, 20), (16, 9), (3, 2), (4, 3), (5, 4), (7, 6), (1, 1)]
INPUT_ASPECT = 0x1158da1


CHOOSER_TABLE = 28               # struct menu_table in lib/menu/xpp


def chooser_table(camera, entry):
    """The address of an entry's Fn chooser table (xpp_menu_choosers[entry])."""
    return camera.symbols['xpp_menu_choosers'] + CHOOSER_TABLE * entry


def available():
    try:
        from tools.sd_boot import xpp_test_inputs
        return xpp_test_inputs.missing()
    except Exception as error:   # noqa: BLE001 - any missing input skips
        return str(error)


class Camera:
    def __init__(self, board, facts, samples):
        self.board, self.facts, self.samples = board, facts, samples
        controls = json.loads((registry.ROOT / 'fujimod/catalog/firmware/xt20/2.11/control-ids.generated.json').read_text())
        self.rows = {i['debug_key']: dict(i['scanner']['witness'], electrical=i.get('electrical'))
                     for i in controls['inputs'] if i['debug_key'] and i.get('scanner')}
        self.frame = None

    def run(self, instructions):
        for _ in range(instructions // 1_000_000):
            self.board.run(1_000_000)
            assert self.board.failure is None, self.board.failure
            for output, sequence, width, height, rgba in self.board.native.take_frames():
                if output == 0:
                    self.frame = (sequence, width, height, bytes(rgba))

    def word(self, address):
        return struct.unpack('<I', bytes(self.board.read_physical(address, 4)))[0]

    def aspect_ratio(self):
        return struct.unpack('<HH', bytes(self.board.read_physical(self.symbols['shape_aspect_ratio'], 4)))

    def aspect_preset_index(self):
        native = self.word(INPUT_ASPECT) & 0xff
        ratio = {2: (16, 9), 3: (1, 1)}.get(native, self.aspect_ratio())
        try:
            return PRESET_RATIOS.index(ratio)
        except ValueError:
            return -1

    def aspect_preset_label(self):
        index = self.aspect_preset_index()
        return PRESETS[index] if index >= 0 else None

    def cfg(self, offset):
        base = int.from_bytes(self.board.read_memory(self.facts['cfgdata_location']['value']['address'], 4, 0), 'little')
        return int.from_bytes(self.board.read_memory(base + offset, 2, 0), 'little')

    def _hold_key(self, hold, held_until):
        if held_until is None:
            self.run(hold)
            return
        quantum = 1_000_000
        if hold <= 0 or hold > 30_000_000 or hold % quantum:
            raise ValueError('event-aware hold needs a whole-million budget between 1M and 30M')
        for _ in range(hold // quantum):
            if held_until():
                return
            self.run(quantum)
        if not held_until():
            raise TimeoutError('native key event was not observed within the hold budget')

    def press(self, key, hold=15_000_000, after=300_000_000, until=None, held_until=None):
        """Hold key, release it and run `after` instructions; with `until`, stop once it holds
        (checked every 10M from 20M after the release; the LCD lags the menu state by about 300M).
        held_until optionally ends the physical hold when an observed event arrives,
        checked every 1M instructions up to hold. Timeout/exception always releases
        the input; the default fixed-duration path retains its instruction budgets."""
        if key == 'AE_L':
            channel, upper, lower, hold = 4, 0x3776, 0x3774, 30_000_000
        elif self.rows[key]['input_kind'] == 'kind_5':
            witness = self.rows[key]
            electrical = witness['electrical']
            connection = electrical['connection_id']
            if connection != 'controls-adc-4':
                raise ValueError(f'unsupported callback input connection: {connection}')
            bands = [band for band in electrical['intervals']
                     if band['kind'] == 'configuration_u16'
                     and band.get('when', {}).get('kind') == 'rows_inactive']
            if not bands:
                raise ValueError(f'no inactive-row ADC band for {key}')
            channel = 4
            upper, lower = bands[0]['upper'], bands[0]['lower']
        else:
            w = self.rows[key]
            if w['input_kind'] == 'kind_2':   # GPIO source = bank << 16 | pin
                bank, pin = divmod(w['source'], 1 << 16)
                self.board.native.xpp_gpio_input('gpio', bank, pin, False)
                self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
                try:
                    self._hold_key(hold, held_until)
                finally:
                    self.board.native.xpp_gpio_input('gpio', bank, pin, True)
                    self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
                if until is None:
                    self.run(after)
                    return
                self.run(20_000_000)
                for _ in range((after - 20_000_000) // 10_000_000):
                    if until():
                        self.run(30_000_000)
                        return
                    self.run(10_000_000)
                return
            channel, upper, lower = w['source'], w['upper'], w['lower']
        self.board.native.xpp_adc_input('adc', channel, (self.cfg(upper) + self.cfg(lower)) // 2)
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        try:
            self._hold_key(hold, held_until)
        finally:
            self.board.native.xpp_adc_input('adc', channel, self.samples[channel])
            self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        if until is None:
            self.run(after)
            return
        self.run(20_000_000)
        for _ in range((after - 20_000_000) // 10_000_000):
            if until():
                self.run(30_000_000)           # let a multi-step transition finish
                return
            self.run(10_000_000)

    def pixel(self, x, y):
        _, width, _, rgba = self.frame
        b, g, r, _ = rgba[4 * (y * width + x):4 * (y * width + x) + 4]   # scanout is BGRA
        return r, g, b

    def fresh_frame(self, instructions=300_000_000):
        sequence = self.frame[0]
        self.run(instructions)
        assert self.frame[0] != sequence

    def photos(self):
        """The JPEG paths on the card, or None while the firmware writes."""
        from fujimod._native.emulator import NativeError
        try:
            tree = json.loads(self.board.native.card_tree('sd'))
        except NativeError:
            return None
        if tree.get('busy'):
            return None
        def files(rows):
            for row in rows:
                yield row['path']
                yield from files(row.get('children', []))
        return sorted(p for p in files(tree.get('entries', [])) if p.upper().endswith('.JPG'))

    def focus_manual(self):
        """Set the focus selector to MF."""
        self.board.native.xpp_gpio_input('gpio', 10, 9, False)
        self.board.native.xpp_gpio_input('gpio', 10, 10, True)
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))

    def shoot(self):
        """A full press at MF (S1, S2: GPIO bank 0 bits 0/1, low pressed); the new card JPEG's bytes."""
        gpio = lambda line, high: self.board.native.xpp_gpio_input('gpio', *line, high)
        self.focus_manual()
        self.run(50_000_000)
        before = self.photos() or []
        gpio((0, 0), False)
        self.run(20_000_000)
        gpio((0, 1), False)
        new = []
        for _ in range(60):
            self.run(10_000_000)
            new = [p for p in (self.photos() or []) if p not in before]
            if new:
                break
        gpio((0, 1), True)
        gpio((0, 0), True)
        assert new, 'no photo on the card'
        self.run(200_000_000)
        self.last_photo = new[-1]
        return bytes(self.board.native.card_read('sd', new[-1]))

    def save(self, path):
        from PIL import Image
        _, width, height, rgba = self.frame
        r, g, b, _ = Image.frombytes('RGBA', (width, height), rgba).split()
        Image.merge('RGB', (b, g, r)).save(path)   # scanout is BGRA


ACCELEROMETER = 0x1c             # I2C bus 1 (xt20-discovery hardware inputs)


def accelerometer_registers(x, y, z):
    """Registers 1..6 of the accelerometer for X, Y and Z counts: 12-bit, left-justified,
    big-endian, as the body reads them (0xc7a77c)."""
    words = [((v & 0xfff) << 4).to_bytes(2, 'big') for v in (x, y, z)]
    return {str(1 + i): b for i, b in enumerate(b for word in words for b in word)}


def seeded_card_definition(card_definition, registers):
    """card_definition with the accelerometer's declared registers replaced, so the body boots
    holding the camera in another orientation. The device graph is the only input changed."""
    def definition(*args, **kwargs):
        result = card_definition(*args, **kwargs)
        found = []

        def walk(value):
            if isinstance(value, dict):
                if value.get('address') == ACCELEROMETER and 'registers' in value:
                    value['registers'] = dict(registers)
                    found.append(value)
                for item in value.values():
                    walk(item)
            elif isinstance(value, list):
                for item in value:
                    walk(item)
        walk(result[0].devices)
        assert len(found) == 1, f'expected one accelerometer at 0x{ACCELEROMETER:x}, found {len(found)}'
        return result
    return definition


def boot_seeded(ffboot_bytes, card_files, limit=600_000_000, step=10_000_000, *, card_medium=None,
                private=False, microphone_wav=None):
    """Get a REC-ready graph with files present at power-on."""
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    board, options, _ = verify.ready_board(FIRMWARE, ffboot_bytes, limit, step,
                                           card_files=card_files, card_medium=card_medium,
                                           private=private, microphone_wav=microphone_wav)
    return board, options
