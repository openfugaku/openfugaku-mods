"""Check the screen numbers of the pages a build puts into an X-Processor 4 body's own menu.

    python -m decomp.tools.menu_page_screens BUILD     # a folder with mods.elf, manifest.json and the region files

A menu table starts with a screen number. Stock's code for DISP/BACK, a half-press and closing the menu reads it, so a
page below I.Q. that carries SAVE DATA SETTING's number (SET UP) leaves an X-S10 between menu and shooting
(2026-12-26).

Some numbers also have a picture or code of their own in stock's menu, whatever table is open: on the X-S10 3.11 GRAIN
EFFECT's 0x7c and MOUNT ADAPTOR SETTING's 0x80. A page of ours is a plain list and carries a number without.

The mods' tables do not exist in the built files: lib/menu fills them in when the camera starts and when a list opens.
This runs that code of the build on stock's image and walks the menus the camera would show. Every table that is not in
stock's own table array is one of ours. What a number means comes from the body's own firmware, never from a constant of
ours: the tabs below which stock's own tables carry it, and stock's code (ScreenCode).

A page of ours below a tab of the shooting or the movie menu needs either the number of the list it hangs on, or one
that stock's own tables use in these menus and that is a plain list to stock's code: drawn with the picture most of
stock's lists share, and asked for nowhere by itself. Pages below the other tabs need a number of their own tab.

While a list of choices is open, stock looks its page up by the number again. lib/menu's hook on that search has to
answer our page. It did not for the rows declared with XPP_MENU_ENTRY, and stock drew its own page of that number behind
the list, and no choices: LENS 1 to LENS 6 of MOUNT ADAPTOR SETTING in place of LIGHT LEAKS (X-S10).

It finds: a number of another menu, a number stock never uses, a number with a screen or code of its own, a kind of page
stock never shows with that number, a list for which stock finds another page, and a page that goes back to another tab
than the one it was opened from. It does not find: stock code that is handed the number by its caller or that keeps it
for later, code outside the main unit of the firmware (the UI overlay asks for the number too), and a page that is hidden
right after the start (the output names them).
"""
import argparse
from collections import Counter, namedtuple
from functools import cached_property
import json
from pathlib import Path
import struct

HEADER = struct.Struct('<HBBHHIIIIII')
ROW = struct.Struct('<II')
END_KEY, MAX_ROWS = 0x7FFFFFFE, 256
RAM_SIZE = 0x10000000
RESIDENT = 'main', 'kernel'     # memset and memcpy of stock are in the kernel unit
UI_MODE_REC, MENUCOM_PROPERTY = 3, 6
LIST_KIND = 8                                   # a page with a list of rows
SHOOTING = 'RECMENU_', 'MOVIEMENU_'             # stock's names of the tabs of the shooting and the movie menu
QUICK = 'QUICK_'                                # the Quick Menu draws the open table, not the one its number finds
Table = namedtuple('Table', 'address screen kind flags parent rows id')
Found = namedtuple('Found', 'table path tab opener_tab answer', defaults=(None,))


def table(read, address):
    screen, kind, flags, _, _, _, _, parent, rows, _, number = HEADER.unpack(read(address, HEADER.size))
    return Table(address, screen, kind, flags, parent, rows, number)


def children(read, found):
    """(key, child) of each row that opens a table. A stock value list may end without a terminator: stop there."""
    for at in range(MAX_ROWS if found.rows else 0):
        key, child = ROW.unpack(read(found.rows + ROW.size * at, ROW.size))
        if key >= END_KEY:
            return
        if child:
            yield key, child


def _immediate(word):
    """The constant of an ARM data-processing instruction."""
    turn = (word >> 8 & 15) * 2
    return ((word & 0xff) >> turn | (word & 0xff) << 32 - turn) & 0xffffffff


def _target(address, word):
    """Where the B or BL `word` at `address` goes."""
    return address + 8 + 4 * ((word & 0xffffff ^ 0x800000) - 0x800000)


class ScreenCode:
    """What stock's code does with the screen number of the open page, read from the firmware image.

    The screen painter asks for the number and jumps by it. The case of an ordinary page only names a picture (mov r0,
    #picture; bl draw; b end). No other jump table in the image has hundreds of such cases, which is how it is found."""

    CASES = 0x100           # lib/menu looks a page up by the low byte of its number

    def __init__(self, image, tables):
        self.image, self.tables = image, tables

    @cached_property
    def painter(self):
        """(address of the jump, {number: picture} of the cases that only name a picture), or None: not recognised in
        this firmware (X-T3 5.11)."""
        found = []
        for register in range(13):
            for at in self.image.patterns(struct.pack('<I', 0x979ff100 | register)):    # ldrls pc, [pc, register, lsl #2]
                try:
                    cases = [self._picture(case) for case in self.image.words(at + 8, self.CASES)]
                except ValueError:                          # a shorter table, or data that reads like a jump
                    continue
                draw = Counter(case[1] for case in cases if case).most_common(1)
                if draw:
                    found.append((draw[0][1], at, {number: case[0] for number, case in enumerate(cases)
                                                   if case and case[1] == draw[0][0]}))
        count, *painter = max(found, key=lambda one: one[0], default=(0,))
        return painter if count >= self.CASES // 2 else None

    def _picture(self, case):
        """(picture, function that draws it) of a case that does nothing else, or None."""
        name, draw, end = self.image.words(case, 3)
        if draw >> 24 != 0xeb or end >> 24 != 0xea:
            return None
        if name & 0xfff0f000 == 0xe3000000:
            return name >> 4 & 0xf000 | name & 0xfff, _target(case + 4, draw)
        return (_immediate(name), _target(case + 4, draw)) if name & 0xfffff000 == 0xe3a00000 else None

    @cached_property
    def list_picture(self):
        """The picture most of stock's lists share, the painter's answer to an unknown number left out."""
        at, pictures = self.painter
        other, _ = self._picture(_target(at + 4, self.image.words(at + 4, 1)[0]))
        lists = {found.screen for found in self.tables.values() if found.kind == LIST_KIND}
        (picture, _), = Counter(pictures[number] for number in lists
                                if pictures.get(number, other) != other).most_common(1)
        return picture

    @cached_property
    def asked(self):
        """{number: [address]}: stock asks which page is open and compares the answer with this number."""
        at = self.painter[0]
        calls = [(at - 4 * back, self.image.words(at - 4 * back, 1)[0]) for back in range(1, 6)]
        getter = next(_target(address, word) for address, word in calls if word >> 24 == 0xeb)
        found = {}
        for base, data in self.image.regions:
            words = struct.unpack(f'<{len(data) // 4}I', bytes(data[:len(data) // 4 * 4]))
            for index, word in enumerate(words[:-1]):
                if word >> 24 == 0xeb and words[index + 1] & 0xfffff000 == 0xe3500000 \
                        and _target(base + 4 * index, word) == getter:          # bl getter; cmp r0, #number
                    found.setdefault(_immediate(words[index + 1]), []).append(base + 4 * index)
        return found

    def special(self, number):
        """Why a page with this number is no plain list to stock, or None. Without a painter nothing is known."""
        if self.painter is None:
            return None
        picture = self.painter[1].get(number)
        if picture is None:
            return 'stock draws a screen of its own for this number'
        if picture != self.list_picture:
            return f'stock draws picture {picture:#x} for this number, not the one of its lists, {self.list_picture:#x}'
        if number in self.asked:
            return f'stock has code of its own for this number at {self.asked[number][0]:#x}'
        return None


class Stock:
    """Stock's own tables: `tables` {address: Table}, `names` {address: name}, `owners` {screen number: {tab}}, `kinds`
    {(screen number, tab): {(kind, flags)}}; `code` is its ScreenCode."""

    def __init__(self, tables, names, code):
        self.tables, self.names, self.code, self.owners, self.kinds = tables, names, code, {}, {}
        for found in tables.values():
            self.owners.setdefault(found.screen, set()).add(self.tab(found))
            self.kinds.setdefault((found.screen, self.tab(found)), set()).add((found.kind, found.flags))

    def tab(self, found, mods=None):
        """The tab `found` is in, by its parent pointers: the table right below a menu's list of tabs. A table outside
        these menus (Q, a chooser of a function button) counts as in the one its parents end at."""
        seen = set()
        while found.parent and found.address not in seen:
            seen.add(found.address)
            above = self.tables.get(found.parent) or (mods or {}).get(found.parent)
            if above is None or self.name(above.address).endswith('MENU_TAB_TBL'):
                break
            found = above
        return found.address

    def name(self, address):
        return self.names.get(address, hex(address))

    def like(self, number, tab):
        """The tabs with this number that count as `tab`: any tab of the shooting and movie menus for one of them."""
        shooting = lambda address: self.name(address).startswith(SHOOTING)
        return {owner for owner in self.owners.get(number, ())
                if owner == tab or shooting(owner) and shooting(tab)}

    def refuses(self, number, tab):
        """Why a page of ours below `tab` must not carry this number, or None."""
        if number not in self.owners:
            return 'no table of stock carries this number'
        if not self.like(number, tab):
            return f'belongs to {", ".join(sorted(map(self.name, self.owners[number])))}, not to {self.name(tab)}'
        if self.name(tab).startswith(SHOOTING) and number != self.tables[tab].screen:
            return self.code.special(number)
        return None


def ours(camera, stock):
    """Every table that is not stock's, reached through the rows of stock's own tables, as Found: its path of row keys,
    the tab its parents lead back to, the tab of the row that opens it, and the table stock finds by its number while it
    is open. `camera` has read(address, size), open(table), which does what lib/menu does when stock shows that table,
    page(table), the address of the page that MENU/OK opens on a row with this table, and find(table), stock's search
    for a table by its number while this one is open."""
    found, seen, mods = [], set(), {}
    for start in stock.tables.values():
        queue = [(start.address, (stock.name(start.address),), stock.tab(start))]
        while queue:
            address, path, tab = queue.pop(0)
            if all(child in stock.tables for _, child in children(camera.read, table(camera.read, address))):
                continue
            camera.open(table(camera.read, address))
            for key, child in children(camera.read, table(camera.read, address)):
                if child in stock.tables:
                    continue
                child = camera.page(table(camera.read, child))
                if (child, tab) in seen:
                    continue
                seen.add((child, tab))
                mods[child] = below = table(camera.read, child)
                found.append(Found(below, path + (hex(key),), stock.tab(below, mods), tab, camera.find(below)))
                queue.append((child, path + (hex(key),), tab))
    return found


def problems(stock, pages, camera):
    """One line per fault; `pages` from ours()."""
    out = []
    for page in pages:
        found, where = page.table, ' > '.join(page.path)
        number = f'screen {found.screen:#x}, kind {found.kind}'
        refused = stock.refuses(found.screen, page.opener_tab)
        kinds = set().union(*(stock.kinds[found.screen, tab] for tab in stock.like(found.screen, page.opener_tab)))
        if refused:
            out.append(f'{where}: {number}: {refused}')
        elif (found.kind, found.flags) not in kinds:
            out.append(f'{where}: {number}, flags {found.flags}: stock has this number there only with (kind, flags) '
                       f'{sorted(kinds)}')
        if not stock.name(page.opener_tab).startswith(QUICK) and not holds(camera, page.answer, found.address):
            out.append(f'{where}: {number}: while it is open, stock finds {stock.name(page.answer)} by this number, '
                       'which does not hold it: that page is drawn, with an empty box of choices')
        if page.tab != page.opener_tab:
            out.append(f'{where}: goes back to {stock.name(page.tab)}, opened from {stock.name(page.opener_tab)}')
    return out


def holds(camera, answer, address):
    """Stock draws an open table by its number: the table it finds has to be the open one, or the page above it."""
    return bool(answer) and (answer == address or address in {
        camera.page(table(camera.read, child)) for _, child in children(camera.read, table(camera.read, answer))})


def stock_tables(firmware):
    """Stock's table array, read from the firmware image."""
    from tools.bringup.locators import xp4_menu_tables
    from tools.bringup.locators.firmware_image import FirmwareImage

    class Image(FirmwareImage):
        diagnostics = []

        def cached(self, _, read):
            return read()

    image = Image(firmware)
    array = xp4_menu_tables.tables(image)
    names = {array['nodes'][number]['address']: name.removeprefix(xp4_menu_tables.PREFIX + 'UIMENUCOM_')
             for name, number in array['names'].items()}
    addresses = [node['address'] for node in array['nodes'].values()]
    tables = {address: table(image.read, address) for address in addresses}
    return Stock(tables, names, ScreenCode(image, tables))


class Core:
    """An X-Processor 4 core with stock's image in memory, stock's variables zero as before the start. Caches and the MMU
    are off and nothing else of the camera runs. (The guard of tools/emulator/prepare's harness takes some Thumb
    instructions for coprocessor ones, so this uses the board itself.) `symbols` {name: address} is what run() can call."""

    def __init__(self, firmware, symbols):
        from fujimod._native.emulator import Board
        from tools import firmware_registry as registry

        self.symbols, self.loaded, entry = symbols, [], registry.load(firmware)
        self.board = Board.from_xp4(json.dumps(dict(ram_size=RAM_SIZE, cores=1, discovery=False, cbar=0xffff0000)))
        for unit in RESIDENT:
            for address, data in registry.mapped_regions(entry, unit):
                self.load(address, bytes(data))

    def load(self, address, data):
        self.board.physical_write(address, data)
        self.loaded.append(range(address, address + len(data)))

    def read(self, address, size):
        return bytes(self.board.physical_read(address, size))

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def call(self, name, *args):
        """Run int name(unsigned int *args), a hook of lib/menu."""
        stack = RAM_SIZE - 0x10000
        self.board.physical_write(stack + 0x100, struct.pack(f'<{len(args)}I', *args))
        return self.run(name, stack + 0x100)

    def run(self, name, argument):
        """What the function returns for one argument."""
        from fujimod.emulator.processor import register_name
        from fujimod.emulator.registers import NAMES

        entry, end, stack = self.symbols[name], RAM_SIZE - 0x1000, RAM_SIZE - 0x10000
        self.board.physical_write(end, struct.pack('<I', 0xeafffffe))    # b .
        registers = {key: register_name(NAMES[key]) for key in ('cpsr', 'sp', 'lr', 'r0', 'pc')}
        values = dict(cpsr=0xd3 | (entry & 1) << 5, sp=stack, lr=end, r0=argument, pc=entry & ~1)
        for register, value in values.items():
            self.board.reg_write(0, registers[register], value)
        for _ in range(1000):
            self.board.run(10_000, 1000, None, None)
            at = self.board.reg_read(0, registers['pc'])
            if at == end:
                return self.board.reg_read(0, registers['r0'])
            if not any(at in part for part in self.loaded):
                raise RuntimeError(f'{name} jumped to code that is not in memory; now at {at:#x}')
        raise RuntimeError(f'{name} did not return: {at:#x}, {self.board.failure()}')


class Started(Core):
    """The core with a build in memory too, its menu made and open."""

    def __init__(self, firmware, build):
        from decomp.tools.mod_elf import load_elf

        build = Path(build)
        manifest = json.loads((build / 'manifest.json').read_text())
        elf = load_elf((build / 'mods.elf').read_bytes())
        super().__init__(firmware, {symbol.name: symbol['st_value'] for symbol in elf.iter_symbols()})
        for region in manifest['regions']:
            data = (build / region['file']).read_bytes() if region.get('file') else bytes(region['size'])
            self.load(int(region['address'], 16), data)
        for word in manifest['words']:
            self.board.physical_write(int(word['address'], 16), struct.pack('<I', int(word['new'], 16)))
        self.find(None)                             # stock's first search for a table: lib/menu fills in its own
        status = self.word(self.symbols['xpp_menu_status'])
        if status:
            raise RuntimeError(f'lib/menu refused the build\'s menu: status {status:#x}')
        self.first_page = self.word(self.symbols['xpp_menu_pages'] + 28)
        self.board.physical_write(self.symbols['ui_mode'], bytes([UI_MODE_REC]))
        self.board.physical_write(self.symbols['menu_open'], struct.pack('<I', 1))

    def open(self, found):
        """The question stock asks when it draws a table: which row is the cursor's."""
        self.board.physical_write(self.symbols['menu_node'], struct.pack('<I', found.address))
        self.call('menu_shown_value_hook', 1, 1, found.screen, MENUCOM_PROPERTY)

    def find(self, found):
        """Stock's search for a table by its number, with lib/menu's hook on it, while `found` is open."""
        if found:
            self.board.physical_write(self.symbols['menu_node'], struct.pack('<I', found.address))
        return self.run('menu_table_by_key', found.screen if found else 0)

    def page(self, found):
        """A row that shows a value beside its page's name (LIGHT LEAKS) holds a table of one row for that value, with
        the page's own id; MENU/OK opens the page."""
        page = self.symbols['xpp_menu_pages'] + HEADER.size * (found.id - self.first_page)
        return page if 0 <= found.id - self.first_page < 64 and table(self.read, page).id == found.id else found.address


def declared_pages(build):
    """The labels of the build's pages in lib/menu's order, by key."""
    items = json.loads((Path(build) / 'menu-manifest.json').read_text())['items']
    pages = sorted((item for item in items if item['page']), key=lambda item: item['key'])
    return [item['label_text'] for item in pages]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('build', type=Path)
    build = parser.parse_args().build
    firmware = json.loads((build / 'manifest.json').read_text())['target']
    stock, camera = stock_tables(firmware), Started(firmware, build)
    pages, labels = ours(camera, stock), dict(enumerate(declared_pages(build), camera.first_page))
    for page in pages:
        what = labels.get(page.table.id, 'a list')
        print(f'{stock.name(page.opener_tab)} | {" > ".join(page.path)} | {what} | screen {page.table.screen:#x} '
              f'kind {page.table.kind} flags {page.table.flags} back to {stock.name(page.tab)}')
    hidden = [label for number, label in labels.items() if number not in {page.table.id for page in pages}]
    print('hidden right after the start, not checked:', ', '.join(hidden) or 'no page')
    if stock.code.painter is None:
        print("stock's screen painter was not recognised: numbers with a picture of their own are not checked")
    found = problems(stock, pages, camera)
    print('\n'.join(found) or f'{len(pages)} tables of the mods: every screen number belongs where the table is')
    return bool(found)


if __name__ == '__main__':
    raise SystemExit(main())
