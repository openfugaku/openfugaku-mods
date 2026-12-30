"""Scanner tickets retain virtual-time bounds at the declared CPU ratio."""
import json
from types import SimpleNamespace
from unittest.mock import Mock,patch
import unittest
from emulator.testbed.guest_calls import guest_call


class GuestCallTests(unittest.TestCase):
    def invoke(self,ratio,*,explicit=None,ready=6_000_000,tick_step=None):
        board=SimpleNamespace(instructions=0,virtual_ticks=0,tick_ratio=(ratio,1),
                              failure=None,testbed_scanner_stub=None,quantum=1000,record=Mock())
        tracking={'active':False,'stores':[]}
        def read_set_begin():
            tracking.update(active=True,stores=[])
        def read_set_end():
            tracking['active']=False
            return json.dumps({'stores':tracking['stores'],'devices':[]})
        board.native=SimpleNamespace(read_set_begin=read_set_begin,read_set_end=read_set_end)
        board.ticket_state=0
        def read_memory(address,size,cpu_id=0):
            if tracking['active']:tracking['stores'].append([address,address+size])
            return board.ticket_state.to_bytes(size,'little')
        board.read_memory=read_memory
        def run(count,*,pause_at_tick=None,store_watches=None,device_watches=None):
            start=board.instructions
            end=start+count
            if store_watches and board.ticket_state==0:
                end=min(end,start+ready-board.instructions)
            if pause_at_tick is not None:
                end=min(end,start+max(0,pause_at_tick-board.virtual_ticks)*ratio)
            board.instructions=end
            board.virtual_ticks+=tick_step if tick_step is not None else (end-start)//ratio
            if board.instructions>=ready and tick_step is None:board.ticket_state=2
        board.run=run
        class Ticket:
            @property
            def done(self):return int.from_bytes(board.read_memory(0x1000,4),'little')==2
            def result(self):return 123
        stub=SimpleNamespace(submit=lambda *_args:Ticket(),handle=None)
        handle=Mock()
        # The clock bounds are under test, not the stack guard: this board has no kernel task table.
        with patch('emulator.testbed.inputs.ScannerStub',return_value=stub),\
                patch('emulator.testbed.patch.install_ram_patch',return_value=handle),\
                patch('emulator.testbed.guest_calls.task_stack',return_value=(1,2,3)),\
                patch('emulator.testbed.guest_calls.StackGuard'):
            try:
                options={} if explicit is None else {'timeout_instructions':explicit}
                return guest_call(board,0x1234,**options),board
            finally:handle.remove.assert_called_once()

    def test_camera_clock_waits_for_the_actual_scanner_ticket(self):
        result,board=self.invoke(24)
        self.assertEqual(result,123)
        self.assertEqual(board.instructions,6_000_000)
        self.assertEqual(board.record.call_args.kwargs['instruction_limit'],48_000_000)
        self.assertLess(board.record.call_args.kwargs['virtual_ticks'],2_000_000)

    def test_explicit_instruction_cap_is_not_scaled(self):
        with self.assertRaises(TimeoutError):self.invoke(24,explicit=2_000_000)

    def test_ratio_one_and_virtual_time_bounds_still_refuse_an_unfinished_call(self):
        with self.assertRaises(TimeoutError):self.invoke(1)
        with self.assertRaises(TimeoutError):self.invoke(24,tick_step=2_000_001)
