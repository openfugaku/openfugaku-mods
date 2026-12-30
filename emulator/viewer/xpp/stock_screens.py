"""Read the stock screen request and the sub-screen that actually drew."""
from functools import cached_property


SHOOTING_DISPLAY_SCENES = {
    'standard': 'UILIB_SUB_SCR_RECMODE',
    'info_off': 'UILIB_SUB_SCR_RECMODE_OSDOFF',
    'info_panel': 'UILIB_SUB_SCR_RECMODE_INFO',
}


class StockScreens:
    def __init__(self, catalog):
        self.catalog = catalog
        self.observations = catalog.data['observation']['playback']

    def read(self, board, field='screen'):
        """Read the stock request, or the drawn sub-screen when field is page. A row's mask keeps
        the sub-screen id and drops flag bits stored beside it (X-H1: a 12-bit id in a halfword)."""
        row = self.observations[field]
        value = int.from_bytes(board.read_memory(row['address'], row['width'], 0), 'little')
        return self.screen_id(value, field)

    def screen_id(self, value, field):
        row = self.observations[field]
        return value & row.get('mask', (1 << 8 * row['width']) - 1)

    @cached_property
    def scenes(self):
        """Sub-screen ids by stock name: the firmware's own name table, or the ids the body's
        catalog declares when its firmware carries no such table (X-Pro2 5.11)."""
        declared = self.observations.get('scenes')
        if declared is not None:
            return declared
        from tools.bringup.locators.corpus import Corpus
        from tools.bringup.locators.menu_layout import enum_names
        return enum_names(Corpus(self.catalog.firmware_id), 'UILIB_SUB_SCR_PLAYINFO')

    @cached_property
    def rec_screens(self):
        return frozenset(value for name, value in self.scenes.items()
                         if name.startswith('UILIB_SUB_SCR_REC'))

    @cached_property
    def shooting_screens(self):
        """The live view's own screens: not RECSTART, which stock shows while it returns to REC, nor a menu."""
        return frozenset(value for name, value in self.scenes.items()
                         if name.startswith('UILIB_SUB_SCR_RECMODE') and not name.endswith('_MENU'))

    def shooting_display(self, level):
        name = SHOOTING_DISPLAY_SCENES.get(level)
        if name not in self.scenes:
            raise ValueError(f'Shooting display level is not located: {level}')
        return self.scenes[name]

    def display_levels(self):
        """The located shooting display levels, in SHOOTING_DISPLAY_SCENES order."""
        return [level for level, name in SHOOTING_DISPLAY_SCENES.items() if name in self.scenes]

    def display_level(self, board):
        drawn = self.read(board, 'page')
        return next((level for level, name in SHOOTING_DISPLAY_SCENES.items()
                     if self.scenes.get(name) == drawn), None)

    def rec_ready(self, board, display_ready):
        """Require a lit LCD with OSD and the requested stock REC sub-screen."""
        if not display_ready:
            return False
        drawn = self.read(board, 'page')
        return drawn in self.rec_screens and drawn == self.read(board)
