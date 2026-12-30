"""Actual C_REC matrix dispatch with explicit action and trace sinks.

This qualifies state/event selection and transitions, not autofocus or movement.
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

ROOT = registry.ROOT
MACHINE = 70
STATES, EVENTS = 0x1bb053c, 0x1be59f0
WIDTHS, MATRICES, ACTIONS, FOLLOWS = 0x18c6a84, 0x18eb5f4, 0x18f072c, 0x18f1ea8
MATRIX, ACTION_TABLE, FOLLOW_TABLE = 0x18d9f28, 0x18f2ae8, 0x18ea768
RAM, STACK = 0x4000000, 0x1000000


@pytest.fixture(scope='module')
def native(tmp_path_factory,request):
    from fujimod.emulator.board import make_board
    from fujimod.emulator.definition import Definition
    from fujimod.emulator.driver_harness import DriverHarness
    from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
    from fujimod.emulator.harness_memory import MemoryLayout
    from fujimod.emulator.routine_board import RoutineBoard
    if not registry.source_path(registry.load('xt20-211')).is_file():
        pytest.skip('needs xt20-211 firmware')
    image, _, _ = xpp_mods.base_image('xt20-211')
    rows = {r['name']: r for r in csv.DictReader(
        stock_facts.ledger_file('xt20-211', 'symbols.tsv').open(), delimiter='\t')}
    row = rows['uism_step']
    start, end = int(row['address'],16), int(row['end'],16)
    body = image.data[start:end]
    assert hashlib.sha256(body).hexdigest() == row['sha256']
    execution = dict(processors=[dict(model='cortex-a7',released=True,mprofile=None,rprofile=None,
        registers=[['Pstate',0x13],['Sp',STACK]])],ram=[dict(base=0,size=RAM)],
        mappings=[dict(core=0,address=0,physical=0,size=RAM,permissions=7)],
        dma_mappings=[dict(address=0,physical=0,size=RAM,permissions=3)],peripherals=[],decoders=[],
        instructions_per_tick=[1,1])
    devices = dict(kind='xpp',cpus=[dict(mpidr=0x80000000,configuration_base=0xffff0000,cycles_per_tick=64)],
        gic=dict(distributor=0xffff1000,cpu_interface=0xffff2000,lines=256),nodes=[])
    board = make_board(Definition(execution,devices,()),{})
    caller = RoutineBoard(board,cpu_identity=(None,),device_graph={},input_manifest={'scene':{},'assets':{}})
    class NoSymbols:
        def entries(self,name): return ()
        def ranges(self,entry): return None
        def containing(self,address): return None
    real_actions = getattr(request, 'param', False)
    calls, options = [], {}
    images = [CodeImage('uism_step',start,body),
              CodeImage('trace sink',0x148ce18,bytes.fromhex('1eff2fe1'))]
    for action in (415,422,423,424,425,427,428):
        address = struct.unpack_from('<I',image.data,ACTION_TABLE+action*4)[0]
        row = rows[f'ui_c_rec_action_{action}']
        assert address == int(row['address'],16)
        body = bytes(image.data[address:int(row['end'],16)])
        assert hashlib.sha256(body).hexdigest() == row['sha256']
        images.append(CodeImage(f'actual action {action}',address,body))
    matrix = bytes(image.data[MATRIX:0x18e1de8])
    assert hashlib.sha256(matrix).hexdigest() == rows['ui_c_rec_matrix']['sha256']
    boundaries = {0x148dfc8:'mf_permission',0x149a0a4:'instant_af',0xb510b8:'setting',
                  0x1499f60:'af_transition',0x13ab918:'dispatch',
                  0x148db28:'release_permission',0x1498f20:'release_request'}
    images.extend(CodeImage(name,address,bytes.fromhex('1eff2fe1')) for address,name in boundaries.items())
    harness = DriverHarness(HarnessInputs(board=caller,memory=MemoryLayout((0,RAM),(),()),
        images=tuple(images),reserved_images=(),caller=CallerLayout(0x1000,STACK,(0x200000,0x210000)),
        symbols=NoSymbols(),observed_memory=((0,RAM),)),ram_fixture=(),fetch_guard=True)
    harness.stub(0x148ce18,0,label='explicit UI trace sink')
    for action in (415,422,423,424,425,427,428):
        address = struct.unpack_from('<I',image.data,ACTION_TABLE+action*4)[0]
        if not real_actions:
            harness.stub(address,action,label=f'explicit native action {action} sink')
    def boundary(name):
        def invoke(context):
            calls.append((name,context.arg(0),context.arg(1)))
            if name.endswith('permission'): return options['permission']
            if name == 'setting': return options['setting']
            return 17 if name == 'dispatch' else 77
        return invoke
    for address,name in boundaries.items():
        harness.stub(address,boundary(name),label=f'explicit {name} boundary; no autofocus or movement')
    root=tmp_path_factory.mktemp('ui-machine'); receipts=[]
    def run(state,event,follow=None,missing=False,permission=1,setting=1):
        calls.clear();options.update(permission=permission,setting=setting)
        harness.write(0x1158d9c,b'\0')
        width=struct.unpack_from('<H',image.data,WIDTHS+MACHINE*2)[0]
        assert width == 39
        harness.write(WIDTHS+MACHINE*2,struct.pack('<H',width))
        for base,value in ((MATRICES,0 if missing else MATRIX),(ACTIONS,ACTION_TABLE),(FOLLOWS,FOLLOW_TABLE)):
            harness.write(base+MACHINE*4,struct.pack('<I',value))
        cell=MATRIX+(event*width+state)*4
        original=bytes(image.data[cell:cell+4]); action,native_follow=struct.unpack('<Hh',original)
        harness.write(cell,struct.pack('<Hh',action,native_follow if follow is None else follow))
        harness.write(ACTION_TABLE,bytes(image.data[ACTION_TABLE:ACTION_TABLE+429*4]))
        harness.write(FOLLOW_TABLE,bytes(image.data[FOLLOW_TABLE:FOLLOW_TABLE+8]))
        assert struct.unpack_from('<II',image.data,FOLLOW_TABLE)==(0,0)
        harness.write(STATES+MACHINE*2,struct.pack('<H',state))
        harness.write(EVENTS+MACHINE*2,struct.pack('<H',event))
        writable=() if follow is None or follow>0 or missing else ((STATES+MACHINE*2,STATES+MACHINE*2+2),)
        result=harness.call(start,(MACHINE,),max_instructions=1000,record_stores=True,
            allowed_stores=writable,coverage=True)
        receipts.append(dict(state=state,event=event,follow=follow,missing=missing,result=result))
        (root/'receipts.json').write_text(json.dumps(receipts,indent=2))
        assert result['returned'] and result['failure'] is None,result
        result['boundary_calls']=list(calls)
        assert harness.read(EVENTS+MACHINE*2,2)==struct.pack('<H',event)
        return result,struct.unpack('<H',harness.read(STATES+MACHINE*2,2))[0]
    yield run
    board.close()


@pytest.mark.parametrize('state,press,release',[(4,423,427),(5,424,425),(6,415,428),(7,0,422)])
@pytest.mark.parametrize('event',[0x5c,0x5d])
def test_native_c_rec_dispatches_distinct_press_release_rows(native,state,press,release,event):
    result,current=native(state,event)
    assert result['return_value']==(press if event==0x5c else release)
    assert current==state and not result['stores']


@pytest.mark.parametrize('follow',[0,-5,-24])
def test_native_transition_updates_state_vector_and_preserves_event(native,follow):
    result,current=native(4,0x5c,follow)
    assert result['return_value']==423 and current==-follow


def test_native_missing_machine_matrix_leaves_state_and_event_untouched(native):
    result,current=native(4,0x5c,missing=True)
    assert result['return_value']==0 and current==4 and not result['stores']


@pytest.mark.parametrize('native',[True],indirect=True)
@pytest.mark.parametrize('state',[4,5])
@pytest.mark.parametrize('permission',[0,1])
@pytest.mark.parametrize('setting',[0,1])
def test_native_mf_press_uses_permission_and_state_specific_af_policy(native,state,permission,setting):
    result,current=native(state,0x5c,permission=permission,setting=setting)
    names=[call[0] for call in result['boundary_calls']]
    expected=['mf_permission']
    if permission:
        if state==5: expected+=['setting']
        expected+=['instant_af'] if state==4 or setting==1 else ['af_transition','dispatch']
    assert names==expected and current==state and not result['stores']
    assert result['return_value']==(0 if not permission else 1 if state==4 or setting==1 else 17)
    if permission and state==5:
        assert result['boundary_calls'][1]==('setting',0x286,0)


@pytest.mark.parametrize('native',[True],indirect=True)
@pytest.mark.parametrize('state',[4,5])
@pytest.mark.parametrize('permission',[0,1])
@pytest.mark.parametrize('setting',[0,1])
def test_native_release_checks_interval_only_in_state_four(native,state,permission,setting):
    result,current=native(state,0x5d,permission=permission,setting=setting)
    expected=['setting'] if state==4 else []
    blocked=state==4 and setting==1
    if not blocked:
        expected+=['release_permission']
        if permission: expected+=['release_request','dispatch']
    assert [call[0] for call in result['boundary_calls']]==expected
    assert result['return_value']==(17 if permission and not blocked else 0)
    assert current==state and not result['stores']
    if state==4: assert result['boundary_calls'][0]==('setting',0x1bb,0)
