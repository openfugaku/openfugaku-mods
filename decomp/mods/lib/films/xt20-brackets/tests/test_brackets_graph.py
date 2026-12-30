"""Native X-T20 bracket pickers and capture on the strict SD-booted graph board."""
import json
import struct
import sys
from pathlib import Path

import pytest

from fujimod.emulator.registers import R4, R5
from tools.sd_boot.xpp_mods import load_target

MODS = Path(__file__).resolve().parents[4]
from decomp.mods.hide_films.xpp.tests import hide_camera as menu  # noqa: E402

pytestmark = [pytest.mark.timeout(540, method='thread'), pytest.mark.slow]
PROVIA_MATRIX = (1033, -87, 78, -72, 1155, -59, 76, -275, 1223)
CARD_MATRIX = (1200, -150, -26, -60, 1110, -26, 10, -200, 1214)
ETERNA_MATRIX = (948, 101, -25, -73, 1060, 37, -34, -186, 1244)
SOURCES = {
    menu.CARD_FILM: json.dumps({'name': 'Matrix only', 'base': 'provia', 'matrix': CARD_MATRIX}).encode(),
    'FUJIMOD/SETTINGS.JSN': json.dumps({'stock_choices': {'current': {'values': [
        {'setting': 'film_bracket_1', 'value': 'card_204'},
        {'setting': 'film_bracket_2_1', 'value': 'unreadable'},
    ]}}}).encode(),
}
PROVIA, VELVIA = 0, 3
ETERNA = menu.BUILTIN_KEYS[menu.BUILTIN_LABELS.index('ETERNA')]
CLASSIC_NEG = menu.BUILTIN_KEYS[menu.BUILTIN_LABELS.index('CLASSIC Neg.')]
STOCK_ROWS = [0, 3, 1, 0xe, 0xd, 0xc, 0x10, 0x12, 0x11, 0x13, 8, 10, 9, 11, 5]
PICKER_IDS = [0x1f1, 0x1f2, 0x1f3]
TARGET = load_target(menu.FIRMWARE)
PROFILE_SLOT_CALL = int(TARGET['symbols']['film_still_profile_slot_call'], 16)
PROFILE_SLOT_RETURN = PROFILE_SLOT_CALL + 4
STILL_MATRIX_RETURN = 0x1510660  # after the native matrix copy into the still parameter block
BANK = int(TARGET['symbols']['persistent_settings_banks'], 16)


def enter(camera, key):
    menu.move_to(camera, menu.table_rows(camera).index(key))
    menu.step(camera, 'RIGHT')


def open_bracket_options(camera, bank):
    menu.step(camera, 'EXE_M')
    menu.step(camera, 'LEFT')
    menu.go_to(camera, menu.TAB_BAR, 2)
    menu.step(camera, 'RIGHT')
    assert camera.word(menu.NODE + 4) == 0x30
    enter(camera, 0x85)  # DRIVE SETTING
    enter(camera, bank)
    assert camera.word(menu.NODE + 4) == 0x125


def open_pickers(camera, bank):
    open_bracket_options(camera, bank)
    enter(camera, 3)
    assert camera.word(menu.NODE + 4) == 0x198


def open_slot(camera, index):
    enter(camera, index)
    assert camera.word(menu.NODE + 4) == PICKER_IDS[index]
    return menu.table_rows(camera)


def choose(camera, key):
    menu.move_to(camera, menu.table_rows(camera).index(key))
    menu.step(camera, 'EXE_M')


def set_bracket_drive(camera, bank):
    rows = json.loads((menu.xt20_camera.registry.ROOT /
                       'fujimod/catalog/firmware/xt20/2.11/control-ids.generated.json').read_text())
    scanner = next(row['scanner']['witness'] for row in rows['inputs']
                   if row['event'] == 0x5034 + bank)
    sample = (camera.cfg(scanner['upper']) + camera.cfg(scanner['lower'])) // 2
    camera.board.native.xpp_adc_input('adc', scanner['source'], sample)
    # Match the native scanner interrupt's poll budget, as in the existing input helpers.
    camera.board.write_physical(menu.POLL_COUNTER, (8).to_bytes(4, 'little'))
    camera.run(150_000_000)
    open_bracket_options(camera, bank)
    enter(camera, 0)  # BKT SELECT
    choose(camera, 2)  # FILM SIMULATION BKT
    menu.leave_menu(camera)


class Profiles:
    """Observe the real still profile builder immediately after it resolves each frame."""
    def __init__(self, camera):
        self.camera = camera
        self.board = camera.board
        self.original_run = self.board.run
        self.frames = []
        self.matrices = {}
        self.profiles = {}

    def __enter__(self):
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, [PROFILE_SLOT_RETURN, STILL_MATRIX_RETURN])
        self.board.run = self.run
        return self

    def run(self, instructions, **kwargs):
        stop = self.board.instructions + instructions
        while self.board.instructions < stop:
            before = self.board.instructions
            self.original_run(stop - before, **kwargs)
            observed = False
            while (event := self.board.native.instruction_event()) is not None:
                core, pc = event
                self.observe(core, pc)
                observed = True
                self.board.native.instruction_resume(*event)
            assert observed or self.board.instructions > before, self.board.failure

    def observe(self, core, pc):
        cpu = self.board.cpus[core]
        read = self.board.read_physical
        profile = cpu.reg_read(R4)
        if pc == PROFILE_SLOT_RETURN:
            metadata = cpu.reg_read(R5)
            request = self.camera.word(metadata + 0x14) - 0x1d84
            mode, stored, slot = (read(address, 1)[0] for address in
                                  (metadata + 2, metadata + 9, profile + 0x52))
            frame = int.from_bytes(read(request + 0x18f0, 2), 'little')
            active = self.camera.word(self.camera.symbols['film_sims_active'])
            self.frames.append((mode, frame, stored, slot, active))
            self.profiles[core, profile] = frame
        elif (core, profile) in self.profiles:
            params = cpu.reg_read(R5)
            if params == 0x1d0771c:
                frame = self.profiles.pop((core, profile))
                self.matrices[frame] = struct.unpack('<9h', read(params + 0x12a, 18))

    def __exit__(self, *_):
        self.board.run = self.original_run
        for core in range(len(self.board.cpus)):
            self.board.native.instruction_points(core, [])


def shoot_bracket(camera):
    before = set(camera.photos() or [])
    with Profiles(camera) as witness:
        camera.shoot()
        for _ in range(40):
            files = set(camera.photos() or []) - before
            if len(files) >= 3:
                break
            camera.run(50_000_000)
    assert len(files) == 3, (files, witness.frames)
    return witness.frames, witness.matrices


def assert_filter(camera):
    menu.open_hide_page(camera)
    menu.set_page_row(camera, 'Velvia', hidden=True)
    menu.set_page_row(camera, 'ETERNA', hidden=True)
    menu.move_to(camera, len(menu.FILM_LABELS))
    menu.step(camera, 'RIGHT')
    menu.step(camera, 'DOWN')
    menu.step(camera, 'EXE_M')
    menu.leave_menu(camera)

    open_pickers(camera, 0)
    for index in range(3):
        rows = open_slot(camera, index)
        assert VELVIA not in rows
        assert (ETERNA in rows) == (index == 0)
        assert (menu.CARD_FIRST in rows) == (index == 1)
        menu.step(camera, 'DISP_B')
    menu.leave_menu(camera)


def watch_picker_reads(camera, manifest):
    watched = {}
    for row in manifest['audit']['mods']:
        for read in row['stock_reads']:
            if read['data'].startswith('xpp_stock_bracket'):
                watched[read['data']] = tuple(int(read[field], 16) for field in ('data_start', 'data_end'))
    assert len(watched) == 6
    regions = [(int(row['address'], 16), int(row['address'], 16) + row['size'])
               for row in manifest['regions']]
    # BKT1 opens all three lists again after the visibility changes.
    camera.board.native.memory_watch_begin(sorted(watched.values()), limit=400_000,
                                           exclude_pcs=regions)
    return watched


def assert_picker_reads(camera, manifest, watched):
    declared = {(read['data'], int(read['reader_address'], 16))
                for row in manifest['audit']['mods'] for read in row['stock_reads']
                if read['data'] in watched}
    trace = camera.board.native.memory_watch_state()
    assert not trace['violation'], trace['violation']
    reads = {(name, row['pc']) for row in trace['records'] if row['source'] == 'cpu-read'
             for name, (low, high) in watched.items() if low <= row['address'] < high}
    assert set(watched) == {name for name, _ in reads}
    assert reads <= declared, sorted((name, hex(pc)) for name, pc in reads - declared)
    camera.board.native.memory_watch_end()


def saved_choices(camera):
    document = menu.settings_document(camera) or {}
    choices = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return {item['setting']: item['value'] for item in choices}


@pytest.mark.parametrize('bank', [0, 1], ids=['bkt1', 'bkt2'])
@pytest.mark.requires_mod_image
def test_bracket_pickers_resolve_each_frame(tmp_path_factory, bank):
    if reason := menu.available():
        pytest.skip(reason)
    camera = menu.boot(tmp_path_factory, SOURCES)
    try:
        manifest = json.loads((camera.root / 'card' / 'manifest.json').read_text())
        watched = watch_picker_reads(camera, manifest)
        initial = bytes(camera.board.read_physical(BANK + 0x127, 6))
        menu.select_film(camera, CLASSIC_NEG)
        set_bracket_drive(camera, bank)
        open_pickers(camera, bank)
        for index, key in enumerate((ETERNA, menu.CARD_FIRST, PROVIA)):
            rows = open_slot(camera, index)
            assert rows == STOCK_ROWS + menu.BUILTIN_KEYS + [menu.CARD_FIRST]
            if index == 0:
                # The absent file number and malformed name both fall back to plain PROVIA.
                assert rows[menu.cursor(camera)] == PROVIA
            choose(camera, key)
            assert camera.word(menu.NODE + 4) == 0x198
        menu.leave_menu(camera)

        stored = bytes(camera.board.read_physical(BANK + 0x127, 6))
        assert stored[bank * 3:bank * 3 + 3] == bytes(3)
        assert stored[(1 - bank) * 3:(1 - bank) * 3 + 3] == initial[(1 - bank) * 3:(1 - bank) * 3 + 3]
        assert camera.word(camera.symbols['film_choice_key']) == CLASSIC_NEG
        setting = 'film_bracket_2' if bank == 0 else 'film_bracket_2_2'
        assert menu.wait(camera, lambda: saved_choices(camera).get(setting) == 'card_205', tries=12)
        if bank == 0:
            assert_filter(camera)
        assert camera.word(camera.symbols['xpp_menu_stock_status']) == 0
        assert_picker_reads(camera, manifest, watched)

        frames, matrices = shoot_bracket(camera)
        assert frames == [(5, 1, 0, 9, 1), (5, 2, 0, 0, 0xff), (5, 3, 0, 0, 0)]
        assert matrices == {1: ETERNA_MATRIX, 2: CARD_MATRIX, 3: PROVIA_MATRIX}
    finally:
        camera.board.close()
