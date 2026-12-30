"""Run both compiled terminal entries with explicit RAM-backed register inputs."""
import json
from pathlib import Path
import re
import struct

import pytest
from capstone import Cs, CS_ARCH_ARM, CS_ARCH_ARM64, CS_MODE_ARM
from fujimod.emulator.board import make_board
from fujimod.emulator.definition import Asset, Definition, Image

ROOT = Path(__file__).resolve().parents[4]
ASSETS = ROOT / 'fujimod/crates/recovery/assets'


@pytest.mark.parametrize('arch,model', [('arm', 'cortex-r5f'), ('aarch64', 'armv8a')])
@pytest.mark.parametrize('base', [0x10000, 0x100000])
def test_terminal_entry_is_stack_free_relocatable_and_sleeps_after_writes(arch, model, base):
    program = bytearray((ASSETS / f'green-led-{arch}.generated.bin').read_bytes())
    layout = json.loads((ASSETS / f'green-led-{arch}.generated.json').read_text())
    decoder = Cs(CS_ARCH_ARM if arch == 'arm' else CS_ARCH_ARM64, CS_MODE_ARM)
    code_offset = layout['config']+4+layout['capacity']*12
    code = list(decoder.disasm(program[code_offset:], base+code_offset))
    assert sum(i.size for i in code) == len(program)-code_offset
    assert all(not re.search(r'\b(?:sp|wsp)\b', i.op_str) and i.mnemonic not in ('bl','blx','blr','ret') for i in code)
    terminal = next(i.address for i in code if i.mnemonic == 'wfe')
    assert code[0].mnemonic == ('msr' if arch == 'aarch64' else 'cpsid')
    assert any(i.address < terminal and i.mnemonic == ('dsb' if arch == 'aarch64' else 'mcr') for i in code)
    assert any(i.mnemonic == 'b' and i.op_str.removeprefix('#') == hex(terminal) for i in code)
    registers = base+0x1000
    struct.pack_into('<I6I', program, layout['config'], 2,
                     registers, 0xff, 0xa5, registers+4, 0, 0x12345678)
    initial = struct.pack('<2I', 0x76543210, 0xffffffff)
    supplied = {'program':bytes(program),'register-inputs':initial}
    execution = dict(processors=[dict(model=model,released=True,mprofile=None,
        rprofile=(dict(cp14_identity=0, tcm=dict(atcm=dict(bytes=0, reset=0), btcm=dict(bytes=0, reset=0)))
                  if arch=='arm' else None),
        registers=[['Pc',base],['Pstate' if arch=='aarch64' else {'Arm32':'Cpsr'},0xd if arch=='aarch64' else 0x13],['Sp',0]])],
        ram=[dict(base=base,size=0x10000)],mappings=[dict(core=0,address=base,physical=base,size=0x10000,permissions=7)],
        dma_mappings=[dict(address=base,physical=base,size=0x10000,permissions=3)],peripherals=[],decoders=[],instructions_per_tick=[1,1])
    devices = dict(kind='xp5',boot_entry='rom',controls=None,storage=None,companion=None,displays=[],
                   interrupts=None,aprofile=[],windows=[],sd=[])
    if arch == 'aarch64':
        devices['interrupts'] = dict(affinities=[0], lines=128, distributor=0xfa000000,
                                    redistributor=0xfa080000, stride=0x20000, initial=[])
        devices['aprofile'] = [(0, dict(clock=dict(counter_hz=1000, ticks_per_second=1000),
            physical_irq=30, virtual_irq=27, pmu_hz=1000, implementation=None))]
    definition = Definition(execution,devices,
        tuple(Asset(name,len(data))for name,data in supplied.items()),
        images=(Image('program',base),Image('register-inputs',registers)))
    with make_board(definition,supplied) as board:
        board.native.instruction_points(0,[terminal])
        board.run(1000)
        assert board.failure is None
        assert board.native.instruction_event() == (0,terminal)
        assert board.read_memory(registers,8) == struct.pack('<2I',0x765432a5,0x12345678)
        assert board.read_memory(base,len(program)) == bytes(program)
        assert board.native.reg_read(0,json.dumps('Sp')) == 0

        # Execute the real sleep instruction, then let virtual time advance.
        board.native.instruction_resume(0, terminal)
        board.native.instruction_points(0, [])
        board.run(1000)
        assert board.failure is None
        assert board.quiescent, board.state()
        asleep = board.instructions
        board.run(10000)
        assert board.instructions == asleep
        assert board.quiescent, board.state()
        assert board.read_memory(registers,8) == struct.pack('<2I',0x765432a5,0x12345678)
        mask = 0x3c0 if arch == 'aarch64' else 0x1c0
        assert board.native.reg_read(0,json.dumps('Pstate')) & mask == mask
