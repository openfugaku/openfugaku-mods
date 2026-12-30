"""Execute checked preloaded transfers without any ROM or storage hardware."""
import json
import struct

import pytest
from fujimod.emulator.board import make_board
from fujimod.emulator.definition import Asset, Definition, Image
from tools import firmware_registry as registry

ROOT=registry.ROOT
ASSETS=ROOT/'fujimod/crates/recovery/assets'
RETURN=0x8000
RAM_SIZE=0x1000000
STACK=0xf00000


def prepared(address):
    layout=json.loads((ASSETS/'xpp-preloaded.generated.json').read_text())
    program=bytearray((ASSETS/'xpp-preloaded.generated.bin').read_bytes())
    layout['address']=address
    struct.pack_into('<3I',program,layout['config'],0x8100,0x190000,0x190001)
    struct.pack_into('<I',program,layout['config_reference'],address+layout['config'])
    execution=dict(processors=[dict(model='cortex-a7',released=True,mprofile=None,rprofile=None,
        registers=[['Pstate',0x13],['Sp',STACK]])],ram=[dict(base=0,size=RAM_SIZE)],
        mappings=[dict(core=0,address=base,physical=0,size=RAM_SIZE,permissions=7) for base in [0,0x40000000]],
        dma_mappings=[dict(address=base,physical=0,size=RAM_SIZE,permissions=3) for base in [0,0x40000000]],peripherals=[],decoders=[],instructions_per_tick=[1,1])
    devices=dict(kind='xpp',cpus=[dict(mpidr=0x80000000,configuration_base=0xffff0000,cycles_per_tick=64)],
        gic=dict(distributor=0xffff1000,cpu_interface=0xffff2000,lines=256),nodes=[])
    definition=Definition(execution,devices,(Asset('program',len(program)),),
                          images=(Image('program',layout['address']),))
    return make_board(definition,{'program':bytes(program)}),layout,bytes(program)


@pytest.mark.parametrize('address',[0x200000,0xb963c0,0xd40000])
@pytest.mark.parametrize('pstate',[0x13,0x93])
def test_relocated_preload_preserves_stock_gates_and_cache_without_storage(address,pstate):
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout,CodeImage,HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    class Symbols:
        def entries(self,name): return ()
        def ranges(self,entry): return None
        def containing(self,address): return None
    board,layout,program=prepared(address)
    with board:
        caller=RoutineBoard(board,cpu_identity=(None,),device_graph={},input_manifest={'scene':{},'assets':{}})
        inputs=HarnessInputs(board=caller,memory=MemoryLayout((0,RAM_SIZE),((0x40000000,0,RAM_SIZE),),()),
            images=(CodeImage('compiled preload helper',layout['address'],program),
                    CodeImage('cache publication callee placeholder',0x8100,bytes(4))),
            reserved_images=((layout['address'],layout['address']+layout['size']),),
            caller=CallerLayout(RETURN,STACK,(0x700000,0x710000)),symbols=Symbols(),observed_memory=((0,RAM_SIZE),))
        h=DriverHarness(inputs,ram_fixture=((0x190000,b'\x01\x01'),),fetch_guard=True)
        barriers=[]
        h.stub(0x8100,lambda ctx:barriers.append(1)or 0,label='Declared stock cache-publication boundary')
        result=h.call(address+layout['preloaded'],(),cpsr=pstate,inject_interrupts=False,
            max_instructions=1000,allowed_code=((address,address+layout['size']),))
        assert result['returned'] and result['failure'] is None and result['return_value']==0,result
        assert result['registers']['cpsr']&0x80==pstate&0x80
        assert barriers==[1]
        for flag in [0x190000,0x190001]:
            for value in [0,2,255]:
                h.write(flag,bytes([value]))
                result=h.call(address+layout['preloaded'],(),cpsr=pstate,max_instructions=1000,inject_interrupts=False)
                assert result['returned'] and result['failure'] is None and result['return_value']==0xffffff01,result
                assert result['registers']['cpsr']&0x80==pstate&0x80
                assert barriers==[1]
            h.write(flag,b'\x01')
