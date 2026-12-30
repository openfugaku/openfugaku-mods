"""Strict X-T20 graph-board camera for the sd-volume-name tests: one SD-booted
mod card, native key input, and the emulated card's raw sectors.

Input is physical: ADC levels for the key matrix, and the key-scan poll counter
(0xfdb034) that the sub-CPU wake line would raise; the graph board does not
model that wake, so a press writes the counter after each ADC change, as
`decomp/mods/lib/menu/xpp/tests/xt20_camera.py` does. The menu is navigated
through the stock menu tables; no guest function is called and no guest memory
other than that counter is written.

The RTC starts at the clock the graph definition declares (peer clock
`seconds`, seconds since 2000-01-01) and advances with virtual ticks; the
expected card label is computed from it.
"""
from __future__ import annotations

import hashlib
import json
import struct
import sys
from datetime import datetime, timedelta
from pathlib import Path

from tools import firmware_registry as registry
from tools import stock_facts

FIRMWARE = 'xt20-211'
MOD = Path(__file__).resolve().parents[1]
# Menu state block (as decomp/mods/aspect-ratio/xpp/tests/test_fn_assignment.py):
# +0 table, +4 table ID, +8 cursor row, +0x10 row count, +0x850 open flag.
MENU_NODE = 0x113a880
# Set to 8 by the line-2 handler 0xc8b998 when the key poll runs.
POLL_COUNTER = 0xfdb034
STEP = 1_000_000
SETTINGS = {'setup': 'done', 'language': 'en'}
CARD = dict(label='CAMERA', partition_start=8192, sectors_per_cluster=64,
            sectors=0x1000000, max_dirty_sectors=131072)
EPOCH = datetime(2000, 1, 1)
_CLOCKS: dict[str, tuple[int, int]] = {}


def available() -> str | None:
    """Why this body's builds or boots cannot run here, or None."""
    try:
        from tools.sd_boot import xpp_test_inputs
        return xpp_test_inputs.missing()
    except Exception as error:   # noqa: BLE001 - any missing input skips
        return str(error)


def _verify():
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    return verify


def declared_clock(firmware_id: str, ffboot: bytes) -> tuple[int, int]:
    """The graph definition's RTC start: (seconds since 2000-01-01, ticks per second)."""
    digest = hashlib.sha256(ffboot).hexdigest()
    if digest not in _CLOCKS:
        from emulator.boards.boot_profile import resolve_boot
        from tools.emulator.prepare.xpp import card_definition
        definition, _, _ = card_definition(resolve_boot(firmware_id), ffboot,
                                           storage_profile='profile', camera_settings=SETTINGS)
        found = []

        def walk(node):
            if isinstance(node, dict):
                for key, value in node.items():
                    if key == 'clock' and isinstance(value, dict) and \
                            {'seconds', 'ticks_per_second'} <= set(value):
                        found.append((value['seconds'], value['ticks_per_second']))
                    walk(value)
            elif isinstance(node, list):
                for value in node:
                    walk(value)

        walk(definition.devices)
        assert len(found) == 1, found
        _CLOCKS[digest] = found[0]
    return _CLOCKS[digest]


class Camera:
    def __init__(self, board, options, facts, clock):
        self.board, self.options, self.facts = board, options, facts
        self.clock = clock
        controls = json.loads((registry.ROOT / 'fujimod/catalog/firmware/xt20/2.11/'
                               'control-ids.generated.json').read_text())
        self.rows = {entry['debug_key']: entry['scanner']['witness']
                     for entry in controls['inputs'] if entry['debug_key'] and entry.get('scanner')}
        self.samples = options['xpp_adc']['samples']
        self.modes = facts['ui_modes']['value']
        self.ui_mode = facts['ui_mode']['value']

    # ---- execution -------------------------------------------------------------------------
    def run(self, instructions: int) -> None:
        for _ in range(instructions // STEP):
            self.board.run(STEP)
            assert self.board.failure is None, self.board.failure

    def word(self, address: int) -> int:
        return struct.unpack('<I', bytes(self.board.read_physical(address, 4)))[0]

    def cfg(self, offset: int) -> int:
        base = int.from_bytes(self.board.read_memory(self.facts['cfgdata_location']['value']['address'], 4, 0), 'little')
        return int.from_bytes(self.board.read_memory(base + offset, 2, 0), 'little')

    def mode(self) -> int:
        return self.board.read_memory(self.ui_mode, 1, 0)[0]

    def menu_state(self) -> list[int]:
        return [self.word(MENU_NODE + offset) for offset in (0, 4, 8, 0x10)] + \
               [self.word(MENU_NODE + 0x850) & 0xff]

    def press(self, key: str, hold: int = 15_000_000, after: int = 300_000_000, until=None) -> None:
        """A native press: ADC level in, poll counter, hold; release, then `after`
        instructions. With `until`, stop as soon as it holds (checked every 10M from
        20M after the release; the menu state leads the LCD)."""
        witness = self.rows[key]
        channel, upper, lower = witness['source'], witness['upper'], witness['lower']
        self.board.native.xpp_adc_input('adc', channel, (self.cfg(upper) + self.cfg(lower)) // 2)
        self.board.write_physical(POLL_COUNTER, (8).to_bytes(4, 'little'))
        self.run(hold)
        self.board.native.xpp_adc_input('adc', channel, self.samples[channel])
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

    def step(self, key: str, hold: int = 15_000_000) -> None:
        """A menu press, done once the menu node's table, cursor, rows or open byte change."""
        before = self.menu_state()
        self.press(key, hold=hold, until=lambda: self.menu_state() != before)

    # ---- card ------------------------------------------------------------------------------
    def medium(self):
        return self.board.native.card_medium('sd')

    def card_state(self) -> dict:
        return json.loads(self.board.native.card_state('sd'))

    def sector(self, block: int) -> bytes:
        return bytes(self.medium().sector(block))

    def card_layout(self) -> dict:
        """MBR partition start, boot sector, backup and root directory sector."""
        mbr = self.sector(0)
        assert mbr[0x1fe:0x200] == b'\x55\xaa', mbr[0x1f0:].hex()
        start = struct.unpack_from('<I', mbr, 0x1be + 8)[0]
        boot = self.sector(start)
        backup = struct.unpack_from('<H', boot, 0x32)[0]
        reserved = struct.unpack_from('<H', boot, 0x0e)[0]
        fats = boot[0x10]
        fat_size = struct.unpack_from('<I', boot, 0x24)[0]
        root_cluster = struct.unpack_from('<I', boot, 0x2c)[0]
        per_cluster = boot[0x0d]
        root = start + reserved + fats * fat_size + (root_cluster - 2) * per_cluster
        return dict(start=start, boot=boot, backup_block=start + backup,
                    backup=self.sector(start + backup), root_block=root, root=self.sector(root))

    def files(self) -> list[str]:
        """Every path on the card."""
        def walk(rows):
            for row in rows:
                yield row['path']
                yield from walk(row.get('children', []))
        return sorted(walk(json.loads(self.board.native.card_tree('sd')).get('entries', [])))

    def format(self) -> None:
        """SET-UP > USER SETTING > FORMAT, OK in the dialog (its cursor starts on CANCEL)."""
        assert self.mode() == self.modes['rec']
        for key in ('EXE_M', 'LEFT', 'DOWN', 'DOWN', 'DOWN', 'DOWN', 'DOWN', 'RIGHT'):
            self.step(key)
        self.step('EXE_M')            # USER SETTING
        self.step('EXE_M')            # FORMAT
        self.step('UP')               # CANCEL -> OK
        self.writes_before = self.card_state()['revision']
        self.press('EXE_M')           # the format starts

    def wait_for_format(self, limit: int = 900_000_000) -> int:
        """Run until the format's card writes have stopped; returns the write revision."""
        before = getattr(self, 'writes_before', 0)
        last, quiet, spent = before, 0, 0
        while spent < limit:
            self.run(10_000_000)
            spent += 10_000_000
            state = self.card_state()
            if state['revision'] == last:
                quiet += 1
            else:
                quiet, last = 0, state['revision']
            if last > before and quiet >= 5 and not state['busy']:
                return last
        raise AssertionError(f'format did not finish (revision {self.card_state()["revision"]})')

    # ---- dates -----------------------------------------------------------------------------
    def expected_dates(self) -> list[str]:
        """Card-date labels the declared RTC can produce now and one day later."""
        seconds, ticks = self.clock
        now = seconds + self.board.virtual_ticks // ticks
        return [(EPOCH + timedelta(seconds=now)).strftime('%Y-%m-%d'),
                (EPOCH + timedelta(seconds=now + 86_400)).strftime('%Y-%m-%d')]


def boot(firmware_id: str, ffboot: bytes, *, limit: int = 600_000_000) -> Camera:
    """One strict SD-boot to REC from a composed card's ffboot.bin."""
    board, options, result = _verify().boot(firmware_id, ffboot, limit)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    facts = json.loads(stock_facts.firmware_file(registry.load(firmware_id), 'facts.json').read_text())['facts']
    camera = Camera(board, options, facts, declared_clock(firmware_id, ffboot))
    camera.run(400_000_000)
    return camera


def boot_seeded(firmware_id: str, ffboot: bytes, files: dict[str, bytes], *,
                limit: int = 600_000_000) -> Camera:
    """A strict SD-boot to REC from a card that holds `files` before the start."""
    from emulator.boards.boot_profile import resolve_boot
    from fujimod._native.emulator import normalize_card_files
    from fujimod.emulator.board import make_board
    from tools.emulator.prepare.xpp import card_definition
    definition, assets, options = card_definition(resolve_boot(firmware_id), ffboot,
                                                  storage_profile='profile', camera_settings=SETTINGS)
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    board.native.card_format('sd', json.dumps(CARD), dict(normalize_card_files(list(files.items()))))
    facts = json.loads(stock_facts.firmware_file(registry.load(firmware_id), 'facts.json').read_text())['facts']
    camera = Camera(board, options, facts, declared_clock(firmware_id, ffboot))
    while camera.mode() != camera.modes['rec']:
        assert board.instructions < limit, _verify().boot_diagnostics(board, camera.ui_mode)
        camera.run(10_000_000)
    camera.run(400_000_000)
    return camera


def stock_card(firmware_id: str) -> bytes:
    """The stock card image (no mod) from FujiMod's recovery builder."""
    from fujimod import recovery
    source = registry.source_path(registry.load(firmware_id)).read_bytes()
    return recovery.build(firmware_id, source)['ffboot.bin']
