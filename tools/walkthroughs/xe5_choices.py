"""Native X-E5 choices. The first FUJIMOD row is the version.
"""
import json
from io import BytesIO
from pathlib import Path

from PIL import Image

from tools import firmware_registry
from tools.bringup.reference_inputs import firmware_document
from tools.walkthroughs import saved_settings
from tools.walkthroughs.fixtures import card_files

# These guides walk stock's own menu (FUJIMOD in SET UP or SHOOTING SETTING, by the target). In a build with Focalized UI
# MENU/OK opens the app unless MENU STYLE is STOCK, which the app reads from the "menu" section of
# FUJIMOD/SETTINGS.JSN (focalized-ui/xp5/style.c); a build without the app ignores the section.
stock_menu = card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"stock"}}'})


def _press(camera, control):
    camera.set_input(control, 'pressed', edge=True)
    camera.set_input(control, 'released', edge=False)


def _read(camera, address, size=4):
    return int.from_bytes(camera.board.read_memory(address, size, 0), 'little')


def check_saved_size(data, expected):
    """Check both the compressed image and the Exif dimensions a viewer reads: one
    (width, height) or a set of them."""
    allowed = expected if isinstance(expected, set) else {expected}
    with Image.open(BytesIO(data)) as image:
        assert image.format == 'JPEG'
        assert image.size in allowed, (image.size, expected)
        exif = image.getexif().get_ifd(0x8769)
        size = exif[0xA002], exif[0xA003]
        assert size == image.size, (size, image.size)
        return exif


class CaptureChoices:
    shape_rows = ('aspect-ratio', 'desqueeze-jpeg', 'matte', 'digital-crop')
    # The FUJIMOD page's direct rows in the projection's order (ORDER, then build order), as
    # (rows' name, owning mod, row count). Focalized UI puts MENU STYLE and STOCK MENU first and
    # RENDERER last (focalized-ui/xp5/style.c, renderer.c).
    direct_rows = (('focalized-ui/style', 'focalized-ui', 2),
                   ('jpeg-max', 'jpeg-max', 1), ('noise-reduction', 'noise-reduction', 1),
                   ('framing-guideline', 'framing-guideline', 1), ('surround-view', 'surround-view', 3),
                   ('light-leaks', 'light-leaks', 1), ('film-grain', 'film-grain', 1),
                   ('film-borders', 'film-borders', 1), ('date-stamp', 'date-stamp', 1),
                   ('date-folders', 'date-folders', 1), ('usb-debug', 'usb-debug', 1),
                   ('boot-setup', 'boot-setup', 2),
                   ('focalized-ui/renderer', 'focalized-ui', 1))

    def __init__(self, camera, guide):
        self.camera, self.guide = camera, guide
        manifest = camera.inventory.manifest
        self.mods = {mod['name'] for mod in manifest['mods']}
        target = Path(__file__).parents[2] / f'decomp/mods/targets/{manifest["target"]}.json'
        self.target = json.loads(target.read_text())
        # A body that drops a press made before the current menu level has drawn waits that long.
        self.settle_seconds = self.target.get('menu_press_settle_ms', 0) / 1000
        facts = firmware_document(firmware_registry.load(manifest['target']))['facts']
        self.menu_active = facts['remote_menu']['value']['menu_active_address']
        self.page_key = int(self.target['menu_page_key'], 0)
        offset = int(self.target['menu_cursor_row_offset'], 0)
        # A target without a pinned cursor row word uses the located menu cursor.
        pinned = self.target.get('menu_cursor_row')
        self.node = (int(pinned, 0) - offset if pinned
                     else facts['menu_tree']['value']['cursor_address'])
        self.cursor = self.node + offset
        # FUJIMOD is in the tab every mode's menu has, SET UP, where the target says so, else in SHOOTING SETTING.
        in_setup = self.target['menu_fujimod_tab_key'] == self.target.get('menu_projection_tab_key')
        self.tab, self.tab_title = (6, 'SET UP') if in_setup else (3, 'SHOOTING SETTING')

    def _press_settle(self):
        if self.settle_seconds:
            self.camera._run_for(self.settle_seconds)

    def _active(self):
        return _read(self.camera, self.node, 8)

    def _row(self):
        return _read(self.camera, self.cursor)

    def _enter(self, control='menu_ok_button'):
        old = self._active()
        self._press_settle()
        _press(self.camera, control)
        node = self.camera.wait_until(
            lambda: self._active() if self._active() not in (0, old) else None,
            f'{control} to change the active menu node')
        self._settle()
        return node

    def _settle(self):
        # A list that is opening does not take a key yet (the catalog's `observation.menu`: probed
        # 0.6 guest s after each key; here LEFT 0.3 s after MENU was lost and at 0.6 s taken, and
        # MENU/OK 0.2 s after a list opened was lost). Cursor moves wait for the row instead.
        settle = self.camera.catalog.data['observation'].get('menu', {}).get('settle_seconds')
        if settle:
            self.camera.settle(round(settle * self.camera.ticks_per_second))

    def _move(self, index, *, count=10):
        current = self._row()
        assert 0 <= index < count and 0 <= current < count, (current, index, count)
        step = 1 if current < index else -1
        for target in range(current + step, index + step, step):
            _press(self.camera, 'focus_stick.down' if step > 0 else 'focus_stick.up')
            self.camera.wait_until(lambda target=target: self._row() == target, f'menu row {target}')

    def first_row(self, rows):
        """The index of a mod's first direct row among all the direct rows. `choose` finds the list."""
        offset = 0
        for name, mod, count in self.direct_rows:
            if name == rows:
                return offset
            if mod in self.mods:
                offset += count
        raise ValueError(rows)

    def direct_lists(self):
        """The titles of the lists holding the direct rows: one, or two when the rows pass one pool."""
        count = sum(count for _, mod, count in self.direct_rows if mod in self.mods)
        if not count:
            return []
        return ['MOD SETTINGS'] if count <= self.target['menu_projection_rows'] else [
            'MOD SETTINGS 1/2', 'MOD SETTINGS 2/2']

    def shape_row(self, mod):
        """The SHAPE & ASPECT row of a mod, or of ASPECT RATIO's 'custom-width' and
        'custom-height', which follow MATTE and precede DIGITAL CROP."""
        rows = [name for name in self.shape_rows[:3] if name in self.mods]
        if 'aspect-ratio' in self.mods:
            rows += ['custom-width', 'custom-height']
        if 'digital-crop' in self.mods:
            rows.append('digital-crop')
        return rows.index(mod)

    def _on_fujimod(self):
        # LP64 fm_menu_node.children and fm_menu_row.key in lib/menu/xp5-tree.
        rows = _read(self.camera, self._active() + 0x20, 8)
        return _read(self.camera, rows + self._row() * 16) == self.page_key

    def _open_page(self):
        # Closing the menu clears menu_active but retains the node and row.
        # Reopening it can already put the cursor on FUJIMOD.
        _press(self.camera, 'menu_ok_button')
        self.camera.wait_until(lambda: _read(self.camera, self.menu_active) and self._active(),
                               'the shooting menu to open')
        self._settle()
        if not self._on_fujimod():
            self._enter('focus_stick.left')
            self._move(self.tab)
            self._enter()
            if not self._on_fujimod():
                self._move(0, count=18)
                _press(self.camera, 'focus_stick.up')
                self.camera.wait_until(self._on_fujimod, 'the FUJIMOD row')
        return self._enter()

    def open(self, title, *, extra_lists=()):
        lists = self.direct_lists()
        if 'halation' in self.mods:
            lists.append('HALATION')
        if 'tone-effects' in self.mods:
            lists.append('TONE')
        if self.mods.intersection(self.shape_rows):
            lists.append('SHAPE & ASPECT')
        lists.extend(extra_lists)
        with self.guide.step(f'Choose {self.tab_title} > FUJIMOD'):
            self.page_node = self._open_page()
        self.lists = lists
        self._open_list(self._direct_title(0) if title == 'MOD SETTINGS' else title)

    def change_list(self, title):
        assert self._enter('disp_back_button') == self.page_node
        self._open_list(title)

    def _open_list(self, title):
        with self.guide.step(f'Choose FUJIMOD > {title}'):
            self._move(1 + self.lists.index(title))
        self.list_node, self.list_title = self._enter(), title

    def _direct_title(self, row):
        return self.direct_lists()[row // self.target['menu_projection_rows']]

    def _detail(self, row):
        if self.list_title.startswith('MOD SETTINGS'):
            # `row` counts through all the direct rows; a second list holds the rows past the first pool.
            if self._direct_title(row) != self.list_title:
                self.change_list(self._direct_title(row))
            row %= self.target['menu_projection_rows']
        assert self._active() == self.list_node
        self._move(row)
        detail = self._enter()
        expected = int(self.target[f'menu_setting_{row + 1}'], 0)
        assert _read(self.camera, detail + 8) == expected
        return detail

    def choose(self, row, title, options, index, *, recentered=None):
        detail = self._detail(row)
        # A list has ten setting IDs. Each detail has its own option count
        # immediately after the stock node in fm_menu_shadow_choice.
        count = _read(self.camera, detail + 0x38)
        assert count == len(options), (title, count, options)
        with self.guide.step(f'Set {title} to {options[index]}'):
            self._move(index, count=count)
        assert self._enter() == self.list_node
        commit = self.camera.input_index
        # The highlighted index alone is a preview. Leave and reopen the
        # detail so stock has to fetch the committed selection again.
        self._detail(row)
        expected = index if recentered is None else recentered
        self.camera.wait_until(lambda: self._row() == expected, f'{title} readback')
        assert self._row() == expected
        self._record(title, options[index], commit, detail, expected)
        assert self._enter('disp_back_button') == self.list_node

    def _record(self, title, option, commit, detail, readback):
        """Report the MENU/OK press that committed an option of a row the build's own memory holds:
        the guide's mod owns it. Stock fetched the committed option again before this is called."""
        report = getattr(self.guide, 'report', None)
        if report is None or commit is None:
            return
        region = self.camera.inventory.manifest['region']
        first = int(region['address'], 0)
        if not first <= detail < first + int(region['size'], 0):
            return
        owner = report['identity']['walkthrough'].split('/')[0]
        self.guide.interaction('menu', f'{owner}/{title}', input_index=commit, option=option,
                               readback=readback, node=f'{detail:#x}',
                               instructions=self.camera.board.instructions)

    def exercise(self, row, title, options):
        for index in range(len(options)):
            self.choose(row, title, options, index)

    def close(self):
        """Leave the menu with DISP/BACK, one level at a time. The X-E5's menu runs in the REC mode,
        so the mode alone does not say it is closed; the settings are saved only once it is."""
        for _ in range(8):
            if not _read(self.camera, self.menu_active):
                break
            old = self._active()
            _press(self.camera, 'disp_back_button')
            self.camera.wait_until(
                lambda: not _read(self.camera, self.menu_active) or self._active() != old,
                'DISP/BACK to leave a menu level')
            self._settle()
        assert not _read(self.camera, self.menu_active), 'the menu is still open'
        self.camera.return_to_shooting()

    def saved(self, section, expected):
        self.close()

        def persisted():
            document = saved_settings.saved(self.camera)
            return isinstance(document, dict) and document.get(section) == expected

        self.camera.wait_until(persisted, f'{section} saved on the SD card', seconds=12)
        assert persisted()
