"""X-Processor 4 bodies: IMAGE QUALITY SETTING > RECIPES in the Focal menu: the SD card's recipes listed in pages (14 recipes
per page between PREV and NEXT rows), every choice slot applied once, and every page turned forward and back with the
keypad.

The guide runs on the recipes the mod loaded from the SD card. The emulator seeds the preloaded recipe folder; a
physical camera keeps the SD card it was given, so there the guide observes the recipes already on it (the fixture is
declared `camera_observes`). Either way the pages, captions and applied recipes are checked against the catalog the
mod holds in RAM (recipes/xp4/catalog.c)."""
import struct
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xt3_511 import focal_nav as nav

FOLDER = Path(__file__).resolve().parents[2] / 'optional/preloaded'
RECIPES = {path.relative_to(FOLDER).as_posix(): path.read_bytes()
           for path in sorted((FOLDER / 'FUJIMOD/RECIPES').glob('*.JSN'))}
PAGE = 14        # recipes per page (recipes_xp4.h RECIPES_XP4_PAGE)
ONE_PAGE = 15    # recipes/xp4/chooser.c ONE_PAGE: a catalog this size or smaller lists on one page
NAME_BYTES = 32  # RECIPES_XP4_NAME_MAX + 1
REF_BYTES, FILE_BYTES = 14, 13  # RecipesXp4_Ref (recipes_xp4.h): the file name, then its folder
WINDOW = 9       # picker rows the page publishes (focalized_ui_menu WINDOW)
PREV, NEXT = '< PREV', 'NEXT >'
ITEM = 'recipes_chooser_item'
LIMIT = 4_000_000_000
# File-local state of the mod (recipes/xp4/catalog.c, chooser.c), resolved from the build's mods.elf symbols.
LOCALS = {('catalog.c', 'scan_state'), ('catalog.c', 'count'), ('catalog.c', 'names'),
          ('catalog.c', 'cached_refs'), ('catalog.c', 'cached_count'),
          ('chooser.c', 'current_page'), ('chooser.c', 'applied_file'), ('chooser.c', 'applied_name')}


def page_rows(count, page):
    """chooser.c page_rows: the rows of `page` of a catalog of `count` recipes, PREV, NEXT or a catalog index."""
    if count <= ONE_PAGE:
        return list(range(count))
    start = page * PAGE
    rows = [PREV] if start else []
    rows += list(range(start, min(count, start + PAGE)))
    return rows + ([NEXT] if start + PAGE < count else [])


def page_count(count):
    return 1 if count <= ONE_PAGE else (count - 1) // PAGE + 1


def apply_plan(count):
    """{choice slot: (page, catalog index)}: each slot applied once, on the first page that lists a recipe there. The
    chooser's options are the slots that can hold a recipe (its X70_MENU_CHOICE_KEYS, rows 0..14); a catalog with
    too few recipes to fill one leaves it out, and its option stays uncovered."""
    plan = {}
    for page in range(page_count(count)):
        for slot, row in enumerate(page_rows(count, page)):
            if type(row) is int and slot not in plan:
                plan[slot] = (page, row)
    return plan


def row_of_file(refs, count, file):
    """catalog.c RecipesXp4_catalogCachedFind: the index of `file` in the `count` published RecipesXp4_Ref rows `refs`,
    in either case; -1 when it is empty or no row has it."""
    files = [refs[REF_BYTES * row:REF_BYTES * row + FILE_BYTES].split(b'\0', 1)[0].upper() for row in range(count)]
    return files.index(file.upper()) if file and file.upper() in files else -1


class Recipes:
    """The mod's recipe catalog and chooser state, read from RAM through the build's file-local symbols."""

    def __init__(self, camera):
        from emulator.viewer.xt3_511.focal_coverage import local_symbols
        self.camera = camera
        self.symbols = local_symbols(Path(camera.inventory.build) / 'mods.elf', LOCALS)

    def _int(self, source, name):
        return struct.unpack('<i', self.camera.read(self.symbols[source, name][0], 4))[0]

    @staticmethod
    def _text(raw):
        return raw.split(b'\0', 1)[0].decode('ascii')

    def names(self):
        """The catalog's display names once its scan is ready (scan_state 2), in catalog order."""
        self.camera.wait_until(lambda: self._int('catalog.c', 'scan_state') == 2, 'the recipes catalog scan',
                               instruction_limit=LIMIT)
        count = self._int('catalog.c', 'count')
        address, size = self.symbols['catalog.c', 'names']
        assert 0 <= count <= size // NAME_BYTES, count
        raw = self.camera.read(address, count * NAME_BYTES) if count else b''
        return [self._text(raw[NAME_BYTES * i:NAME_BYTES * (i + 1)]) for i in range(count)]

    def page(self):
        return self._int('chooser.c', 'current_page')

    def applied(self):
        """(catalog index, caption) of the recipe the chooser last applied. The chooser keeps its file, so that a
        rescan that moves the row keeps the choice; the index is the row that has this file, -1 without one."""
        file, name = (self.camera.read(*self.symbols['chooser.c', symbol]).split(b'\0', 1)[0]
                      for symbol in ('applied_file', 'applied_name'))
        address, size = self.symbols['catalog.c', 'cached_refs']
        count = self._int('catalog.c', 'cached_count')
        assert 0 <= count <= size // REF_BYTES, count
        refs = self.camera.read(address, count * REF_BYTES) if count else b''
        return row_of_file(refs, count, file), self._text(name)


def labels(names, page):
    return [row if type(row) is str else names[row] for row in page_rows(len(names), page)]


def _listing(camera):
    """(choice count, first listed choice, captions) of the open picker. The page publishes only the rows it lists,
    which may be fewer than the window."""
    current = nav.state(camera)
    captions = [nav.clean(nav._text(current.picker_labels[i])) for i in range(WINDOW)]
    return current.choices, current.picker_top, [caption for caption in captions if caption]


def _shows(camera, expected):
    """The open picker lists `expected`: its count, and the captions of its listed rows."""
    if not nav.state(camera).picker:
        return False
    count, top, captions = _listing(camera)
    return count == len(expected) and bool(captions) and captions == expected[top:top + len(captions)]


def _wait_page(camera, names, page):
    expected = labels(names, page)
    try:
        camera.wait_until(lambda: _shows(camera, expected), f'RECIPES page {page + 1}')
    except TimeoutError as error:
        raise AssertionError(f'RECIPES page {page + 1} should list {expected}; the picker lists '
                             f'(count, top, captions) {_listing(camera)}') from error


def _open(camera, recipes, names):
    """OK on RECIPES: the picker opens on the chooser's current page, listing it. Returns that page."""
    camera.press('menu_ok', until=lambda: nav.state(camera).picker == 1 or not nav.page_open(camera),
                 description='the RECIPES picker', instruction_limit=LIMIT)
    assert nav.page_open(camera) and nav.state(camera).picker == 1, (
        'OK on RECIPES did not open the picker: the Focal page is closed '
        f'(menu_open={camera.menu_open()}, ui={camera.ui_word():#x}); the SD card holds {len(names)} recipes')
    page = recipes.page()
    _wait_page(camera, names, page)
    return page


def _turn(camera, guide, recipes, names, page, role):
    """OK on the NEXT (last) or PREV (first) row: the picker stays open and lists the next or previous page."""
    rows = labels(names, page)
    nav.move_choice(camera, len(rows) - 1 if role == NEXT else 0)
    assert nav.choice_label(camera) == role, (role, nav.choice_label(camera))
    target = page + (1 if role == NEXT else -1)
    with guide.step(f'Choose RECIPES > {role} (page {target + 1})'):
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 1 and recipes.page() == target,
                     description=f'RECIPES page {target + 1}', instruction_limit=LIMIT)
        _wait_page(camera, names, target)
    return target


def _apply(camera, guide, recipes, names, slot, recipe):
    """Apply the recipe listed at `slot`: the picker closes, one more apply is counted, the row and the chooser name
    it. The checks after the commit are the slot's option postconditions."""
    name = names[recipe]
    nav.move_choice(camera, slot)
    assert nav.choice_label(camera) == name, (slot, nav.choice_label(camera), name)
    item = nav.picker_item(camera)
    assert item == ITEM, item
    before = nav.state(camera).apply_count
    with guide.step(f'Choose RECIPES > {name}'):
        nav.apply_choice(camera, slot)
    assert nav.state(camera).apply_count == before + 1, (name, before, nav.state(camera).apply_count)

    def applied(camera, guide):
        with guide.step(f'View RECIPES > {name}'):
            nav.wait_row_shows(camera, 'RECIPES', name)
            assert recipes.applied() == (recipe, name), (recipes.applied(), recipe, name)
    camera.verify_option(item, slot, applied)


@card_files(RECIPES, camera_observes=True)
@walkthrough('Choose and page through RECIPES', role='test')
def recipes_paging(camera, guide):
    recipes = Recipes(camera)
    names = recipes.names()
    assert len(names) > ONE_PAGE, (f'the SD card holds {len(names)} recipes: RECIPES pages only past {ONE_PAGE}',
                                   names)
    pages, plan = page_count(len(names)), apply_plan(len(names))
    nav.open_page(camera)
    nav.goto_row(camera, 'RECIPES')
    page = _open(camera, recipes, names)
    with guide.step('Open RECIPES'):
        pass
    # A camera keeps the page an earlier session left the chooser on.
    while page:
        page = _turn(camera, guide, recipes, names, page, PREV)
    # Forward through every page, applying each choice slot on the first page that lists a recipe there; the picker
    # reopens on the page it closed on. OK on the applied recipe's row, where the picker opens, applies nothing, so
    # that slot is applied after another has moved the held choice.
    for page in range(pages):
        if page:
            _turn(camera, guide, recipes, names, page - 1, NEXT)
        pending = sorted(slot for slot, (on, _) in plan.items() if on == page)
        while pending:
            held = nav.state(camera).picker_current
            slot = next((slot for slot in pending if slot != held), None)
            assert slot is not None, (f'RECIPES page {page + 1}: only the held choice {held} is left to apply', pending)
            pending.remove(slot)
            _apply(camera, guide, recipes, names, slot, plan[slot][1])
            assert _open(camera, recipes, names) == page
    # Back to the first page.
    for page in range(pages - 1, 0, -1):
        _turn(camera, guide, recipes, names, page, PREV)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
