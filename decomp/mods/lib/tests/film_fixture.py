"""Shared native film processing fixture; stock ARM runs through DriverHarness."""
import importlib.util
import json
from pathlib import Path
import struct
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.film_sim_recipes import Firmware, DEFAULT_ELF, film_index, filter_index
DIRECTORY=modtest.MODS/'lib/films'
spec=importlib.util.spec_from_file_location('film_generate',DIRECTORY/'generate.py')
gen=importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)
MODS=['film-sims','card-films','film-editor']
RESULTS=[]
class Fixture(NativeFixture):
    def __init__(self, build=None, **options):
        super().__init__(build, RESULTS, extra_sections=('overlay4a', 'overlay4b'), **options)

    def options(self, selected=0, **fields):
        self.h.write(self.dev, bytes(0x400))
        initial = {0x104: 1, 0xf8: 2, 0xfc: 2, 0x100: 2, 0x110: 2,
                   0x118: 2, 0x120: 600, 0x11e: 1}
        for key, value in fields.items():
            initial[int(key[1:], 16)] = value
        for offset, value in initial.items():
            if offset == 0x11e:
                self.h.write(self.dev+offset, bytes([value]))
            else:
                self.put(self.dev+offset, value)
        self.call(0x10a6b0c, (self.dev, selected))
        self.call(0x10a65c8, (self.dev, selected))

    def processing(self):
        self.h.write(self.out, bytes(0x2400))
        self.call(0x109cc9c, (self.out, self.dev))
        matrix = self.h.read(self.out, 20)
        self.call(0x10984b8, (self.out+0x20, self.dev))
        chroma = self.h.read(self.out+0x20, 10)
        # Live-view chroma builder (scan_compute_signed_coefficients): its own
        # call of the stock lookup, hooked at 0x109b2bc.
        self.call(0x109b1f4, (self.out+0x40, self.dev))
        self.live_chroma = self.h.read(self.out+0x40, 10)
        self.call(0x109b9d4, (self.dev, self.out))
        luma = self.h.read(self.out+0x112, 24)
        self.call(0x109d424, (self.dev, self.out+0x140))
        curve = self.h.read(self.out+0x180, 9)+self.h.read(self.out+0x18a, 60)
        return matrix, chroma, luma, curve

    def gain_table(self):
        """22 brightness gain values from scan_serialize_configuration48 (0x300..0x32C source)."""
        self.h.write(self.aux, bytes(0x100))
        self.call(0x109ed0c, (self.dev, self.aux))
        return self.h.read(self.aux, 44)
