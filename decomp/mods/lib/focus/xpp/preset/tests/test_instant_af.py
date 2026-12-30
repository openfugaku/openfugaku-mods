"""Actual instant-AF command builders with explicit request/permission sinks.

No recording dispatcher, asynchronous focus or physical lens is emulated here.
"""
import csv
import hashlib
import json
import struct

import pytest
from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods
from tools import stock_facts

ROOT=registry.ROOT
RAM,STACK=0x4000000,0x1000000
BUILDERS=('ui_build_instant_af_request','ui_build_af_transition')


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
    for name in BUILDERS:
        row=rows[name];start,end=int(row['address'],16),int(row['end'],16)
        body=bytes(image.data[start:end]);digest=hashlib.sha256(body).hexdigest()
        assert digest==row['sha256']
        images.append(CodeImage(name,start,body));entries[name]=start;digests[name]=digest
    boundaries={0x1498b70:'permission',0xb510b8:'setting',0x148d518:'key_predicate',0x1498ab0:'command'}
    images.extend(CodeImage(name,address,bytes.fromhex('1eff2fe1')) for address,name in boundaries.items())
    execution=dict(processors=[dict(model='cortex-a7',released=True,mprofile=None,rprofile=None,
        registers=[['Pstate',0x13],['Sp',STACK]])],ram=[dict(base=0,size=RAM)],
        mappings=[dict(core=0,address=0,physical=0,size=RAM,permissions=7)],
        dma_mappings=[dict(address=0,physical=0,size=RAM,permissions=3)],peripherals=[],decoders=[],instructions_per_tick=[1,1])
    devices=dict(kind='xpp',cpus=[dict(mpidr=0x80000000,configuration_base=0xffff0000,cycles_per_tick=64)],
        gic=dict(distributor=0xffff1000,cpu_interface=0xffff2000,lines=256),nodes=[])
    board=make_board(Definition(execution,devices,()),{})
    caller=RoutineBoard(board,cpu_identity=(None,),device_graph={},input_manifest={'scene':{},'assets':{}})
    class NoSymbols:
        def entries(self,name):return ()
        def ranges(self,entry):return None
        def containing(self,address):return None
    harness=DriverHarness(HarnessInputs(board=caller,memory=MemoryLayout((0,RAM),(),()),
        images=tuple(images),reserved_images=(),caller=CallerLayout(0x1000,STACK,(0x200000,0x210000)),
        symbols=NoSymbols(),observed_memory=((0,RAM),)),ram_fixture=(),fetch_guard=True)
    calls=[];options={};receipts=[];root=tmp_path_factory.mktemp('instant-af')
    (root/'inputs.json').write_text(json.dumps(dict(code_sha256=digests,boundaries=boundaries),indent=2))
    def boundary(name):
        def invoke(context):
            count=8 if name=='command' else 2 if name=='setting' else 1
            calls.append((name,*(context.arg(i) for i in range(count))))
            return options.get(name,0)
        return invoke
    for address,name in boundaries.items():harness.stub(address,boundary(name),label='explicit '+name+' sink')
    def run(builder,case='ordinary',setting=0,key=0,flags=(0,0),permission=1,key_predicate=1):
        calls.clear();options.update(permission=permission,setting=setting,key_predicate=key_predicate)
        # Independent bytes in the actual native condition; ordinary zero fields
        # select command152, individual suppressors exercise each comparison.
        data={'ordinary':(0,0,0,0),'forced':(1,4,11,3),'af4':(0,4,0,0),
              'mode11':(0,0,11,0),'state3':(0,0,0,3)}[case]
        for address,value in zip((0x1158dec,0x11df5fc,0x1158ddb,0x1158dee),data):harness.write(address,bytes([value]))
        harness.write(0x11c70e0,struct.pack('<I',key))
        harness.write(0x11d0845,bytes([flags[0]]));harness.write(0x11d12bf,bytes([flags[1]]))
        harness.write(0x11cf9e2,b'\xa5')
        result=harness.call(entries[builder],(),max_instructions=2000,record_stores=True,
            allowed_stores=((0x11cf9e2,0x11cf9e3),),coverage=True)
        receipts.append(dict(builder=builder,case=case,setting=setting,key=key,flags=flags,
            permission=permission,key_predicate=key_predicate,calls=list(calls),result=result))
        (root/'receipts.json').write_text(json.dumps(receipts,indent=2))
        assert result['returned'] and result['failure'] is None,result
        assert harness.read(0x11cf9e2,1)==(b'\1' if permission else b'\xa5')
        if not permission:assert not result['stores']
        return list(calls),result
    yield run
    board.close()


@pytest.mark.parametrize('builder',BUILDERS)
@pytest.mark.parametrize('case',['ordinary','forced','af4','mode11','state3'])
@pytest.mark.parametrize('setting',[0,1])
@pytest.mark.parametrize('key',[0,0x29])
@pytest.mark.parametrize('flags',[(0,0),(0,2),(1,0),(1,2)])
def test_native_af_builder_queues_main_command_after_optional_native_commands(native,builder,case,setting,key,flags):
    calls,result=native(builder,case,setting,key,flags)
    expected=[('permission',101 if builder==BUILDERS[0] else 100)]
    if builder==BUILDERS[0] and case in ('ordinary','forced'):
        expected.append(('command',0x98,4,0,0,0,0x20c0000,0,0))
    expected.append(('setting',0x286,0))
    if setting==0 and key==0x29:
        expected.append(('key_predicate',0x29))
        if flags==(0,0):expected.append(('command',0x88,2,0,0,0,0x2160000,0,0))
        if flags==(1,2):expected.append(('command',0x88,1,0,0,0,0x2160000,0,0))
    expected.append(('command',100,0,0,0,0,0x2090000,0x803f,0))
    assert calls==expected


@pytest.mark.parametrize('builder',BUILDERS)
def test_native_af_permission_refusal_preserves_pending_flag_and_queues_nothing(native,builder):
    calls,result=native(builder,permission=0)
    assert calls==[('permission',101 if builder==BUILDERS[0] else 100)]


@pytest.mark.parametrize('builder',BUILDERS)
def test_native_key_predicate_refusal_only_suppresses_key_dependent_command(native,builder):
    calls,result=native(builder,key=0x29,key_predicate=0)
    assert ('key_predicate',0x29) in calls
    assert not any(call[:2]==('command',0x88) for call in calls)
    assert calls[-1]==('command',100,0,0,0,0,0x2090000,0x803f,0)
