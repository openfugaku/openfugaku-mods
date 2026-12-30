"""Native XPP value/row resource readers over explicit table/publication fixtures.

Actual stock lookup/count/copy branches execute; menu lookup is a fixture.
This is not a complete UI option walkthrough or physical camera acceptance.
"""
import csv
import hashlib
import json
from pathlib import Path
import struct

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from tools import stock_facts

ROOT=registry.ROOT
HEADER,CHILD,GRANDCHILD=0x220000,0x220040,0x220080
VALUES,RECORDS,ROOT_ROWS,CHILD_ROWS=0x221000,0x222000,0x223000,0x223040
PROPERTY=0x4a
CHOICES=(0,4,7,9)
END=0x7ffffffe


@pytest.fixture(scope='module')
def native(tmp_path_factory):
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Definition
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout,CodeImage,HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    if not registry.source_path(registry.load('xt20-211')).is_file():pytest.skip('needs xt20-211 firmware')
    image,_,_=xpp_mods.base_image('xt20-211')
    rows={r['name']:r for r in csv.DictReader(stock_facts.ledger_file('xt20-211', 'symbols.tsv').open(),delimiter='\t')}
    images=[];entries={};digests={}
    for name in ('menu_row_resource','menu_value_resource','menu_row_count'):
        row=rows[name];start,end=int(row['address'],16),int(row['end'],16)
        data=image.data[start:end];digest=hashlib.sha256(data).hexdigest()
        assert digest==row['sha256']
        images.append(CodeImage(name,start,data));entries[name]=start;digests[name]=digest
    images.append(CodeImage('explicit table lookup sink',0xbeeab8,bytes.fromhex('1eff2fe1')))
    ram,stack=0x4000000,0x1000000
    execution=dict(processors=[dict(model='cortex-a7',released=True,mprofile=None,rprofile=None,
        registers=[['Pstate',0x13],['Sp',stack]])],ram=[dict(base=0,size=ram)],
        mappings=[dict(core=0,address=0,physical=0,size=ram,permissions=7)],
        dma_mappings=[dict(address=0,physical=0,size=ram,permissions=3)],
        peripherals=[],decoders=[],instructions_per_tick=[1,1])
    devices=dict(kind='xpp',cpus=[dict(mpidr=0x80000000,configuration_base=0xffff0000,cycles_per_tick=64)],
        gic=dict(distributor=0xffff1000,cpu_interface=0xffff2000,lines=256),nodes=[])
    board=make_board(Definition(execution,devices,()),{})
    caller=RoutineBoard(board,cpu_identity=(None,),device_graph={},input_manifest={'scene':{},'assets':{}})
    class NoSymbols:
        def entries(self,name):return ()
        def ranges(self,entry):return None
        def containing(self,address):return None
    harness=DriverHarness(HarnessInputs(board=caller,memory=MemoryLayout((0,ram),(),()),
        images=tuple(images),reserved_images=(),caller=CallerLayout(0x1000,stack,(0x200000,0x210000)),
        symbols=NoSymbols(),observed_memory=((0,ram),)),ram_fixture=(),fetch_guard=True)
    harness.stub(0xbeeab8,HEADER,label='explicit native table lookup result')
    root=tmp_path_factory.mktemp('resource-readers');receipts=[]
    (root/'inputs.json').write_text(json.dumps(dict(code_sha256=digests,table='synthetic 8-byte rows and 48-byte records'),indent=2))
    def configure(depth):
        header=lambda prop,rows,records:struct.pack('<6I',(prop<<16)|0x43,0,0,0,rows,records)
        values=b''.join(struct.pack('<II',value,0) for value in CHOICES)+struct.pack('<II',END,0)
        harness.write(VALUES,values)
        harness.write(RECORDS,b''.join(struct.pack('<12I',*(0x5000+index*0x100+field for field in range(12))) for index in range(len(CHOICES))))
        harness.write(HEADER,header(PROPERTY if depth==0 else 0x11,VALUES if depth==0 else ROOT_ROWS,RECORDS if depth==0 else 0))
        harness.write(ROOT_ROWS,struct.pack('<4I',111,CHILD,END,0))
        harness.write(CHILD,header(PROPERTY if depth==1 else 0x22,VALUES if depth==1 else CHILD_ROWS,RECORDS if depth==1 else 0))
        harness.write(CHILD_ROWS,struct.pack('<4I',112,GRANDCHILD,END,0))
        harness.write(GRANDCHILD,header(PROPERTY,VALUES,RECORDS))
    def call(name,*args):
        result=harness.call(entries[name],args,max_instructions=10000,record_stores=True,allowed_stores=(),
            coverage=True,registers={'cpacr':15<<20,'fpexc':1<<30,**{f'r{i}':0x12340000+i for i in range(4,12)}})
        receipts.append(dict(name=name,args=args,result=result));(root/'receipts.json').write_text(json.dumps(receipts,indent=2))
        assert result['returned'] and result['failure'] is None,result
        assert not result['stores']
        assert all(result['registers'][f'r{i}']==0x12340000+i for i in range(4,12))
        assert result['registers']['sp']==stack
        return result['return_value'],set(result['executed'])
    yield configure,call
    board.close()


@pytest.fixture(scope='module')
def declared_readers():
    target=json.loads((ROOT/'decomp/mods/targets/xt20-211.json').read_text())['symbols']
    metadata=json.loads((ROOT/'decomp/mods/lib/menu-stock-choices/quality/lib.json').read_text())
    result={}
    for row in metadata['xpp']['audit']['stock_reads']:
        result.setdefault(row['data'],set()).add(int(target[row['reader']],16))
    return result


@pytest.mark.parametrize('depth',[0,1,2])
@pytest.mark.parametrize('slot',[0,1,3,99])
@pytest.mark.parametrize('field',[0,5,11])
def test_native_value_resources_cover_first_later_and_absent_keys_at_every_depth(native,declared_readers,depth,slot,field):
    configure,call=native;configure(depth)
    value=CHOICES[slot] if slot<len(CHOICES) else slot
    result,executed=call('menu_value_resource',0x1234,PROPERTY,value,field)
    expected_slot=slot if slot<len(CHOICES) else 0
    assert result==0x5000+expected_slot*0x100+field
    first=(0x138b820,0x138b8f8,0x138b9c8)[depth]
    later=(0x138b84c,0x138b924,0x138b9f4)[depth]
    copy=(0x138b888,0x138b95c,0x138ba2c)[depth]
    assert {first,copy}<=executed
    assert (later in executed)==(slot!=0)
    for surface in ('menu','fn','quick'):
        assert {first,later}<=declared_readers[f'xpp_stock_quality_{surface}_rows']
        assert copy in declared_readers[f'xpp_stock_quality_{surface}_records']


@pytest.mark.parametrize('slot',[0,1,3])
@pytest.mark.parametrize('field',[0,5,11])
def test_native_row_resources_copy_all_record_words(native,declared_readers,slot,field):
    configure,call=native;configure(0)
    result,executed=call('menu_row_resource',0x1234,slot,field)
    assert result==0x5000+slot*0x100+field
    assert 0x138b764 in executed
    for surface in ('menu','fn','quick'):
        assert 0x138b764 in declared_readers[f'xpp_stock_quality_{surface}_records']
