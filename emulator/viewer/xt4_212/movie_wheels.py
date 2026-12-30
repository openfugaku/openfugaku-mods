"""MOVIE MODE of the X-T4 2.12 in Focal's X100VI look: one page with a wheel for the frame and a wheel for the rate.

MENU/OK on the row MOVIE MODE opens the page (decomp/mods/focalized-ui/xt3_wheel_editor.c) with its first wheel
focused. UP and DOWN go to the row above and below, which is applied at once through stock's own setter; LEFT and
RIGHT change wheels; MENU/OK keeps what is chosen. A wheel's rows are those of stock's own table, and the page reads
back from stock which one is held after every step: `MovieWheels.held` is that key. Physical keys only, on the page
`tree_nav` drives."""
import struct
from typing import NamedTuple

from emulator.viewer.xt3_511 import focal_nav, tree_nav as nav

ROW = 'MOVIE MODE'
MOVIE_SETTING, MOVIE_MODE = 0x014f44a0, 0x06    # the movie menu's first stock table, and its row of this page
FRAME, RATE = 0, 1                              # the page's wheels
FHD_16_9, FHD_3_2 = 2, 11                       # rows of the frame wheel; the 3:2 ones are open-gate's
RATE_29_97, RATE_59_94 = 3, 5                   # rows of the rate wheel
WHEEL = struct.Struct('<II2I2IHH')              # xt3_wheel_editor.c struct wheel
WHEELS_BYTES = 0x1a8                            # its `wheels`, the open page
ENTER_QUIET = 10                                # page quiet times for the movie live view to start


class Wheel(NamedTuple):
    held: int       # the key stock holds
    keys: tuple     # the keys on the wheel, from the top down
    refused: tuple  # those of them that are dimmed: stock takes them not now


def enter_movie(camera):
    """The STILL/MOVIE dial to MOVIE, until the movie live view stands."""
    camera.set_input('still_movie_mode_dial', 'position', position='MOVIE')
    quiet(camera, ENTER_QUIET)


def quiet(camera, times=2):
    camera.settle(times * camera._execution['page_quiet_instructions'])


class MovieWheels:
    def __init__(self, camera):
        self.camera = camera
        self.address = focal_nav.local_symbol(camera, 'wheels')

    def open(self):
        """MENU/OK on the row MOVIE MODE, from the shooting screen or the open menu's first tab."""
        nav.open_menu(self.camera)
        nav.to_rows(self.camera)
        nav.find_label(self.camera, ROW)
        nav.press(self.camera, 'menu_ok', lambda: nav.observed(self.camera).editor == 1, 'the MOVIE MODE page')
        page, = (row['child'] for row in self.camera.menu_table(MOVIE_SETTING) if row['key'] == MOVIE_MODE)
        self.tables = [row['child'] for row in self.camera.menu_table(page)]
        assert nav.observed(self.camera).editor_field_count == len(self.tables) > RATE, self.tables
        memory = self.camera.read(self.address, WHEELS_BYTES)
        first = next(at for at in range(0, len(memory), 4) if memory[at:at + 4] == struct.pack('<I', self.tables[0]))
        self.first = self.address + first
        for wheel in range(len(self.tables)):
            self.read(wheel)
        assert nav.observed(self.camera).editor_field == FRAME, nav.observed(self.camera).editor_field

    def read(self, wheel):
        table, _, *bits, rows, held = WHEEL.unpack(self.camera.read(self.first + WHEEL.size * wheel, WHEEL.size))
        keys = [row['key'] for row in self.camera.menu_table(table)]
        assert table == self.tables[wheel] and len(keys) == rows, (wheel, hex(table), rows, keys)
        listed, refused = bits[0] | bits[1] << 32, bits[2] | bits[3] << 32
        # A row's place counts from the wheel's bottom.
        places = [(rows - 1 - at, key) for at, key in enumerate(keys)]
        return Wheel(keys[rows - 1 - held], tuple(key for place, key in places if listed >> place & 1),
                     tuple(key for place, key in places if refused >> place & 1))

    def held(self, wheel):
        return self.read(wheel).held

    def choose(self, wheel, key):
        """Turn `wheel` to its row `key`, one row at a time."""
        camera = self.camera
        while nav.observed(camera).editor_field != wheel:
            field = nav.observed(camera).editor_field
            nav.press(camera, 'right' if wheel > field else 'left',
                      lambda field=field: nav.observed(camera).editor_field != field, 'the next wheel')
        for _ in self.read(wheel).keys:
            held, keys, refused = self.read(wheel)
            if held == key:
                return
            assert key in keys and key not in refused, (wheel, key, keys, refused)
            nav.press(camera, 'down' if keys.index(key) > keys.index(held) else 'up',
                      lambda held=held: self.held(wheel) != held, f'the row after {held} of wheel {wheel}')
        assert self.held(wheel) == key, (wheel, key, self.read(wheel))

    def apply(self):
        """MENU/OK keeps the wheels as they are and goes back to the list."""
        chosen = [self.held(wheel) for wheel in range(len(self.tables))]
        nav.press(self.camera, 'menu_ok', lambda: nav.observed(self.camera).editor == 0, 'the list behind MOVIE MODE')
        assert [self.held(wheel) for wheel in range(len(self.tables))] == chosen, chosen
        label = nav.text(nav.observed(self.camera).focused_label)
        assert label == ROW, label
