"""Execute the stack-free startup marker and verify its continuation state."""
import json
from pathlib import Path
import re
import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
import pytest
from fujimod.emulator.board import make_board
from fujimod.emulator.definition import Asset, Definition, Image

ASSETS = Path(__file__).resolve().parents[4] / 'fujimod/crates/recovery/assets'


@pytest.mark.parametrize('base', [0x10000, 0x103000])
@pytest.mark.parametrize('literal_load', [False, True])
def test_startup_preserves_registers_flags_and_unmapped_stack(base, literal_load):
    program = bytearray((ASSETS/'early-led-arm.generated.bin').read_bytes())
    layout = json.loads((ASSETS/'early-led-arm.generated.json').read_text())
    code_at = layout['config']+292
    code = list(Cs(CS_ARCH_ARM, CS_MODE_ARM).disasm(program[code_at:], base+code_at))
    assert all(not re.search(r'\b(?:sp|lr|r[5-9]|r10|r11)\b', i.op_str)
               and i.mnemonic not in ('bl', 'blx', 'bx') for i in code)
    assert code[-1].mnemonic == 'b' and code[-1].op_str == f'#{base+40:#x}'
    registers, continuation = base+0x1000, base+0x2000
    struct.pack_into('<I6I', program, layout['config'], 2,
                     registers, 0xff, 0xa5, registers+4, 0, 0x12345678)
    struct.pack_into('<I', program, layout['resume'], 0xe59f0004 if literal_load else 0xe1a00000)
    struct.pack_into('<2I', program, layout['resume']+8, continuation, 0x12345678)
    initial = {index:0xa0000000+index for index in [*range(13),14]}
    flags = 0xa80000d3
    supplied = {'program':bytes(program),'register-inputs':struct.pack('<2I', 0x76543210, 0xffffffff)}
    execution = dict(processors=[dict(model='cortex-r5f',released=True,mprofile=None,
        rprofile=dict(cp14_identity=0,tcm=dict(atcm=dict(bytes=0,reset=0),btcm=dict(bytes=0,reset=0))),
        registers=[['Pc',base],[{'Arm32':'Cpsr'},flags],['Sp',0],
                   *[[{'Arm32':{'R':name}},value] for name,value in initial.items()]])],
        ram=[dict(base=base,size=0x10000)],mappings=[dict(core=0,address=base,physical=base,size=0x10000,permissions=7)],
        dma_mappings=[dict(address=base,physical=base,size=0x10000,permissions=3)],peripherals=[],decoders=[],instructions_per_tick=[1,1])
    devices = dict(kind='xp5',boot_entry='rom',controls=None,storage=None,companion=None,displays=[],
                   interrupts=None,aprofile=[],windows=[],sd=[])
    definition = Definition(execution,devices,
        tuple(Asset(name,len(data))for name,data in supplied.items()),
        images=(Image('program',base),Image('register-inputs',registers)))
    with make_board(definition,supplied) as board:
        board.native.instruction_points(0,[continuation])
        board.run(1000)
        assert board.failure is None
        assert board.native.instruction_event() == (0,continuation)
        assert board.read_memory(registers,8) == struct.pack('<2I',0x765432a5,0x12345678)
        assert board.native.reg_read(0,json.dumps('Sp')) == 0
        assert board.native.reg_read(0,json.dumps({'Arm32':'Cpsr'})) == flags
        for name,value in initial.items():
            expected = 0x12345678 if literal_load and name == 0 else value
            assert board.native.reg_read(0,json.dumps({'Arm32':{'R':name}})) == expected
