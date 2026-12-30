"""Paused snapshots retain bytes/alias/core behavior without caching MMIO."""
import unittest
from decomp.mods.lib.menu.tests.conformance.paused_state import PausedReads,settle_stride,row_direction


class PausedStateTests(unittest.TestCase):
    def test_route_skips_hidden_rows_and_respects_descriptor_wrap(self):
        rows={'statuses':[2,3,0,0,0,0,0,0],'cursor':2,'wrap':True}
        self.assertEqual(row_direction(rows,7),'up')
        self.assertEqual(row_direction(rows,4),'down')
        rows['wrap']=False
        self.assertEqual(row_direction(rows,7),'down')
        rows['cursor']=7
        self.assertEqual(row_direction(rows,2),'up')
        self.assertEqual(row_direction(rows,1),'up')

    def test_pages_refresh_each_observation_and_preserve_aliases_and_cores(self):
        class Board:
            ram=bytearray(range(256))*32
            _running=False
            def __init__(self):self.calls=[]
            def read_memory(self,address,size,cpu_id=0):
                self.calls.append((address,size,cpu_id))
                address &= 0x3fffffff
                return self.ram[address:address+size]
        board=Board();snapshot=PausedReads(board)
        for core,address in ((0,12),(0,17),(1,12),(0,0x4000000c)):
            self.assertEqual(snapshot.read_memory(address,3,core),board.ram[12:15] if address&0x3fffffff==12 else board.ram[17:20])
        self.assertEqual(len(board.calls),3)
        board.ram[12]=99
        self.assertNotEqual(snapshot.read_memory(12,1),PausedReads(board).read_memory(12,1))
        snapshot.read_memory(4095,2)
        self.assertEqual(board.calls[-1],(4095,2,0))

    def test_non_ram_reads_are_never_cached_and_live_sampling_is_refused(self):
        class Board:
            ram=bytes(4096)
            _running=False
            def read_memory(self,address,size,cpu_id=0):
                self.count=getattr(self,'count',0)+1
                return self.count.to_bytes(size,'little')
        board=Board();snapshot=PausedReads(board)
        self.assertNotEqual(snapshot.read_memory(0xfff00364,4),snapshot.read_memory(0xfff00364,4))
        board._running=True
        with self.assertRaisesRegex(RuntimeError,'paused'):PausedReads(board)

    def test_only_ready_candidates_use_fine_sampling_and_close_keeps_poses(self):
        self.assertEqual(settle_stride(None,False,True,False,True,1),11_000)
        for animation,context,mismatch,ready in ((True,True,False,True),(False,False,False,True),
                                                (False,True,True,True),(False,True,False,False)):
            self.assertEqual(settle_stride(None,animation,context,mismatch,ready,1),250_000)
            self.assertEqual(settle_stride('popup-close',animation,context,mismatch,ready,1),50_000)


if __name__=='__main__':unittest.main()
