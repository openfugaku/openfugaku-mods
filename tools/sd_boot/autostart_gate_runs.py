"""The SD autostart gates (G1 install, G2 autostart, G3 fallback, G4 baseline, G5 uninstall, G6 rescue, G7 check only,
G8 an SD card the patch cannot start, G9 an SD card without room for the backup, G11 a low battery).

Each gate returns a dict with `passed`, the evidence it checked and the instruction counts of its boots. The inputs
(production mod build, flash-loader card) are built into the work directory once. Images for later boots are the stock NOR
with the builder's blocks spliced in, so a gate does not depend on the run of an earlier one; G1 and G5 also compare the NOR
a run left with those blocks.
"""
from __future__ import annotations

import json
import shutil
import struct
import subprocess
import sys
import zlib
from pathlib import Path

from tools.emulator.prepare.card import CardFiles
from tools.sd_boot import autostart_gates as gates
from tools.sd_boot import autostart_message
from tools.sd_boot import xp4_mods, xp4_sd_autostart
from tools.sd_boot.xp4_flash_loader import load_stock

FIRMWARE = 'xt3-511'
MODS = ('decomp/mods/fujimod', 'decomp/mods/aspect-ratio', 'decomp/mods/framing-guideline',
        'decomp/mods/date-folders/xp4', 'decomp/mods/sd-volume-name/xp4', 'decomp/mods/hide-films',
        'decomp/mods/noise-reduction', 'decomp/mods/film-sims', 'decomp/mods/recipes', 'decomp/mods/sd-autostart')
# The X-T3 production set is not an X-E4 target (aspect-ratio, film-sims and recipes
# list other bodies; hide-films needs film-sims). Install and uninstall need fujimod and sd-autostart.
# The X-S10's and X-T4's gates need no more than these two either.
BODY_MODS = {
    'gfx100s-213': ('decomp/mods/fujimod', 'decomp/mods/sd-autostart', 'decomp/mods/internal-data-backup'),
    'xe4-201': ('decomp/mods/fujimod', 'decomp/mods/sd-autostart'),
    'xs10-311': ('decomp/mods/fujimod', 'decomp/mods/sd-autostart'),
    'xt4-212': ('decomp/mods/fujimod', 'decomp/mods/sd-autostart'),
}
BLOCK = 0x20000
INSTALL_LIMIT = 4_000_000_000
# The X-S10's execution clock runs six instructions a tick, so its installer's 5 s wait alone ends at 2.7 G.
# The X-S10, X-T4 and GFX100S also back up internal storage before an install: about 39 G instructions for the 64 MiB on
# the X-S10.
BODY_INSTALL_LIMIT = {'gfx100s-213': 60_000_000_000, 'xs10-311': 60_000_000_000, 'xt4-212': 60_000_000_000}
# Bodies whose stock boot loads its own bytes at the mods' addresses: without the mods, the installer's words there say
# nothing. On the X-S10 that is module 4.
STOCK_USES_REGION = {'xs10-311'}
PHASE_REFUSED = 4  # SdAutostart_Phase_REFUSED: a message why, and FLASH NOT CHANGED
PHASE_BACKUP = 5   # SdAutostart_Phase_BACKUP: BACKING UP INTERNAL DATA
# Bodies whose installer checks the battery and whose board has a fuel gauge: its I2C node and address, and the first of the
# two registers that hold the charge, high byte first. The high byte is about the percentage.
BATTERY_GAUGE = {'xs10-311': ('byte-i2c', 0x36, 4)}
CHARGE_LOW = 0x1800         # the X-S10 reads 19 percent and shows one bar: LOW, the state below half
# Bodies whose gates read the installer's message from the LCD (autostart_message.py): stock presents nothing by itself on
# their still shooting screen, so a message that is only due there is not seen.
LCD_MESSAGE = ('xs10-311',)
KEEP_ON = 'DO NOT TURN OFF THE CAMERA'
STATE_NAMES = {0: 'UNKNOWN', 1: 'STOCK', 2: 'INSTALLED', 3: 'REMOVED', 4: 'UNRECOGNIZED'}


def root():
    from tools import firmware_registry as registry
    return registry.ROOT


def _run(command, log):
    done = subprocess.run(command, cwd=root(), stdout=log.open('w'), stderr=subprocess.STDOUT, check=False)
    if done.returncode:
        raise RuntimeError(f'{command[2:5]} failed, see {log}')


# A finished card and the mod build it came from (`autostart_gates --card DIR --build DIR`): G2, G4 and G10 then boot that
# card's files exactly as they are, instead of a card built here. A gate that needs a setting boots a copy with it.
EXACT = {}


def inputs(work):
    """(mod build directory, flash-loader card directory) for the production mod set with sd-autostart."""
    if EXACT:
        return EXACT['build'], EXACT['card']
    work = Path(work)
    build, card = work / 'mod-build', work / 'card'
    work.mkdir(parents=True, exist_ok=True)
    if not (build / 'manifest.json').is_file():
        _run([sys.executable, '-m', 'tools.sd_boot.xp4_mods', 'build', FIRMWARE, *BODY_MODS.get(FIRMWARE, MODS),
              str(build), '--region', 'located-0'],
             work / 'mod-build.log')
    if not (card / 'ffboot.bin').is_file():
        _run([sys.executable, '-m', 'tools.sd_boot.xp4_mods', 'card', FIRMWARE, str(build), str(card),
              '--loader', 'flash', '--variant', 'production', '--packing', 'none'], work / 'card.log')
    return build, card


def card_with(card, work, name, settings):
    """A copy of `card` whose FUJIMOD/SETTINGS.JSN is `settings` (None: no file)."""
    target = Path(work) / name
    if target.exists():
        shutil.rmtree(target)
    shutil.copytree(card, target)
    if settings is not None:
        (target / 'FUJIMOD').mkdir(exist_ok=True)
        (target / 'FUJIMOD' / 'SETTINGS.JSN').write_text(json.dumps(settings))
    return target


def card_without_first_stage(card, work, name):
    """A card directory the ROM start accepts whose ffinit.bin and ffboot.bin are absent: only the tree remains."""
    target = card_with(card, work, name, None)
    manifest = json.loads((target / 'manifest.json').read_text())
    (target / 'ffinit.bin').unlink()
    (target / 'ffboot.bin').unlink()
    return target, manifest


class Images:
    """The builder's blocks and the NOR image of the stock camera, with the blocks spliced in for the later boots."""

    def __init__(self, blocks, stock):
        self.blocks, self.stock = blocks, stock

    @classmethod
    def build(cls, work):
        work = Path(work)
        work.mkdir(parents=True, exist_ok=True)
        blocks = xp4_sd_autostart.build_blocks(FIRMWARE, root=work / 'stub')
        cached = work / f'stock-{FIRMWARE}.nor'
        if cached.is_file():
            return cls(blocks, cached.read_bytes())
        board = gates.new_board(FIRMWARE, None, buttons_held=False)
        try:
            if getattr(board, 'needs_first_start_dismiss', False):
                # Bodies without a located settings layout initialize runtime NOR journal blocks on
                # first cold boot from an erased 64 MiB flash; capture that settled stock NOR once.
                gates.run_until_rec(board)
                stock = board.nor_medium()
                cached.write_bytes(stock)
                return cls(blocks, stock)
            return cls(blocks, board.nor_medium())
        finally:
            board.native.close()

    def with_block(self, name):
        image = bytearray(self.stock)
        image[:BLOCK] = getattr(self.blocks, name)
        return bytes(image)


def symbols(build):
    manifest = json.loads((Path(build) / 'manifest.json').read_text())
    return {name: int(value, 16) for name, value in manifest['symbols'].items()}


def word(board, address):
    return struct.unpack('<I', bytes(board.read_memory(address, 4)))[0]


def autostart_state(board, table):
    return dict(runs=word(board, table['SdAutostart_runs']), result=struct.unpack(
        '<i', bytes(board.read_memory(table['SdAutostart_result'], 4)))[0],
        before=word(board, table['SdAutostart_before']), after=word(board, table['SdAutostart_after']))


def install_limit():
    """The instruction count by which the installer must have finished on this body."""
    return BODY_INSTALL_LIMIT.get(FIRMWARE, INSTALL_LIMIT)


def finished(table, seen=None):
    """The installer has stored its outcome: it writes before, after and result when the flash work returns. `seen` gets
    the count of the first slice after which it had started."""
    def condition(board):
        state = autostart_state(board, table)
        if seen is not None and state['runs'] == 1:
            seen.setdefault('started', board.instructions)
        return state['runs'] == 1 and (state['after'] != 0 or state['result'] != 0)
    return condition


def wait_for_report(board, limit=1_000_000_000):
    """Run on until the final status file (its AFTER line) is on the SD card, at least 50 M instructions and at most
    `limit`. A whole release has more SD card work than a gate's own card. The gate then judges what is there."""
    end = board.instructions + limit
    gates.run_for(board, 50_000_000)
    while board.instructions < end and b'AFTER ' not in (gates.card_file(board, gates.STATUS) or b''):
        gates.run_for(board, 50_000_000)


def watch_message(board, image):
    """The LCD against the flash writes from now on, None on a body whose gates do not read it."""
    return autostart_message.Watch(board, image) if FIRMWARE in LCD_MESSAGE else None


def message_result(board, table, watch, working, outcome):
    """{'message': evidence} once the message has gone, {} on a body whose gates do not read the LCD."""
    if watch is None:
        return {}
    gates.run_until(board, lambda b: word(b, table['SdAutostart_phase']) == 0, install_limit())
    gates.run_for(board, 500_000_000)           # stock's pass without the message is presented a little later
    return dict(message=watch.result(working, outcome))


def message_passed(shown):
    return all(row['passed'] for row in shown.values())


def backup_files(board):
    """{name: bytes} of the files in the SD card's BACKUP folder."""
    view = CardFiles.for_board(board)
    folder = next((entry for entry in view.tree()['entries'] if entry['name'].upper() == 'BACKUP'), None)
    return {entry['name'].upper(): bytes(view.read(entry['path'])) for entry in (folder or {}).get('children', ())}


def _storage_defines(target):
    """Read FM_INTERNAL_STORAGE_{BASE,BYTES,UNREAD_TAIL_BYTES} from target JSON defines or its C target header."""
    import re
    defined = target.get('defines') or {}
    header_text = ''
    if target.get('header'):
        header = root() / target['header']
        if header.is_file():
            header_text = header.read_text()
    values = {}
    for name in ('BASE', 'BYTES', 'UNREAD_TAIL_BYTES'):
        macro = 'FM_INTERNAL_STORAGE_' + name
        if macro in defined:
            values[name] = int(str(defined[macro]).rstrip('uUlL'), 0)
            continue
        match = re.search(rf'^\s*#define\s+{macro}\s+(0x[0-9a-fA-F]+|\d+)[uUlL]*\b', header_text, re.M)
        values[name] = int(match.group(1), 0) if match else 0
    return values


def backup_difference(files, storage, target):
    """What is wrong with the SD card's one backup of `storage` on `target`, or None. The image is the whole internal
    storage: `storage`, which the board ends where the update does, then the erased rest, with the end that stock's reader
    refuses filled with 0xa5. The receipt names its checksum and the bytes that were not read."""
    defines = _storage_defines(target)
    base, size, tail = defines['BASE'], defines['BYTES'], defines['UNREAD_TAIL_BYTES']
    images = {name: data for name, data in files.items() if name.endswith('.IMG')}
    if len(images) != 1:
        return f'{len(images)} backups: {sorted(files)}'
    (name, image), = images.items()
    expected = storage.ljust(size, b'\xff')[:size - tail] + b'\xa5' * tail
    if len(image) != len(expected):
        return f'{name} has {len(image)} bytes, not {len(expected)}'
    if image != expected:
        pages = [at for at in range(0, len(image), 4096) if image[at:at + 4096] != expected[at:at + 4096]]
        first = next(at for at in range(pages[0], pages[0] + 4096) if image[at] != expected[at])
        return (f'{name} differs in {len(pages)} pages of 4 KiB from {pages[0]:#x} to {pages[-1]:#x}; at {first:#x} '
                f'{image[first:first + 16].hex()}, not {expected[first:first + 16].hex()}')
    receipt = files.get(name.replace('.IMG', '.TXT'), b'').decode('ascii', 'replace')
    for line in (f'\nCRC32={zlib.crc32(image):08x}', *([f'\nNOT_READ=0x{base + size - tail:08x}'] if tail else ())):
        if line not in receipt:
            return f'the receipt lacks {line.strip()}: {receipt!r}'
    return None


BACKUP_DONE, BACKUP_FAILED = 4, 5    # enum FM_InternalBackupState (internal-data-backup/xpp/backup.h)


def watch_backup(board, table, stock):
    """Run until the backup has ended, looking at the whole NOR after every slice: when each part of it was seen."""
    seen = dict(started_on_stock_flash=False, flash_unchanged_until_it_ended=True, ended_without_an_error=False)

    def ended(board):
        state = word(board, table['FM_InternalBackup_status'])
        if state in (BACKUP_DONE, BACKUP_FAILED) and word(board, table['SdAutostart_phase']) == PHASE_BACKUP:
            seen['ended_without_an_error'] = state == BACKUP_DONE
            seen['ended_at'] = board.instructions
            seen['flash_unchanged_until_it_ended'] &= board.nor_medium() == stock
            return True
        if autostart_state(board, table)['result']:
            return True
        same = board.nor_medium() == stock
        seen['flash_unchanged_until_it_ended'] &= same
        if state:
            seen['started_on_stock_flash'] |= same
            seen.setdefault('started_at', board.instructions)
        return False
    gates.run_until(board, ended, install_limit())
    return seen


def g1(work):
    """Install: ROM start with the buttons held, REC, the 5 s timer, on some bodies the backup (the NOR is still stock when
    it has ended, and the SD card then holds it), the patched block in the NOR, the status file."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    card = card_with(card, work, 'card-install', {'sd_autostart': {'enabled': True}})
    board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=images.stock)
    try:
        rec = gates.run_until_rec(board)
        watch, backup = watch_message(board, images.stock), {}
        # Linked where an install backs up internal storage first (decomp/mods/sd-autostart/sd_autostart_backup.c).
        if 'FM_InternalBackup_status' in table:
            backup = watch_backup(board, table, images.stock)
        done = gates.run_until(board, finished(table), install_limit())
        status = autostart_state(board, table)
        wait_for_report(board)
        nor = board.nor_medium()
        report = gates.card_file(board, gates.STATUS)
        if backup:
            difference = backup_difference(backup_files(board), images.stock, xp4_mods.load_target(FIRMWARE))
            backup.update(image_matches=difference is None, **({'difference': difference} if difference else {}))
        shown = message_result(board, table, watch, ['INSTALLING AUTOSTART', KEEP_ON], ['AUTOSTART INSTALLED'])
        return dict(passed=all(backup.values()) and message_passed(shown)
                    and nor[:BLOCK] == images.blocks.patched and nor == images.with_block('patched')
                    and status['result'] == 0 and status['after'] == 2
                    and report is not None and b'AFTER INSTALLED' in report and b'RESULT 0' in report,
                    rec_instructions=rec, run_instructions=done, final_instructions=board.instructions,
                    autostart=status, status_file=None if report is None else report.decode('ascii', 'replace'),
                    backup=backup, **shown, nor_block0_is_patched=nor[:BLOCK] == images.blocks.patched,
                    nor_equals_stock_with_patched_block=nor == images.with_block('patched'))
    finally:
        board.native.close()


STUB_RUN_ADDRESS = 0xfff1e000


def stub_ran(board, images):
    """The stub copies its image to SRAM before anything else, so those bytes there show that core 0 entered it."""
    stub = images.blocks.stub
    return bytes(board.read_memory(STUB_RUN_ADDRESS, len(stub.code) - stub.entry_size)) == stub.code[stub.entry_size:]


def mods_loaded(board, table, build):
    """The installer's generated image is in RAM only when ffboot.bin loaded the mod region and its data: its first word
    is the block size the generator wrote."""
    return word(board, table['SdAutostart_image']) == BLOCK


def row_state(board, table):
    """What BOOT SETUP shows: -1 until the installer's timer has read block 0, then 0 MANUAL or 1 AUTOMATIC."""
    return struct.unpack('<i', bytes(board.read_memory(table['SdAutostart_installedState'], 4)))[0]


def rec_boot(card, storage_image, *, buttons_held, table, images, settle=20_000_000, limit=1_500_000_000,
             with_mods=False):
    """One boot to REC and `settle` more instructions (`with_mods`: counted from the time the installer's timer has read
    block 0, when it would also start a change); the evidence of what ran. The board is closed before returning.

    `autostart` is None on a body of STOCK_USES_REGION when the mods are not loaded."""
    board = gates.new_board(FIRMWARE, card, buttons_held=buttons_held, storage_image=storage_image)
    try:
        rec = gates.run_until_rec(board, limit)
        if with_mods:
            gates.run_until(board, lambda b: row_state(b, table) >= 0, install_limit())
        gates.run_for(board, settle)
        loaded = mods_loaded(board, table, None)
        readable = loaded or FIRMWARE not in STOCK_USES_REGION
        return dict(rec_instructions=rec, final_instructions=board.instructions, stub_ran=stub_ran(board, images),
                    mods_loaded=loaded, autostart=autostart_state(board, table) if readable else None,
                    row_state=row_state(board, table) if loaded else None, nor=board.nor_medium(),
                    status_file=gates.card_file(board, gates.STATUS))
    finally:
        board.native.close()


def installer_idle(run):
    """Whether a boot without the mods ran no installer: its run counter is zero, or, on a body whose stock boot puts its
    own bytes there, it wrote no status file. Every caller also checks that the mods are not loaded and the whole NOR."""
    if FIRMWARE in STOCK_USES_REGION:
        return run['status_file'] is None
    return run['autostart']['runs'] == 0


def g2(work):
    """Autostart: the patched NOR, buttons not held: the stub loads ffboot.bin, the mods run and BOOT SETUP reads AUTOMATIC."""
    return mods_start(work, 'patched', buttons_held=False)


def mods_start(work, block, *, buttons_held):
    """A start of the mods from the card as it is, on the NOR with `block`: the row shows its state and the installer does
    nothing, long enough after the time it would have started."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    image = images.with_block(block)
    run = rec_boot(card, image, buttons_held=buttons_held, table=table, images=images, settle=500_000_000, with_mods=True)
    report, unchanged = run['status_file'], run['nor'] == image
    passed = (run['stub_ran'] == (block == 'patched') and run['mods_loaded'] and unchanged and report is None
              and run['autostart']['runs'] == 0 and run['row_state'] == (1 if block == 'patched' else 0))
    return dict(passed=bool(passed), stub_ran=run['stub_ran'], mods_loaded=run['mods_loaded'], autostart=run['autostart'],
                row_state=run['row_state'], status_file=None if report is None else report.decode('ascii', 'replace'),
                rec_instructions=run['rec_instructions'], final_instructions=run['final_instructions'],
                nor_unchanged=unchanged)


def g3(work):
    """Fallback: the patched NOR, buttons not held, with no ffinit.bin or ffboot.bin on the card, and with no card."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    bare, _ = card_without_first_stage(card, work, 'card-bare')
    result = dict(passed=True)
    for name, directory in (('no_first_stage_files', bare), ('no_card', None)):
        run = rec_boot(directory, images.with_block('patched'), buttons_held=False, table=table, images=images)
        stock = (run['stub_ran'] and not run['mods_loaded'] and installer_idle(run)
                 and run['nor'] == images.with_block('patched'))
        result[name] = dict(passed=bool(stock), stub_ran=run['stub_ran'], mods_loaded=run['mods_loaded'], autostart=run['autostart'],
                            rec_instructions=run['rec_instructions'], final_instructions=run['final_instructions'])
        result['passed'] = result['passed'] and bool(stock)
    return result


def g4(work):
    """Baseline: the stock NOR, buttons not held, with and without the card: stock REC and the stub never entered."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    result = dict(passed=True)
    for name, directory in (('card', card), ('no_card', None)):
        run = rec_boot(directory, images.stock, buttons_held=False, table=table, images=images)
        stock = (not run['stub_ran']) and not run['mods_loaded'] and installer_idle(run) and run['nor'] == images.stock
        result[name] = dict(passed=bool(stock), stub_ran=run['stub_ran'], mods_loaded=run['mods_loaded'], autostart=run['autostart'],
                            rec_instructions=run['rec_instructions'], final_instructions=run['final_instructions'])
        result['passed'] = result['passed'] and bool(stock)
    return result


def g5(work):
    """Uninstall: the patched NOR, buttons held, enabled:false: the NOR equals the uninstalled image; then stock REC."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    card = card_with(card, work, 'card-uninstall', {'sd_autostart': {'enabled': False}})
    board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=images.with_block('patched'))
    try:
        rec = gates.run_until_rec(board)
        watch = watch_message(board, images.with_block('patched'))
        done = gates.run_until(board, finished(table), install_limit())
        status = autostart_state(board, table)
        wait_for_report(board)
        nor = board.nor_medium()
        report = gates.card_file(board, gates.STATUS)
        shown = message_result(board, table, watch, ['REMOVING AUTOSTART', KEEP_ON], ['AUTOSTART REMOVED'])
    finally:
        board.native.close()
    removed = nor == images.with_block('uninstalled') and status['result'] == 0 and status['after'] == 3
    after = rec_boot(card, nor, buttons_held=False, table=table, images=images)
    stock = (not after['stub_ran']) and (not after['mods_loaded']) and installer_idle(after)
    if FIRMWARE in STOCK_USES_REGION:
        stock = stock and after['nor'] == nor
    return dict(passed=bool(removed and stock and message_passed(shown)),
                nor_is_uninstalled=nor == images.with_block('uninstalled'),
                autostart=status, status_file=None if report is None else report.decode('ascii', 'replace'),
                run_instructions=done, rec_instructions=rec, **shown,
                next_boot=dict(stub_ran=after['stub_ran'], mods_loaded=after['mods_loaded'], autostart=after['autostart'],
                               rec_instructions=after['rec_instructions'], final_instructions=after['final_instructions']))


RESCUE_MODS = ('decomp/mods/fujimod', 'decomp/mods/sd-autostart')
SUBSECTOR = 0x1000
# A normal power-on of the damaged block gets this far without reaching REC (a stock boot reaches it by ~110 M).
DAMAGED_LIMIT = 400_000_000


def rescue_inputs(work):
    """(mod build, rescue SD card directory): fujimod and sd-autostart, the setup FFINIT, restore and FUJIMOD/BLOCK0.BIN."""
    work = Path(work)
    build, card = work / 'rescue-build', work / 'rescue-card'
    work.mkdir(parents=True, exist_ok=True)
    if not (build / 'manifest.json').is_file():
        _run([sys.executable, '-m', 'tools.sd_boot.xp4_mods', 'build', FIRMWARE, *RESCUE_MODS, str(build),
              '--region', 'located-0'], work / 'rescue-build.log')
    if not (card / 'ffboot.bin').is_file():
        _run([sys.executable, '-m', 'tools.sd_boot.xp4_mods', 'card', FIRMWARE, str(build), str(card),
              '--loader', 'flash', '--variant', 'production', '--packing', 'none', '--sd-autostart', 'rescue'], work / 'rescue-card.log')
    return build, card


def interrupted_install(images):
    """The NOR a power loss inside the install's one erase leaves: the stub written, subsector 0 erased."""
    image = bytearray(images.with_block('patched'))
    image[:SUBSECTOR] = b'\xff' * SUBSECTOR
    return bytes(image)


def normal_boot_reaches_rec(storage_image, limit):
    """Whether a normal power-on (buttons not held, no SD card) of `storage_image` reaches REC within `limit`."""
    board = gates.new_board(FIRMWARE, None, buttons_held=False, storage_image=storage_image)
    try:
        try:
            return dict(rec=True, instructions=gates.run_until_rec(board, limit))
        except (TimeoutError, RuntimeError) as stopped:
            return dict(rec=False, instructions=board.instructions, stopped=str(stopped)[:200])
    finally:
        board.native.close()


def g6(work):
    """Rescue: the NOR of an interrupted install (stub written, subsector 0 erased). A normal power-on does not reach
    REC; the rescue SD card's button-chord boot reaches REC and writes the stock block 0 back; then a normal power-on
    with no SD card is the stock camera."""
    build, card = rescue_inputs(work)
    table, images = symbols(build), Images.build(work)
    broken, seen = interrupted_install(images), {}
    damaged = normal_boot_reaches_rec(broken, DAMAGED_LIMIT)
    board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=broken)
    try:
        rec = gates.run_until_rec(board)
        watch = watch_message(board, broken)
        done = gates.run_until(board, finished(table, seen), install_limit())
        status = autostart_state(board, table)
        wait_for_report(board)
        nor = board.nor_medium()
        report = gates.card_file(board, gates.STATUS)
        shown = message_result(board, table, watch, ['RESTORING FLASH', KEEP_ON], ['FLASH RESTORED'])
    finally:
        board.native.close()
    restored = (nor == images.stock and status['result'] == 0 and status['before'] == 4 and status['after'] == 1
                and report is not None and b'BEFORE UNRECOGNIZED' in report and b'AFTER STOCK' in report
                and b'RESULT 0' in report)
    after = rec_boot(None, nor, buttons_held=False, table=table, images=images)
    stock = (not after['stub_ran']) and (not after['mods_loaded']) and after['nor'] == images.stock
    return dict(passed=bool(not damaged['rec'] and restored and stock and message_passed(shown)),
                damaged_normal_boot=damaged,
                nor_is_stock=nor == images.stock, nor_block0_is_stock=nor[:BLOCK] == images.blocks.stock,
                autostart=status, status_file=None if report is None else report.decode('ascii', 'replace'),
                **shown, rec_instructions=rec, installer_started=seen.get('started'), run_instructions=done,
                next_boot=dict(stub_ran=after['stub_ran'], mods_loaded=after['mods_loaded'],
                               rec_instructions=after['rec_instructions'], final_instructions=after['final_instructions']))


def g7(work):
    """Check only: {"check": true} classifies block 0 and reports it on the stock and on the patched NOR, and writes no
    flash: the whole NOR is the one the boot started from."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    card = card_with(card, work, 'card-check', {'sd_autostart': {'check': True}})
    result = dict(passed=True)
    for name, state, text in (('stock', 1, b'STOCK'), ('patched', 2, b'INSTALLED'), ('uninstalled', 3, b'REMOVED')):
        image = images.with_block(name)
        board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=image)
        try:
            rec = gates.run_until_rec(board)
            done = gates.run_until(board, finished(table), install_limit())
            status = autostart_state(board, table)
            wait_for_report(board)
            unchanged = board.nor_medium() == image
            report = gates.card_file(board, gates.STATUS)
        finally:
            board.native.close()
        reported = report == b'BEFORE ' + text + b'\r\nAFTER ' + text + b'\r\nRESULT 0\r\n'
        passed = unchanged and reported and status == dict(runs=1, result=0, before=state, after=state)
        result[name] = dict(passed=bool(passed), autostart=status, nor_unchanged=unchanged, rec_instructions=rec,
                            run_instructions=done,
                            status_file=None if report is None else report.decode('ascii', 'replace'))
        result['passed'] = result['passed'] and bool(passed)
    return result


def full_card(build, work):
    """The full card of `build`: the boot ROM loads it with the buttons held, the patch does not start it."""
    card = Path(work) / 'card-full'
    if not (card / 'ffboot.bin').is_file():
        _run([sys.executable, '-m', 'tools.sd_boot.xp4_mods', 'card', FIRMWARE, str(build), str(card),
              '--loader', 'full', '--sd-card-read', 'rom'], Path(work) / 'card-full.log')
    return card


def g8(work):
    """An SD card the patch cannot start, the full card: with `enabled: true` nothing is written, the message shows, and
    the status file and the setting say so. Then `enabled: false` with the same card still removes the patch."""
    build, _ = inputs(work)
    table, images = symbols(build), Images.build(work)
    full, result = full_card(build, work), {}
    for name, enabled, start, end in (('install', True, 'stock', 'stock'), ('remove', False, 'patched', 'uninstalled')):
        card = card_with(full, work, f'card-full-{name}', {'sd_autostart': {'enabled': enabled}})
        board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=images.with_block(start))
        try:
            rec = gates.run_until_rec(board)
            done = gates.run_until(board, finished(table), install_limit())
            status, phase = autostart_state(board, table), word(board, table['SdAutostart_phase'])
            gates.run_until(board, lambda b: word(b, table['SdAutostart_phase']) == 0, install_limit())
            wait_for_report(board)
            nor = board.nor_medium()
            report, settings = gates.card_file(board, gates.STATUS), gates.card_file(board, gates.SETTINGS)
            shown = struct.unpack('<i', bytes(board.read_memory(table['SdAutostart_installedState'], 4)))[0]
        finally:
            board.native.close()
        result[name] = dict(nor_as_expected=nor == images.with_block(end), autostart=status, phase=phase, row_state=shown,
                            status_file=None if report is None else report.decode('ascii', 'replace'),
                            # The settings library drops an empty section from the file.
                            setting=json.loads(settings).get('sd_autostart', {}) if settings else None,
                            rec_instructions=rec, run_instructions=done)
    install, remove = result['install'], result['remove']
    install['passed'] = (install['nor_as_expected'] and install['phase'] == PHASE_REFUSED and install['row_state'] == 0
                         and install['autostart'] == dict(runs=1, result=-16, before=1, after=1) and install['setting'] == {}
                         and install['status_file'] == 'BEFORE STOCK\r\nAFTER STOCK\r\nRESULT -16\r\n'
                         'SD CARD CANNOT START BY ITSELF. NOTHING WAS CHANGED.\r\n')
    remove['passed'] = (remove['nor_as_expected'] and remove['autostart'] == dict(runs=1, result=0, before=2, after=3)
                        and remove['setting'] == {'enabled': False})
    return dict(passed=install['passed'] and remove['passed'], **result)


def without_room(medium, free_bytes):
    """`medium` with all but the first `free_bytes` of its free clusters marked used, as on an SD card full of pictures."""
    start = struct.unpack_from('<I', bytes(medium.sector(0)), 454)[0]
    boot = bytes(medium.sector(start))
    per_cluster, reserved, copies = boot[13], struct.unpack_from('<H', boot, 14)[0], boot[16]
    total, fat_sectors, information = (struct.unpack_from(code, boot, at)[0] for code, at in
                                       (('<I', 32), ('<I', 36), ('<H', 48)))
    fat = start + reserved
    clusters = (total - reserved - copies * fat_sectors) // per_cluster
    table = bytearray(b''.join(bytes(medium.sector(fat + index)) for index in range(fat_sectors)))
    left = keep = free_bytes // (per_cluster * 512)
    for cluster in range(2, clusters + 2):
        if struct.unpack_from('<I', table, cluster * 4)[0]:
            continue
        if left:
            left -= 1
        else:
            struct.pack_into('<I', table, cluster * 4, 0x0fffffff)
    if left:
        raise ValueError('The SD card has less room than that already')
    for copy in range(copies):
        medium.write_sectors(fat + copy * fat_sectors, bytes(table))
    sector = bytearray(medium.sector(start + information))
    struct.pack_into('<I', sector, 488, keep)
    medium.write_sectors(start + information, bytes(sector))
    return medium


def set_charge(board, charge, firmware_id=None):
    """The charge word the body's fuel gauge answers with from now on."""
    node, address, register = BATTERY_GAUGE[firmware_id or FIRMWARE]
    for offset, value in enumerate(charge.to_bytes(2, 'big')):
        board.native.byte_i2c_register_input(node, address, register + offset, value)


def g9(work):
    """An SD card without room for the backup, on a body that makes one: with `enabled: true` nothing is written to the
    NOR and the message shows."""
    build, card = inputs(work)
    table, images = symbols(build), Images.build(work)
    card = card_with(card, work, 'card-install', {'sd_autostart': {'enabled': True}})
    board = gates.new_board(FIRMWARE, card, buttons_held=True)
    try:
        medium = without_room(board.card_medium(0), 16 << 20)
    finally:
        board.native.close()
    board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=images.stock, medium=medium)
    try:
        rec = gates.run_until_rec(board)
        done = gates.run_until(board, finished(table), install_limit())
        status, phase = autostart_state(board, table), word(board, table['SdAutostart_phase'])
        blocks = word(board, table['FM_InternalBackup_status'] + 4)
        gates.run_until(board, lambda b: word(b, table['SdAutostart_phase']) == 0, install_limit())
        wait_for_report(board)
        nor = board.nor_medium()
        report, settings = gates.card_file(board, gates.STATUS), gates.card_file(board, gates.SETTINGS)
        shown = struct.unpack('<i', bytes(board.read_memory(table['SdAutostart_installedState'], 4)))[0]
        final = board.instructions
    finally:
        board.native.close()
    return dict(passed=nor == images.stock and phase == PHASE_REFUSED and shown == 0 and 0 < blocks < 512
                and status == dict(runs=1, result=-17, before=1, after=1),
                nor_unchanged=nor == images.stock, autostart=status, phase=phase, row_state=shown, backup_blocks=blocks,
                status_file=None if report is None else report.decode('ascii', 'replace'),
                settings=None if settings is None else settings.decode('ascii', 'replace'),
                rec_instructions=rec, run_instructions=done, final_instructions=final)


def g10(work):
    """First start: the stock NOR, buttons held, the card as it is: the mods run, nothing is installed and BOOT SETUP reads
    MANUAL. A release's card must pass: only the owner's choice in BOOT SETUP may install."""
    return mods_start(work, 'stock', buttons_held=True)


def g11(work):
    """A low battery, on a body that checks it: an install, after its complete backup, and a removal write nothing to the
    NOR, and the message, the status file, the setting and the row say so."""
    build, plain = inputs(work)
    table, images, result = symbols(build), Images.build(work), {}
    for name, enabled, block, state, text in (('remove', False, 'patched', 2, 'INSTALLED'),
                                              ('install', True, 'stock', 1, 'STOCK')):
        card, image = card_with(plain, work, f'card-low-{name}', {'sd_autostart': {'enabled': enabled}}), images.with_block(block)
        board = gates.new_board(FIRMWARE, card, buttons_held=True, storage_image=image)
        try:
            set_charge(board, CHARGE_LOW)
            rec = gates.run_until_rec(board)
            watch = watch_message(board, image)
            backup = watch_backup(board, table, image) if enabled else {}
            done = gates.run_until(board, finished(table), install_limit())
            status, phase = autostart_state(board, table), word(board, table['SdAutostart_phase'])
            battery = board.read_memory(int(xp4_mods.load_target(FIRMWARE)['symbols']['battery_level'], 0), 1)[0]
            gates.run_until(board, lambda b: word(b, table['SdAutostart_phase']) == 0, install_limit())
            wait_for_report(board)
            shown_text = message_result(board, table, watch, None, ['CHARGE THE BATTERY FIRST', 'FLASH NOT CHANGED'])
            unchanged = board.nor_medium() == image
            report, settings = gates.card_file(board, gates.STATUS), gates.card_file(board, gates.SETTINGS)
            shown = row_state(board, table)
        finally:
            board.native.close()
        setting = json.loads(settings).get('sd_autostart', {}) if settings else None
        report = None if report is None else report.decode('ascii', 'replace')
        passed = (unchanged and message_passed(shown_text) and all(backup.values()) and phase == PHASE_REFUSED
                  and shown == int(not enabled) and setting == {}
                  and status == dict(runs=1, result=-18, before=state, after=state)
                  and report == f'BEFORE {text}\r\nAFTER {text}\r\nRESULT -18\r\n'
                  'CHARGE THE BATTERY FIRST. NOTHING WAS CHANGED.\r\n')
        result[name] = dict(passed=bool(passed), nor_unchanged=unchanged, battery_level=battery, autostart=status, phase=phase,
                            row_state=shown, status_file=report, setting=setting, backup=backup, **shown_text,
                            rec_instructions=rec, run_instructions=done)
    return dict(passed=all(run['passed'] for run in result.values()), **result)
