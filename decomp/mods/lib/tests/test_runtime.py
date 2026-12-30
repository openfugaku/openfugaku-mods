#!/usr/bin/env python3
"""Integration tests of the mod runtime control stub (decomp/mods/lib/runtime.S); no USB.

Runs the built region of a `mod.py --mode runtime` build through
tools.emulator.prepare.harness.FirmwareHarness (Rust-hosted Unicorn, Cortex-R5F
proxy for the camera's R4, verified section SHA-256, fetch guard on every
call) and checks the INSTALL / ROLLBACK / STATUS / INIT control operations on
core 0 and the cache worker on core 1 against the stock words of the mapped
images. INIT runs the build's real boot event handlers in the harness (only
the region and the word sections are mapped, so an init that calls other
stock code fails the test); with region-probe in the build it checks the
probe counters. The cases run in order on one stub (each is a subTest; a
failed case skips the rest).

Focalized UI also maps kernel0 for stock memcpy, allows 10M instructions for its real
Q/Fn registration, and checks its two menu-root data registrations explicitly.

It tests a runtime-mode build given with --build-dir (the tests no longer build
one; pytest collects no case from this file). Run directly:

    .venv/bin/python decomp/mods/lib/tests/test_runtime.py --build-dir DIR

When every case
passes, the test writes RECORD (runtime-tests.json: result, the manifest's
SHA-256, cases and harness declarations) into the tested build directory;
tools/x70_mod_install.py apply --execute refuses a build without a matching
record. Nothing else is written.

Initializers with stock dependencies can declare --section NAME and
--callee-stub ADDRESS=VALUE. Extra verified images, substituted callees and
their call counts appear in the receipt; these are isolated-harness limits,
not qualifications of those callees' real asynchronous behavior.
--init-instruction-bound declares a larger bounded INIT workload. An initializer
that intentionally populates stock data can declare --init-data-range ADDRESS:SIZE;
the test records its before/after hashes and requires that published value to
survive later control calls. Hook words and all other mapped bytes remain checked.
Runtime allocations stay retained after rollback, including dynamic page nodes.

Declared substitutions (repeated in the record's ``harness`` block):
  * The region bytes are a FirmwareHarness payload at the region address (DRAM
    outside every manifest section). The host-written per-command token and
    the refusal cases (foreign word, broken cookie, oversized count) are
    seeded through the coherent bus write (board.write_memory), the path the
    camera's debug write stands in for.
  * The stub's word stores into stock sections are guest stores through the
    uncached alias (logged with record_stores at physical addresses), not
    harness patches.
  * CP14 CPU identity is the real native one: core 0 reads 0x4003, core 1
    0x5003.
  * The native kernel-timer node supplies the stock log-clock read performed
    by the hdmi-rec late initializer.
  * lib/work's screen-on initializer reads the stock millisecond clock,
    whose dispatch_interfaces data is outside the mapped sections; that read
    is a declared substitution with a fixed clock.
  * A Focalized UI build runs with the FPU enabled (CPACR 0xf00000, FPEXC
    0x40000000), as the camera has it at FM_BootScreenOn.
  * TEARDOWN and ROLLBACK run the stock timer and posted UI callbacks the
    camera's tasks would run between checks. A session installed but never
    shown closes without creating its toolkit.
  * Cache maintenance (DCCIMVAC, ICIALLU) and barriers execute as Unicorn
    executes them (no cache model); their order and operands are observed
    with harness observers on the stub's own instruction addresses.
Establishes software behavior only: no cache coherence, concurrency with
camera tasks, USB query path or worker dispatch.
"""
import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import tempfile
import struct
import sys
from types import SimpleNamespace
import unittest

from decomp.mods.lib.tests import modtest  # noqa: E402  (import paths for the imports below)
from decomp.mods.lib.tests.modtest import ROOT, sha256 as sha  # noqa: E402

RECORD = 'runtime-tests.json'
UNCACHED = 0x40000000
CPU_IDS = {0: 0x4003, 1: 0x5003}
MCR_DCCIMVAC, MCR_ICIALLU = 0xee070f3e, 0xee070f15
BARRIERS = {0xf57ff04f: 'dsb', 0xf57ff06f: 'isb'}
E_INVALID, E_ALREADY, E_STALE = -22, -114, -116
OP_INSTALL, OP_ROLLBACK, OP_STATUS, OP_INIT, OP_TEARDOWN = 1, 2, 3, 4, 5
PROBE = ('x70mod_probe_data_count', 'x70mod_probe_shared_count', 'x70mod_probe_cpu')
LATE_PROBE = ('x70mod_probe_late_count', 'x70mod_probe_late_cpu')   # the late stage, run by INIT too
FINISH = [('dsb',), ('dsb',)]   # mailbox publication: DSB, token, DSB
SENTINELS = {f'r{i}': 0x10101010*i for i in range(4, 12)}
# Isolated driver budget per control call; it only stops a call that never returns.
INSTRUCTION_BOUND = 2_000_000
INIT_INSTRUCTION_BOUND = INSTRUCTION_BOUND
STUB_INITIALIZERS = False

# Focalized UI's late initializer posts its hidden GL open through the stock dispatcher
# and timer API. These firmware services are outside the isolated word-section
# mapping, so substitute the declared outcomes when that initializer is present.
# Addresses are dispatch_current_task / dispatch_send_message in S4 and
# ui_sys_start_timer in S5-2; the UI task id is 0x21.
FOCALIZED_INIT_CALLEE_STUBS = ((0x009c19e0, 0x21), (0x009c2d64, 0),
                           (0x0103c8a0, 0))
# The boot indicator and the layer code use the FPU, which the camera has
# enabled by FM_BootScreenOn. The isolated caller starts with it off.
FOCALIZED_VFP = {'cpacr': 0xf00000, 'fpexc': 0x40000000}
# lib/event/work's screen-on initializer stamps pending work with the mods'
# millisecond clock, which reads the kernel tick word outside the isolated
# mapping. Substitute a fixed clock.
WORK_INIT_CLOCK_MS = 1000
MENU_ROOTS, MENU_ROOT_COUNT = 0x00b56384, 188   # menu_tree_roots[]
# lib/lifetime masks interrupts around its registry and starts/stops stock
# timers; substitute those firmware services when it is linked.
LIFETIME_CALLEE_STUBS = ((0x009c1300, 0), (0x009c13d8, 0), (0x0103c8a0, 0),
                         (0x0103c964, 0))
CALLEE_STUB_NAMES = {
    0x009c19e0: 'dispatch_current_task',
    0x009c2d64: 'dispatch_send_message',
    0x0103c8a0: 'ui_sys_start_timer',
    0x0103c964: 'ui_sys_stop_timer',
    0x009c1300: 'dispatch_enter_nested_critical',
    0x009c13d8: 'dispatch_leave_nested_critical',
}
UI_SYS_START_TIMER = 0x0103c8a0


def initializer_stubs(manifest, base, size):
    """Declared unit boundaries, not evidence that guest initialization works."""
    entries = []
    for init in manifest.get('inits', []):
        address = int(init['address'], 16)
        if address & 3 or not base <= address < base + size:
            raise ValueError('Initializer stub is outside the verified runtime code')
        entries.append(dict(address=hex(address), symbol=f"{init['mod']}:{init['name']}",
                            return_value=0, calls=0, kind='initializer'))
    return entries
FIXTURE_ROOT_SLOT = 0x00b56384 + 4 * 0x7f      # menu_tree_roots[0x7f]


def load_build(build_dir):
    build_dir = Path(build_dir)
    manifest = json.loads((build_dir/'manifest.json').read_text())
    if manifest.get('mode') != 'runtime' or 'runtime' not in manifest:
        raise ValueError(f'{build_dir}: not a runtime-mode mod build')
    region = manifest['regions'][0]
    data = (build_dir/region['file']).read_bytes()
    if sha(data) != region['sha256']:
        raise ValueError(f'{build_dir}: region file hash differs from the manifest')
    return manifest, int(region['address'], 16), data


def event_counters(build_dir):
    """Load addresses of the FM_ON subscribers' call counters (lib/event): each
    emit increments its subscriber's file-static counter, which the manifest's
    symbol list omits, so they are read from mods.elf."""
    from elftools.elf.elffile import ELFFile
    with (Path(build_dir)/'mods.elf').open('rb') as stream:
        return frozenset(symbol['st_value'] & ~UNCACHED for symbol
                         in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                         if symbol.name.startswith('fm_on_counters_'))


def mapped_sections(firmware_id, addresses):
    from tools import firmware_registry
    manifest = json.loads((firmware_registry.path(firmware_registry.load(firmware_id), 'mapped')
                           / 'manifest.json').read_text())
    names = []
    for address in addresses:
        section = next((s for s in manifest['sections']
                        if s['address'] <= address < s['address']+s['size']), None)
        if section is None:
            raise ValueError(f'word 0x{address:08x} is outside every mapped section')
        if section['name'] not in names:
            names.append(section['name'])
    return tuple(names)


def largest_mapped_section(firmware_id):
    from tools import firmware_registry
    manifest = json.loads((firmware_registry.path(firmware_registry.load(firmware_id), 'mapped')
                           / 'manifest.json').read_text())
    return max(manifest['sections'], key=lambda section: section['size'])['name']


def recipe_profile(firmware_id):
    """The target's REC run configuration and hardware overlays, as its
    walkthrough boots use them (tools/bringup/emulator_target.RECIPES)."""
    from emulator.boards.boot_profile import resolve_boot
    from tools.bringup.emulator_target import RECIPES
    recipe = RECIPES[firmware_id]
    return resolve_boot(firmware_id, configuration_id=recipe.configuration_id,
                        overlays=recipe.overlays, private_overlays=recipe.private_overlays)


class Stub:
    event_counters = frozenset()   # set from mods.elf by the caller (event_counters)

    def __init__(self, manifest, base, data):
        from tools.emulator.prepare.harness import FirmwareHarness
        from tools.firmware_registry import firmware_for_source
        rt = manifest['runtime']
        self.manifest, self.base, self.data, self.rt = manifest, base, data, rt
        self.words = [(int(w['address'], 16), int(w['old'], 16), int(w['new'], 16)) for w in manifest['words']]
        self.state = base+rt['state_offset']
        self.layout = rt['state_layout']
        self.nonce = int(rt['nonce'], 16)
        focalized_ui = any(init.get('name') == 'initialize_focalized_ui_main' for init in manifest.get('inits', []))
        # Q/Fn registration walks the real popup tables (~5.2M instructions).
        # controls' late init also uses kernel0's memcpy at 0x4352c.
        self.instruction_bound = 10_000_000 if focalized_ui else INSTRUCTION_BOUND
        # Its INIT also stores past the harness's default 1,048,576-entry log.
        self.store_bound = 1 << 22 if focalized_ui else None
        self.init_instruction_bound = max(self.instruction_bound, INIT_INSTRUCTION_BOUND)
        declared_stubs = list(CALLEE_STUBS)
        implied = []
        if any(init.get('name') == 'initialize_focalized_ui_main'
               for init in manifest.get('inits', [])):
            implied += FOCALIZED_INIT_CALLEE_STUBS
        self.vfp = dict(FOCALIZED_VFP) if any(
            init.get('mod') == 'focalized-ui' and init.get('name') == 'show'
            for init in manifest.get('inits', [])) else {}
        if any(lib.get('name') == 'lifetime' for lib in manifest.get('libs', [])):
            implied += LIFETIME_CALLEE_STUBS
        for address, value in implied:
            if address not in {a for a, _ in declared_stubs}:
                declared_stubs.append((address, value))
        # A hook-free or ISP-only mod can link lifetime services from image
        # sections absent from its hook table. Substitutions must still name
        # verified, mapped stock instructions, never arbitrary scratch memory.
        # The build's own firmware: a runtime build is tested on its target.
        firmware = manifest.get('target') or firmware_for_source(__file__)
        self.sections = tuple(dict.fromkeys((*mapped_sections(firmware,
            [a for a, _, _ in self.words]+[a for a, _ in declared_stubs]),
            *(('kernel0',) if focalized_ui else ()), *EXTRA_SECTIONS)))
        # Zero-hook entry-only builds map the firmware's largest code section
        # (x70-110 section5, x100t-111 stream-0032025c).
        self.sections = self.sections or (largest_mapped_section(firmware),)
        self.h = FirmwareHarness(profile=recipe_profile(firmware), sections=self.sections, ram_fixture=(), cpu=0, payloads=((base, data),), fetch_guard=True)
        from tools.emulator.prepare.core_devices import kernel_timers
        self.h.attach(kernel_timers())
        self.callee_stubs = []
        self.timer_callbacks = []
        self.posted_callbacks = []
        for address, value in declared_stubs:
            entry = dict(address=hex(address), symbol=CALLEE_STUB_NAMES.get(address),
                         return_value=value, calls=0)
            self.callee_stubs.append(entry)
            def substitute(ctx, entry=entry, address=address):
                entry['calls'] += 1
                if address == UI_SYS_START_TIMER:
                    self.timer_callbacks.append(ctx.reg('r2'))
                return entry['return_value']
            self.h.stub(address, substitute, label='declared runtime-test callee')
        self.seeds, self.ops = [], []
        self.code = bytearray(data[:rt['code_size']])
        self.init_stock_words = {}
        symbols = {s['name']: s for s in manifest['symbols']}
        self.symbols = symbols
        if 'FM_TimerClock_milliseconds' in symbols:
            self.h.stub(int(symbols['FM_TimerClock_milliseconds']['address'], 16), WORK_INIT_CLOCK_MS,
                        label='declared runtime-test clock')
        if 'x70_menu_post' in symbols:
            # The UI task is not part of the isolated caller. Record the
            # callbacks it would run so TEARDOWN can drain them.
            self.h.observe(int(symbols['x70_menu_post']['address'], 16),
                           lambda ctx: self.posted_callbacks.append(ctx.reg('r0')),
                           label='posted UI callback')
        self.initializer_calls = []
        if STUB_INITIALIZERS:
            for entry in initializer_stubs(manifest, base, rt['code_size']):
                self.callee_stubs.append(entry)
                def substitute_init(ctx, entry=entry):
                    entry['calls'] += 1
                    self.initializer_calls.append(entry['address'])
                    return 0
                self.h.stub(int(entry['address'], 16), substitute_init,
                            label='declared isolated runtime initializer')
        self.init_data = []
        for address, size in INIT_DATA_RANGES:
            if size <= 0 or not any(base <= address and address+size <= base+len(image)
                                    for base, image in self.h.images):
                raise ValueError('Initializer data range is outside mapped images')
            if any(address < word+4 and word < address+size for word, _, _ in self.words):
                raise ValueError('Initializer data range overlaps a hook word')
            before = self.read(address, size)
            self.init_data.append(dict(address=address, size=size, before=before, after=before))
        self.control = int(symbols['x70mod_control']['address'], 16)
        self.worker = int(symbols['x70mod_worker_cache']['address'], 16)
        assert self.control == base and self.worker == base+rt['worker_offset']
        stub_end = self.worker+symbols['x70mod_worker_cache']['size']
        assert symbols['x70mod_worker_cache']['size'] > 0 and stub_end <= base+rt['words_offset']
        for at in range(base, stub_end, 4):
            word = struct.unpack_from('<I', data, at-base)[0]
            if word & 0xffff0fff == MCR_DCCIMVAC:
                self.h.observe(at, self._op('dccimvac', (word >> 12) & 15), label='dccimvac')
            elif word == MCR_ICIALLU:
                self.h.observe(at, self._op('iciallu'), label='iciallu')
            elif word in BARRIERS:
                self.h.observe(at, self._op(BARRIERS[word]), label=BARRIERS[word])

    def _op(self, name, register=None):
        def record(ctx):
            self.ops.append((name, ctx.reg(f'r{register}')) if register is not None else (name,))
        return record

    def replace(self, address, raw, reason):
        self.h.replace_payload(address, bytes(raw), reason=reason)
        self.code[address-self.base:address-self.base+len(raw)] = raw

    def seed(self, address, raw, reason):
        self.h.board.write_memory(address & ~UNCACHED, bytes(raw), 0)
        self.seeds.append(dict(address=hex(address), size=len(raw), sha256=sha(bytes(raw)), reason=reason))

    def read(self, address, size):
        return bytes(self.h.board.read_memory(address & ~UNCACHED, size, 0))

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def init_runner_store(self, address):
        """A store of lib/init.S's runner itself: its painted init stack, its
        four init-stack record words (peak, overflows, init, refused) and the
        boot events' subscriber call counters."""
        address &= ~UNCACHED
        if address in self.event_counters:
            return True
        stack = self.symbols.get('x70mod_init_stack')
        if stack and 0 <= address - (int(stack['load_address'], 16) & ~UNCACHED) < stack['size']:
            return True
        peak = self.symbols.get('x70mod_init_stack_peak')
        return bool(peak) and 0 <= address - (int(peak['load_address'], 16) & ~UNCACHED) < 16

    def stock_word(self, address):
        """The mapped stock image's word at address."""
        for base, image in self.h.images:
            if base <= address and address + 4 <= base + len(image):
                return struct.unpack_from('<I', image, address - base)[0]
        raise KeyError(hex(address))

    def current(self):
        return [self.word(a) for a, _, _ in self.words]

    def stock_bytes_after(self):
        """Hooks are restored, declared initializer data keeps its published
        value, and stock words INIT registered hold their expected values."""
        for address, value in self.init_stock_words.items():
            assert self.word(address) == value, 'registered menu root changed'
        for base, image in self.h.images:
            expected = bytearray(image)
            for entry in self.init_data:
                address, size = entry['address'], entry['size']
                if base <= address and address+size <= base+len(image):
                    expected[address-base:address-base+size] = entry['after']
            sites = {a for a in [*(a for a, _, _ in self.words), *self.init_stock_words]
                     if base <= a < base+len(image)}
            live = self.read(base, len(image))
            for a in sites:
                o = a-base
                live = live[:o]+image[o:o+4]+live[o+4:]
            if live != expected:
                from itertools import islice
                changed = list(islice((hex(base+i) for i, (actual, expected_byte) in
                                      enumerate(zip(live, expected)) if actual != expected_byte), 16))
                raise AssertionError('stock bytes outside the word sites changed: ' + str(changed))

    def check_saved(self, result):
        regs = result['registers']
        assert all(regs[k] == v for k, v in SENTINELS.items()), 'callee-saved register changed'
        assert regs['sp'] == self.sp

    def control_call(self, op, cpu=0):
        token = (self.word(self.state+self.layout['token'])+0x01010101) & 0xffffffff or 1
        self.seed(self.state+self.layout['token'], struct.pack('<I', token), 'host token')
        self.seed(self.state+self.layout['control_mailbox'], b'\xa5'*self.layout['control_mailbox_size'],
                  'host mailbox fill')
        self.ops.clear()
        from tools.emulator.prepare.harness import STACK_POINTER
        self.sp = STACK_POINTER
        bound = dict(store_limit=self.store_bound) if self.store_bound else {}
        result = self.h.call(self.control, (op,), cpu=cpu, record_stores=True,
                             registers=dict(SENTINELS, **self.vfp), **bound,
                             max_instructions=self.init_instruction_bound if op in (OP_INIT, OP_TEARDOWN, OP_ROLLBACK)
                             else self.instruction_bound)
        assert result['returned'] and result['failure'] is None and result['return_value'] == 0, (result['failure'], self.callee_stubs)
        self.check_saved(result)
        mailbox = struct.unpack('<11I', self.read(self.state+self.layout['control_mailbox'], 44))
        assert mailbox[0] == self.nonce and mailbox[1] == op and mailbox[7] == token, mailbox
        assert mailbox[8] == self.word(self.state+self.layout['inits_done']), mailbox
        assert mailbox[9] == self.word(self.state+self.layout['finis_done']), mailbox
        assert mailbox[10] == self.word(self.state+self.layout['live']), mailbox
        assert mailbox[6] == CPU_IDS[cpu], mailbox
        assert self.read(self.base, len(self.code)) == bytes(self.code), 'code changed'
        state_lo = self.state & ~UNCACHED
        state_hi = state_lo+self.layout['size']
        outside = [(a, w, v) for a, w, v, pc in result['stores'] if not state_lo <= a < state_hi]
        return dict(status=struct.unpack('<i', struct.pack('<I', mailbox[2]))[0], result=mailbox[3],
                    new=mailbox[4], old=mailbox[5], cpu=hex(mailbox[6]), token=hex(token),
                    inits_done=mailbox[8], finis_done=mailbox[9], live=mailbox[10],
                    instructions=result['instructions'], word_stores=outside, cache_ops=list(self.ops))

    def drain(self, op, attempts=8):
        """TEARDOWN or ROLLBACK until nothing is held, running the stock timer
        and posted UI callbacks the camera's tasks would run between attempts.
        Posted UI work runs only after the finis: before that it is the open
        app's frame work, and a Focalized UI session closes in its own step."""
        result = self.control_call(op)
        for _ in range(attempts):
            if not result['result'] and result['status'] == 0:
                break
            pending = list(self.timer_callbacks)
            self.timer_callbacks.clear()
            if result['finis_done']:
                pending += self.posted_callbacks
                self.posted_callbacks.clear()
            for callback in pending:
                called = self.h.call(callback, (), cpu=0, max_instructions=self.instruction_bound)
                assert called['returned'] and called['failure'] is None, called
            result = self.control_call(op)
        return result

    def probe(self):
        """{name: (load address, value)} of the region-probe counters, if built in."""
        return {n: (int(self.symbols[n]['load_address'], 16),
                    self.word(int(self.symbols[n]['load_address'], 16)))
                for n in PROBE + LATE_PROBE if n in self.symbols}

    def fixture(self):
        """{finis, ticks, store, timer} of the lifetime fixture, if built in."""
        names = ('lifetime_fixture_finis', 'lifetime_fixture_ticks', 'lifetime_fixture_store',
                 'lifetime_fixture_timer')
        if names[0] not in self.symbols:
            return None
        return {name.split('_')[-1]: self.word(int(self.symbols[name]['load_address'], 16)) for name in names}

    def calls(self, name):
        return sum(entry['calls'] for entry in self.callee_stubs if entry['symbol'] == name)

    def worker_call(self, cpu, length=8):
        mailbox = self.state+self.layout['worker_mailbox']
        nonce = 0x5a5a0000 | cpu
        self.seed(mailbox, b'\xa5'*16, 'host worker mailbox fill')
        descriptor = self.h.alloc(8, data=struct.pack('<2I', mailbox, nonce))
        self.ops.clear()
        from tools.emulator.prepare.harness import STACK_POINTER
        self.sp = STACK_POINTER
        result = self.h.call(self.worker, (descriptor | UNCACHED, length), cpu=cpu, record_stores=True,
                             registers=dict(SENTINELS), max_instructions=INSTRUCTION_BOUND)
        assert result['returned'] and result['failure'] is None, result['failure']
        self.check_saved(result)
        values = struct.unpack('<4I', self.read(mailbox, 16))
        lo = mailbox & ~UNCACHED
        stores = [(a, w) for a, w, v, pc in result['stores']]
        return dict(return_value=result['return_value'], mailbox=values, nonce=nonce, stores=stores,
                    mailbox_range=(lo, lo+16), cache_ops=list(self.ops))


def expected_publish_ops(words):
    ops = []
    for address, _, _ in words:
        line = address & ~0x1f
        ops += [('dccimvac', line), ('dsb',), ('dsb',), ('dccimvac', line)]
    return ops+[('dsb',), ('iciallu',), ('dsb',), ('isb',)]+FINISH


class RuntimeStubChecks:
    """The control-stub cases of one runtime build (`build_dir`, else the
    default build), in order on one stub; mixed into a TestCase."""
    build_dir = None

    def test_control_stub_cases_in_order(self):
        build_dir = Path(self.build_dir)
        (build_dir/RECORD).unlink(missing_ok=True)      # only a run that passes now leaves a record
        manifest, base, data = load_build(build_dir)
        s = self.stub = Stub(manifest, base, data)
        s.event_counters = event_counters(build_dir)
        seq = self.seq = modtest.Sequence(self)
        c = seq.case
        words, n = s.words, len(s.words)
        old = [o for _, o, _ in words]
        new = [w for _, _, w in words]

        with c('words-table-matches-manifest') as case:
            assert n == s.rt['words_count'] <= s.rt['words_capacity']
            table = data[s.rt['words_offset']:s.rt['words_offset']+12*n]
            assert [struct.unpack_from('<3I', table, 12*i) for i in range(n)] == words
            assert struct.unpack_from('<I', data, s.rt['words_count_offset'])[0] == n
            assert s.current() == old, 'mapped images do not hold the manifest old words'
            case.note(words=n)

        with c('status-stock') as case:
            r = s.control_call(3)
            assert (r['status'], r['result'], r['new'], r['old'], r['word_stores']) == (0, n, 0, n, [])
            assert r['inits_done'] == 0
            case.note(**{k: r[k] for k in ('result', 'new', 'old', 'cpu', 'inits_done')})

        with c('install-cpu0') as case:
            r = s.control_call(1)
            assert (r['status'], r['result'], r['new'], r['old']) == (0, n, n, 0), r
            assert s.current() == new
            assert [(a, w) for a, w, v in r['word_stores']] == [(a, 4) for a, _, _ in words], r['word_stores']
            assert [v for a, w, v in r['word_stores']] == new
            assert r['cache_ops'] == expected_publish_ops(words), r['cache_ops']
            assert s.word(s.state+s.layout['installed']) == 1
            s.stock_bytes_after()
            case.note(stores=n, cache_ops=len(r['cache_ops']), instructions=r['instructions'])

        with c('status-installed'):
            r = s.control_call(3)
            assert (r['status'], r['result'], r['new'], r['old'], r['word_stores']) == (0, n, n, 0, [])

        # INIT: once, after INSTALL, every table entry in order (region-probe:
        # FM_BootSettings and FM_BootScreenOn subscribers that increment counters and record CPU ids).
        inits = manifest.get('inits', [])
        with c('init-cpu0', inits=[i['name'] for i in inits]) as case:
            assert len(inits) == s.rt['inits_count']
            for init in inits:
                offset = int(init['subscriber'], 16) - base
                assert struct.unpack_from('<I', data, offset)[0] == int(init['address'], 16)
            before = s.probe()
            r = s.control_call(4)
            if STUB_INITIALIZERS:
                assert s.initializer_calls == [hex(int(init['address'], 16)) for init in inits]
            assert (r['status'], r['result'], r['new'], r['old'], r['inits_done']) == (0, len(inits), n, 0, 1), r
            assert s.word(s.state+s.layout['inits_done']) == 1 and s.current() == new
            after = s.probe()
            for entry in s.init_data:
                entry['after'] = s.read(entry['address'], entry['size'])
            if any(init['name'] == 'initialize_focalized_ui_main' for init in inits):
                # A card leases an empty stock menu root while its page is
                # open (menu/page_roots.c), so INIT builds nodes and leaves
                # menu_tree_roots alone; stock_bytes_after() checks that.
                roots = {a for a, w, v in r['word_stores']
                         if MENU_ROOTS <= a < MENU_ROOTS + 4 * MENU_ROOT_COUNT and w == 4}
                assert not roots, ('INIT changed a stock menu root', sorted(map(hex, roots)))
                s.stock_bytes_after()
            if before:
                assert set(after) == set(PROBE) | set(LATE_PROBE), after
                assert [after[k][1] for k in PROBE] == [before[PROBE[0]][1]+1, before[PROBE[1]][1]+1, CPU_IDS[0]], after
                assert [after[k][1] for k in LATE_PROBE] == [before[LATE_PROBE[0]][1]+1, CPU_IDS[0]], after
                probe_sites = {after[k][0] for k in PROBE + LATE_PROBE}
                stores = {(a, w) for a, w, v in r['word_stores'] if not s.init_runner_store(a)}
                if s.fixture() is not None:
                    # The fixture's registry and counters live in the region;
                    # its one stock store is the recorded menu root slot.
                    stores = {(a, w) for a, w in stores if not base <= a < base + len(data)}
                    probe_sites = {FIXTURE_ROOT_SLOT}
                assert stores <= {(a, 4) for a in probe_sites}, r['word_stores']
            elif not inits:
                assert r['word_stores'] == [], r['word_stores']
            case.note(result=r['result'], probe={k: hex(v[1]) for k, v in after.items()},
                      stores=len(r['word_stores']), instructions=r['instructions'])

        if s.init_data:
            with c('initializer-data-must-stay-at-its-published-value'):
                for entry in s.init_data:
                    altered = bytes([entry['after'][0] ^ 1]) + entry['after'][1:]
                    s.seed(entry['address'], altered, 'negative control: initializer data changed')
                    with self.assertRaises(AssertionError):
                        s.stock_bytes_after()
                    s.seed(entry['address'], entry['after'], 'restore initializer data')
                s.stock_bytes_after()

        with c('init-twice-refused-already'):
            r = s.control_call(4)
            assert (r['status'], r['result'], r['word_stores'], r['inits_done']) == (E_ALREADY, 0, [], 1), r
            assert s.probe() == after
            if STUB_INITIALIZERS:
                assert s.initializer_calls == [hex(int(init['address'], 16)) for init in inits]

        with c('status-reports-inits-done'):
            r = s.control_call(3)
            assert (r['status'], r['inits_done']) == (0, 1), r

        with c('install-twice-refused-stale' if n else 'empty-install-is-idempotent'):
            r = s.control_call(1)
            assert (r['status'], r['word_stores'], r['cache_ops']) == (
                E_STALE if n else 0, [], FINISH if n else expected_publish_ops(words)), r
            assert s.current() == new

        fixture = s.fixture()
        slot_stock = s.word(FIXTURE_ROOT_SLOT) if fixture is not None else None
        if fixture is not None:
            with c('init-recorded-stock-store-and-timer') as case:
                assert fixture['store'] == 0 and fixture['timer'] == 0 and fixture['finis'] == 0, fixture
                ticks = int(s.symbols['lifetime_fixture_ticks']['address'], 16)
                assert s.word(FIXTURE_ROOT_SLOT) == ticks and s.calls('ui_sys_start_timer') == 1
                r = s.control_call(OP_STATUS)
                assert (r['status'], r['live'], r['finis_done']) == (0, 2, 0), r
                case.note(live=r['live'])
            slot_stock = next(struct.unpack_from('<I', image, FIXTURE_ROOT_SLOT-base)[0]
                              for base, image in s.h.images if base <= FIXTURE_ROOT_SLOT < base+len(image))

        if fixture is not None:
            with c('drain-keeps-timers-stores-finis-and-hooks-alive'):
                setter=int(s.symbols['lifetime_fixture_set_ready']['address'],16)
                called=s.h.call(setter,(0,),max_instructions=INSTRUCTION_BOUND)
                assert called['returned'] and called['failure'] is None,called
                for op in (OP_TEARDOWN,OP_ROLLBACK):
                    r=s.control_call(op)
                    assert r['finis_done']==0 and r['live']>0,r
                    assert r['status']==(-16 if op==OP_ROLLBACK else 0),r
                    assert s.fixture()['finis']==0 and s.calls('ui_sys_stop_timer')==0
                    assert s.word(FIXTURE_ROOT_SLOT)==ticks and s.current()==new
                called=s.h.call(setter,(1,),max_instructions=INSTRUCTION_BOUND)
                assert called['returned'] and called['failure'] is None,called

        with c('teardown-runs-finis-and-stops-what-init-started') as case:
            r = s.drain(OP_TEARDOWN)
            assert (r['status'], r['result'], r['live'], r['finis_done'], r['inits_done']) == (0, 0, 0, 1, 1), r
            assert s.current() == new, 'TEARDOWN leaves the hooks to ROLLBACK'
            if fixture is not None:
                assert s.fixture()['finis'] == 1 and s.calls('ui_sys_stop_timer') == 1
                assert s.word(FIXTURE_ROOT_SLOT) == slot_stock
                stock_stores = [(a, v) for a, w, v in r['word_stores'] if not base <= a < base + len(data)]
                assert stock_stores == [(FIXTURE_ROOT_SLOT, slot_stock)], r['word_stores']
            case.note(result=r['result'], instructions=r['instructions'])

        with c('teardown-is-repeatable-and-runs-finis-once'):
            r = s.control_call(OP_TEARDOWN)
            assert (r['status'], r['result'], r['finis_done']) == (0, 0, 1), r
            if fixture is not None:
                assert s.fixture()['finis'] == 1 and s.calls('ui_sys_stop_timer') == 1

        with c('init-after-teardown-refused'):
            r = s.control_call(OP_INIT)
            assert (r['status'], r['result'], r['word_stores']) == (E_ALREADY, 0, []), r

        with c('worker-cache-cpu1') as case:
            w = s.worker_call(1)
            lo, hi = w['mailbox_range']
            assert w['return_value'] == 0 and w['mailbox'] == (w['nonce'], CPU_IDS[1], 0, n), w['mailbox']
            assert all(lo <= a < hi for a, _ in w['stores']), w['stores']
            lines = [('dccimvac', a & ~0x1f) for a, _, _ in words]
            assert w['cache_ops'] == lines+[('dsb',), ('iciallu',), ('dsb',), ('isb',), ('dsb',)], w['cache_ops']
            assert s.current() == new
            case.note(mailbox=[hex(v) for v in w['mailbox']])

        with c('worker-cache-wrong-length-refused'):
            w = s.worker_call(1, length=12)
            assert w['return_value'] == (E_INVALID & 0xffffffff) and w['stores'] == [] and w['cache_ops'] == []

        with c('control-on-cpu1-refused'):
            r = s.control_call(2, cpu=1)
            assert (r['status'], r['word_stores']) == (E_INVALID, []) and r['cpu'] == hex(CPU_IDS[1])
            assert s.current() == new

        if words:
            foreign = (words[0][0], 0xe1a00000)
            with c('rollback-and-install-refuse-foreign-word', address=hex(foreign[0])):
                s.seed(foreign[0], struct.pack('<I', foreign[1]), 'foreign writer at the first word site')
                r = s.control_call(2)
                assert (r['status'], r['word_stores']) == (E_STALE, []), r
                assert s.current() == [foreign[1]]+new[1:]
                r = s.control_call(1)
                assert (r['status'], r['word_stores']) == (E_STALE, [])
                s.seed(foreign[0], struct.pack('<I', new[0]), 'restore our word')

        with c('broken-cookie-refuses-every-op'):
            nonce_at = s.state+s.layout['nonce']
            s.seed(nonce_at, struct.pack('<I', s.nonce ^ 1), 'broken lease cookie')
            for op in (OP_INSTALL, OP_ROLLBACK, OP_STATUS, OP_INIT, OP_TEARDOWN):
                # The mailbox still carries LEASE_NONCE from the code, so check by hand.
                token = 0x7f000000+op
                s.seed(s.state+s.layout['token'], struct.pack('<I', token), 'host token')
                result = s.h.call(s.control, (op,), record_stores=True, max_instructions=INSTRUCTION_BOUND)
                assert result['returned'] and result['return_value'] == 0
                mailbox = struct.unpack('<11I', s.read(s.state+s.layout['control_mailbox'], 44))
                assert struct.unpack('<i', struct.pack('<I', mailbox[2]))[0] == E_INVALID and mailbox[7] == token
                lo = s.state & ~UNCACHED
                assert all(lo <= a < lo+s.layout['size'] for a, _, _, _ in result['stores'])
            assert s.current() == new
            w = s.worker_call(1)
            assert w['mailbox'][1:] == (CPU_IDS[1], E_INVALID & 0xffffffff, 0) and w['cache_ops'] == [('dsb',)], w
            s.seed(nonce_at, struct.pack('<I', s.nonce), 'restore lease cookie')

        with c('oversized-count-refused'):
            count_at = base+s.rt['words_count_offset']
            s.replace(count_at, struct.pack('<I', s.rt['words_capacity']+1), 'oversized words count')
            r = s.control_call(2)
            assert (r['status'], r['word_stores']) == (E_INVALID, []), r
            s.replace(count_at, struct.pack('<I', n), 'restore words count')

        with c('rollback-cpu0') as case:
            r = s.control_call(2)
            assert (r['status'], r['result'], r['new'], r['old']) == (0, n, 0, n), r
            assert s.current() == old
            hook_sites = {a for a, _, _ in words}
            assert [(a, w, v) for a, w, v in r['word_stores'] if a in hook_sites] == \
                [(a, 4, o) for a, o, _ in words]
            if s.init_stock_words:
                # The registrations go back to their stock values (checked
                # by stock_bytes_after below).
                s.init_stock_words = {a: s.stock_word(a) for a in s.init_stock_words}
            assert r['cache_ops'] == expected_publish_ops(words)
            assert s.word(s.state+s.layout['installed']) == 0
            s.stock_bytes_after()
            case.note(stores=n)

        with c('rollback-of-stock-is-idempotent'):
            r = s.control_call(2)
            assert (r['status'], r['new'], r['old']) == (0, 0, n) and s.current() == old

        with c('reinstall-and-rollback'):
            r = s.control_call(1)
            assert r['status'] == 0 and s.current() == new
            r = s.control_call(2)
            assert r['status'] == 0 and s.current() == old

        if seq.failed is None:
            self.check_rollback_tears_down(manifest, base, data)
        if seq.failed is None:
            write_record(build_dir, seq, s)

    def check_rollback_tears_down(self, manifest, base, data):
        """ROLLBACK after INIT, with no TEARDOWN, runs the TEARDOWN work first."""
        s = Stub(manifest, base, data)
        with self.seq.case('rollback-without-teardown-tears-down') as case:
            assert s.control_call(OP_INSTALL)['status'] == 0
            assert s.control_call(OP_INIT)['status'] == 0
            r = s.drain(OP_ROLLBACK)
            assert (r['status'], r['finis_done'], r['live']) == (0, 1, 0), r
            assert s.current() == [o for _, o, _ in s.words]
            fixture = s.fixture()
            if fixture is not None:
                assert fixture['finis'] == 1 and s.calls('ui_sys_stop_timer') == 1
            s.stock_bytes_after()
            case.note(instructions=r['instructions'])


def write_record(build_dir, seq, stub):
    """RECORD in the tested build directory: the passing run, keyed by the
    manifest's SHA-256 (tools/x70_mod_install.py requires it)."""
    record = dict(result='pass', manifest_sha256=sha((build_dir/'manifest.json').read_bytes()),
                  recorded_utc=datetime.now(timezone.utc).isoformat(), summary=seq.summary(),
                  harness=dict(sections=list(stub.sections), callee_stubs=stub.callee_stubs,
                               devices=['kernel-timers'], vfp=stub.vfp,
                               instruction_bound=stub.instruction_bound,
                               init_instruction_bound=stub.init_instruction_bound,
                               store_bound=stub.store_bound,
                               init_stock_words={hex(a): hex(v) for a, v in stub.init_stock_words.items()},
                               init_data=[dict(address=hex(e['address']), size=e['size'],
                                   before_sha256=sha(e['before']), after_sha256=sha(e['after']))
                                   for e in stub.init_data]))
    path = build_dir/RECORD
    temporary = path.with_name(RECORD+'.tmp')
    temporary.write_text(json.dumps(record, indent=2)+'\n')
    os.replace(temporary, path)
    return path


CALLEE_STUBS = ()
EXTRA_SECTIONS = ()
INIT_DATA_RANGES = ()


def main():
    global CALLEE_STUBS, EXTRA_SECTIONS, INIT_INSTRUCTION_BOUND, INIT_DATA_RANGES, STUB_INITIALIZERS
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--build-dir', type=Path, required=True, help='a mod.py --mode runtime build')
    parser.add_argument('--stub-initializers', action='store_true',
                        help='isolate control mechanics with recorded initializer stubs; '
                             'requires separate full-board initialization coverage')
    parser.add_argument('-v', '--verbose', action='store_true')
    parser.add_argument('--callee-stub', action='append', default=[], metavar='ADDRESS=VALUE',
                        help='explicit isolated-harness callee substitution, recorded in the receipt')
    parser.add_argument('--section', action='append', default=[], help='additional verified firmware section for init dependencies')
    parser.add_argument('--init-instruction-bound', type=int, default=INSTRUCTION_BOUND,
                        help='bounded INIT work for builds with large native catalogs; recorded in the receipt')
    parser.add_argument('--init-data-range', action='append', default=[], metavar='ADDRESS:SIZE',
                        help='declared mutable data populated by INIT, preserved by rollback and recorded')
    args = parser.parse_args()
    STUB_INITIALIZERS = args.stub_initializers
    if args.init_instruction_bound <= 0: parser.error('INIT instruction bound must be positive')
    INIT_INSTRUCTION_BOUND = args.init_instruction_bound
    INIT_DATA_RANGES = tuple(tuple(int(v, 0) for v in pair.split(':')) for pair in args.init_data_range)
    if any(len(pair) != 2 for pair in INIT_DATA_RANGES): parser.error('INIT data range needs ADDRESS:SIZE')
    CALLEE_STUBS = tuple(tuple(int(v, 0) for v in pair.split('=')) for pair in args.callee_stub)
    EXTRA_SECTIONS = tuple(args.section)
    if any(len(pair) != 2 for pair in CALLEE_STUBS): parser.error('callee stub needs ADDRESS=VALUE')
    cls = type('BuildDirTests', (RuntimeStubChecks, unittest.TestCase), dict(build_dir=args.build_dir.resolve()))
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(cls)
    result = unittest.TextTestRunner(verbosity=2 if args.verbose else 1).run(suite)
    if result.wasSuccessful() and cls.build_dir is not None and (Path(cls.build_dir)/RECORD).is_file():
        record = json.loads((Path(cls.build_dir)/RECORD).read_text())
        print(json.dumps(dict(result=record['result'], cases=record['summary']['cases'],
                              record=str(Path(cls.build_dir)/RECORD)), indent=2))
    sys.exit(0 if result.wasSuccessful() else 1)


if __name__ == '__main__':
    main()
