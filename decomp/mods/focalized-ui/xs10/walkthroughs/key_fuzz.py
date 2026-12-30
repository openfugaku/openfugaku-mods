"""X-S10 3.11: seeded random keys over Fujimod's menu, the camera's own menu and Q, and the camera shoots after each.

The keys and the replay are the other bodies' (focalized-ui/walkthroughs/_key_fuzz.py); this file reads the X-Processor
4 page. The focus stick is the four directions, and a half-press is a key of its own. `menu` starts in Fujimod's menu,
`own` in the camera's own I.Q. list (DISP/BACK during a hand-over), `q` in Q. A key that finds everything closed opens
the start again, except a half-press.

After every key the camera must rest: Fujimod's page without an error, or the camera's own menu, or no menu. After every
sequence DISP/BACK must close what is open and the camera must shoot (ways_out.shoots).

MENU/OK and RIGHT are sent as DISP/BACK, and recorded so, where they would start something long or erase something
(FORMAT, RESET, the wireless functions, BACK UP). EDIT/SAVE CUSTOM SETTING is entered and left like any row, and nothing
can be saved there: as long as the camera's own menu shows that screen or one below it, neither MENU/OK nor RIGHT is
sent, and only these confirm. The run also counts the calls of stock's two save routines, which must stay at 0."""
import re
from functools import cache

from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.walkthroughs import _key_fuzz as fuzz
from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff, ways_out as ways
from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav
from tools.walkthroughs.menu_crawl import DESTRUCTIVE

ALPHABET = fuzz.ALPHABET + (('half', 2),)
LENGTH = 16
DISPLAYS = 4    # DISP/BACK goes round the shooting displays
SEEDS = fuzz.seeds({'menu': range(0, 2), 'own': range(100, 102), 'q': range(200, 201)})
CONTROLS = {'up': 'up', 'down': 'down', 'left': 'left', 'right': 'right', 'ok': 'menu_ok', 'back': 'back', 'q': 'quick'}
CUSTOM = 'EDIT/SAVE CUSTOM SETTING'
# Rows the shared lists do not name: the wireless functions, and AUTO POWER OFF, which would end the run.
LONG_HERE = re.compile(r'WIRELESS|BLUETOOTH|PAIRING|NETWORK|INSTAX|PC AUTO SAVE|PIXEL MAPPING|AUTO POWER OFF|POWER MANAGEMENT|'
                       r'SHOW QR CODE', re.I)
STOCK_TABLES = re.compile(r'FORMAT_TBL|RESET|INIT|DUST|PIXELMAPPING|WLAN|WIFI|WIRELESS|PAIRING|PCSAVE|INSTAX|POWER')
SAVES = ('custom_setting_save', 'custom_setting_save_alt')


@cache
def stock_names():
    from decomp.tools.menu_page_screens import stock_tables
    return stock_tables('xs10-311').names


class Session:
    def __init__(self, camera):
        self.camera = camera

    def shown(self):
        """page, quick, own or closed."""
        camera = self.camera
        if nav.page_open(camera):
            return 'quick' if camera.page_kind() == 'quick' else 'page'
        return 'own' if camera.menu_open() else 'closed'

    def _confirms_nothing(self, shown):
        """Whether MENU/OK or RIGHT is safe on the focused row."""
        camera = self.camera
        if shown == 'page':
            if camera.page_kind() != 'rows' or nav.state(camera).rail:
                return True
            label = nav.focused(camera)[0]
            return label == CUSTOM or not (DESTRUCTIVE.search(label) or fuzz.LONG_ACTIONS.search(label)
                                           or LONG_HERE.search(label))
        if shown != 'own':
            return True
        table, custom, chain = ways.node(camera), int(ways.target()['symbols']['custom_menu_table'], 0), []
        while table and table not in chain:
            chain.append(table)
            table = camera.u32(table + 16)          # the table it goes back to
        if custom in chain:
            return False
        listed, at = ways.rows(camera, chain[0]), camera.cursor_row()
        if at < len(listed):
            key, child = listed[at]
            item = ways.declared(camera, key)
            if item is not None and ways.runs_action(item):
                return False
            chain.append(child)
        return not any(STOCK_TABLES.search(stock_names().get(table, '')) for table in chain)

    def send(self, key, start):
        camera, shown = self.camera, self.shown()
        if shown == 'closed' and key != 'half':
            key = start
        if key in ('ok', 'right') and not self._confirms_nothing(shown):
            key = 'back'
        if key == 'half':
            ways.half_press(camera, 0.6)
        elif key == 'menu':
            nav.open_page(camera)
        elif key == 'own':
            ways.own_menu(camera, ways.IMAGE, ways.CUSTOM_EDIT)
        else:
            camera.press(CONTROLS[key], until=False, description=f'random key {key}')
        return key

    def check(self, seed, sent):
        camera, where = self.camera, dict(seed=seed, keys=sent)
        try:
            handoff.run(camera, 0.5)
            handoff.until(camera, lambda: not handoff.active(camera), 21, 'the hand-over to end')
            ways.answered(camera)
            # Stock's menu shuts for a moment on the way into SET UP and out of it; then it comes back by itself.
            handoff.until(camera, lambda: camera.menu_open() or camera.mode() != ways.SET_UP_MODE, 6, "stock's SET UP to open")
        except TimeoutError as error:
            raise AssertionError(('The camera does not rest', where, ways.state(camera))) from error
        assert not (nav.page_open(camera) and camera.menu_open()), ('Both menus are open', where, ways.state(camera))
        assert camera.focal_health().error == 0, (where, camera.focal_health())

    def screen(self, seed, sent):
        return None if self.shown() == 'closed' else str(self.where())

    def leave(self):
        camera = self.camera
        for _ in range(12):
            if self.shown() == 'closed':
                break
            camera.press('back', until=False, description='DISP/BACK')
            handoff.run(camera, 0.5)
            handoff.until(camera, lambda: not handoff.active(camera), 21, "the way back to Fujimod's menu")
        for _ in range(DISPLAYS):    # the keys may have left stock's information display on, which shows no scene
            if ways.on_lcd(camera):
                break
            camera.press('back', until=False, description='DISP/BACK, the next shooting display')
            handoff.run(camera, 1)
        ways.shoots(camera, 'after the sequence and DISP/BACK')

    def where(self):
        camera, shown = self.camera, self.shown()
        if shown == 'page':
            now = nav.state(camera)
            focused = nav.focused(camera) if camera.page_kind() == 'rows' and not now.rail else None
            return dict(shown=shown, tab=now.tab, depth=now.depth, row=now.row, kind=camera.page_kind(), focused=focused)
        if shown == 'own':
            table = ways.node(camera)
            return dict(shown=shown, table=stock_names().get(table, hex(table)), row=camera.cursor_row())
        return dict(ways.state(camera), scene=ways.on_lcd(camera))


def _seed(start, seed):
    @fitted_lens
    @walkthrough(f'Random keys from {dict(menu="MENU/OK", own="the camera menu", q="Q")[start]}, seed {seed}: the camera '
                 'shoots after them, on the X-S10', role='test')
    @ways.without_rest
    def guide(camera, guide):
        camera.set_mode_dial('M')
        with camera.count_entries(SAVES) as saves:
            fuzz.replay(Session(camera), guide, seed, start,
                        fuzz.sequence(seed, start=start, alphabet=ALPHABET, length=LENGTH))
        assert not any(saves.values()), saves
        guide.report['custom_settings_saved'] = saves
    guide.walkthrough_factory = True
    return guide


for _start, _seeds in SEEDS.items():
    for _number in _seeds:
        globals()[f'{_start}_seed_{_number}'] = _seed(_start, _number)
