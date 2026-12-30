"""EXR II's core index on both emulated cores.

The emulator's CP14 core identity (DBGDSAR) is the camera's: CPU0 reads 0x4003
and core 1 reads 0x5003.
FM_CPU0_ONLY_GUARD depends on this index being 0 only on CPU0.
"""
from pathlib import Path
import unittest

from decomp.mods.lib.tests import modtest
from decomp.tools import mod
from decomp.tools import mod_ninja_probe as probe
from tools.emulator.prepare.harness import FirmwareHarness

PROVIDER = Path(__file__).resolve().parents[1]
ROOT = Path(__file__).resolve().parents[6]
BASE, SIZE = 0x2000000, 0x1000


@unittest.skipUnless(modtest.toolchain_available(), 'matching ARM32 compiler is unavailable')
class CoreIndex(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        unit = probe.SourceUnit('tasks-exr2-core', str(PROVIDER), ('core.c',),
                                ('-O2', '-ffreestanding', '-std=gnu99'))
        build = probe.build(probe.Request(units=(unit,), region=(BASE, SIZE),
                                          keep=('FM_Tasks_providerCore',), extern=('FM_Tasks_providerCore',)),
                            root=ROOT / '.tools' / 'tasks-exr2-core-ninja')
        elf = mod.read_elf((Path(build) / 'mods.elf').read_bytes())
        payload, _ = mod.region_image(elf, BASE, SIZE)
        cls.core = elf['symbols']['FM_Tasks_providerCore']['value']
        cls.h = FirmwareHarness(firmware='x70-110', sections=('section4',), ram_fixture=(),
                                payloads=((BASE, payload),), fetch_guard=True)
        cls.allowed = ((BASE, BASE + len(payload)),)

    def test_cpu0_is_core_0_and_the_other_core_is_1(self):
        for cpu, index in ((0, 0), (1, 1)):
            with self.subTest(cpu=cpu):
                result = self.h.call(self.core, cpu=cpu, allowed_code=self.allowed)
                self.assertTrue(result['returned'], result['failure'])
                self.assertEqual(result['registers']['r0'], index)


if __name__ == '__main__':
    unittest.main()
