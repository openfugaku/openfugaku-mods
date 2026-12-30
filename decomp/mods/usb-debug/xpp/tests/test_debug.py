"""Checks for the X-T2 volatile USB debug entry (decomp/mods/usb-debug/xpp).

The card build goes through tools.sd_boot.xpp_mods, the same builder the SD card uses. The
behavior cases execute the real compiled C and the real thunk on FujiMod's bare Cortex-A7
driver guard:

* a generic board declares physical DRAM covering the firmware's low RAM and the mod region, plus
  one 4 KiB synthetic RAM window that stands in for the GPIO bank 1 input snapshot. No GPIO, USB
  or other device is modeled, and the window holds only the values a scenario writes;
* the stock configuration byte getter and the RAM-only setter are harness boundaries: each is a
  stub at its target symbol which checks its arguments and touches only the F7 byte. The setter's
  F7 write is a host write through the stub, not a guest store;
* the thunk's continuation is the declared return address of the target's native return symbol.

These are isolated single-routine calls. They do not model a whole-firmware boot, the native
key task, a real USB connection or both cores at once; `tests/test_xt2_native.py` covers the native
full-firmware case and documents its current model limit.
"""
import struct

import pytest


@pytest.fixture
def built(xt2_built):
    return xt2_built

STATE_FIELDS = ('phase', 'attempts', 'refusals', 'reason', 'original_f7', 'changes')
PHASE_IDLE, PHASE_ENABLED, PHASE_RESTORED, PHASE_FAULT = range(4)
REC = 3
F7_INDEX = 0xF7
STACK = 0x2000000
CALLER_RETURN = 0x1000
SCRATCH = (0x100000, 0x110000)


class Bench:
    """One isolated call board: the built region, one scenario's private state and two stubs."""

    def __init__(self, built, *, readback=True, **state):
        from fujimod.emulator.board import make_board
        from fujimod.emulator.definition import Asset, Definition, Image
        from fujimod.emulator.driver_harness import DriverHarness
        from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
        from fujimod.emulator.harness_memory import MemoryLayout, MemoryRegion
        from fujimod.emulator.routine_board import RoutineBoard

        self.built = built
        symbols = built.symbols
        self.state_address = symbols['usb_debug_xt20_state']
        self.toggle = symbols['usb_debug_xt20_toggle']
        self.entry = symbols['usb_debug_xt20_entry']
        self.native_return = symbols['xt20_usb_debug_fn_return']
        self.getter = symbols['xt20_usb_debug_cfg_get']
        self.setter = symbols['xt20_usb_debug_cfg_set_ram']
        self.cache = symbols['xt20_usb_debug_expected_cache']
        self.f7 = self.cache + F7_INDEX
        self.physical_window = symbols['xt20_usb_debug_physical_vbus'] & ~0xFFF
        low = [value for value in symbols.values() if value < self.physical_window]
        highest = max(*low, built.end)
        self.ram = max(0x1000000, (highest + 0xFFFF) & ~0xFFFF)
        self.calls = []

        region = bytearray(built.region)
        struct.pack_into('<6I', region, self.state_address - built.base,
                         *(state.get(name, 0) for name in STATE_FIELDS))
        region = bytes(region)
        execution = dict(
            processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
                             registers=[['Pstate', 0x13], ['Sp', STACK]])],
            ram=[dict(base=0, size=self.ram),
                 dict(base=self.physical_window, size=0x1000)],
            mappings=[dict(core=0, address=0, physical=0, size=self.ram, permissions=7),
                      dict(core=0, address=self.physical_window, physical=self.physical_window,
                           size=0x1000, permissions=7)],
            dma_mappings=[dict(address=0, physical=0, size=self.ram, permissions=3),
                          dict(address=self.physical_window, physical=self.physical_window,
                               size=0x1000, permissions=3)],
            peripherals=[], decoders=[], instructions_per_tick=[1, 1])
        devices = dict(
            kind='xpp',
            cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000, cycles_per_tick=64)],
            gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000, lines=256),
            nodes=[])
        placeholder = b'\x1e\xff\x2f\xe1'   # bx lr: the stubs never run it
        images = (CodeImage('usb-debug-xpp region', built.base, region),
                  CodeImage('configuration getter boundary', self.getter, placeholder),
                  CodeImage('configuration setter boundary', self.setter, placeholder))
        self.board = make_board(
            Definition(execution, devices, (Asset('region', len(region)),),
                       images=(Image('region', built.base),)), {'region': region})
        caller = RoutineBoard(self.board, cpu_identity=(None,), device_graph={},
                              input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(
            board=caller,
            memory=MemoryLayout((0, self.ram), (),
                                (MemoryRegion(self.physical_window, self.physical_window + 0x1000, 'sram'),)),
            images=images,
            reserved_images=(),
            caller=CallerLayout(CALLER_RETURN, STACK, SCRATCH),
            symbols=_NoSymbols(),
            observed_memory=((0, self.ram), (self.physical_window, self.physical_window + 0x1000)))
        self.h = DriverHarness(inputs, ram_fixture=(), fetch_guard=True)
        self.h.stub(self.getter, self._get, label='stock configuration byte getter')
        self.h.stub(self.setter, self._set(readback), label='stock RAM-only configuration setter')
        self.setup(**state)

    def __enter__(self):
        return self

    def __exit__(self, *exception):
        self.board.close()

    # -- harness boundaries -------------------------------------------------
    def _get(self, context):
        assert context.arg(0) == F7_INDEX
        self.calls.append(('get', context.arg(0)))
        return context.read(self.f7, 1)[0]

    def _set(self, readback):
        def setter(context):
            assert context.arg(0) == F7_INDEX
            assert context.arg(1) in (0, 1)
            self.calls.append(('set', context.arg(0), context.arg(1)))
            if readback:
                context.write(self.f7, bytes([context.arg(1)]))
            return None
        return setter

    # -- scenario memory ----------------------------------------------------
    def write(self, address, data):
        self.h.write(address, data)

    def setup(self, *, mode=REC, phase=PHASE_IDLE, f7=None, physical=0, debounced=0, driver=2,
              context=2, decision=0, klass=None, pointer=None):
        symbols = self.built.symbols
        self.write(symbols['xt20_usb_debug_mode_byte'], bytes([mode]))
        self.write(symbols['xt20_usb_debug_physical_vbus'], struct.pack('<I', physical))
        self.write(symbols['xt20_usb_debug_debounced_vbus'], struct.pack('<I', debounced))
        self.write(symbols['xt20_usb_debug_driver_state'], struct.pack('<H', driver))
        self.write(symbols['xt20_usb_debug_context_state'], bytes([context]))
        self.write(symbols['xt20_usb_debug_cable_decision'], bytes([decision]))
        self.write(symbols['xt20_usb_debug_context_class'],
                   struct.pack('<I', (0 if phase == PHASE_IDLE else 3) if klass is None else klass))
        self.write(symbols['xt20_usb_debug_cfg_pointer_cell'],
                   struct.pack('<I', self.cache if pointer is None else pointer))
        self.write(self.f7, bytes([(1 if phase == PHASE_ENABLED else 0) if f7 is None else f7]))

    # -- results ------------------------------------------------------------
    def state(self):
        return struct.unpack('<6I', self.h.read(self.state_address, 24))

    def f7_value(self):
        return self.h.read(self.f7, 1)[0]

    def call(self, entry=None, registers=None, args=()):
        return self.h.call(entry or self.toggle, args, max_instructions=2000,
                           registers=registers,
                           lr=None if entry is None else self.native_return,
                           allowed_code=((self.built.base,
                                          min(self.built.text_end, self.state_address)),),
                           record_stores=True, include_stack=True,
                           allowed_stores=((self.state_address, self.state_address + 24),
                                           (self.f7, self.f7 + 1),
                                           (STACK - 0x400, STACK + 64)))


class _NoSymbols:
    def entries(self, name):
        return ()

    def ranges(self, entry):
        return None

    def containing(self, address):
        return None


# -- card build ---------------------------------------------------------------

def test_build_replaces_only_the_image_size_word_and_keeps_the_boot_map(built):
    from decomp.tools import mod_sd_card_a7
    words = built.manifest['words']
    hooks = [word for word in words if word['kind'] == 'insn']
    assert len(hooks) == 1
    hook = hooks[0]
    site = built.symbols['xt20_usb_debug_fn_image_size_site']
    assert (hook['address'], hook['old'], hook['name']) == (hex(site), '0xe3a00006',
                                                            'usb_debug_xt20_entry')
    offset = (built.symbols['usb_debug_xt20_entry'] - site - 8) // 4
    assert int(hook['new'], 16) == 0xEA000000 | (offset & 0xFFFFFF)
    assert mod_sd_card_a7.linker_stubs(built.elf) == []
    edits = [word for word in words if word['kind'] == 'card-word']
    assert [(edit['address'], edit['old'], edit['new']) for edit in edits] == [
        (edit['address'], edit['old'], edit['new']) for edit in built.target['card_words']]
    for name in ('usb_debug_xt20_entry', 'usb_debug_xt20_toggle', 'usb_debug_xt20_state'):
        assert built.base <= built.symbols[name] < built.end


# -- isolated execution -------------------------------------------------------

def test_repeated_entries_after_enable_refuse_until_restore(built):
    with Bench(built) as bench:
        result = bench.call()
        assert result['returned'] and result['failure'] is None
        assert bench.state() == (PHASE_ENABLED, 1, 0, 0, 0, 1)
        assert bench.f7_value() == 1
        assert bench.calls == [('get', F7_INDEX), ('set', F7_INDEX, 1), ('get', F7_INDEX)]

        for _ in range(16):
            assert bench.call()['returned']
        assert bench.state() == (PHASE_ENABLED, 17, 16, 6, 0, 1)
        assert bench.f7_value() == 1

        bench.write(bench.built.symbols['xt20_usb_debug_context_class'], struct.pack('<I', 3))
        assert bench.call()['returned']
        assert bench.state() == (PHASE_RESTORED, 18, 16, 0, 0, 2)
        assert bench.f7_value() == 0

        assert bench.call()['returned']
        assert bench.state() == (PHASE_RESTORED, 19, 17, 1, 0, 2)
        assert bench.f7_value() == 0


@pytest.mark.parametrize('mode', [0, 3, 4, 5, 6, 9, 12])
def test_only_rec_mode_counts_and_acts(built, mode):
    with Bench(built, mode=mode) as bench:
        assert bench.call()['returned']
        if mode == REC:
            assert bench.state() == (PHASE_ENABLED, 1, 0, 0, 0, 1)
            assert bench.f7_value() == 1
        else:
            assert bench.state() == (PHASE_IDLE, 0, 0, 0, 0, 0)
            assert bench.f7_value() == 0
            assert bench.calls == []


@pytest.mark.parametrize('guard,reason,expected_f7', [
    ('phase', 1, 0),
    ('physical', 2, 0),
    ('debounced', 3, 0),
    ('driver', 4, 0),
    ('context', 5, 0),
    ('klass', 6, 0),
    ('decision', 9, 0),
    ('pointer', 7, 0),
    ('f7', 8, 1),
])
def test_each_guard_refuses_with_only_private_counters(built, guard, reason, expected_f7):
    scenario = dict(phase=PHASE_IDLE)
    if guard == 'phase':
        scenario['phase'] = PHASE_RESTORED
    elif guard == 'physical':
        scenario['physical'] = 0x4000
    elif guard == 'debounced':
        scenario['debounced'] = 1
    elif guard == 'driver':
        scenario['driver'] = 1
    elif guard == 'context':
        scenario['context'] = 1
    elif guard == 'klass':
        scenario['klass'] = 3
    elif guard == 'decision':
        scenario['decision'] = 1
    elif guard == 'pointer':
        scenario['pointer'] = built.symbols['xt20_usb_debug_expected_cache'] + 0x1000
    elif guard == 'f7':
        scenario['f7'] = 1
    with Bench(built, **scenario) as bench:
        result = bench.call()
        assert result['returned'] and result['failure'] is None
        assert bench.state() == (scenario['phase'], 1, 1, reason, 0, 0)
        assert bench.f7_value() == expected_f7
        assert ('set', F7_INDEX, 1) not in bench.calls


def test_restore_requires_the_debug_class_marker(built):
    with Bench(built, phase=PHASE_ENABLED, klass=0) as bench:
        assert bench.call()['returned']
        assert bench.state() == (PHASE_ENABLED, 1, 1, 6, 0, 0)
        assert bench.f7_value() == 1
        assert bench.calls == []


def test_setter_readback_fault_is_terminal(built):
    with Bench(built, readback=False) as bench:
        assert bench.call()['returned']
        assert bench.state() == (PHASE_FAULT, 1, 1, 10, 0, 0)
        assert bench.f7_value() == 0
        assert bench.calls == [('get', F7_INDEX), ('set', F7_INDEX, 1), ('get', F7_INDEX)]
        assert bench.call()['returned']
        assert bench.state() == (PHASE_FAULT, 2, 2, 1, 0, 0)


def test_thunk_preserves_registers_and_resumes_the_native_return(built):
    registers = {f'r{n}': 0x5000 + n for n in range(4, 13)}
    with Bench(built) as bench:
        result = bench.call(entry=bench.entry, args=(1, 2, 3, 4), registers=registers)
        assert result['returned'] and result['failure'] is None
        assert bench.state() == (PHASE_ENABLED, 1, 0, 0, 0, 1)
        assert bench.f7_value() == 1
        assert tuple(result['registers'][f'r{n}'] for n in range(4)) == (1, 2, 3, 4)
        assert result['registers']['r4'] == 0            # native zero result; IMAGE SIZE skips
        assert all(result['registers'][f'r{n}'] == 0x5000 + n for n in range(5, 13))
        assert result['registers']['sp'] == STACK
        assert result['registers']['lr'] == bench.native_return
        assert result['registers']['pc'] == bench.native_return


def test_write_inventory_is_private_state_and_the_checked_f7_byte(built):
    with Bench(built) as bench:
        result = bench.call()
        assert result['returned'] and result['failure'] is None
        state = bench.state_address
        expected = {
            state + 4 * STATE_FIELDS.index('attempts'): 1,
            state + 4 * STATE_FIELDS.index('original_f7'): 0,
            state + 4 * STATE_FIELDS.index('changes'): 1,
            state + 4 * STATE_FIELDS.index('reason'): 0,
            state + 4 * STATE_FIELDS.index('phase'): PHASE_ENABLED,
        }
        written = {address: value for address, width, value, pc in result['stores']
                   if not STACK - 0x400 <= address < STACK}
        assert written == expected
        assert all(width == 4 for address, width, value, pc in result['stores']
                   if not STACK - 0x400 <= address < STACK)
        # No guest instruction stores F7: only the checked stock setter call does.
        assert all(not bench.f7 <= address < bench.f7 + 1
                   for address, width, value, pc in result['stores'])
