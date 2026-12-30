"""Run the XP4 stack-call assembly with a synthetic single-core caller.

The cases below require a matching task identity. They do not define the
contract for a zero CONTEXTIDR, a mismatched task id, or an out-of-range id.
"""

from dataclasses import dataclass
import json
from pathlib import Path
import shlex
import struct

from elftools.elf.elffile import ELFFile
import pytest

from decomp.tools.mod_ninja_link import LinkEdge, register_link
from decomp.tools.ninja_graph import Graph, NinjaWorkspace
from fujimod.emulator.board import make_board
from fujimod.emulator.definition import Asset, Definition, Image
from fujimod.emulator.driver_harness import DriverHarness
from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
from fujimod.emulator.harness_memory import MemoryLayout
from fujimod.emulator.routine_board import RoutineBoard
from toolchains import arm_gnu


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
CODE = 0x10000
TABLE = 0x20000
TASK_STRIDE = 0x150
TASK_ID = 2
BOUNDS = TABLE + (TASK_ID - 1) * TASK_STRIDE + 0x0C
ORIGINAL_SP = 0x32000
OUTER_SP = 0x42000
INNER_SP = 0x52000
STACK_BYTES = 0x100
RAM_SIZE = 0x80000
ORIGINAL_BOUNDS = (ORIGINAL_SP - 0x1000, ORIGINAL_SP + 0x80)
WIDE_BOUNDS = (0, 0xFFFFFFFF)
CALLEE_SAVED = {f'r{i}': 0x12340000 + i for i in range(4, 12)}


class NoSymbols:
    """This board has no stock code or symbol database."""

    def entries(self, name):
        return ()

    def ranges(self, entry):
        return None

    def containing(self, address):
        return None


@dataclass
class StackCall:
    harness: DriverHarness
    symbols: dict[str, int]

    def run(self, target, args, *, stack_pointer=ORIGINAL_SP):
        result = self.harness.call(
            self.symbols[target], args, stack_pointer=stack_pointer,
            stack_bytes=STACK_BYTES, registers=CALLEE_SAVED, record_stores=True,
            allowed_stores=[
                (BOUNDS, BOUNDS + 8),
                *((sp - STACK_BYTES, sp + 4) for sp in (ORIGINAL_SP, OUTER_SP, INNER_SP)),
            ],
            inject_interrupts=False, max_instructions=200,
        )
        assert result['returned'] and result['failure'] is None, result['failure']
        return result

    def call(self, stack_top=OUTER_SP, callback='record_stack', argument=0xBEEF):
        return self.run('FM_Tasks_callOnStack', (stack_top, self.symbols[callback], argument))

    def observe(self, target, snapshots):
        address = self.symbols[target] if isinstance(target, str) else target

        def record(ctx):
            snapshots.append((ctx.reg('sp'), read_bounds(ctx)))

        self.harness.observe(address, record)


def read_bounds(reader):
    return struct.unpack('<II', reader.read(BOUNDS, 8))


@pytest.fixture(scope='module')
def linked_stack_call(tmp_path_factory):
    """Compile only stack.S and the callback fixture with a test-local Ninja graph."""
    compiler = arm_gnu.bin_directory(ROOT)
    if compiler is None:
        pytest.skip('pinned Arm GNU 13.2.Rel1 toolchain is unavailable')
    pins = arm_gnu.pins_file(ROOT)
    include = ROOT / 'decomp/mods/include'
    sources = (HERE.parent / 'stack.S', HERE / 'stack_call_fixture.S')
    workspace = NinjaWorkspace(tmp_path_factory.mktemp('xp4-stack-call'))
    script = workspace.directory / 'fixture.ld'
    script.write_text(f'SECTIONS {{ . = {CODE:#x}; .text : {{ *(.text .text.*) }} }}\n')
    elf = workspace.directory / 'fixture.elf'
    tools = arm_gnu.verified_files(compiler, json.loads(pins.read_text()))
    tool_files = [compiler.parent / name for name in tools]
    objects = tuple(workspace.directory / source.with_suffix('.o').name for source in sources)
    graph = Graph()
    graph.rule('xp4_test_assembly', '$action', depfile=True, audit=True)
    for source, obj in zip(sources, objects, strict=True):
        command = shlex.join(map(str, (
            compiler / 'arm-none-eabi-gcc', '-mcpu=cortex-a7', '-marm', f'-I{include}',
            '-MD', '-MF', obj.with_suffix('.o.d'), '-MQ', obj, '-c', source, '-o', obj,
        )))
        graph.edge([obj], 'xp4_test_assembly', [source],
                   implicit=[pins, *tool_files], variables={'action': command})
    with workspace.locked() as run:
        run.register('stack-call-assembly', graph)
        edge = LinkEdge(compiler / 'arm-none-eabi-ld', script, objects,
                        symbols={'kernel_task_blocks': TABLE}, flags=())
        register_link(run, edge, elf=elf, map_file=workspace.directory / 'fixture.map')
        run.build(elf)
    with elf.open('rb') as stream:
        image = ELFFile(stream)
        code = image.get_section_by_name('.text')
        assert code['sh_addr'] == CODE
        symbols = {s.name: s['st_value'] for s in image.get_section_by_name('.symtab').iter_symbols()}
        return code.data(), symbols


@pytest.fixture
def stack_call(linked_stack_call):
    code, symbols = linked_stack_call
    execution = dict(
        processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
                         registers=[['Pstate', 0xD3], ['Sp', ORIGINAL_SP]])],
        ram=[dict(base=0, size=RAM_SIZE)],
        mappings=[dict(core=0, address=0, physical=0, size=RAM_SIZE, permissions=7)],
        # Board loads the fixture through the physical bus before any call.
        dma_mappings=[dict(address=0, physical=0, size=RAM_SIZE, permissions=3)],
        peripherals=[], decoders=[], instructions_per_tick=[1, 1],
    )
    devices = dict(kind='xpp',
                   cpus=[dict(mpidr=0x80000000, configuration_base=0xFFFF0000, cycles_per_tick=64)],
                   gic=dict(distributor=0xFFFF1000, cpu_interface=0xFFFF2000, lines=256),
                   nodes=[])
    definition = Definition(execution, devices, (Asset('fixture', len(code)),),
                            images=(Image('fixture', CODE),))
    with make_board(definition, {'fixture': code}) as board:
        # Seed CP15 CONTEXTIDR through the CPU interface. The guest reads it normally.
        board.cpus[0].cpr_write(15, 0, 13, 0, 1, 0, False, TASK_ID)
        caller = RoutineBoard(board, cpu_identity=(None,), device_graph={},
                              input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(
            board=caller, memory=MemoryLayout((0, RAM_SIZE), (), ()),
            images=(CodeImage('fixture', CODE, code, readonly=True),), reserved_images=(),
            caller=CallerLayout(0x60000, ORIGINAL_SP, (0x70000, RAM_SIZE)),
            symbols=NoSymbols(), observed_memory=((0, RAM_SIZE),),
        )
        # Give the adjacent task distinct bounds. Using the wrong task slot
        # cannot satisfy the callback or the allowed-store assertions.
        ram = ((TABLE + 0x0C, struct.pack('<II', 0x1000, 0x1800)),
               (BOUNDS, struct.pack('<II', *ORIGINAL_BOUNDS)),
               (TABLE + TASK_STRIDE + 0xCC, struct.pack('<I', TASK_ID)))
        yield StackCall(DriverHarness(inputs, ram_fixture=ram, fetch_guard=True), symbols)


@pytest.mark.parametrize('requested_top', [OUTER_SP, OUTER_SP + 4, OUTER_SP + 8])
def test_callback_uses_aligned_stack_with_widened_bounds(stack_call, requested_top):
    snapshots = []
    stack_call.observe('record_stack', snapshots)
    result = stack_call.call(requested_top)
    # The routine clears the low 3 bits. A 16-byte mask would also move +8.
    assert snapshots == [(requested_top & ~7, WIDE_BOUNDS)]
    assert result['registers']['r0'] == 0xBEEF


def test_restores_task_bounds_stack_pointer_and_callee_saved_registers(stack_call):
    result = stack_call.call()
    assert read_bounds(stack_call.harness) == ORIGINAL_BOUNDS
    assert result['registers']['sp'] == ORIGINAL_SP
    assert {reg: result['registers'][reg] for reg in CALLEE_SAVED} == CALLEE_SAVED


def test_nested_call_restores_the_outer_stack_and_bounds(stack_call):
    snapshots = []
    for name in ('call_on_inner_stack', 'record_stack', 'resume_outer_stack'):
        stack_call.observe(name, snapshots)
    result = stack_call.call(callback='call_on_inner_stack', argument=INNER_SP)
    assert snapshots == [(OUTER_SP, WIDE_BOUNDS), (INNER_SP, WIDE_BOUNDS),
                         (OUTER_SP - 8, WIDE_BOUNDS)]
    assert result['registers']['sp'] == ORIGINAL_SP
    assert read_bounds(stack_call.harness) == ORIGINAL_BOUNDS


def test_partial_bound_updates_keep_the_current_stack_enclosed(stack_call):
    result = stack_call.call()
    bound_stores = [store for store in result['store_records']
                    if BOUNDS <= store['physical'] < BOUNDS + 8]
    assert [(s['physical'], s['width'], s['value']) for s in bound_stores] == [
        (BOUNDS, 4, WIDE_BOUNDS[0]), (BOUNDS + 4, 4, WIDE_BOUNDS[1]),
        (BOUNDS, 4, ORIGINAL_BOUNDS[0]), (BOUNDS + 4, 4, ORIGINAL_BOUNDS[1]),
    ]
    snapshots = []
    for address in dict.fromkeys(store['pc'] for store in bound_stores):
        stack_call.observe(address, snapshots)
    stack_call.call()
    assert [bounds for _, bounds in snapshots] == [
        ORIGINAL_BOUNDS, (WIDE_BOUNDS[0], ORIGINAL_BOUNDS[1]),
        WIDE_BOUNDS, (ORIGINAL_BOUNDS[0], WIDE_BOUNDS[1]),
    ]
    for sp, (lower, upper) in snapshots:
        assert ORIGINAL_SP - STACK_BYTES <= sp <= ORIGINAL_SP
        assert lower <= sp <= upper


def test_alternate_stack_is_outside_unwidened_bounds(stack_call):
    snapshots = []
    stack_call.observe('record_stack', snapshots)
    # Both calls run the same callback on the same alternate stack. This
    # synthetic containment check exercises only the bounds contract.
    stack_call.run('record_stack', (0xBEEF,), stack_pointer=OUTER_SP)
    stack_call.call()
    assert snapshots == [(OUTER_SP, ORIGINAL_BOUNDS), (OUTER_SP, WIDE_BOUNDS)]
    assert [lower <= sp <= upper for sp, (lower, upper) in snapshots] == [False, True]
