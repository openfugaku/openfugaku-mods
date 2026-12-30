"""ME uses the shared native INFO panel rather than its standard REC pages.

Observed in software-nd-indicator-native-d-20261105: DISP selects mode5 and
publishes the information panel (0x50), while capture awaited 0x4a..0x4c.
"""
import unittest
from emulator.viewer.x70_110.walkthrough import X70Camera
class DisplayPageTests(unittest.TestCase):
    def pages(self,display):
        camera=X70Camera.__new__(X70Camera)
        camera.symbols={'ui_input_settings':0x1000}
        camera.word={0x1000:0x1f,0x10f0:display}.__getitem__
        return camera._shooting_pages()
    def test_native_multiple_exposure_information_panel(self):
        self.assertEqual(self.pages(5),(0x50,))
    def test_native_multiple_exposure_standard_and_osd_off(self):
        for mode in (0,8):self.assertEqual(self.pages(mode),(0x4a,0x4b,0x4c))
        self.assertEqual(self.pages(2),(0x4d,0x4e,0x4f))
if __name__=='__main__':unittest.main()
