"""Host checks for the average sink's closing-frame policy."""
import ctypes as c
from pathlib import Path
import unittest

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from tools.ctest.ninja import HostBuilder, HostLink, HostObject
from tools import stock_facts


class AverageControllerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        flags = ('-fPIC', '-std=c99', '-Wall', '-Wextra', '-Werror')
        includes = (LIB / 'include', LIB.parent / 'image-merge/include',
                    LIB.parent / 'image-merge/x70-110/include', stock_facts.include_roots()[1])
        sources = (LIB / 'average.c', Path(__file__).with_name('average_controller_fixture.c'))
        objects = tuple(HostObject(source, flags, includes, optional_warnings=False)
                        for source in sources)
        library = HostBuilder(ROOT, cc='cc').build_library(HostLink('average_controller', objects))
        cls.lib = c.CDLL(str(library))
        cls.lib.fixture_begin.argtypes = (c.c_uint,)
        cls.lib.fixture_developed.argtypes = (c.c_uint, c.c_uint)
        cls.lib.fixture_encode.argtypes = (c.c_uint,)
        cls.lib.fixture_cancel.argtypes = ()
        cls.lib.fixture_state.argtypes = (c.c_uint,)

    def run_frames(self, action):
        self.assertEqual(self.lib.fixture_begin(action), 0)
        self.assertEqual(self.lib.fixture_developed(1, 10), 1)
        self.assertEqual(self.lib.fixture_developed(2, 30), 1)
        self.assertEqual(self.lib.fixture_developed(3, 250), 0)
        self.assertEqual(self.lib.fixture_encode(3), 0)

    def state(self, selector):
        return self.lib.fixture_state(selector)

    def test_save_prefix_uses_closing_raster_as_container_without_appending_it(self):
        self.run_frames(2)
        self.assertEqual(self.state(0), 3)  # all developed events observed
        self.assertEqual(self.state(1), 2)  # only the prefix was accepted
        self.assertEqual(self.state(2), 1)
        self.assertEqual(self.state(3), 0)
        self.assertEqual(self.state(4), 20)  # mean(10, 30), written to frame 3

    def test_include_last_preserves_existing_close_behavior(self):
        self.run_frames(1)
        self.assertEqual(self.state(0), 3)
        self.assertEqual(self.state(1), 3)
        self.assertEqual(self.state(2), 1)
        self.assertEqual(self.state(4), 96)  # mean(10, 30, 250)
        self.assertEqual(self.lib.fixture_cancel(), -16)

    def test_cancel_consumes_later_frames_without_appending_or_saving(self):
        self.assertEqual(self.lib.fixture_begin(2), 0)
        self.assertEqual(self.lib.fixture_developed(1, 10), 1)
        self.assertEqual(self.lib.fixture_developed(2, 30), 1)
        self.assertEqual(self.lib.fixture_cancel(), 0)
        self.assertEqual(self.lib.fixture_developed(3, 250), 1)
        self.assertEqual(self.lib.fixture_encode(3), 1)
        self.assertEqual(self.state(0), 3)
        self.assertEqual(self.state(1), 2)
        self.assertEqual(self.state(2), 0)
        self.assertEqual(self.state(5), 1)


if __name__ == '__main__':
    unittest.main()
