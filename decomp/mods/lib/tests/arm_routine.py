"""An isolated ARMv7 routine run through DriverHarness: a test case class mixes in setUp, tearDown, call, plane and
read_plane, after its setUpClass sets `code` (the routine image, linked at BASE) and `symbols` (name to address)."""
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest  # noqa: E402,F401

BASE = 0x200000
RETURN, STACK, RAM_SIZE, SCRATCH = 0x8000, 0xf00000, 0x1000000, (0x700000, 0xe00000)


class ArmRoutine:
    def setUp(self):
        from fujimod.emulator.board import make_board
        from fujimod.emulator.definition import Asset, Definition, Image
        from fujimod.emulator.driver_harness import DriverHarness
        from fujimod.emulator.harness_inputs import CallerLayout, CodeImage, HarnessInputs
        from fujimod.emulator.harness_memory import MemoryLayout
        from fujimod.emulator.routine_board import RoutineBoard

        class Symbols:
            def entries(self, name): return ()
            def ranges(self, entry): return None
            def containing(self, address): return None
        execution = dict(processors=[dict(model='cortex-a7', released=True, mprofile=None, rprofile=None,
                                          registers=[['Pstate', 0x13], ['Sp', STACK]])],
                         ram=[dict(base=0, size=RAM_SIZE)],
                         mappings=[dict(core=0, address=0, physical=0, size=RAM_SIZE, permissions=7)],
                         dma_mappings=[dict(address=0, physical=0, size=RAM_SIZE, permissions=3)], peripherals=[],
                         decoders=[], instructions_per_tick=[1, 1])
        devices = dict(kind='xpp', cpus=[dict(mpidr=0x80000000, configuration_base=0xffff0000, cycles_per_tick=64)],
                       gic=dict(distributor=0xffff1000, cpu_interface=0xffff2000, lines=256), nodes=[])
        definition = Definition(execution, devices, (Asset('kernel', len(self.code)),), images=(Image('kernel', BASE),))
        self.board = make_board(definition, {'kernel': self.code})
        self.board.__enter__()
        caller = RoutineBoard(self.board, cpu_identity=(None,), device_graph={}, input_manifest={'scene': {}, 'assets': {}})
        inputs = HarnessInputs(board=caller, memory=MemoryLayout((0, RAM_SIZE), (), ()),
                               images=(CodeImage('routine', BASE, self.code),),
                               reserved_images=((BASE, BASE + len(self.code)),),
                               caller=CallerLayout(RETURN, STACK, SCRATCH), symbols=Symbols(),
                               observed_memory=((0, RAM_SIZE),))
        self.h = DriverHarness(inputs, ram_fixture=(), fetch_guard=True)

    def tearDown(self):
        self.board.__exit__(None, None, None)

    def call(self, name, args, budget):
        result = self.h.call(self.symbols[name], args, max_instructions=budget, inject_interrupts=False)
        self.assertIsNone(result['failure'], result['failure'])
        self.assertTrue(result['returned'])
        return result['instructions']

    def plane(self, quads):
        address = self.h.alloc(quads.nbytes + 8)
        self.h.write(address, quads.tobytes() + b'\xa5' * 8)
        return address

    def read_plane(self, address, quads):
        self.assertEqual(self.h.read(address + quads.nbytes, 8), b'\xa5' * 8)
        return np.frombuffer(self.h.read(address, quads.nbytes), np.uint8).reshape(-1, 4)
