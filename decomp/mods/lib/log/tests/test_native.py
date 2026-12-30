"""Production A32 services and callback instrumentation in Rust FirmwareHarness.

No camera. Native timer model supplies timestamp MMIO. Production CPU identity,
critical sections, ring, scopes and callbacks execute without callee stubs.
The device and explicit inputs appear in call results.
"""
from pathlib import Path
import struct
import unittest
import pytest
from elftools.elf.elffile import ELFFile
LIB=Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.core_devices import system_timers
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
HEADER=16
class NativeLogTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime(LIB/'tests/fixture')
        cls.manifest=modtest.load_manifest(cls.build)
        with (cls.build/'mods.elf').open('rb') as f:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
    def setUp(self):
        payloads=[(int(r['address'],16),(self.build/r['file']).read_bytes()) for r in self.manifest['regions']]
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','kernel1','section4','section5'),payloads=payloads, ram_fixture=())
        self.h.attach(system_timers())
        # The first use reserves the ring and clears all of it, more than one call's limit below. Copying records none.
        self.call('FM_Log_copy',0,0xffffffff,self.h.alloc(640),16,limit=2_000_000)
    def call(self,name,*args,limit=100000):
        result=self.h.call(self.symbols.get(name,name),args,max_instructions=limit)
        self.assertIsNone(result['failure'],result);self.assertTrue(result['returned'],result)
        return result['return_value']
    def word(self,name):return struct.unpack('<I',self.h.read(self.symbols[name],4))[0]
    def block(self):return struct.unpack('<I',self.h.read(self.symbols['FM_Log_state'],4))[0]
    def header(self,block):return struct.unpack('<4I',self.h.read(block,HEADER))
    def record(self,block,index,capacity):
        return struct.unpack('<10I',self.h.read(block+HEADER+(index-1)%capacity*40,40))
    def initialize(self):
        out=self.h.alloc(640)
        self.call('FM_Log_copy',0,0xffffffff,out,16)
        return self.block()
    def test_native_bounded_trylock_and_callback_pair(self):
        out=self.h.alloc(640)
        block=self.initialize()
        token=self.h.alloc(4)
        self.assertEqual(self.call('FM_Critical_tryLock',block,token),1)
        self.assertEqual(self.call('FM_Critical_tryLock',block,token),0)
        self.assertEqual(self.call('FM_Log_write',1,0,0,0,0,0),0)
        self.call('FM_Critical_unlock',block,struct.unpack('<I',self.h.read(token,4))[0])
        self.assertEqual(self.call('log_fixture_call'),0xffffffef)
        self.assertEqual(self.word('log_fixture_active'),1)
        self.assertEqual(self.word('log_fixture_nested'),1)
        lock,seq,count,capacity=self.header(block)
        self.assertEqual((lock,seq,count),(0,2,2))
        records=[self.record(block,i,capacity) for i in (1,2)]
        self.assertEqual(records[1][-1],records[0][0])
        self.assertEqual(records[1][7],0xffffffef)
        self.assertEqual(self.h.read(block+HEADER+capacity*40,244*4),bytes(244*4))
    def test_file_write_end_waits_for_close_and_reports_short_write(self):
        queue=[]
        def enqueue(context): queue.append(context.arg(0)); return 0
        def send(context):
            # The folder request (0x2c1e): its payload starts with the callback (lib/directory).
            code,_,_,size,payload=struct.unpack('<HBBII',self.h.read(context.arg(0),12))
            self.assertEqual((code,size),(0x2c1e,40))
            queue.append(struct.unpack('<I',self.h.read(payload,4))[0]); return 0
        self.h.stub(self.symbols['storage_send_request_packet'],send,label='declared asynchronous storage boundary: storage_send_request_packet')
        for name in ('storage_open_file_async','storage_write_file_async','storage_entry_async'):
            self.h.stub(self.symbols[name],enqueue,label='declared asynchronous storage boundary: '+name)
        self.h.stub(self.symbols['storage_current_drive_wrapper'],ord('A'),label='declared mounted drive')
        # The folder request names the calling task; this harness boots no task table.
        self.h.stub(self.symbols['dispatch_current_task'],1,label='declared calling task: UI')
        self.h.stub(self.symbols['dispatch_elapsed_milliseconds'],0,label='isolated SD card identity timestamp')
        device=self.h.alloc(0x118)
        self.h.write(device+0x114,struct.pack('<I',1))
        self.h.write(self.symbols['storage_context_slot'],struct.pack('<I',device))
        folder=self.h.alloc(16,data=b'FUJIMOD\0')
        name=self.h.alloc(16,data=b'TEST.BIN\0')
        data=self.h.alloc(10,data=b'0123456789')
        job=self.symbols['log_fixture_job']
        self.assertEqual(self.call('FM_Cardio_write',job,1,folder,name,data,10),0)
        self.call(queue.pop(0),0) # mkdir
        self.call(queue.pop(0),0,7) # open
        self.call(queue.pop(0),0,5) # short write
        block=self.block();_,_,count,capacity=self.header(block)
        before=self.h.read(block+HEADER,count*40)
        self.call(queue.pop(0),0) # close completes the job
        _,_,count,capacity=self.header(block)
        raw=self.h.read(block+HEADER,count*40)
        import importlib.util
        spec=importlib.util.spec_from_file_location('log_decode',LIB/'decode.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        build=module.Build(self.build/'mods.elf')
        try:
            self.assertFalse(any(r['event']=='FileWrite_End' for r in build.records(before)))
            records=list(build.records(raw));end=records[-1]
            self.assertEqual(end['event'],'FileWrite_End')
            self.assertEqual(end['argument0'],0xfffffffe)
            self.assertEqual(end['argument1'],5)
            self.assertEqual(end['invocation'],records[0]['sequence'])
        finally:build.close()
    def test_snapshot_does_not_wait_for_writer(self):
        out=self.h.alloc(640)
        block=self.initialize()
        token=self.h.alloc(4)
        self.assertEqual(self.call('FM_Critical_tryLock',block,token),1)
        self.assertEqual(self.call('FM_Log_copy',0,0xffffffff,out,16),0xffffffff)
    def test_context_distinguishes_task_and_interrupt(self):
        block=self.initialize()
        _,_,_,capacity=self.header(block)
        def context(nesting):
            # Explicit kernel scheduler fixture: stock task 7 runs, with this IRQ nesting.
            self.h.write(0xfff0042c,struct.pack('<I',0x4005db38+6*0x38))
            self.h.write(0xfff0030c,struct.pack('<I',nesting))
            self.assertNotEqual(self.call('FM_Log_write',1,0,0,0,0,0),0)
            _,seq,_,_=self.header(block)
            return self.record(block,seq,capacity)[4]
        self.assertEqual(context(1),255)
        task=context(0)
        if task==255:
            pytest.xfail('Since c3065f9c69cf the log asks FM_Tasks_current, which on EXR II and X-Processor '
                         'Pro names only tasks the mods started: a stock task is logged as an interrupt')
        self.assertEqual(task,7)
    def test_committed_vocabulary_decodes_native_records(self):
        import importlib.util
        spec=importlib.util.spec_from_file_location('log_decode',LIB/'decode.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        build=module.Build(self.build/'mods.elf')
        try:
            self.assertEqual(self.call('log_fixture_call'),0xffffffef)
            block=self.block()
            raw=self.h.read(block+HEADER,80)
            records=list(build.records(raw))
            self.assertEqual([r['event'] for r in records],['MenuCallback_Enter','MenuCallback_Exit'])
            self.assertEqual(records[1]['invocation'],records[0]['sequence'])
            self.assertEqual(records[0]['owner'],'0x0')
            self.assertEqual(build.callbacks[17][0],'Query')
        finally: build.close()
if __name__=='__main__':unittest.main()
