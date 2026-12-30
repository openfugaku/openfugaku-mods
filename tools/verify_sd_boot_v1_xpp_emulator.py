#!/usr/bin/env python3
"""Boot an X-Processor Pro body from FujiMod's SD card on the XPP graph board.

FujiMod's recovery builder makes `ffsys.bin` and `ffboot.bin` from the
registered update. The board then starts as the F+D boot ROM leaves it: the
whole `ffboot.bin` at RAM 0, core 0 at 0, core 1 waiting for the stage-2
wake SGI (`tools.emulator.prepare.xpp.card_definition`). The run is strict:
any undeclared device access fails it. It passes when the firmware reaches
REC, as in a flash start with the same settings, and the LCD output shows a
drawn frame.

    python tools/verify_sd_boot_v1_xpp_emulator.py --out .tools/sd-boot/xt20-graph
    python tools/verify_sd_boot_v1_xpp_emulator.py --card DIR --out ...   # an existing card
    python tools/verify_sd_boot_v1_xpp_emulator.py --out ... --record     # write progress/sd-boot-v1-stock-boots-in-emulator

By default the run starts after the boot ROM's card read, at the hand-off the
ROM leaves behind, so it measures the loader and the firmware it patches. Pass
`--cold` to start both cores at the captured Agate ROM's reset vector instead:
the ROM then configures the SD card, reads `ffsys.bin` into its workspace at
`0xfff0d000` and loads `ffboot.bin` itself, and the run stops at its hand-off
with the card traffic that phase spent. Add `--to-rec` to resume the RAM image
the ROM leaves on the body graph with the mask ROM mapped, so a loader's ROM file
calls run Agate and the stock firmware comes from the modeled NOR flash, and run
to REC. The SD boot v2 loader card (`tools.sd_boot.xpp_sd_boot_v2_loader`, with an
optional `FMPATCH.BIN`) starts this way:

    python tools/verify_sd_boot_v1_xpp_emulator.py --firmware xh1-215 --cold --to-rec \
        --card CARD --setting pairing=done --out ...

This is software evidence for the card image under declared devices; it does
not show that a camera boots the card. No camera I/O.
"""
import argparse
import atexit
from collections import OrderedDict
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import struct
import sys
from threading import current_thread, main_thread
import time
from tools import stock_facts

ROOT = Path(__file__).resolve().parents[1]

MARKER_LOG = {'xt20-211': 0x10844f8}   # seg5 trace-marker log: count at +0x20, 12-byte entries
SETTINGS = {'setup': 'done', 'language': 'en'}
_READY_LIMIT = 3
_ready_boards = OrderedDict()
_FRAME_STEP = 1_000_000


def card_files(firmware_id, card):
    from fujimod import recovery
    from tools import firmware_registry as registry
    if card is not None:
        return {name: (card / name).read_bytes() for name in ('ffsys.bin', 'ffboot.bin')}
    source = registry.source_path(registry.load(firmware_id)).read_bytes()
    files = recovery.build(firmware_id, source)
    return {name: files[name] for name in ('ffsys.bin', 'ffboot.bin')}


def markers(board, log):
    count = struct.unpack('<I', bytes(board.read_memory(log + 0x20, 4, 0)))[0]
    data = bytes(board.read_memory(log + 0x24, 12 * count, 0))
    return [struct.unpack_from('<I', data, 12 * i)[0] for i in range(count)]


def boot_diagnostics(board, ui_mode):
    """A stalled guest may handle a CPU abort without setting board.failure."""
    from fujimod.emulator.registers import NAMES
    cores = []
    for cpu in board.cpus:
        state = {name: hex(cpu.reg_read(NAMES[name]))
                 for name in ('pc', 'lr', 'sp', 'cpsr', 'spsr')}
        for name, crn, opc2 in (('dfsr', 5, 0), ('dfar', 6, 0), ('ifsr', 5, 1), ('ifar', 6, 2)):
            state[name] = hex(cpu.cpr_read(15, 0, crn, 0, opc2, 0, False))
        cores.append(state)
    return dict(instructions=board.instructions, mode=board.read_memory(ui_mode, 1, 0)[0],
                failure=board.failure, cores=cores)


def _take_frames(board):
    for output, sequence, width, height, rgba in board.native.take_frames():
        board.latest_frames[output] = (sequence, width, height, bytes(rgba))


# The points the Agate ROM reaches while it prepares the card and hands the
# loader to RAM 0; `instruction_points` reports the hand-off as (0, 0).
COLD_WATCH = (0, 0xfff001e8, 0xfff0028c, 0xfff002ac, 0xfff01888, 0xfff02548,
              0xf0000010, 0xf0000030, 0xf0001000, 0xfff0d000)


def cold_card_files(card):
    """The card's own files, with the two files the ROM looks up in upper case."""
    files = {}
    for path in sorted(Path(card).rglob('*')):
        if not path.is_file():
            continue
        name = path.relative_to(card).as_posix()
        files[name.upper() if name in ('ffboot.bin', 'ffsys.bin') else name] = path.read_bytes()
    return files


def cold_boot(firmware_id, card, limit=200_000_000, step=1_000_000):
    """Run the captured Agate ROM over an existing card until it hands over.

    The ROM reads the card through the modeled SD host, so `card_reads` is the
    traffic the card itself costs before any FujiMod code runs. The graph is the
    one `tools.sd_boot.test_xpp_sd_autostart` qualifies, with the boot
    controller's card selector chosen and no body controls.
    """
    from fujimod.emulator.board import make_board
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import cold_card_definition
    files = cold_card_files(card)
    definition, assets = cold_card_definition(resolve_boot(firmware_id), files)
    board = make_board(definition, assets)
    board.set_execution_policy('interactive')
    board.session.input_level('sd-strap', True)
    board.native.instruction_points(0, [0])
    board.native.watch_pcs(sorted(COLD_WATCH))
    handoff, failure = None, None
    try:
        while board.instructions < limit:
            board.run(step)
            if board.failure is not None:
                failure = board.failure
                break
            if board.native.instruction_event() == (0, 0):
                handoff = dict(instructions=board.instructions, virtual_ticks=board.virtual_ticks)
                break
    except Exception as error:   # a strict refusal from a modeled device
        failure = f'{type(error).__name__}: {error}'
    host = json.loads(board.native.device_states('xpp-sd'))[0]['host']
    result = dict(handoff=handoff, failure=failure, instructions=board.instructions,
                  virtual_ticks=board.virtual_ticks, card_reads=host['reads'],
                  card=host['card'], cores=[hex(cpu.reg_read('Pc')) for cpu in board.cpus])
    return board, result


# The mask ROM the loader's file calls run, and the two loader records the run reports.
ROM, ROM_BYTES = 0xfff00000, 0x8000
LOADER_RECORDS = {'sfr1': 0x33000, 'sfv2': 0x33040}
# The ROM hand-off, the stage-2 file body, the v2 loader entry and the unit 0 kernel entry.
LOADER_POINTS = (0, 0x100, 0x10000, 0x57980)


def cold_to_rec(firmware_id, card, limit, settings=SETTINGS, step=10_000_000):
    """Run the ROM over the card to its hand-off, then the RAM image on the body graph to REC.

    The second board starts from the RAM image the ROM left at 0 (core 0 at 0, core 1
    waiting for its SGI, as `card_definition` starts) with the mask ROM mapped and the
    card's files on the SD card, so the loader reads them through the ROM's own calls.
    Early controller state is not transferred.
    """
    from dataclasses import replace
    from emulator.boards.boot_profile import resolve_boot
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Asset, Image
    from tools import firmware_registry as registry
    from tools.emulator.prepare.xpp import card_definition, map_ram

    board, early = cold_boot(firmware_id, card)
    files = cold_card_files(card)
    image = bytes(board.read_physical(0, max(0x10000, len(files['FFBOOT.BIN']))))
    board.close()
    if early['handoff'] is None or early['failure'] is not None:
        return None, dict(early=early, rec_reached_at=None, failure=early['failure'] or 'no ROM hand-off')
    definition, assets, _ = card_definition(resolve_boot(firmware_id), image, storage_profile='profile',
                                            camera_settings=settings, card_files=files)
    execution, devices = dict(definition.execution), dict(definition.devices)
    next(n for n in devices['nodes'] if n['name'] == 'clocks')['model']['options']['running'] = list(range(5))
    map_ram(execution, ROM, ROM_BYTES, ROM, 5)
    assets['mask-rom'] = registry.boot_rom_path(registry.load(firmware_id)).read_bytes()[:ROM_BYTES]
    definition = replace(definition, execution=execution, devices=devices,
                         assets=(*definition.assets, Asset('mask-rom', ROM_BYTES)),
                         images=(*definition.images, Image('mask-rom', ROM)))
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    board.native.watch_pcs(sorted(LOADER_POINTS))
    result = ready_prepared_board(board, firmware_id, limit, step)
    result['early'] = early
    result['entries'] = sorted((row['core'], hex(row['pc'])) for row in json.loads(board.native.pc_entries()))
    result['loader_records'] = {name: bytes(board.read_physical(address, 16)).hex()
                                for name, address in LOADER_RECORDS.items()}
    return board, result


def boot(firmware_id, ffboot, limit, step=10_000_000, *, sensor_image=None, card_files=None,
         card_medium=None, microphone_wav=None):
    from fujimod.emulator.board import make_board
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.xpp import card_definition
    definition, assets, options = card_definition(resolve_boot(firmware_id), ffboot,
                                                  storage_profile='profile', camera_settings=SETTINGS,
                                                  sensor_image=sensor_image, card_files=card_files,
                                                  microphone_wav=microphone_wav)
    board = make_board(definition, assets)
    board.set_execution_policy('exact')
    return board, options, ready_prepared_board(board, firmware_id, limit, step, card_medium=card_medium)


def ready_prepared_board(board, firmware_id, limit, step=10_000_000, *, card_medium=None, frame_ready=None):
    """Observe REC on a prepared XPP board, optionally waiting for a fresh drawn frame."""
    from tools import firmware_registry as registry
    facts = json.loads(stock_facts.firmware_file(registry.load(firmware_id), 'facts.json').read_text())['facts']
    ui_mode, modes = facts['ui_mode']['value'], facts['ui_modes']['value']
    trajectory, rec_at, failure = [], None, None
    board.latest_frames = {}
    try:
        if card_medium is not None:
            board.native.card_retain('sd', card_medium, True, False)
        while board.instructions < limit:
            board.run(step)
            _take_frames(board)
            if board.failure is not None:
                failure = board.failure
                break
            mode = board.read_memory(ui_mode, 1, 0)[0]
            if not trajectory or trajectory[-1][1] != mode:
                trajectory.append((board.instructions, mode))
            if mode == modes['rec']:
                if frame_ready is None or frame_ready(board.latest_frames.get(0)):
                    rec_at = board.instructions
                    break
            elif frame_ready is not None:
                board.latest_frames.clear()
    except Exception as error:   # a strict refusal from a modeled device
        failure = f'{type(error).__name__}: {error}'
    diagnostics = boot_diagnostics(board, ui_mode) if rec_at is None else None
    return dict(diagnostics=diagnostics, rec_reached_at=rec_at, trajectory=trajectory, failure=failure,
                instructions=board.instructions, virtual_ticks=board.virtual_ticks,
                modes=dict(modes))


def _copy_options(value):
    """Copy constructor containers while retaining frozen profile records."""
    if isinstance(value, dict):
        return {key: _copy_options(item) for key, item in value.items()}
    if isinstance(value, list):
        return [_copy_options(item) for item in value]
    if isinstance(value, tuple):
        return tuple(_copy_options(item) for item in value)
    return value


class _ReadyBoard:
    def __init__(self, board, options, result):
        self.board = board
        self.options = options
        self.result = result
        self.checkpoint = board.checkpoint()
        self.attributes = vars(board).copy()
        self.frames = board.latest_frames.copy()
        self.restore = board.restore_checkpoint
        self.close_board = board.close
        self.leased = False

    def borrow(self):
        self.restore(self.checkpoint)
        vars(self.board).clear()
        vars(self.board).update(self.attributes)
        self.board.latest_frames = self.frames.copy()
        self.leased = True

        def release():
            if self.board.close is release:
                self.leased = False

        self.board.close = release
        return self.board, _copy_options(self.options), deepcopy(self.result)

    def close(self):
        vars(self.board).pop('close', None)
        self.close_board()


def _start_ready_board(firmware_id, ffboot, limit, step, sensor_image, card_files,
                       card_medium, settle_instructions, microphone_wav):
    board, options, result = boot(firmware_id, ffboot, limit, step, sensor_image=sensor_image,
                                  card_files=card_files, card_medium=card_medium,
                                  microphone_wav=microphone_wav)
    try:
        assert result['failure'] is None and result['rec_reached_at'] is not None, result
        if settle_instructions:
            board.latest_frames.clear()
        for _ in range(settle_instructions // _FRAME_STEP):
            board.run(_FRAME_STEP)
            assert board.failure is None, board.failure
            _take_frames(board)
        return board, options, result
    except BaseException:
        board.close()
        raise


def ready_board(firmware_id, ffboot, limit, step=10_000_000, *, sensor_image=None, card_files=None,
                settle_instructions=0, card_medium=None, private=False, microphone_wav=None):
    """Borrow a REC-ready XPP graph. Close the board to release the borrow.

    A caller-owned SD medium, a background thread, or a concurrent borrow of
    the same request owns a private board. Use private=True when substituting
    graph construction. The boot verifier uses boot() directly when reaching
    REC (or failing to reach REC) is under test.
    """
    if settle_instructions < 0 or settle_instructions % _FRAME_STEP:
        raise ValueError('REC settling requires a nonnegative whole-million instruction budget')
    arguments = (firmware_id, ffboot, limit, step, sensor_image, card_files, card_medium,
                 settle_instructions, microphone_wav)
    if private or card_medium is not None or current_thread() is not main_thread():
        return _start_ready_board(*arguments)

    sensor = None
    if sensor_image is not None:
        width, height, pixels = sensor_image
        sensor = (width, height, hashlib.sha256(pixels).digest())
    files = tuple(sorted((path, hashlib.sha256(data).digest())
                         for path, data in (card_files or {}).items()))
    microphone = (hashlib.sha256(Path(microphone_wav).read_bytes()).digest()
                  if microphone_wav is not None else None)
    key = (firmware_id, hashlib.sha256(ffboot).digest(), limit, step, sensor, files,
           microphone, settle_instructions, tuple(sorted(SETTINGS.items())))
    prepared = _ready_boards.get(key)
    if prepared is not None and prepared.leased:
        return _start_ready_board(*arguments)
    if prepared is None:
        if len(_ready_boards) >= _READY_LIMIT:
            victim = next((key for key, entry in _ready_boards.items() if not entry.leased), None)
            if victim is None:
                return _start_ready_board(*arguments)
            _ready_boards.pop(victim).close()
        board, options, result = _start_ready_board(*arguments)
        try:
            prepared = _ReadyBoard(board, options, result)
        except BaseException:
            board.close()
            raise
        _ready_boards[key] = prepared
    try:
        checked_out = prepared.borrow()
    except BaseException:
        del _ready_boards[key]
        prepared.close()
        raise
    _ready_boards.move_to_end(key)
    return checked_out


@atexit.register
def _close_ready_boards():
    while _ready_boards:
        _, prepared = _ready_boards.popitem()
        prepared.close()


def cold_main(args):
    """Report the card traffic the boot ROM spends before the loader runs."""
    if args.card is None:
        raise SystemExit('--cold needs --card: the ROM reads the card it starts from')
    args.out.mkdir(parents=True, exist_ok=False)
    started = time.time()
    if args.to_rec:
        return cold_rec_main(args, started)
    board, result = cold_boot(args.firmware, args.card, args.limit)
    board.close()
    result['card_source'] = 'existing'
    result['seconds'] = round(time.time() - started)
    (args.out / 'result.json').write_text(json.dumps(result, indent=2, default=str) + '\n')
    print(json.dumps({key: result[key] for key in ('handoff', 'instructions', 'virtual_ticks',
                                                   'card_reads', 'failure', 'seconds')}, default=str))
    return 0 if result['handoff'] is not None and result['failure'] is None else 1


def cold_rec_main(args, started):
    """Report the cold start and the body run it continues into, with the REC frame."""
    board, result = cold_to_rec(args.firmware, args.card, args.limit, {**SETTINGS, **args.setting})
    passed = result['rec_reached_at'] is not None and result['failure'] is None
    if board is not None:
        if passed:
            drawn = lambda: 0 in board.latest_frames and any(board.latest_frames[0][3][0::4])
            while not drawn() and board.instructions < result['rec_reached_at'] + 400_000_000:
                board.run(10_000_000)
                if board.failure is not None:
                    result['failure'] = board.failure
                    break
                _take_frames(board)
            result['frame_at'] = board.instructions if drawn() else None
            passed = result['frame_at'] is not None and result['failure'] is None
            from PIL import Image
            for output, (_, width, height, rgba) in sorted(board.latest_frames.items()):
                Image.frombytes('RGBA', (width, height), rgba).save(args.out / f'rec-output{output}.png')
        board.close()
    result['card'] = {name: dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
                      for name, data in cold_card_files(args.card).items()}
    result['seconds'] = round(time.time() - started)
    (args.out / 'result.json').write_text(json.dumps(result, indent=2, default=str) + '\n')
    print(json.dumps({key: result.get(key) for key in ('rec_reached_at', 'frame_at', 'trajectory', 'loader_records',
                                                        'failure', 'seconds')}, default=str))
    return 0 if passed else 1


def setting(text):
    key, separator, value = text.partition('=')
    if not separator or not key:
        raise argparse.ArgumentTypeError('expected KEY=VALUE')
    return key, value


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--firmware', default='xt20-211')
    parser.add_argument('--card', type=Path, help='directory with an existing ffsys.bin and ffboot.bin')
    parser.add_argument('--out', type=Path, required=True, help='fresh ignored result directory')
    parser.add_argument('--limit', type=int, default=600_000_000)
    parser.add_argument('--record', action='store_true',
                        help='record the sd-boot-v1-stock-boots-in-emulator stage')
    parser.add_argument('--cold', action='store_true',
                        help='start at the captured Agate ROM and stop at its loader hand-off')
    parser.add_argument('--to-rec', action='store_true',
                        help='with --cold, continue from the hand-off on the body graph to REC')
    parser.add_argument('--setting', type=setting, action='append', default=[], metavar='KEY=VALUE',
                        help='with --to-rec, a camera setting beside setup=done and language=en')
    args = parser.parse_args(argv)
    args.setting = dict(args.setting)
    if args.to_rec and not args.cold:
        parser.error('--to-rec continues a --cold start')
    if args.cold:
        return cold_main(args)
    from tools import firmware_registry as registry
    entry = registry.load(args.firmware)
    args.out.mkdir(parents=True, exist_ok=False)
    started = time.time()
    files = card_files(args.firmware, args.card)
    board, _, result = boot(args.firmware, files['ffboot.bin'], args.limit)
    result['card'] = {name: dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
                      for name, data in files.items()}
    result['card_source'] = 'existing' if args.card else 'fujimod.recovery.build'
    if result['rec_reached_at'] is not None:
        # The REC screen follows the mode change; the first frames are black.
        drawn = lambda: 0 in board.latest_frames and any(board.latest_frames[0][3][0::4])
        while not drawn() and board.instructions < result['rec_reached_at'] + 400_000_000:
            board.run(10_000_000)
            if board.failure is not None:
                result['failure'] = board.failure
                break
            _take_frames(board)
        result['frame_at'] = board.instructions if drawn() else None
        from PIL import Image
        for output, (sequence, width, height, rgba) in sorted(board.latest_frames.items()):
            Image.frombytes('RGBA', (width, height), rgba).save(args.out / f'rec-output{output}.png')
        result['frames'] = {output: sequence for output, (sequence, *_) in board.latest_frames.items()}
    if args.firmware in MARKER_LOG:
        result['markers'] = [f'{code:08x}' for code in markers(board, MARKER_LOG[args.firmware])]
    result['seconds'] = round(time.time() - started)
    (args.out / 'result.json').write_text(json.dumps(result, indent=2, default=str) + '\n')
    passed = result['rec_reached_at'] is not None and result['failure'] is None and result.get('frame_at') is not None
    print(json.dumps({k: result.get(k) for k in ('rec_reached_at', 'frame_at', 'instructions', 'virtual_ticks', 'failure', 'trajectory', 'seconds', 'diagnostics')},
                     default=str))
    if args.record:
        from tools.bringup import progress
        source = f'tools/verify_sd_boot_v1_xpp_emulator.py: {result["card_source"]} card, ffboot.bin ' \
                 f'{result["card"]["ffboot.bin"]["sha256"][:16]}, REC at {result["rec_reached_at"]} instructions'
        progress.record(entry, 'sd-boot-v1-stock-boots-in-emulator', 'pass' if passed else 'fail',
                        None if passed else (result['failure'] or 'REC not reached within the limit'), source=source)
    return 0 if passed else 1


if __name__ == '__main__':
    sys.exit(main())
