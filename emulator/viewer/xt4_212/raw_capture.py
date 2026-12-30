"""X-T4 IMAGE QUALITY RAW through the stock menu."""

import json
from pathlib import Path

from emulator.viewer.xp4_raw import RawDevelopment

from .stock_menu import StockMenu

RAW_CAPTURE = Path(__file__).with_name('raw_capture.json')


class RawCapture(RawDevelopment):
    """IMAGE QUALITY RAW through the stock menu, one RAW exposure, and RAW CONVERSION from PLAY."""

    def _raw_declaration(self):
        return json.loads(RAW_CAPTURE.read_text())

    def _raw_selected(self, located):
        return (self._setting(located['quality']) == located['quality']['raw']
                and self._setting(located['ccd_raw']) == located['ccd_raw']['on'])

    def prepare_raw_capture(self):
        """Stills at MF, then IMAGE QUALITY RAW (tab rail > I.Q. SETTING > IMAGE QUALITY, then its popup). Ends on
        REC with the stock store holding RAW."""
        self.prepare_still_capture()
        self.start_scene()
        self.set_focus_mode('mf')
        located = self._raw_declaration()
        changed = not self._raw_selected(located)
        self.return_to_shooting()
        if changed:
            self._set_image_quality(located['route'])
        if not self._raw_selected(located):
            raise RuntimeError(f'The stock store holds IMAGE QUALITY {self._setting(located["quality"])} and RAW '
                               f'{self._setting(located["ccd_raw"])}, not RAW only')
        if self.guide is not None:
            self.guide.report.setdefault('stock_settings', []).append(dict(
                name='IMAGE QUALITY RAW', quality=self._setting(located['quality']),
                ccd_raw=self._setting(located['ccd_raw']), changed=changed))

    def _set_image_quality(self, route):
        menu = StockMenu(self)
        menu.open()
        try:
            menu.reach_path((route['tab'], route['item']), 'IMAGE QUALITY')
            page = menu.node()
            menu.open_highlighted()
            choices = menu.keys()
            if route['choice'] not in choices:
                raise RuntimeError(f'The IMAGE QUALITY popup lists {choices}, not RAW {route["choice"]}')
            menu.highlight_choice(route['choice'])
            menu.choose(page)
        finally:
            if self.menu_open():
                menu.close()
        self.wait_until(lambda: self.mode() == self.catalog.modes['record'], 'REC after the menu', seconds=3)
        self.return_to_shooting()
