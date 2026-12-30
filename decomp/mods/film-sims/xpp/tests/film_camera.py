"""An SD-booted X-T20 2.11 running the shared film-sims mod (fixture `camera`, registered by conftest.py).

One strict graph-board boot per session. Keys and the shutter follow the aspect-ratio tests'
camera (decomp/mods/lib/menu/xpp/tests/xt20_camera.py): presses write the key-poll counter,
the line-2 bridge recorded in the integration checklist. Films are chosen through the native
FILM SIMULATION picker, so the stock setter, conversion, availability and settings
propagation all run; a still then builds the colour block 0x1a52198.
"""
import json
import struct
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools import stock_facts

FIRMWARE = 'xt20-211'
MOD = Path(__file__).resolve().parents[2]
GENERATED = MOD.parent / 'lib/films/xt20'
POLL_COUNTER = 0xfdb034          # set to 8 by the line-2 handler 0xc8b998
BANKS = (0x114c36c, 0xfd30a0, 0x11d5d80)   # bank 0, mirror, canonical block
FILM = 0x124                     # the stored film value, bank offset
BLOCK, BLOCK_BYTES = 0x1a52198, 0x320      # colour-unit block, written on each still build
STILL, STILL_BYTES = 0x1d0771c, 0x340      # params of the still's own build, once per still
STILL_BLOCK = 0x1a51edc                    # block for the still tone unit (0xfffac000)
NODE = 0x113a880                 # menu state: +0 table, +4 table ID, +8 cursor row, +0x10 rows, +0x850 open
TAP = 15_000_000                 # shorter holds can miss a key poll
IQ_TABLE_ID = 46                 # the I.Q. list MENU/OK opens on the REC screen
IQ_FILM_KEY = 24                 # FILM SIMULATION's row key in it
FSIM_TABLE_ID = 187              # RECMENU_FSIM_TBL
SYSTEM_CODE = 0x11c70e0          # system code word; 0x901b/0xa094 make the hangup detector fire
HUNG_CODES = (0x901b, 0xa094)


def available():
    try:
        from tools.sd_boot import xpp_test_inputs
        reason = xpp_test_inputs.missing()
    except Exception as error:   # noqa: BLE001 - any missing input skips
        return str(error)
    if reason:
        return reason
    try:
        entry = registry.load('x100vi-131')
        source = registry.source_path(entry)
        if not source.is_file() or source.stat().st_size != entry['source']['size']:
            return 'x100vi-131 firmware is not materialized'
    except (OSError, KeyError, ValueError) as error:
        return str(error)
    return None


def s13(value):
    value &= 0x1fff
    return value - 0x2000 if value & 0x1000 else value


class Camera:
    def __init__(self, board, facts, samples, symbols):
        self.board, self.facts, self.samples, self.symbols = board, facts, samples, symbols
        controls = json.loads((registry.ROOT / 'fujimod/catalog/firmware/xt20/2.11/control-ids.generated.json').read_text())
        self.rows = {i['debug_key']: i['scanner']['witness'] for i in controls['inputs'] if i['debug_key'] and i.get('scanner')}
        self.frame = None

    def run(self, instructions):
        for _ in range(instructions // 1_000_000):
            self.board.run(1_000_000)
            assert self.board.failure is None, self.board.failure
            for output, sequence, width, height, rgba in self.board.native.take_frames():
                if output == 0:
                    self.frame = (sequence, width, height, bytes(rgba))

    def read(self, address, size):
        return bytes(self.board.read_physical(address, size))

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def stored_film(self):
        return [self.read(bank + FILM, 1)[0] for bank in BANKS]

    def cfg(self, offset):
        base = int.from_bytes(self.board.read_memory(self.facts['cfgdata_location']['value']['address'], 4, 0), 'little')
        return int.from_bytes(self.board.read_memory(base + offset, 2, 0), 'little')

    def press(self, key, hold=15_000_000, after=300_000_000, until=None):
        w = self.rows[key]
        if w['input_kind'] == 'kind_2':   # GPIO line, low while held
            line = lambda high: self.board.native.xpp_gpio_input('gpio', w['source'] >> 16, w['source'] & 0xffff, high)
        else:
            level = (self.cfg(w['upper']) + self.cfg(w['lower'])) // 2
            line = lambda high: self.board.native.xpp_adc_input(
                'adc', w['source'], self.samples[w['source']] if high else level)
        line(False)
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        self.run(hold)
        line(True)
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

    # Menu navigation on the menu node, as the aspect tests do.
    def menu_state(self):
        return [self.word(NODE + o) for o in (0, 4, 8, 0x10)] + [self.word(NODE + 0x850) & 0xff]

    def step(self, key, hold=15_000_000):
        before = self.menu_state()
        self.press(key, hold=hold, until=lambda: self.menu_state() != before)

    def tap(self, key):
        self.step(key, hold=TAP)

    def table_rows(self):
        table = self.word(NODE)
        rows, k = [], 0
        while (key := self.word(self.word(table + 0x10) + 8 * k)) != 0x7ffffffe:
            rows.append(key)
            k += 1
        return rows

    def move_to(self, row):
        for _ in range((row - self.word(NODE + 8)) % self.word(NODE + 0x10)):
            self.tap('DOWN')
        assert self.word(NODE + 8) == row

    def menu_open(self):
        return bool(self.word(NODE + 0x850) & 0xff)

    def leave_menu(self):
        for _ in range(8):
            if not self.menu_open():
                return
            self.tap('DISP_B')
        assert not self.menu_open(), 'the menu stays open'

    def stock_film_key(self, stored):
        """Resolve a stored stock value to its native picker key (they differ)."""
        from tools.sd_boot import xpp_mods
        table = int(xpp_mods.load_target(FIRMWARE)['symbols']['film_conv_table'], 16)
        matches = []
        for key, row in enumerate(struct.iter_unpack('<4I', self.read(table, 32 * 16))):
            if row == (0xffff,) * 4:
                assert len(matches) == 1, (stored, matches)
                return matches[0]
            if row[0] == stored:
                assert row[2] == stored
                matches.append(key)
        raise AssertionError('stock film conversion table has no bounded terminator')

    def open_film_picker(self):
        """Open FILM SIMULATION from the REC screen through I.Q."""
        self.step('EXE_M')
        assert self.word(NODE + 4) == IQ_TABLE_ID
        self.move_to(self.table_rows().index(IQ_FILM_KEY))
        self.step('RIGHT')
        assert self.word(NODE + 4) == FSIM_TABLE_ID

    def select_film(self, key):
        """Commit the film row with `key` and return to the REC screen."""
        self.open_film_picker()
        self.move_to(self.table_rows().index(key))
        self.step('EXE_M')
        self.leave_menu()

    def photos(self):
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

    def shoot(self):
        """A full press at MF; the new JPEG's bytes."""
        gpio = lambda line, high: self.board.native.xpp_gpio_input('gpio', *line, high)
        gpio((10, 9), False)
        gpio((10, 10), True)
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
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
        return bytes(self.board.native.card_read('sd', new[-1]))

    def system_code(self):
        return self.word(SYSTEM_CODE)

    def block(self):
        return self.read(BLOCK, BLOCK_BYTES)

    def still(self):
        return self.read(STILL, STILL_BYTES)

    def still_block_tone(self):
        return [w & 0x3fff for w in struct.unpack('<28H', self.read(STILL_BLOCK + 0x5c, 56))]


def matrix(block):
    words = struct.unpack_from('<12H', block, 0x54)
    return [s13(words[i]) for i in (0, 1, 2, 4, 5, 6, 8, 9, 10)]


def chroma_store_order(block):
    """Block +0x124..+0x12a hold the chroma in the order 0, 2, 1, 3 of the store row."""
    b = [s13(v) for v in struct.unpack_from('<4H', block, 0x124)]
    return [b[0], b[2], b[1], b[3]]


def tone(block):
    """The 28 u14 points of the first tone channel (block +0x6c)."""
    return [w & 0x3fff for w in struct.unpack_from('<28H', block, 0x6c)]


def still_matrix(still):
    return list(struct.unpack_from('<9h', still, 0x12a))


def still_tone(still):
    """The 28 u14 points of the still's first tone slot."""
    return [w & 0x3fff for w in struct.unpack_from('<28H', still, 0x13c)]


def still_chroma(still):
    return still[0x2e0:0x2e8]


def still_luma_bounds(still):
    return list(still[0x316:0x31a])


def tone_slots(block):
    """The 28 u14 points of the three tone slots (block +0x6c, +0xa8, +0xe4)."""
    return [[w & 0x3fff for w in struct.unpack_from('<28H', block, at)] for at in (0x6c, 0xa8, 0xe4)]


def recipes():
    return json.loads((GENERATED / 'films.generated.json').read_text())['films']


def offered():
    """Shared-choice menu keys of the added films, in recipe order."""
    return list(range(0x20, 0x20 + len(recipes())))


def camera_build():
    from decomp.tools import mod_ninja_xpp

    return mod_ninja_xpp.Request((MOD,), target=FIRMWARE, region='located-0')


def boot_camera(tmp_path_factory, tag, *, sensor_image=None, stock=False):
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp(tag)
    if stock:
        ffboot = verify.card_files(FIRMWARE, None)['ffboot.bin']
        symbols = {}
    else:
        build = mod_ninja_xpp.build(camera_build())
        manifest = json.loads((build / 'manifest.json').read_text())
        symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
        xpp_mods.compose_card(FIRMWARE, build, root / 'card')
        ffboot = (root / 'card/ffboot.bin').read_bytes()
    board, options, result = verify.ready_board(FIRMWARE, ffboot, 600_000_000, sensor_image=sensor_image)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(FIRMWARE), 'facts.json').read_text())['facts']
    cam = Camera(board, facts, options['xpp_adc']['samples'], symbols)
    cam.root = root
    cam.options = options
    cam.run(400_000_000)
    return cam


@pytest.fixture(scope='session')
def camera(tmp_path_factory):
    if (reason := available()):
        pytest.skip(reason)
    cam = boot_camera(tmp_path_factory, 'xt20-film-sims')
    yield cam
    cam.board.close()
