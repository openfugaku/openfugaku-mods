"""Build and run freestanding XPP routines on a one-core test board."""

from contextlib import contextmanager

import pytest

from decomp.tools import mod, mod_ninja_compile, mod_ninja_link, mod_sd_card_a7, mod_xpp
from tools import firmware_registry as registry

CODE = 0x200000
CODE_SIZE = 0x10000
RETURN = 0x8000
STACK = 0xf00000
SCRATCH = (0x700000, 0xe00000)
RAM_SIZE = 0x3300000


def build_probe(work, sources, includes, *, entry, extra_flags=(), symbols=None, keep=(), events=()):
    build_cpu, build_toolchain, _ = mod_sd_card_a7.toolchain_modules()
    entry_firmware = registry.load('xt20-211')
    cpu = mod_xpp.mod_cpu(build_cpu, entry_firmware)
    try:
        tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
        build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
    except (OSError, KeyError, ValueError) as error:
        pytest.skip(str(error))
    flags = (*mod_sd_card_a7.compile_flags(cpu), *extra_flags, *(f'-I{path}' for path in includes))
    objects = tuple(
        mod_ninja_compile.build_object(mod_ninja_compile.ObjectEdge(tools.cc, source, flags), root=work)
        for source in sources
    )
    retained = ''.join(f'EXTERN({name})\n' for name in keep)
    ranges = ''.join(f"        . = ALIGN(8); __start_fm_ev_{name} = .; KEEP(*(fm_ev_{name})) __stop_fm_ev_{name} = .;\n"
                     for name in events)
    script = work / 'probe.ld'
    script.write_text(f"""ENTRY({entry})
{retained}SECTIONS {{
    . = {CODE:#x};
    .text : {{ *(.text .text.*) }}
    .rodata : {{
        *(.rodata .rodata.*)
{ranges}    }}
    .data : {{ *(.data .data.* .x70mod.shared.*) }}
    .bss (NOLOAD) : {{ *(.bss .bss.* COMMON) }}
    /DISCARD/ : {{ *(.ARM.exidx* .ARM.extab* .x70mod.hooks .x70mod.strings) }}
}}
""")
    link = mod_ninja_link.build(
        mod_ninja_link.LinkEdge(tools.ld, script, objects, symbols=symbols or {}),
        root=work,
    )
    elf = mod.read_elf(link.elf.read_bytes())
    image, _ = mod.region_image(elf, CODE, CODE_SIZE)
    entries = {name: symbol['value'] for name, symbol in elf['symbols'].items()}
    return image, entries


@contextmanager
def isolated_routine(image):
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Asset, Definition, Image
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard

    class Symbols:
        def entries(self, name):
            return ()

        def ranges(self, entry):
            return None

        def containing(self, address):
            return None

    execution = dict(
        processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
                         registers=[['Pstate', 0x13], ['Sp', STACK]])],
        ram=[dict(base=0, size=RAM_SIZE)],
        mappings=[dict(core=0, address=0, physical=0, size=RAM_SIZE, permissions=7)],
        dma_mappings=[dict(address=0, physical=0, size=RAM_SIZE, permissions=3)],
        peripherals=[], decoders=[], instructions_per_tick=[1, 1],
    )
    devices = dict(kind='xpp', cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000, cycles_per_tick=64)],
                   gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000, lines=256), nodes=[])
    definition = Definition(execution, devices, (Asset('probe', len(image)),), images=(Image('probe', CODE),))
    with make_board(definition, {'probe': image}) as board:
        caller = RoutineBoard(board, cpu_identity=(None,), device_graph={}, input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(
            board=caller, memory=MemoryLayout((0, RAM_SIZE), (), ()),
            images=(CodeImage('probe', CODE, image),), reserved_images=((CODE, CODE + len(image)),),
            caller=CallerLayout(RETURN, STACK, SCRATCH), symbols=Symbols(), observed_memory=((0, RAM_SIZE),),
        )
        yield DriverHarness(inputs, ram_fixture=(), fetch_guard=True)
