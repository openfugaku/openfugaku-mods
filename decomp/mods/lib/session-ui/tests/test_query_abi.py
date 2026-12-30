"""Real stock USB query dispatch with built session entries in FirmwareHarness.

OS message send/current-task are declared stubs. No USB device, UI scheduling
or storage hardware is simulated by these ABI tests.
"""
import argparse
import json
from pathlib import Path
import struct
import sys
import unittest

ROOT=Path(__file__).resolve().parents[5]
from decomp.mods.lib.tests import modtest
from tools.emulator.prepare.harness import FirmwareHarness
from tools.firmware_registry import firmware_for_source
BUILD=None
REPORT_DIR = modtest.out_dir('session-ui') / 'tests/query-abi'


class QueryABI(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = BUILD or modtest.runtime('movie-curve')

    def setUp(self):
        self.manifest=json.loads((self.build/'manifest.json').read_text())
        self.symbols={s['name']:int(s.get('load_address',s['address']),16) for s in self.manifest['symbols']}
        payloads=[(int(r['address'],16),(self.build/r['file']).read_bytes()) for r in self.manifest['regions']]
        self.h=FirmwareHarness(firmware=firmware_for_source(__file__), sections=('kernel0','section4','section5'),ram_fixture=(),payloads=payloads)
        self.messages=[]
        self.send_status=0
        def send(ctx):
            command,sender,task,size,pointer=struct.unpack('<HBBII',ctx.read(ctx.arg(1),12))
            self.messages.append(dict(command=command,channel=ctx.arg(0),payload=ctx.read(pointer,size).hex()))
            return self.send_status
        self.h.stub(0x9c19e0,0x24,label='declared USB task identity')
        self.h.stub(0x9c2d64,send,label='declared OS message send; no completion synthesized')
        self.booted=False

    def boot(self):
        init=next(i for i in self.manifest['inits'] if i['name']=='session_ui_boot')
        result=self.h.call(int(init['address'],16),args=(),max_instructions=100000)
        self.assertTrue(result['returned'] and not result['failure'],result['failure'])
        self.booted=True

    def put(self,address,raw):
        if isinstance(raw,int):raw=struct.pack('<I',raw)
        self.h.board.write_memory(address&0x3fffffff,raw,0)

    def query(self,entry,argument,boot=True):
        if boot and not self.booted:self.boot()
        packet=bytearray(512);struct.pack_into('<I',packet,0,0x450006);struct.pack_into('<I',packet,16,argument)
        self.put(0x15f8128,packet);self.put(0x15f7c64,32)
        self.put(0x1638394,0x17d2910);self.put(0x17d291c,self.symbols[entry])
        self.put(0x17d5478,struct.pack('<4I4B3I',0,32,32,0,1,0,0,0,0,0,0))
        r=self.h.call(0x10acccc,args=(0,),max_instructions=100000,record_stores=True)
        self.assertTrue(r['returned'] and not r['failure'],r['failure'])
        output,length=self.h.alloc(4),self.h.alloc(4)
        reply=self.h.call(0x10acb9c,args=(output,length),max_instructions=100000,record_stores=True)
        self.assertTrue(reply['returned'] and not reply['failure'],reply['failure'])
        self.assertEqual(reply['return_value'],0x3000000,'USB reply was withheld')
        self.assertEqual(self.h.read(0x16329f4,1),b'\0')
        self.assertFalse(any(m['command']==0x3407 for m in self.messages),'Accidentally entered asynchronous USB mode')
        return dict(entry=entry,argument=argument,dispatch=r,reply=reply,messages=self.messages)

    def test_busy_ui_callback_replies_and_preserves_pending_request(self):
        mailbox=self.symbols['session_ui_mailbox']
        self.put(mailbox,struct.pack('<5Ii5I',3,2,77,1,0,0,1,0,0,0,1))
        report=self.query('movie_curve_control',5)
        state=struct.unpack('<5Ii5I',self.h.read(mailbox,44))
        self.assertEqual(state[:5],(3,2,77,1,0));self.assertEqual(state[9:],(1,1))
        self.assertEqual(self.messages,[])
        REPORT_DIR.mkdir(parents=True, exist_ok=True)
        (REPORT_DIR/'query-busy-ui.json').write_text(json.dumps(report,indent=2)+'\n')

    def test_accepted_ui_callback_replies_before_ui_executes(self):
        self.query('movie_curve_control',5)
        self.assertEqual([m['command'] for m in self.messages],[0,0x7ff0])
        self.assertEqual(struct.unpack('<2I',self.h.read(self.symbols['session_ui_mailbox']+12,8)),(1,0))

    def test_early_ui_callback_is_refused_without_posting(self):
        self.query('movie_curve_control',5,boot=False)
        mailbox=self.symbols['session_ui_mailbox']
        self.assertEqual(struct.unpack('<i',self.h.read(mailbox+36,4))[0],-11)
        self.assertEqual(self.messages,[])

    def test_enqueue_error_one_is_shared_status_not_async_usb(self):
        self.send_status=1
        self.query('movie_curve_control',5)
        state=struct.unpack('<5Ii5I',self.h.read(self.symbols['session_ui_mailbox'],44))
        self.assertEqual(state[3:7],(1,1,1,4))
        self.assertEqual(state[9:],(1,1))

    def test_busy_file_callback_replies_without_replacing_operation(self):
        self.put(self.symbols['x70_file_state'],1)
        self.query('x70_file',2)
        self.assertEqual(self.h.read(self.symbols['x70_file_state'],4),struct.pack('<I',1))
        self.assertEqual(self.h.read(self.symbols['x70_file_ops'],4),bytes(4))
        self.assertEqual(self.h.read(self.symbols['x70_file_enqueue_status'],4),struct.pack('<I',1))
        self.assertEqual(self.messages,[])

    def test_invalid_file_callback_replies_with_shared_error(self):
        self.query('x70_file',255)
        self.assertEqual(self.h.read(self.symbols['x70_file_state'],4),struct.pack('<I',3))
        self.assertEqual(self.h.read(self.symbols['x70_file_status'],4),b'\xff'*4)

    def test_existing_ui_hold_defers_execution(self):
        self.boot()
        mailbox=self.symbols['session_ui_mailbox']
        self.put(mailbox,struct.pack('<5Ii5I',4,0,0,1,0,0,1,0,0,0,1))
        self.put(0xcb6634,b'\x01')
        result=self.h.call(self.symbols['session_ui_execute'],args=(0,),max_instructions=100000,record_stores=True)
        self.assertTrue(result['returned'] and not result['failure'],result['failure'])
        state=struct.unpack('<5Ii5I',self.h.read(mailbox,44))
        self.assertEqual(state[3:7],(1,0,0,1)) # still queued, not completed
        self.assertEqual(state[8],0) # callback never ran
        # Explicit isolated fixture completion of the pre-existing stock hold.
        # Full RustBoard rehearsal separately requires natural acknowledgments.
        self.put(0xcb6634,b'\0')
        output=self.h.alloc(16);data=self.h.alloc(84)
        self.put(output,struct.pack('<HBBII',0,0,1,84,data))
        result=self.h.call(self.symbols['dispatch_receive_message'],args=(1,output,0xffffffff),max_instructions=100000,record_stores=True)
        self.assertTrue(result['returned'] and not result['failure'],result['failure'])
        self.assertEqual(result['return_value'],0)
        state=struct.unpack('<5Ii5I',self.h.read(mailbox,44))
        self.assertEqual(state[3:7],(1,1,-38,4));self.assertEqual(state[8],1)


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--build-dir',type=Path)
    parser.add_argument('--report-dir', type=Path, default=REPORT_DIR)
    args,rest=parser.parse_known_args();BUILD=args.build_dir.resolve() if args.build_dir else None
    REPORT_DIR = args.report_dir.resolve()
    unittest.main(argv=[sys.argv[0],*rest],verbosity=2)
