"""X-E4 IMAGE QUALITY RAW and manual focus through the stock menu."""

from emulator.viewer.xp4_raw import RawDevelopment


class RawCapture(RawDevelopment):
    def _raw_menu_key(self, key, description):
        before = self.frame_sequence()
        self._adc_key(key)
        self.wait_until(lambda: self.frame_sequence() != before, description, seconds=3)

    def prepare_raw_capture(self):
        """Set RAW quality and manual focus in the stock shooting menu."""
        self.prepare_still_capture()
        self.start_scene()
        self._raw_menu_key('EXE_M', 'the I.Q. SETTING menu')
        self._raw_menu_key('8DIR_D', 'the IMAGE QUALITY row')
        self._raw_menu_key('EXE_M', 'the IMAGE QUALITY options')
        for _ in range(4):
            self._raw_menu_key('8DIR_D', 'the next IMAGE QUALITY option')
        self._raw_menu_key('EXE_M', 'RAW quality committed')

        self._raw_menu_key('8DIR_L', 'the I.Q. SETTING tab')
        self._raw_menu_key('8DIR_D', 'the AF/MF SETTING tab')
        self._raw_menu_key('8DIR_R', 'the AF/MF SETTING menu')
        self._raw_menu_key('8DIR_D', 'the FOCUS MODE row')
        self._raw_menu_key('EXE_M', 'the FOCUS MODE options')
        self._raw_menu_key('8DIR_D', 'the manual focus option')
        self._raw_menu_key('EXE_M', 'manual focus committed')
        self.press('back', until=False)
        self.wait_until(lambda: not self.menu_open(), 'closing AF/MF SETTING', seconds=3)
