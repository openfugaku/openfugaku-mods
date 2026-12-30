"""Full firmware capture with UI task1 suspended by the stock kernel API.

Explicit test fixture: scoped scanner-context guest calls suspend/resume task1.
Physical inputs, worker scheduling and FAT writes are production code. Export
commands are explicit host debug-memory fixtures; the actual worker reads the SD file.
No camera or USB actions. This qualifies a blocked UI, not every possible hang.
"""
from io import BytesIO
import asyncio
import json
from pathlib import Path
import sys
import tarfile
import unittest
import pytest
HERE=Path(__file__).resolve().parent
MOD=HERE.parent
from decomp.mods.lib.tests import modtest
from decomp.mods.bug_report.walkthroughs.archive_evidence import observe_request,assert_archive_capture
from emulator.viewer.camera import Camera
from tools.walkthroughs.inventory import Inventory
from emulator.testbed.guest_calls import guest_call
from tools.emulator.prepare.card import CardFiles, InvalidFile

# Builds the boot SD card and boots the camera.
pytestmark = [pytest.mark.cpu_slots(1), pytest.mark.timeout(600)]

class UiStallTests(unittest.TestCase):
    def test_archive_is_written_without_the_ui_task(self):
        output=MOD/'out/tests/ui-stall'
        output.mkdir(parents=True,exist_ok=True)
        build=modtest.shared('x70-release')
        camera=Camera.open(Inventory(build),output)
        board=camera.board
        camera.session.remote()  # Connect the native physical contact panel.
        def run():camera.check(camera.session.run({'limit':250_000,'pixels':False}))
        def wait(predicate,seconds=10):
            deadline=board.virtual_ticks+seconds*12_000_000
            while not predicate():
                self.assertLess(board.virtual_ticks,deadline,'Blocked-UI report timed out')
                run()
        def edge(key,pressed):
            # This fixture deliberately suspends the UI receiver. Apply the
            # external contact directly; the interactive remote correctly
            # refuses a new press while that task cannot receive.
            board.native.contact_input(key,None,not pressed)
            contacts=int(camera.control_position('delete_button')!='released')|(
                int(camera.control_position('disp_back_button')!='released')<<1)
            wait(lambda:camera.word('report_scan_contacts')==contacts,3)
        stock=modtest.mod.build.read_symbols('app')
        task=camera.symbols['kernel0_task_table']
        self.assertEqual(guest_call(board,stock['kernel_suspend_task'],1),0)
        self.assertTrue(board.read_memory(task+12,1,0)[0]&4)
        try:
            # The scanner still times the hold while the UI task is suspended.
            with observe_request(camera):
                edge('delete_button',True)
                wait(lambda:camera.word('report_phase')!=0,3)
            wait(lambda:camera.word('report_phase') in (4,5),30)
            self.assertEqual(camera.word('report_phase'),4,hex(camera.word('report_error')))
            path=board.read_memory(camera.symbols['report_path'],64,0).split(b'\0')[0].decode()
            card=CardFiles.for_board(board)
            raw=card.read(path.split(':',1)[1].replace('\\','/'))
            with tarfile.open(fileobj=BytesIO(raw)) as archive:
                self.assertTrue(archive.extractfile('tasks-core0.bin').read()[12]&4)
                self.assertTrue(archive.extractfile('fujimod-log.bin').read())
                manifest=json.load(archive.extractfile('manifest.json'))
                self.assertEqual(manifest['format_version'],1)
                screen=next(item for item in manifest['files'] if item['path']=='screen.bmp')
                if 'screen.bmp' in archive.getnames():
                    self.assertEqual(archive.getnames()[0],'screen.bmp')
                    assert_archive_capture(archive,manifest,camera._bug_report_request,MOD/'out/tests/ui-stall')
                else:
                    self.assertNotEqual(screen['status'],0)
                for item in manifest['files']:
                    if item.get('status',0):continue
                    data=archive.extractfile(item['path']).read()
                    self.assertEqual(len(data),item.get('bytes',0))
                    self.assertNotIn('crc32',item)
            from tools.x70_session import Files
            async def call(entry, argument):
                self.assertEqual(entry,camera.symbols['x70_file'])
                board.write_memory(camera.symbols['x70_file_request'],argument.to_bytes(4,'little'))
                wait(lambda:camera.word('x70_file_request')==0)
            async def write(address,data):board.write_memory(address,data)
            async def read(address,size):return board.read_memory(address,size,0)
            async def sleep(_):run()
            async def export():
                files=Files(camera.inventory.manifest,write,read,call)
                exported=await files.fetch(path,sleep=sleep)
                self.assertEqual(exported,raw)
                await files.remove(path,sleep=sleep)
            asyncio.run(export())
            with self.assertRaisesRegex(InvalidFile,'not found'):card.read(path)
            wait(lambda:camera.word('report_visible')==1)
            report_url=board.read_memory(camera.word('report_url')&0x3fffffff,4096,0).split(b'\0')[0].decode()
            (MOD/'out/tests/ui-stall-report.tar').write_bytes(raw)
            (MOD/'out/tests/ui-stall-result.json').write_text(json.dumps(dict(
                passed=True,issue_url=report_url,
                fixture='Stock suspend/resume of task1 through scoped guest calls',
                path=path,archive_bytes=len(raw),ui_suspended_in_archive=True),indent=2)+'\n')
        finally:
            edge('delete_button',False)
            self.assertEqual(guest_call(board,stock['kernel_resume_task'],1),0)
        self.assertFalse(board.read_memory(task+12,1,0)[0]&4)
