"""FM_cardState against the stock key scanner of the X70 and the X-E2S.

Stock publishes SD card detection two ways. key_initialize_state reads the
contact straight into the detect key's record and sends no event, at power-on
and on every wake. After that, key_scan_prepare debounces the contact and sends
key 0x10 or 0x90 through key_release_event. FM_BootSettings runs before either.

This links exr2/medium/presence.c with one firmware's stock names, writes the
hooks it declares over that firmware's instructions with the mod builder's own
planner, and runs those stock routines from the registered firmware. The detect
pin is the only input that changes. No shared mod build is involved.

Their key tables differ: X70 1.10 has 85 records
with the detect key first, X-E2S 1.11 has 66 with the detect key at index 15.
"""
import json
from pathlib import Path
import struct
from types import SimpleNamespace

import pytest

from decomp.tools import mod, mod_entry, mod_port
from decomp.tools.mod_ninja_compile import ObjectEdge, build_object
from decomp.tools.mod_ninja_link import LinkEdge
from decomp.tools.mod_ninja_link import build as build_link
from emulator.boards.boot_profile import resolve_boot
from toolchains import arm_gnu
from tools import stock_facts
from tools.emulator.prepare.harness import FirmwareHarness

LIB = Path(__file__).resolve().parents[1]
MODS = LIB.parents[1]
ROOT = MODS.parents[1]
FIRMWARES = ('x70-110', 'xe2s-111')
BASE = 0x01800000
KEY_RECORD_BYTES = 28       # struct key_record (key_event_state.h)
CARD_DETECT, REMOVED = 0x10, 0x90
WORKSPACE_BYTES = 0x20000
DEVICE = 0x114              # the selected device in stock's storage context
IMPORTS = ('key_table', 'key_record_find', 'key_release_event', 'key_initialize_state',
           'storage_context_slot', 'storage_open_workspace', 'storage_close_request',
           'storage_lookup_handle_mapping', 'storage_release_handle_mapping', 'storage_release_completion_token')
TOKENS = 'storage_completion_token_acquire:completion_token_slots'

SCRIPT = f'''SECTIONS {{
 . = {BASE:#x};
 .text : {{ KEEP(*(.text .text.*)) }}
 .rodata : {{ *(.rodata .rodata.*) }}
 .events : ALIGN(4) {{
  __start_fm_ev_FM_BootSettings = .; KEEP(*(fm_ev_FM_BootSettings)) __stop_fm_ev_FM_BootSettings = .;
  __start_fm_ev_FM_CardChanged = .; KEEP(*(fm_ev_FM_CardChanged)) __stop_fm_ev_FM_CardChanged = .;
 }}
 .data : ALIGN(4) {{ KEEP(*(.data .data.* .bss .bss.* COMMON .x70mod.shared .x70mod.shared.*)) }}
 .x70mod.hooks 0x7f000000 : {{ KEEP(*(.x70mod.hooks)) }}
 .x70mod.strings : {{ KEEP(*(.x70mod.strings)) }}
 /DISCARD/ : {{ *(.x70mod.hook_phases .comment .note* .ARM.*) }}
}}
'''


@pytest.fixture(scope='module', params=FIRMWARES)
def provider(request, tmp_path_factory):
    """presence.c linked for one body, with the stock words its hooks replace."""
    toolchain = arm_gnu.bin_directory(ROOT)
    if toolchain is None:
        pytest.skip('Pinned Arm GNU 13.2.Rel1 is not installed')
    _, stocks, rows, _ = mod_port.load_target(request.param)

    def stock(name):
        return int(rows[name]['other_address'], 0)

    work = tmp_path_factory.mktemp('presence')
    script = work / 'presence.ld'
    script.write_text(SCRIPT)
    target = json.loads((MODS / 'targets' / f'{request.param}.json').read_text())
    (work / 'cardio_exr2_medium_target.generated.h').write_text(
        f'#define CARDIO_EXR2_MEDIUM_SD_CARD_DETECT_STATE_ADDRESS {target["sd_card_detect_state_address"]}u\n')
    flags = ('-mcpu=cortex-r4', '-marm', '-Os', '-ffreestanding', '-fno-builtin', '-ffunction-sections',
             '-fdata-sections', f'-I{MODS / "include"}', f'-I{MODS / "lib/event/include"}',
             f'-I{LIB / "include"}', f'-I{LIB / "exr2/include"}', f'-I{MODS / "lib/cardio-job-engine/include"}',
             f'-I{work}', *(f'-I{path}' for path in stock_facts.include_roots()))
    objects = tuple(build_object(ObjectEdge(toolchain / 'arm-none-eabi-gcc', source, flags),
                                 root=work / source.stem)
                    for source in (LIB / 'exr2/medium/presence.c', LIB / 'exr2/stock-busy/stock_busy.c',
                                   MODS / 'lib/event/dispatch.c',
                                   LIB / 'tests/scanner_fixture/subscriber.c'))
    linked = build_link(LinkEdge(toolchain / 'arm-none-eabi-ld', script, objects,
                                 symbols={'completion_token_slots': stock(TOKENS),
                                          **{name: stock(name) for name in IMPORTS}}), root=work).elf.read_bytes()
    elf = mod.read_elf(linked)
    hooks, strings = (elf['sections'][name] for name in ('.x70mod.hooks', '.x70mod.strings'))
    records = mod.parse_records((hooks['address'], hooks['data']), (strings['address'], strings['data']))
    read_word = mod.word_reader(stocks)
    lowered, trampolines = mod_entry.arm32_records(records, elf, read_word, mod.encode_branch)
    words = mod.plan_words(lowered, [], read_word, hex)     # refuses a stock word presence.c does not expect
    sections = [section for name, section in
                mod.read_elf(mod.patch_elf_many(linked, trampolines))['sections'].items()
                if name not in ('.x70mod.hooks', '.x70mod.strings')]
    image = bytearray(max(section['address'] + section['size'] for section in sections) - BASE)
    for section in sections:
        if not section['nobits']:
            at = section['address'] - BASE
            image[at:at + section['size']] = section['data']
    return SimpleNamespace(
        firmware=request.param, stock=stock, read_word=read_word, image=bytes(image),
        symbols={name: row['value'] for name, row in elf['symbols'].items()},
        patches=tuple((word['address'], struct.pack('<I', word['new'])) for word in words))


class Camera:
    """One body's stock key scanner with presence.c hooked in and one movable contact."""

    def __init__(self, provider):
        self.stock, self.symbols = provider.stock, provider.symbols
        scan = self.stock('key_scan_prepare')
        profile = resolve_boot(provider.firmware, overlays=())
        images = {item['name']: item for item in profile.manifest['sections']}
        code = next(name for name, item in images.items()
                    if item['address'] <= scan < item['address'] + item['size'])
        self.h = h = FirmwareHarness(profile=profile, sections=('kernel0', code), ram_fixture=(),
                                     stock_units=() if 'kernel0' in images else ('kernel0',),
                                     payloads=((BASE, provider.image),), patches=provider.patches,
                                     fetch_guard=True)
        self.keys = []
        bound = provider.read_word(scan + 0x80)             # cmp r5, #records: the scanner's own loop
        assert bound & 0xffffff00 == 0xe3550000
        index = self.call(self.stock('key_record_find'), CARD_DETECT)
        assert index < bound & 0xff
        self.record = self.stock('key_table') + index * KEY_RECORD_BYTES
        record = struct.unpack('<IIIII', h.read(self.record, 20))
        assert record[0] == CARD_DETECT and record[2] >> 8 & 0xff == 2     # a GPIO contact
        self.pin, self.closed = record[3], record[4] >> 16
        self.inserted = False
        for other in set(range(bound & 0xff)) - {index}:    # stock's own disabled flag (kind bit 0)
            kind = self.stock('key_table') + other * KEY_RECORD_BYTES + 4
            value = int.from_bytes(h.read(kind, 4), 'little') | 1
            h.data_override(kind, struct.pack('<I', value), 'only the SD card contact is scanned')
        for name in ('pin_bank_read_input', 'pin_bank_400a0000_read_pin'):
            h.stub(self.stock(name), self.read_pin, label='GPIO input: the SD card contact, other contacts open')
        for name in ('hw_condition_initialize_hooks', 'hw_condition_refresh_metrics', 'read_cfgdata_byte',
                     'storage_request_abort', 'sdhc_clear_initialized', 'output_route_set_requested_level'):
            h.stub(self.stock(name), 0, label=name + ': outside the key scanner')
        poll = mod.decode_branch(provider.read_word(scan + 0xc), scan + 0xc)
        assert poll and poll['link']
        h.stub(poll['target'], 0, label="The scanner's auxiliary contact poll: not in key_table")
        self.notify = self.symbols['test_key_event']
        h.stub(self.notify, self.key_event, label="Stock's key event receiver: recorded")

    def read_pin(self, context):
        if context.arg(0) != self.pin:
            return 2                    # matches neither contact level
        return self.closed if self.inserted else self.closed ^ 1

    def key_event(self, context):
        self.keys.append(context.u32(context.arg(0)))
        return 0

    def call(self, entry, *args):
        result = self.h.call(entry, args, max_instructions=400_000)
        assert result['returned'] and not result.get('failure'), result.get('failure')
        return result['return_value']

    def word(self, name, offset=0):
        return int.from_bytes(self.h.read(self.symbols[name] + offset, 4), 'little')

    def state(self):
        out = self.h.alloc(12)
        self.call(self.symbols['FM_cardState'], out)
        return struct.unpack('<3I', self.h.read(out, 12))

    def boot(self, inserted, device=None):
        """cpu_process_entry's FM_BootSettings, then stock's key initialization."""
        self.inserted = inserted
        first, stop = (self.symbols[f'__{edge}_fm_ev_FM_BootSettings'] for edge in ('start', 'stop'))
        assert stop > first
        self.call(self.symbols['FM_Event_dispatchState'], first, stop)
        assert self.state()[:2] == (0, 0)
        if device is not None:
            self.select_device(device)
        assert self.call(self.stock('key_initialize_state'), self.notify, 0) == 0

    def sleep(self, inserted):
        """The camera sleeps and wakes, with the SD card in or out by then.

        RAM is kept and no scanner pass runs. On wake stock copies the GPIO inputs to
        the pin bank at 0x400a0000 (X70 0x011e5f40, X-E2S 0x01210664) and runs
        key_initialize_state again (X70 0x011e6444, X-E2S 0x01210a1c), so both contact
        readers give the level at wake."""
        self.inserted = inserted
        assert self.call(self.stock('key_initialize_state'), self.notify, 0) == 0

    def scan(self):
        """More scanner passes than the contact's debounce count."""
        for _ in range(1 + self.h.read(self.record + 20, 1)[0]):
            self.call(self.stock('key_scan_prepare'))

    def store_device(self, routine, offset, **registers):
        """Run one stock device store, up to the instruction after it."""
        site = self.stock(routine) + offset
        self.h.stop_at(site + 4, label='after the device store')
        result = self.h.call(site, registers=registers, max_instructions=1000)
        self.h.remove(site + 4)
        assert not result['returned'] and not result.get('failure'), result.get('failure')
        for name, value in registers.items():
            assert result['registers'][name] == value       # the hook leaves stock's registers alone

    def select_device(self, device):
        self.call(self.symbols['cardio_storage_opened'], device)

    def close_device(self):
        """storage_close_request's str r2,[r3,#0x114], where r2 is -1."""
        context = self.h.alloc(DEVICE + 4)
        self.store_device('storage_close_request', 0x54, r0=0, r1=1, r2=0xffffffff, r3=context)
        assert self.h.read(context + DEVICE, 4) == b'\xff' * 4

    def watch_storage(self, workspace_status=0):
        """Run stock's own open and close; record what each step finds reported."""
        self.steps = []

        def step(name, status=0):
            def run(_context):
                self.steps.append((name, self.word('test_closes'), self.word('test_mounts')))
                return status
            self.h.stub(self.stock(name), run, label=name + ': the file system is not under test')
        self.h.stub(self.stock('storage_device_for_drive'), 0, label='drive C is device 0')
        for name in ('fs_fill_buffer', 'fs_initialize_volume_boot', 'fs_close_volume',
                     'storage_refresh_device_summary'):
            step(name)
        step('fs_initialize_storage_workspace', workspace_status)

    def open_workspace(self):
        self.steps.clear()
        data, message = self.h.alloc(0x40), self.h.alloc(16)
        self.h.write(data + 4, struct.pack('<7I', self.workspace, WORKSPACE_BYTES, 8, 0, 0, 0, 1))
        self.h.write(data + 0x38, b'C')
        self.h.write(message + 8, struct.pack('<I', data))
        self.call(self.stock('storage_open_workspace'), message)
        return self.steps, self.word('test_closes'), self.word('test_mounts')

    def close(self):
        self.h.board.close()


@pytest.fixture
def camera(provider):
    camera = Camera(provider)
    yield camera
    camera.close()


def test_bodies_that_tell_fm_card_changed():
    """A body wired without the medium builds without an error, and its subscribers are never called."""
    for firmware in FIRMWARES:
        wiring = json.loads((ROOT / f'decomp/mods/targets/wiring/{firmware}.json').read_text())
        assert 'cardio/exr2/medium' in wiring['libs']['cardio'], firmware


def test_sd_card_present_at_boot(camera):
    camera.boot(inserted=True)
    assert camera.keys == []            # stock sends no insertion event
    present, mounted, revision = camera.state()
    assert (present, mounted) == (1, 0)
    assert camera.word('test_changes') == 1
    camera.scan()
    assert camera.keys == [] and camera.state() == (1, 0, revision)

    camera.select_device(3)             # stock mounts it: subscribers hear of the mount
    assert camera.state()[:2] == (1, 1) and camera.state()[2] > revision
    assert camera.word('test_changes') == 2
    assert camera.word('test_seen', 4) == 1
    assert camera.word('test_removals') == 0


def test_device_selected_before_key_initialization(camera):
    """The order an X70 1.10 SD card boot takes in the emulator."""
    camera.boot(inserted=True, device=0)
    assert camera.state()[:2] == (1, 1)
    assert camera.word('test_changes') == 1 and camera.word('test_seen', 4) == 1


def test_sd_card_inserted_after_boot(camera):
    camera.boot(inserted=False)
    camera.scan()
    assert camera.state()[:2] == (0, 0)
    assert camera.word('test_changes') == 0 and camera.word('test_removals') == 0

    camera.inserted = True
    camera.scan()
    assert camera.keys == [CARD_DETECT]
    assert camera.state()[:2] == (1, 0)
    assert camera.word('test_changes') == 1


def test_sd_card_removed_then_reinserted(camera):
    camera.boot(inserted=True)
    camera.select_device(3)
    revisions = [camera.state()[2]]

    camera.inserted = False
    camera.scan()
    assert camera.keys == [REMOVED]
    assert camera.state()[:2] == (0, 0)
    assert camera.word('test_removals') == 1
    revisions.append(camera.state()[2])

    camera.inserted = True
    camera.scan()
    assert camera.keys == [REMOVED, CARD_DETECT]
    # Stock has not closed storage: the mount was the one that was taken out.
    assert camera.state()[:2] == (1, 0)
    assert camera.word('test_removals') == 1
    revisions.append(camera.state()[2])
    camera.select_device(3)
    assert camera.state()[:2] == (1, 1)
    revisions.append(camera.state()[2])
    assert revisions == sorted(set(revisions))


def test_sd_card_removed_while_asleep(camera):
    """Stock sends no removal key for it, on wake or later."""
    camera.boot(inserted=True, device=3)
    changes, revision = camera.word('test_changes'), camera.state()[2]
    camera.sleep(inserted=False)
    assert camera.state()[:2] == (0, 0) and camera.state()[2] > revision
    assert camera.word('test_changes') == changes + 1 and camera.word('test_removals') == 1
    camera.scan()
    camera.sleep(inserted=False)        # still out: not a second removal
    assert camera.keys == []
    assert camera.word('test_changes') == changes + 1 and camera.word('test_removals') == 1

    camera.inserted = True
    camera.scan()
    assert camera.keys == [CARD_DETECT] and camera.state()[0] == 1
    assert camera.word('test_removals') == 1


def test_sd_card_inserted_while_asleep(camera):
    """An X-E2S did this on 2026-12-12 and woke in the same firmware session."""
    camera.boot(inserted=False)
    camera.sleep(inserted=True)
    camera.scan()
    assert camera.keys == [] and camera.state()[:2] == (1, 0)
    assert camera.word('test_changes') == 1 and camera.word('test_removals') == 0


def test_sd_card_stays_in_while_asleep(camera):
    camera.boot(inserted=True, device=3)
    changes, state = camera.word('test_changes'), camera.state()
    camera.sleep(inserted=True)
    camera.scan()
    assert camera.keys == [] and camera.state() == state
    assert camera.word('test_changes') == changes and camera.word('test_removals') == 0


def test_stock_closes_the_device(camera):
    """The SD card stays in; stock unmounts it, then mounts it again."""
    camera.boot(inserted=True, device=3)
    changes = camera.word('test_changes')
    camera.close_device()
    assert camera.state()[:2] == (1, 0) and camera.word('test_changes') == changes + 1
    camera.close_device()               # already closed: no second event
    assert camera.word('test_changes') == changes + 1
    camera.select_device(3)
    assert camera.state()[:2] == (1, 1) and camera.word('test_changes') == changes + 2
    assert camera.word('test_removals') == 0


def test_sd_card_swapped_while_asleep(camera):
    """The contact is closed before and after, so only the medium check can tell.

    The provider has to ask it at the next mount, and may not call the SD card
    mounted before it has answered. test_sd_card_medium.py's swapped-asleep has the
    answer itself."""
    camera.boot(inserted=True, device=0)
    asked, closed = camera.word('test_mounts'), camera.word('test_closes')
    camera.close_device()               # stock closes storage to sleep
    camera.h.replace_payload(camera.symbols['test_undecided'], struct.pack('<I', 1),
                             reason='the medium check has not answered')
    camera.sleep(inserted=True)
    camera.scan()
    assert camera.keys == [] and camera.word('test_removals') == 0
    changes = camera.word('test_changes')
    camera.select_device(0)             # the same device word as before
    assert camera.word('test_closes') == closed + 1 and camera.word('test_mounts') == asked + 1
    assert camera.state()[:2] == (1, 0) and camera.word('test_changes') == changes   # not told for a moment either

    camera.h.replace_payload(camera.symbols['test_undecided'], struct.pack('<I', 0),
                             reason='the medium check has answered')
    camera.call(camera.symbols['FM_CardioMedium_ready'])
    assert camera.state()[:2] == (1, 1) and camera.word('test_changes') == changes + 1


@pytest.mark.parametrize('workspace_status', [0, 1])
def test_stock_opens_storage(camera, workspace_status):
    """The session before ends before stock touches its workspace, and the mount
    is reported after the file system is up, whether or not stock closed first."""
    camera.watch_storage(workspace_status)
    camera.workspace = camera.h.alloc(WORKSPACE_BYTES)
    camera.h.write(camera.stock('storage_context_slot'), struct.pack('<I', 0))
    for opened in (1, 2):
        steps, closes, mounts = camera.open_workspace()
        names = ['fs_fill_buffer', 'fs_initialize_storage_workspace', 'fs_initialize_volume_boot',
                 'storage_refresh_device_summary']
        if workspace_status:
            names.remove('fs_initialize_volume_boot')
        assert [name for name, *_ in steps] == names
        assert all(seen == (opened, opened - 1) for _, *seen_ in steps[:-1] for seen in [tuple(seen_)])
        assert steps[-1][1:] == (opened, opened) and (closes, mounts) == (opened, opened)
        # Still open: stock does nothing, and nothing is reported.
        assert camera.open_workspace() == ([], opened, opened)
        camera.h.write(camera.workspace + 0x2210, bytes(4))     # stock's own mark: open it again


def test_a_file_left_open_ends_with_its_storage_session(camera):
    """A sleep cuts a save off: nobody closes that file, and stock's close of
    storage keeps its token. Stock would look busy until the battery is pulled."""
    camera.watch_storage()
    camera.workspace = camera.h.alloc(WORKSPACE_BYTES)
    camera.h.write(camera.stock('storage_context_slot'), struct.pack('<I', 0))
    camera.open_workspace()
    acquire, insert, lookup = (camera.stock(name) for name in (
        'storage_acquire_completion_token', 'storage_insert_handle_mapping', 'storage_lookup_handle_mapping'))
    code = struct.unpack('<64I', camera.h.read(acquire, 256))
    calls = [acquire + 4 * at for at, word in enumerate(code) if word & 0x0f000000 == 0x0b000000]
    for at in calls[:2]:                # the acquire's two calls; the release makes the same two
        camera.h.stub(mod.decode_branch(code[(at - acquire) // 4], at)['target'], 0,
                      label="Stock's token semaphore: no kernel runs here")
    busy = camera.symbols['FM_Cardio_stockBusy']
    assert camera.call(busy) == 0
    opened = camera.call(acquire)
    camera.h.write(camera.workspace + 0x2210, bytes(4))
    camera.call(insert, opened)
    assert opened and camera.call(lookup, opened) and camera.call(busy) == 1
    waiting = camera.call(acquire)      # an open still in stock's queue
    camera.open_workspace()
    tokens = struct.unpack('<16I', camera.h.read(camera.stock(TOKENS), 64))
    assert [token for token in tokens if token] == [waiting]
    assert camera.call(lookup, opened) == 0
