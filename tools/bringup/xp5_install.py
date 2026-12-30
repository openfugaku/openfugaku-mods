"""Emulator install stages on the X-Processor 5 catalog board: SD boot and the stock SD updater.

Both stages run the firmware's X-Processor 5 execution recipe (`APPLICATION_RECIPES`, board
'xp5') on `tools.emulator.prepare.xp5.Xp5Board` with the registered update file. No camera I/O.
SD card files are built in a temporary directory outside the repository and removed when the
run ends; the update file is read from where the caller keeps it and is never copied.

sd-boot-v1-stock-boots-in-emulator
    `marble_init.bin` and `ffboot.bin` are FujiMod's startup SD card for the firmware, built
    from the registered update (`fujimod.recovery.build(..., startup=True)`). The board starts
    in the mask ROM (`SD_STARTS`: the run configuration's `-sd-card-start` overlay and a
    reference body's boot ROM, a declared input) with the SD straps selected: the ROM loads
    the stage file from the emulated SD card, the stage file reads `ffboot.bin` into RAM and
    the stock reset stage continues. The run passes when the firmware reaches strict REC with
    a drawn display, every reset stage word in which the SD card image differs from the
    update holds its SD card value in RAM (a flash start holds the stock value), and every
    code unit of the load map still equals the SD card image at its load address.
    `--card DIR` rehearses a prepared `marble_init.bin` and `ffboot.bin` instead. When DIR
    holds the `manifest.json` of a FujiMod XP5 image (`tools.sd_boot.xp5_mods`), the run also
    passes only when every immutable range and hook word of its mod build is in RAM at REC, and
    the result lists when they appeared and the build's variables once per guest second.

firmware-update-stock-installs-in-emulator
    The registered (official) update is on the emulated SD card under its published name, as
    an in-memory volume. The body's `boot.firmware_update` chord is held from power-on, the
    recipe's battery fixture is applied and the recipe's keys answer the updater's dialogs.
    The stock storage driver compares every sector with the new data and skips an equal one,
    so an install of the installed version programs no firmware. The board therefore starts
    with declared extents of the internal flash erased (`UpdateRun.erased_flash`, the board's
    `XT5_FLASH_ERASED` host input): firmware the start already holds in RAM and never reads
    from flash. The run passes when exactly the firmware ranges in those extents differ from
    the update before the last confirmation, the guest then programs flash, and every located
    firmware range equals the update's image after the write journal settles. The result lists
    all post-confirmation writes and subtracts the located firmware ranges from their union. The installed flash is
    then the image the REC stage boots, so no second boot is run.

    python -m tools.bringup.xp5_install xt5-431 sd-boot-v1-stock-boots-in-emulator --update DAT --record
    python -m tools.bringup.xp5_install xt5-431 firmware-update-stock-installs-in-emulator --update DAT --record

`--update PATH` names the original update file when the registry's copy is not materialized;
its size and SHA-256 must be the registered ones. `--patch FILE` applies emulator-only memory
patches (the `fujimod-emulator boot --patch` TOML: address, original_hex, patched_hex, reason)
whenever the guest holds a patch's original bytes. A patched run and a prepared SD card are
rehearsals: they are reported in the result and record nothing.
"""
import argparse
from contextlib import contextmanager
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import time
import tomllib
from uuid import uuid4

from tools import firmware_registry as registry

SD_BOOT, UPDATER = 'sd-boot-v1-stock-boots-in-emulator', 'firmware-update-stock-installs-in-emulator'
STAGES = (SD_BOOT, UPDATER)
# The stage file the boot ROM runs and the RAM image that stage reads, as the catalog start
# takes them (`--card-file`); the startup builder's copy of the update is left out.
CARD_FILES = ('marble_init.bin', 'ffboot.bin')
UNIT_SAMPLE_BYTES = 0x1000
TICKS_PER_MS = 1_000_000
TICKS_PER_SECOND = 1_000_000_000
# Guest time between two observations of a running board.
STEP_INSTRUCTIONS = 10_000_000
FLASH_BASE = 0xf0000000
# The board's physical key names (FujiMod `Key::parse`) of the catalog's debug key names.
EMULATOR_KEYS = dict(DISP_B='BACK', EXE_M='OK', UP='UP', DOWN='DOWN', LEFT='LEFT', RIGHT='RIGHT',
                     CMD2_PUSH='FRONT_PUSH', CMD_PUSH='REAR_PUSH', **{'8DIR_U': 'STICK_UP'})


def emulator_key(name):
    if name not in EMULATOR_KEYS:
        raise ValueError(f'The XP5 board has no physical key for {name}')
    return EMULATOR_KEYS[name]


@dataclass(frozen=True)
class SdStart:
    """How one firmware's run configuration starts from the SD card."""
    overlay: str
    # Added to the REC budget: the boot ROM and the stage file read the whole RAM image first.
    load_instructions: int
    # The firmware whose registry entry declares the mask ROM the start begins in, and its body.
    # No ROM of the firmware's own body need exist: a reference body's ROM is a declared input.
    boot_rom: str
    boot_rom_body: str
    # The execution engine, policy and quantum of the start, when they differ from the recipe's:
    # the mask ROM and the card stage run at EL3, which the hypervisor engine cannot enter.
    engine: str | None = None
    execution_policy: str | None = None
    quantum: int | None = None
    power_registers: tuple[tuple[int, int], ...] = ()


SD_STARTS = {
    # No X-T5 boot ROM capture exists; the X100VI capture
    # is the reference ROM. Measured: the ROM and the stage file take about 2.2G instructions
    # before the reset stage runs.
    'xt5-432': SdStart('xt5-432-sd-card-start', 8_000_000_000,
                       'x100vi-131', 'x100vi'),
    'xt5-431': SdStart('xt5-431-sd-card-start', 8_000_000_000,
                       'x100vi-131', 'x100vi'),
    # The same mask ROM (one part of the processor); the X-H2 startup card is also built by
    # `fujimod.recovery.build`. Budget measured below.
    'xh2-530': SdStart('xh2-530-sd-card-start', 4_000_000_000,
                       'x100vi-131', 'x100vi',
                       engine='unicorn', execution_policy='interactive', quantum=1000),
    # The reference ROM enters the stage with SP 0xff83f400. The X-H2S's own
    # mask ROM digest and incoming stack have not been measured. Use its stock
    # setup profile's power-controller register for the emulated start.
    'xh2s-730': SdStart('xh2s-730-sd-card-start', 1_000_000_000,
                        'x100vi-131', 'x100vi',
                        engine='unicorn', execution_policy='interactive', quantum=1000,
                        power_registers=((0x10, 2),)),
    # The X-S20 shares the processor and its mask ROM; its REC recipe already runs on Unicorn.
    # The budget is the X-H2's, not measured on this body.
    'xs20-330': SdStart('xs20-330-sd-card-start', 4_000_000_000,
                        'x100vi-131', 'x100vi',
                        engine='unicorn', execution_policy='interactive', quantum=1000),
    # X-M5 1.30: the reference ROM as on the X-H2S, under Unicorn like the body's recipe. The
    # startup SD card is FujiMod's (`fujimod.recovery.build`). Budget and power registers not yet
    # measured on this body.
    'xm5-130': SdStart('xm5-130-sd-card-start', 4_000_000_000,
                       'x100vi-131', 'x100vi',
                       engine='unicorn', execution_policy='interactive', quantum=1000),
    # The X-E5's own mask ROM has not been captured; the reference ROM starts its SD boot v1 and
    # v2 cards. The budget is the X-H2's, not measured here.
    'xe5-112': SdStart('xe5-112-sd-card-start', 4_000_000_000,
                       'x100vi-131', 'x100vi',
                       engine='unicorn', execution_policy='interactive', quantum=1000),
}


@dataclass(frozen=True)
class UpdateRun:
    """How one firmware's stock updater runs on the board."""
    # UI mode the power-on dispatcher enters with the update chord held.
    update_mode: int
    # Guest time from one dialog answer to the next, and how long each key is held.
    key_interval_ms: int
    key_hold_ms: int
    # Observation window while the flash is written. The install has ended when every firmware
    # range equals the update and no page was erased or programmed for `quiet_windows` windows.
    window_ms: int
    quiet_windows: int
    install_instructions: int
    # (flash offset, size) extents of the installed image that start erased: whole 4 KiB pages
    # that the start does not read before the install.
    erased_flash: tuple[tuple[int, int], ...]
    # Run configuration overlays of the updater start (empty: default start).
    overlays: tuple[str, ...] = ()
    # False runs the update with the lens mount empty, a state the camera supports, for a body
    # whose updater asks its configured lens for something no lens record answers.
    lens: bool = True


UPDATE_RUNS = {
    # UI_MODE_UPDATE is 9 on X-T5 4.31 (mode name function 0x115d3b0); the power-on dispatcher
    # 0x2aeaf24 enters it with DISP/BACK held. Each dialog was answered 3 s or more after it
    # appeared in the observed runs. The install budget is a bound, not a measurement.
    # Erased extents, in the updater's 128 KiB blocks: 0x20000..0x80000 (reset stage and unit 0),
    # 0x1a0000..0x1c0000 (section table) and 0x300000..0x820000 (unit 4). The loader start
    # preloads these into RAM; a boot to the update page reads flash from 0xc0000 to 0x1a0000 and
    # from 0x1c0000 on, never these (flash read ranges of run a25, 2026-11-21). The storage
    # write 0x138494c reads each sector back (0x1383e88), compares it with the new data
    # (0x1383bdc) and writes only a sector that differs (0x138438c).
    # After the firmware blocks the updater writes its own data areas (flash 0x6840000 and
    # 0x6d80000 on) and then shows the end page, about 30 s after the last firmware sector in
    # the observed run; 20 quiet windows (40 s without a page written) end after that page.
    'xt5-431': UpdateRun(update_mode=9, key_interval_ms=3000, key_hold_ms=150, window_ms=2000,
                         quiet_windows=20, install_instructions=120_000_000_000,
                         erased_flash=((0x20000, 0x60000), (0x1a0000, 0x20000), (0x300000, 0x520000))),
    # Mode 9 is named UI_MODE_UPDATE at 0x1221ff8. The dialog timings and budget
    # are inherited from X-T5. The X-E5 load map locates unit 14 at
    # 0x66a0000..0x6720000. Erase one aligned 64 KiB NOR unit within it, at
    # the same start offset as the previous NAND fixture. The stage checks
    # that no recorded device read overlaps it before the last confirmation.
    'xe5-112': UpdateRun(update_mode=9, key_interval_ms=3000, key_hold_ms=150, window_ms=2000,
                         quiet_windows=20, install_instructions=120_000_000_000,
                         erased_flash=((0x66c0000, 0x10000),), overlays=('xe5-112-setup-start',)),
}
UPDATE_RUNS['xh2-530'] = UpdateRun(
    # The X-T5's values, until an X-H2 run shows the update mode and dialogs. The erased extents
    # are the same three: the X-H2 load map places the reset stage at flash 0x28000, unit 0 at
    # 0x60000 and the section table at 0x1a0000 as the X-T5 does, and unit 4 at 0x300000..0x840000.
    update_mode=9, key_interval_ms=3000, key_hold_ms=150, window_ms=2000, quiet_windows=20,
    install_instructions=120_000_000_000,
    erased_flash=((0x20000, 0x60000), (0x1a0000, 0x20000), (0x300000, 0x540000)))
UPDATE_RUNS['xs20-330'] = UpdateRun(
    # The power-on dispatcher 0x2b1b8a0 is the X-T5's 0x2aeaf24 (key 9, DISP_B, requests mode
    # action 0x10), and the located UI modes are the X-T5's, so the update mode is 9. Dialog
    # timings and budget are the X-T5's. The X-S20 load map places the reset stage, unit 0 and the
    # section table as the X-T5 does and unit 4 at 0x300000..0x840000, as the X-H2 does.
    update_mode=9, key_interval_ms=3000, key_hold_ms=150, window_ms=2000, quiet_windows=20,
    install_instructions=120_000_000_000,
    erased_flash=((0x20000, 0x60000), (0x1a0000, 0x20000), (0x300000, 0x540000)))
UPDATE_RUNS['xm5-130'] = UpdateRun(
    # Mode 9 is named UI_MODE_UPDATE by the mode-name function 0x0122090c. Dialog timings and
    # budget are the X-E5's. Load-map unit 14 sits at flash 0x66a0000 (512 KiB) as on the X-E5, so
    # the same erased extent lies inside it; the serial-NAND model erases its whole block. The
    # updater asks the catalog lens for request family 0x1f, which no lens record models, so the
    # update runs with the mount empty.
    update_mode=9, key_interval_ms=3000, key_hold_ms=150, window_ms=2000, quiet_windows=20,
    install_instructions=120_000_000_000,
    erased_flash=((0x66c0000, 0x10000),), overlays=('xm5-130-setup-start',), lens=False)
FLASH_PAGE = 0x1000
FLASH_DEVICE = 'firmware-flash-storage'


def erased_environment(extents):
    """The board's host input for the erased extents of the installed flash (`XT5_FLASH_ERASED`)."""
    for offset, size in extents:
        if offset % FLASH_PAGE or size % FLASH_PAGE or size <= 0:
            raise ValueError(f'Erased flash extent {offset:#x}+{size:#x} is not whole 4 KiB pages')
    return ','.join(f'{offset:#x}+{size:#x}' for offset, size in extents)


def power_environment(pairs):
    return ','.join(f'{register:#x}={value}' for register, value in pairs)


def battery_environment(inputs):
    """The board's host input for the recipe's battery fixture (`XT5_POWER_REGISTERS`)."""
    if inputs.battery_source != 'power-controller':
        raise ValueError(f'The XP5 board takes its battery from power-controller registers, not {inputs.battery_source}')
    pairs = (tuple(inputs.battery),) + tuple(inputs.power_registers)
    return power_environment(pairs)


@contextmanager
def board_environment(fixture):
    """Set inputs read when creating the device models, then restore the host environment."""
    previous = {name: os.environ.get(name) for name in fixture}
    os.environ.update(fixture)
    try:
        yield
    finally:
        for name, value in previous.items():
            if value is None:
                del os.environ[name]
            else:
                os.environ[name] = value


def registered_update(entry, update=None):
    """The registered update file, or `update` when it has the registered size and digest."""
    path = Path(update) if update is not None else registry.source_path(entry)
    if (not path.is_file() or path.stat().st_size != entry['source']['size']
            or registry.file_sha256(path) != entry['source']['sha256']):
        raise ValueError(f'{path} is not the registered update file for {entry["id"]}; '
                         'pass the original DAT with --update')
    return path


def startup_card(firmware_id, update_bytes):
    """FujiMod's startup SD card for the firmware: the two boot files, without the update copy."""
    from fujimod import recovery
    files = recovery.build(firmware_id, update_bytes, startup=True)
    missing = [name for name in CARD_FILES if name not in files]
    if missing:
        raise ValueError(f'{firmware_id}: the startup SD card builder gave no {missing}')
    return {name: bytes(files[name]) for name in CARD_FILES}


# An SD card whose reset stage differs from the update's in more words than this is not a
# stock-firmware SD card of that update.
MAX_CARD_WORDS = 256


def card_words(load_map_document, card_image, update_image):
    """The reset stage words whose value tells this SD card's RAM image from a flash start.

    `card_image` is the SD card's `ffboot.bin` and `update_image` the inverted update. Both hold
    the reset stage (RAM 0, the load map's `loader_init` source); a flash start copies the
    update's. Every 4-byte word in which the two differ is a word only this SD card can have put
    in RAM: the preload selector of a preloaded startup, or the recipe's reset stage edit of a
    stock-selector startup (X-T5 4.31: the section 4 decode destination at 0x2ec4, with the
    update's own selector kept). Each row is (address, width, SD card value, stock value).
    """
    facts = load_map_document['facts']
    source = facts['loader_init']['value']['source']
    if source['compression'] != 'raw':
        raise ValueError('The reset stage of this update is not stored raw')
    at, size = facts['load_map']['value']['reset_dat'], source['size']
    stock, card = update_image[at:at + size], card_image[:size]
    if len(stock) != size or len(card) != size:
        raise ValueError('The update or the SD card RAM image ends inside the reset stage')
    # Erased filler (all ones) after the stage's code and data is not firmware: an SD card image
    # may hold other bytes there, and nothing reads them.
    words = [dict(address=offset, width=4, card=int.from_bytes(card[offset:offset + 4], 'little'),
                  stock=int.from_bytes(stock[offset:offset + 4], 'little'))
             for offset in range(0, size, 4)
             if card[offset:offset + 4] != stock[offset:offset + 4] and stock[offset:offset + 4] != b'\xff' * 4]
    if not words:
        raise ValueError("The SD card's reset stage equals the update's; an SD card start cannot be told apart")
    if len(words) > MAX_CARD_WORDS:
        raise ValueError(f"The SD card's reset stage differs from the update's in {len(words)} words")
    return words


def code_units(load_map_document):
    """Load-map units with an entry point: they begin with code the running firmware keeps."""
    return [dict(id=unit['id'], role=unit['role'], address=unit['address'])
            for unit in load_map_document['facts']['load_map']['value']['units'] if 'entry' in unit]


def read_card_words(read_memory, words):
    rows = []
    for word in words:
        found = int.from_bytes(bytes(read_memory(word['address'], word['width'])), 'little')
        rows.append(dict(word, address=hex(word['address']), found=found, from_card=found == word['card']))
    return rows


def compare_units(read_memory, units, image):
    """The first bytes of every code unit in RAM against the SD card's RAM image."""
    rows = []
    for unit in units:
        address = unit['address']
        if len(image) < address + UNIT_SAMPLE_BYTES:
            raise ValueError(f'The SD card RAM image ends before unit {unit["id"]} at {address:#x}')
        found = bytes(read_memory(address, UNIT_SAMPLE_BYTES))
        rows.append(dict(id=unit['id'], role=unit['role'], address=hex(address), bytes=UNIT_SAMPLE_BYTES,
                         equals_card=found == image[address:address + UNIT_SAMPLE_BYTES]))
    return rows


def flash_ranges(load_map_document):
    """Every flash extent an install must leave equal to the update image: (flash offset, size, name)."""
    load_map = load_map_document['facts']['load_map']['value']
    ranges = [(unit['flash_offset'], unit['source']['size'], f'unit {unit["id"]}')
              for unit in load_map['units'] if unit['source']['size'] > 0]
    copy = load_map['reset_copy']
    ranges.append((copy['flash'], copy['size'], 'section table'))
    ranges.append((load_map['reset_dat'] - load_map['flash_dat_bias'],
                   load_map_document['facts']['loader_init']['value']['source']['size'], 'reset stage'))
    return sorted(ranges)


class InstalledFlash:
    """The board's internal flash, read from the flash model's state.

    The CPU sees the flash through a device, which host memory reads do not reach. A serial
    NOR model holds the installed image (the update's payload at `bias`, with the declared
    extents erased) and a session overlay with the current bytes of each seeded, erased or
    programmed 4 KiB page. A serial NAND model keeps its die to itself; the board mirrors the
    die's main area into the aperture shadow, which `inspect` reads. `refresh` reads the
    overlay and the guest access evidence. `read` composes the current bytes without producing
    guest operations.
    """

    def __init__(self, device_state, image, bias, erased=(), inspect=None):
        self.device_state, self.image, self.bias = device_state, image, bias
        self.erased = tuple(erased)
        self.inspect = inspect
        self.medium = None
        self.pages = {}
        self.reads = {}
        self.writes = []

    def refresh(self):
        states = self.device_state()
        if len(states) != 1 or states[0].get('medium') not in ('nor', 'nand'):
            raise ValueError('The board has no single serial flash model')
        self.medium = states[0]['medium']
        if self.medium == 'nand' and self.inspect is None:
            raise ValueError('A serial NAND flash is read through the aperture shadow')
        session = states[0]['session']
        self.pages = {int(index): bytes(page) for index, page in session.get('pages', {}).items()}
        self.reads = session['reads']
        self.writes = session['writes']
        return self

    def _installed(self, offset, size):
        data = bytearray(self.image[self.bias + offset:self.bias + offset + size].ljust(size, b'\xff'))
        for start, length in self.erased:
            low, high = max(start, offset), min(start + length, offset + size)
            if low < high:
                data[low - offset:high - offset] = b'\xff' * (high - low)
        return data

    def read(self, offset, size):
        if self.medium == 'nand':
            return bytes(self.inspect(FLASH_BASE + offset, size))
        data = self._installed(offset, size)
        for index in range(offset // FLASH_PAGE, (offset + size - 1) // FLASH_PAGE + 1):
            page = self.pages.get(index)
            if page is not None:
                start = index * FLASH_PAGE
                low, high = max(start, offset), min(start + FLASH_PAGE, offset + size)
                data[low - offset:high - offset] = page[low - start:high - start]
        return bytes(data)


def open_flash_observer(board, image, bias, erased):
    return InstalledFlash(lambda: json.loads(board._native.device_state_values(FLASH_DEVICE)),
                          image, bias, erased, inspect=board._native.physical_inspect)


def merge_intervals(intervals):
    merged = []
    for start, end in sorted(intervals):
        if merged and start <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], end)
        else:
            merged.append([start, end])
    return merged


def write_summary(operations, firmware):
    intervals = merge_intervals((op['offset'], op['offset'] + op['size']) for op in operations)
    located = merge_intervals((start, start + size) for start, size, _ in firmware)
    outside = []
    for start, end in intervals:
        for low, high in located:
            if high <= start:
                continue
            if low >= end:
                break
            if low > start:
                outside.append([start, low])
            start = max(start, high)
        if start < end:
            outside.append([start, end])
    return dict(
        operations_written=len(operations),
        erases_written=sum(op['kind'] == 'erase' for op in operations),
        programs_written=sum(op['kind'] == 'program' for op in operations),
        write_ranges=dict(bytes=sum(op['size'] for op in operations), ranges=intervals),
        write_ranges_outside_firmware=outside,
        pages_written=sum(end - start for start, end in merge_intervals(
            (start // FLASH_PAGE, (end + FLASH_PAGE - 1) // FLASH_PAGE) for start, end in intervals)),
        written_ranges=sorted(ranges_in(firmware, [(start, end - start) for start, end in intervals])),
    )


def ranges_in(ranges, extents):
    """Names of the ranges that overlap one of the (offset, size) extents."""
    return [name for offset, size, name in ranges
            if any(offset < start + length and start < offset + size for start, length in extents)]


def differing_ranges(read_flash, ranges, image, bias):
    """Names of the ranges whose flash bytes differ from the update image (`image` is the inverted DAT)."""
    return [name for offset, size, name in ranges
            if bytes(read_flash(offset, size)) != image[bias + offset:bias + offset + size]]


class Patches:
    """Emulator-only memory patches of a rehearsal, applied whenever their original bytes are present."""

    def __init__(self, rows):
        self.rows = []
        for row in rows:
            original, patched = bytes.fromhex(row['original_hex']), bytes.fromhex(row['patched_hex'])
            if not original or len(original) != len(patched) or original == patched:
                raise ValueError(f'Patch at {row["address"]:#x} needs equal-sized, different original and patched bytes')
            self.rows.append(dict(address=row['address'], original=original, patched=patched,
                                  reason=row['reason'], applied=[]))

    @classmethod
    def load(cls, path):
        return cls(tomllib.loads(Path(path).read_text())['patch'])

    def apply(self, board):
        for row in self.rows:
            if bytes(board.read_memory(row['address'], len(row['original']))) == row['original']:
                board.write_memory(row['address'], row['patched'])
                row['applied'].append(board.virtual_ticks)

    def report(self):
        return [dict(address=hex(row['address']), original=row['original'].hex(), patched=row['patched'].hex(),
                     reason=row['reason'], applied_at_ticks=row['applied']) for row in self.rows]


class ModPlacement:
    """The mods of a FujiMod XP5 SD boot v1 image (`tools.sd_boot.xp5_mods`) in guest RAM.

    Host reads only. Each observation compares every immutable range of the mod build with its
    SHA-256 and every hook word with its stock and mod values; a row is kept whenever that
    state changes. The build's variables are read every `interval_ticks` of guest time, so a
    counter the mod's hooks move shows when its code runs.
    """

    def __init__(self, record, interval_ticks=TICKS_PER_SECOND):
        mods = record['mods']
        self.immutable = [(int(row['address'], 16), row['size'], row['sha256']) for row in mods['immutable']]
        self.words = [(int(row['address'], 16), int(row['old'], 16), int(row['new'], 16)) for row in mods['words']]
        self.variables = [(row['name'], int(row['address'], 16), row['size']) for row in mods['variables']]
        self.interval_ticks, self.next_sample = interval_ticks, 0
        self.changes, self.samples, self.last = [], [], None

    def state(self, read_memory):
        code = tuple(hashlib.sha256(bytes(read_memory(address, size))).hexdigest() == sha256
                     for address, size, sha256 in self.immutable)
        words = []
        for address, old, new in self.words:
            value = int.from_bytes(bytes(read_memory(address, 4)), 'little')
            words.append('mod' if value == new else 'stock' if value == old else hex(value))
        return dict(code_intact=all(code), words=tuple(words))

    def observe(self, board):
        state = self.state(board.read_memory)
        if state != self.last:
            self.changes.append(dict(state, words=list(state['words']), instructions=board.instructions,
                                     virtual_ticks=board.virtual_ticks))
            self.last = state
        if board.virtual_ticks >= self.next_sample:
            self.samples.append(dict(virtual_ticks=board.virtual_ticks, **{
                name: int.from_bytes(bytes(board.read_memory(address, size)), 'little')
                for name, address, size in self.variables}))
            self.next_sample = board.virtual_ticks + self.interval_ticks

    def report(self):
        return dict(immutable=[dict(address=hex(address), size=size, sha256=sha256)
                               for address, size, sha256 in self.immutable],
                    words=[dict(address=hex(address), old=hex(old), new=hex(new)) for address, old, new in self.words],
                    changes=self.changes, variables=self.samples)

    def placed(self):
        """Whether the last observation had every immutable range and every hook word of the build."""
        return self.last is not None and self.last['code_intact'] and all(word == 'mod' for word in self.last['words'])


class RecCheck:
    """Strict REC on an XP5 board: the REC modes with no pending mode, no menu and stock code
    intact, held for the recipe's settle time with a drawn frame captured inside that time."""

    def __init__(self, document, plan, settle_seconds, system_mode=1, mod_words=()):
        self.plan, self.settle_ticks = plan, settle_seconds * TICKS_PER_SECOND
        self.system_mode = system_mode
        self.mod_words = tuple(mod_words)
        self.controls = document['facts']['remote_menu']['value']
        self.checks = document['facts']['identity_checks']['value']
        self.history, self.latest, self.held_from, self.frame = [], {}, None, None

    def state(self, board):
        from .state_value import read_field
        state = dict(instructions=board.instructions, virtual_ticks=board.virtual_ticks,
                     ui_mode=read_field(board.read_memory, self.plan, 'ui_mode'),
                     system_mode=read_field(board.read_memory, self.plan, 'system_mode'))
        if not self.history or any(state[key] != self.history[-1][key] for key in ('ui_mode', 'system_mode')):
            self.history.append(state)
        return state

    def ready(self, board, state):
        from .state_value import read_field
        return ((state['ui_mode'], state['system_mode']) == (self.plan['ui_modes']['rec'], self.system_mode)
                and read_field(board.read_memory, self.plan, 'pending_ui_mode',
                               address=self.controls['pending_mode_address']) == 0
                and read_field(board.read_memory, self.plan, 'menu_active',
                               address=self.controls['menu_active_address']) == 0
                and all(self.stock_code(board.read_memory, check) for check in self.checks))

    def stock_code(self, read_memory, check):
        """Whether a checked range holds stock code, a mod's own hook words taken as the stock words."""
        data = bytearray(read_memory(check['address'], check['size']))
        for address, old, new in self.mod_words:
            offset = address - check['address']
            if 0 <= offset <= len(data) - 4 and data[offset:offset + 4] == new.to_bytes(4, 'little'):
                data[offset:offset + 4] = old.to_bytes(4, 'little')
        return hashlib.sha256(data).hexdigest() == check['sha256']

    def settled(self, board):
        from .execution_stage import xp5_frame_ready
        state = self.state(board)
        for frame in board.scanout_frames():
            self.latest[frame['output']] = dict(frame, virtual_ticks=board.virtual_ticks)
        if not self.ready(board, state):
            self.held_from = None
            return False
        if self.held_from is None:
            self.held_from = board.virtual_ticks
        drawn = [frame for frame in self.latest.values()
                 if frame['virtual_ticks'] >= self.held_from and xp5_frame_ready(frame)]
        if drawn and board.virtual_ticks - self.held_from >= self.settle_ticks:
            self.frame = min(drawn, key=lambda frame: frame['output'])
            return True
        return False

    def last_frame(self):
        return max(self.latest.values(), key=lambda frame: frame['virtual_ticks']) if self.latest else None


def open_board(recipe, update, *, overlays=(), card_files=None, camera_settings=None, boot_rom=None,
               start=None):
    """The recipe's XP5 board for this update with the caller's start overlay, SD card files and boot ROM."""
    from tools.emulator.prepare.xp5 import Xp5Board
    engine = start.engine or recipe.engine if start else recipe.engine
    policy = start.execution_policy or recipe.execution_policy if start else recipe.execution_policy
    quantum = start.quantum or recipe.quantum or 1000 if start else recipe.quantum or 1000
    fixture = {}
    if start and start.power_registers:
        fixture['XT5_POWER_REGISTERS'] = power_environment(start.power_registers)
    if start and start.engine == 'unicorn':
        # The mask ROM starts at EL3. On a Linux host FujiMod would hand the A53 cores over to
        # Dynarmic A64, whose receiving board it then refuses to open for this start.
        fixture['FUJIMOD_XP5_DYNARMIC_A64'] = '0'
    with board_environment(fixture):
        board = Xp5Board(configuration_id=recipe.configuration_id, overlays=tuple(overlays), engine=engine,
                         quantum=quantum, update=update, camera_settings=camera_settings,
                         card_files=card_files, boot_rom=boot_rom, execution_policy=policy)
    return board


def run_until(board, budget, stop_when, patches=None):
    """Advance in observation steps until `stop_when(board)`, a failure or the instruction budget.

    Returns 'stopped', 'failure' or 'limit'.
    """
    origin = board.instructions
    while board.instructions < origin + budget:
        if patches is not None:
            patches.apply(board)
        board.run(min(STEP_INSTRUCTIONS, origin + budget - board.instructions))
        if board.failure is not None:
            return 'failure'
        if stop_when(board):
            return 'stopped'
    return 'limit'


def _png(frame):
    from .execution_stage import xp5_scanout
    return xp5_scanout(frame, frame['virtual_ticks'])


def sd_boot(entry, document, load_map, plan, out, update, *, patches=None, instruction_limit=None, card=None):
    from .emulator_target import APPLICATION_RECIPES
    fid = entry['id']
    recipe, start = APPLICATION_RECIPES[fid], SD_STARTS[fid]
    update_bytes = update.read_bytes()
    placement = None
    if card is None:
        files, source = startup_card(fid, update_bytes), 'fujimod.recovery.build startup'
    else:
        files, source = {name: (card / name).read_bytes() for name in CARD_FILES}, 'prepared SD card files'
        placement = fujimod_image(card, fid, files)
    words, units = card_words(load_map, files['ffboot.bin'], registry.invert(update_bytes)), code_units(load_map)
    rom = registry.boot_rom_path(registry.load(start.boot_rom))
    budget = instruction_limit or recipe.boot_instructions + start.load_instructions
    check = RecCheck(document, plan, recipe.rec_settle_seconds, recipe.rec_system_mode,
                     placement.words if placement is not None else ())
    result = dict(overlay=start.overlay, camera_settings=dict(recipe.camera_settings), instruction_limit=budget,
                  boot_rom=dict(firmware=start.boot_rom, body=start.boot_rom_body,
                                sha256=registry.file_sha256(rom)),
                  card={name: dict(bytes=len(data), sha256=registry.sha256(data)) for name, data in files.items()},
                  card_source=source)
    if start.power_registers:
        result['power_registers'] = {hex(register): value for register, value in start.power_registers}
    with tempfile.TemporaryDirectory(prefix='xp5-sd-card-') as directory:
        paths = {}
        for name, data in files.items():
            paths[name] = Path(directory) / name
            paths[name].write_bytes(data)
        board = open_board(recipe, update, overlays=(start.overlay,), card_files=paths, boot_rom=rom, start=start,
                           camera_settings=dict(recipe.camera_settings) if recipe.storage_profile else None)
        # A recipe that answers the first-start pages by key presses does so here at the same
        # guest times as in its own boot.
        keys = [dict(key=key, pressed_at_ticks=at * TICKS_PER_MS,
                     released_at_ticks=(at + recipe.startup_key_hold_ms) * TICKS_PER_MS)
                for at, key in recipe.startup_keys]
        for press in keys:
            board.input(press['key'], True, at=press['pressed_at_ticks'])
            board.input(press['key'], False, at=press['released_at_ticks'])
        result['startup_keys'] = keys
        def stop_when(current):
            if placement is not None:
                placement.observe(current)
            return check.settled(current)
        try:
            outcome = run_until(board, budget, stop_when, patches)
            if placement is not None:
                result['mods'] = placement.report()
            result.update(outcome=outcome, failure=board.failure, instructions=board.instructions,
                          virtual_ticks=board.virtual_ticks, mode_history=check.history,
                          card_words=read_card_words(board.read_memory, words),
                          units=compare_units(board.read_memory, units, files['ffboot.bin']))
            frame = check.frame or check.last_frame()
            if frame is not None:
                scanout, png = _png(frame)
                (out / ('rec.png' if check.frame else 'last.png')).write_bytes(png)
                result['scanout'] = scanout['value']
        finally:
            board.close()
    reason = (f'execution failure: {result["failure"]}' if result['outcome'] == 'failure' else
              f'REC not reached within {budget} instructions: {check.history[-1] if check.history else None}'
              if result['outcome'] == 'limit' else
              'REC was reached without the SD card image in RAM'
              if not all(word['from_card'] for word in result['card_words']) else
              'code units in RAM differ from the SD card image'
              if not result['units'] or not all(row['equals_card'] for row in result['units']) else
              f'the FujiMod image is not in RAM at REC: {placement.last}'
              if placement is not None and not placement.placed() else None)
    return reason is None, result, reason


def fujimod_image(card, firmware_id, files):
    """The `ModPlacement` of a prepared SD card that `tools.sd_boot.xp5_mods` composed, else None."""
    from tools.sd_boot import xp5_mods
    path = card / 'manifest.json'
    if not path.is_file():
        return None
    record = json.loads(path.read_text())
    if record.get('schema') != xp5_mods.SCHEMA:
        return None
    if record['firmware'] != firmware_id or any(
            registry.sha256(files[name]) != record['files'][name]['sha256'] for name in CARD_FILES):
        raise ValueError(f'{path} describes other SD card files or another firmware')
    return ModPlacement(record)


def updater_keys(inputs, run, start_ticks):
    """Plan one dialog answer per interval, each held for the hold time."""
    pressed = []
    at = start_ticks
    for key in inputs.keys:
        at += run.key_interval_ms * TICKS_PER_MS
        released = at + run.key_hold_ms * TICKS_PER_MS
        pressed.append(dict(key=key, pressed_at_ticks=at, released_at_ticks=released))
    return pressed


def press_updater_key(board, press):
    key = emulator_key(press['key'])
    start = max(board.virtual_ticks, press['pressed_at_ticks'])
    end = start + press['released_at_ticks'] - press['pressed_at_ticks']
    board.input(key, True, at=start)
    board.input(key, False, at=end)
    return dict(press, pressed_at_ticks=start, released_at_ticks=end)


def updater(entry, document, load_map, plan, out, update, *, patches=None, instruction_limit=None):
    from .emulator_target import APPLICATION_RECIPES
    from .state_value import read_field
    fid = entry['id']
    recipe = APPLICATION_RECIPES[fid]
    inputs = recipe.updater
    if inputs is None:
        raise ValueError(f'{fid}: the execution recipe has no checked updater inputs')
    timing = UPDATE_RUNS[fid]
    held = boot_chord(entry, 'firmware_update')
    update_mode = timing.update_mode
    budget = instruction_limit or timing.install_instructions
    # The battery fixture is a host input of the board, read when the power controller is built.
    # So are the erased extents of the installed flash, read when the flash model is built.
    fixture = dict(XT5_POWER_REGISTERS=battery_environment(inputs),
                   XT5_FLASH_ERASED=erased_environment(timing.erased_flash))
    with board_environment(fixture):
        board = open_board(recipe, update, overlays=timing.overlays,
                           card_files={entry['source']['filename']: update},
                           camera_settings=dict(recipe.camera_settings) if recipe.storage_profile else None)
    if not timing.lens:
        board._native.detach_lens()
    history, screens, latest = [], [], {}

    def observe(current):
        mode = read_field(current.read_memory, plan, 'ui_mode')
        if not history or history[-1]['ui_mode'] != mode:
            history.append(dict(instructions=current.instructions, virtual_ticks=current.virtual_ticks, ui_mode=mode))
        for frame in current.scanout_frames():
            latest[frame['output']] = dict(frame, virtual_ticks=current.virtual_ticks)
        return mode

    def screen(name):
        frame = max(latest.values(), key=lambda frame: frame['virtual_ticks']) if latest else None
        if frame is None:
            screens.append(dict(file=None, at_ticks=board.virtual_ticks))
            return
        (out / name).write_bytes(_png(frame)[1])
        screens.append(dict(file=name, at_ticks=frame['virtual_ticks']))

    result = dict(held=held, keys=list(inputs.keys), overlays=list(timing.overlays), lens_mounted=timing.lens,
                  instruction_limit=budget,
                  battery=dict(source=inputs.battery_source, registers=battery_environment(inputs)),
                  erased_flash=[dict(offset=hex(offset), size=hex(size)) for offset, size in timing.erased_flash],
                  card={entry['source']['filename']: entry['source']['sha256']})
    ceiling = board.instructions + budget

    def advance(stop_when):
        return run_until(board, max(ceiling - board.instructions, 0), stop_when, patches)

    def advance_to(tick):
        def reached(current):
            observe(current)
            return current.virtual_ticks >= tick
        return advance(reached)

    try:
        start = board.virtual_ticks
        for key in held:
            board.input(key, True, at=start)
        outcome = advance(lambda current: observe(current) == update_mode)
        if outcome == 'stopped':
            # The update page draws after the mode change; then the chord is released.
            step_outcome = advance_to(board.virtual_ticks + timing.key_interval_ms * TICKS_PER_MS)
            screen('update-page.png')
            if board.failure is not None or step_outcome != 'stopped':
                outcome = 'failure' if board.failure is not None else step_outcome
            else:
                for key in held:
                    board.input(key, False, at=board.virtual_ticks)
                pressed = updater_keys(inputs, timing, board.virtual_ticks)
                result['pressed'] = []
                for number, press in enumerate(pressed, 1):
                    # The screen each answer is given on, captured just before its key.
                    step_outcome = advance_to(press['pressed_at_ticks'])
                    screen(f'dialog-{number}-{press["key"]}.png')
                    if board.failure is not None or step_outcome != 'stopped':
                        outcome = 'failure' if board.failure is not None else step_outcome
                        break
                    if number < len(pressed):
                        result['pressed'].append(press_updater_key(board, press))
        if outcome == 'stopped' and board.failure is None:
            ranges = flash_ranges(load_map)
            image = registry.invert(update.read_bytes())
            bias = load_map['facts']['load_map']['value']['flash_dat_bias']
            flash = open_flash_observer(board, image, bias, timing.erased_flash)
            flash.refresh()
            before = differing_ranges(flash.read, ranges, image, bias)
            first_write = len(flash.writes)
            # The final key has not been queued yet, so the journal boundary
            # remains exact even when advance_to overshoots its target tick.
            result['pressed'].append(press_updater_key(board, pressed[-1]))
            reads_before = flash.reads
            preinstall_erased_reads = ranges_in(
                [(start, size, hex(start)) for start, size in timing.erased_flash],
                [(start, end - start) for start, end in reads_before['ranges']],
            )
            windows, quiet, differing = [], 0, before
            previous_write = first_write
            pending = set(before)
            while board.failure is None and board.instructions < ceiling:
                advance_to(board.virtual_ticks + timing.window_ms * TICKS_PER_MS)
                flash.refresh()
                writes = flash.writes[previous_write:]
                previous_write = len(flash.writes)
                # Previously compared ranges can change only through journaled writes.
                # Recheck the affected ranges when writes pause instead of rereading the image.
                if writes:
                    intervals = merge_intervals((op['offset'], op['offset'] + op['size']) for op in writes)
                    pending.update(ranges_in(ranges, [(start, end - start) for start, end in intervals]))
                elif pending:
                    differing = differing_ranges(
                        flash.read, [item for item in ranges if item[2] in pending], image, bias)
                    pending = set(differing)
                windows.append(dict(at_ticks=board.virtual_ticks, operations=previous_write,
                                    ops_delta=len(writes), differing=differing))
                quiet = quiet + 1 if not writes and not differing else 0
                if before and previous_write > first_write and quiet >= timing.quiet_windows:
                    break
            screen('install-end.png')
            final_differing = differing_ranges(
                flash.read, [item for item in ranges if item[2] in pending], image, bias)
            result.update(flash=dict(medium=flash.medium, reads_before_install=reads_before,
                                     preinstall_erased_reads=preinstall_erased_reads,
                                     differing_before_install=before,
                                     expected_before_install=ranges_in(ranges, timing.erased_flash),
                                     windows=windows, rewritten_ranges=sorted(set(before) - set(final_differing)),
                                     operations_before_install=first_write,
                                     settled=quiet >= timing.quiet_windows,
                                     **write_summary(flash.writes[first_write:], ranges)),
                          firmware_ranges=len(ranges), differing_ranges=final_differing)
        result.update(outcome=outcome, failure=board.failure, instructions=board.instructions,
                      virtual_ticks=board.virtual_ticks, mode_history=history, screens=screens)
    finally:
        board.close()
    reason = (f'execution failure: {result["failure"]}' if result['failure'] is not None else
              f'the update mode {update_mode} was not entered: {history[-1] if history else None}'
              if result['outcome'] != 'stopped' else
              f'the flash differed from the update before the install at {result["flash"]["differing_before_install"]}, '
              f'not at the erased {result["flash"]["expected_before_install"]}'
              if result['flash']['differing_before_install'] != result['flash']['expected_before_install'] else
              'no erased firmware range was programmed after the final confirmation'
              if not result['flash']['programs_written'] or not result['flash']['rewritten_ranges']
              or not set(result['flash']['rewritten_ranges']) <= set(result['flash']['written_ranges']) else
              f'flash differs from the update at {result["differing_ranges"]}' if result['differing_ranges'] else
              f'guest read the erased fixture before confirmation at {result["flash"]["preinstall_erased_reads"]}'
              if result['flash']['preinstall_erased_reads'] else
              'the updater did not reach the required quiet window' if not result['flash']['settled'] else None)
    return reason is None, result, reason


def boot_chord(entry, mode):
    """Emulator key names of the body's catalog `boot.<mode>` chord (each held control's press key)."""
    from .reference_inputs import _physical_controls
    physical = _physical_controls(entry, root=registry.ROOT)
    chord = physical.get('boot', {}).get(mode)
    if chord is None:
        raise ValueError(f'{entry["id"]}: the body catalog has no boot.{mode} chord')
    keys = []
    for hold in chord['hold']:
        if set(hold) != {'id'}:
            raise ValueError(f'Unsupported boot hold {hold}')
        control, _, action = hold['id'].partition('.')
        keys.append(emulator_key(physical['controls'][control]['behavior'][action or 'press']['name']))
    return keys


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('firmware')
    parser.add_argument('stage', choices=STAGES)
    parser.add_argument('--index', type=Path, default=registry.ROOT / '.tools/corpus/families.sqlite')
    parser.add_argument('--update', type=Path,
                        help='original update file, when the registered copy is not materialized')
    parser.add_argument('--out', type=Path, help='fresh ignored result directory')
    parser.add_argument('--instruction-limit', type=int)
    parser.add_argument('--card', type=Path,
                        help='sd-boot-v1-stock-boots-in-emulator: rehearse this directory with a prepared '
                             'marble_init.bin and ffboot.bin instead of the built SD card')
    parser.add_argument('--patch', type=Path, help='emulator-only memory patches; the run is a rehearsal')
    parser.add_argument('--record', action='store_true', help='record the stage result')
    args = parser.parse_args(argv)
    if (args.patch or args.card) and args.record:
        parser.error('a patched run or a prepared SD card is a rehearsal and records nothing')
    if args.card and args.stage != SD_BOOT:
        parser.error('--card applies to sd-boot-v1-stock-boots-in-emulator')
    from .emulator_target import APPLICATION_RECIPES
    from .probe_plan import prepare
    from .reference_inputs import firmware_document
    entry = registry.load(args.firmware)
    recipe = APPLICATION_RECIPES.get(args.firmware)
    if recipe is None or recipe.board != 'xp5':
        parser.error(f'{args.firmware} has no X-Processor 5 execution recipe')
    if recipe.engine == 'hypervisor' and not (args.stage == SD_BOOT and SD_STARTS[args.firmware].engine):
        from . import hvf_python
        hvf_python.reexec('tools.bringup.xp5_install', sys.argv[1:] if argv is None else argv)
    if args.stage == SD_BOOT and args.firmware not in SD_STARTS:
        parser.error(f'{args.firmware} has no SD card start')
    if args.stage == UPDATER and (recipe.updater is None or args.firmware not in UPDATE_RUNS):
        parser.error(f'{args.firmware} has no checked updater inputs')
    update = registered_update(entry, args.update)
    document, plan = firmware_document(entry), prepare(args.firmware, None, args.index)
    load_map = json.loads((entry['_dir'] / 'update-load-map.json').read_text())
    if load_map['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('The located load map belongs to another update')
    out = args.out or registry.ROOT / 'tools/bringup/build' / args.firmware / f'{args.stage}-{uuid4().hex[:12]}'
    out.mkdir(parents=True, exist_ok=False)
    patches = Patches.load(args.patch) if args.patch else None
    started = time.time()
    run = sd_boot if args.stage == SD_BOOT else updater
    try:
        options = dict(card=args.card) if args.stage == SD_BOOT else {}
        passed, result, reason = run(entry, document, load_map, plan, out, update, patches=patches,
                                     instruction_limit=args.instruction_limit, **options)
    except Exception as error:   # a strict refusal or a missed stock milestone
        passed, result, reason = False, {}, f'{type(error).__name__}: {error}'
    result.update(stage=args.stage, firmware_id=args.firmware, passed=passed, reason=reason,
                  update_sha256=entry['source']['sha256'], seconds=round(time.time() - started),
                  interventions=patches.report() if patches else [],
                  counts_as_stage=patches is None and args.card is None)
    (out / 'result.json').write_text(json.dumps(result, indent=2, default=str) + '\n')
    print(json.dumps(dict(output=str(out), passed=passed, reason=reason, seconds=result['seconds'])))
    if args.record:
        from . import progress
        summary = ('failed' if not passed else
                   f'REC at {result["instructions"]} instructions with {len(result["card_words"])} SD card '
                   f'word(s) and {len(result["units"])} code units of ffboot.bin '
                   f'{result["card"]["ffboot.bin"]["sha256"][:16]} in RAM' if args.stage == SD_BOOT else
                   f'{len(result["flash"]["rewritten_ranges"])} of {result["firmware_ranges"]} firmware ranges '
                   f'started erased and were programmed ({result["flash"]["pages_written"]} pages written), '
                   f'all equal the update')
        progress.record(entry, args.stage, 'pass' if passed else 'fail', reason,
                        source=f'tools/bringup/xp5_install.py: {summary}')
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
