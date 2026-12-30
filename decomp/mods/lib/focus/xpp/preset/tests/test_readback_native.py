"""Execute the XPP lifecycle helpers as pinned-compiler Cortex-A7 code.

No native lens events, firmware hook publication or physical timing are modeled.
"""
import json
import hashlib
from pathlib import Path
import shlex
import struct
import subprocess

import pytest

from decomp.tools import build_cpu, build_toolchain
from tools import firmware_registry as registry


def test_lifecycle_helpers_run_on_cortex_a7(tmp_path):
    from elftools.elf.elffile import ELFFile
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Definition
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    profile = build_cpu.PROFILES['xprocessor-pro-mods']
    toolchain = build_toolchain.resolve(profile.toolchain, registry.ROOT,
                                        build_toolchain.native_root(registry.ROOT))
    if not toolchain.cc.is_file():
        pytest.skip('needs pinned XPP Arm GNU 13.2.Rel1 compiler')
    build_toolchain.verify_host_tools(profile.toolchain, registry.ROOT, toolchain.root)
    source = tmp_path / 'readback.c'
    source.write_text('''
#include "readback.h"
void reset(struct FM_FocusReadback *s){FM_FocusReadback_reset(s);}
void invalidate(struct FM_FocusReadback *s){FM_FocusReadback_invalidate(s);}
int begin(struct FM_FocusReadback *s,struct FM_FocusReadbackTicket *t){return FM_FocusReadback_begin(s,t);}
int finish(struct FM_FocusReadback *s,const struct FM_FocusReadbackTicket *t,int ok,int p){return FM_FocusReadback_finish(s,t,ok,p);}
int read_sample(const struct FM_FocusReadback *s,struct FM_FocusReadbackSample *p){return FM_FocusReadback_read(s,p);}
''')
    elf_path = tmp_path / 'readback.elf'
    subprocess.run([str(toolchain.cc), *shlex.split(profile.flags), *shlex.split(profile.defaults),
        '-ffreestanding', '-nostdlib', '-Wall', '-Wextra', '-Werror',
        '-I', str(Path(__file__).resolve().parents[1]), str(source),
        '-Wl,-Ttext=0x400000', '-Wl,-e,reset', '-o', str(elf_path)], check=True)
    def digest(path):
        with path.open('rb') as stream:
            return hashlib.file_digest(stream, 'sha256').hexdigest()
    (tmp_path / 'build.json').write_text(json.dumps(dict(cpu_profile=profile.identifier,
        toolchain=profile.toolchain, compiler_sha256=digest(toolchain.cc),
        source_sha256=digest(source), elf_sha256=digest(elf_path),
        header_sha256=digest(Path(__file__).resolve().parents[1] / 'readback.h')), indent=2))
    with elf_path.open('rb') as stream:
        elf = ELFFile(stream)
        images = tuple(CodeImage(section.name, section['sh_addr'], section.data())
                       for section in elf.iter_sections()
                       if section['sh_flags'] & 2 and section['sh_type'] == 'SHT_PROGBITS' and section['sh_size'])
        symbols = {symbol.name: symbol['st_value'] for symbol in elf.get_section_by_name('.symtab').iter_symbols()
                   if symbol.name in ('reset', 'invalidate', 'begin', 'finish', 'read_sample')}
    ram, stack = 0x800000, 0x700000
    execution = dict(processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
        registers=[['Pstate', 0x13], ['Sp', stack]])], ram=[dict(base=0, size=ram)],
        mappings=[dict(core=0, address=0, physical=0, size=ram, permissions=7)],
        dma_mappings=[dict(address=0, physical=0, size=ram, permissions=3)],
        peripherals=[], decoders=[], instructions_per_tick=[1, 1])
    devices = dict(kind='xpp', cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000,
        cycles_per_tick=64)], gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000, lines=256), nodes=[])
    board = make_board(Definition(execution, devices, ()), {})
    caller = RoutineBoard(board, cpu_identity=(None,), device_graph={}, input_manifest={'scene': {}, 'assets': {}})
    class NoSymbols:
        def entries(self, name): return ()
        def ranges(self, entry): return None
        def containing(self, address): return None
    harness = DriverHarness(HarnessInputs(board=caller, memory=MemoryLayout((0, ram), (), ()),
        images=images, reserved_images=(), caller=CallerLayout(0x1000, stack, (0x200000, 0x210000)),
        symbols=NoSymbols(), observed_memory=((0, ram),)), ram_fixture=(), fetch_guard=True)
    state, ticket, old, sample = 0x202000, 0x202100, 0x202110, 0x202200
    receipts = []
    def call(name, *args):
        stores = ((sample, sample+12),) if name == 'read_sample' else ((state, state+24), (ticket, ticket+8))
        result = harness.call(symbols[name], args, max_instructions=1000, record_stores=True, allowed_stores=stores)
        receipts.append(dict(name=name, result=result))
        (tmp_path / 'receipts.json').write_text(json.dumps(receipts, indent=2))
        assert result['returned'] and result['failure'] is None, result
        return result['return_value']
    try:
        harness.write(sample, b'\xa5'*12)
        call('reset', state)
        assert call('begin', state, ticket) == 1
        assert call('finish', state, ticket, 1, (-123)&0xffffffff) == 1
        assert call('read_sample', state, sample) == 1
        assert struct.unpack('<IIi', harness.read(sample, 12)) == (1, 1, -123)
        harness.write(old, harness.read(ticket, 8))
        call('reset', state)
        assert call('begin', state, ticket) == 1
        assert call('finish', state, old, 1, 333) == 0
        assert call('read_sample', state, sample) == 0
        assert struct.unpack('<IIi', harness.read(sample, 12)) == (1, 1, -123)
        assert call('finish', state, ticket, 1, 200) == 1
        assert call('read_sample', state, sample) == 1
        assert struct.unpack('<IIi', harness.read(sample, 12)) == (2, 2, 200)
        assert call('begin', state, ticket) == 1
        call('invalidate', state)
        assert call('finish', state, ticket, 1, 300) == 0
        assert call('read_sample', state, sample) == 0
        for accepted, position in ((0, 300), (1, -32768)):
            assert call('begin', state, ticket) == 1
            assert call('finish', state, ticket, accepted, position&0xffffffff) == 0
            assert call('read_sample', state, sample) == 0
    finally:
        board.close()
