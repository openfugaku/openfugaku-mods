"""The RECIPES guide against a model of the chooser (recipes/xp4/chooser.c) on the Focal page: it pages and applies
by the catalog the mod holds, whatever the SD card has, and refuses a catalog too small to page."""
from contextlib import contextmanager
from types import SimpleNamespace

import pytest

from decomp.mods.recipes.walkthroughs.keypad import menu


class Chooser:
    """chooser.c over a catalog of names, shown in a one-row Focal page with a nine-row picker window."""

    def __init__(self, names, page=0, visible=menu.WINDOW):
        self.visible = visible
        self.names, self.current_page, self.applied_recipe, self.applied_name = names, page, -1, '---'
        self.open, self.picker, self.choice, self.top, self.apply_count, self.held = False, 0, 0, 0, 0, 0

    def rows(self):
        return menu.labels(self.names, self.current_page)

    def state(self):
        rows = self.rows()
        return SimpleNamespace(
            tabs=1, rows=1, row=0, top=0, window_count=1, depth=0, picker=self.picker, choices=len(rows),
            choice=self.choice, picker_top=self.top, picker_current=self.held, apply_count=self.apply_count,
            apply_refused=0, labels=[b'RECIPES'], values=[self.applied_name.encode()],
            # The page publishes the rows it lists and clears the rest of its window.
            picker_labels=[label.encode() for label in rows[self.top:self.top + self.visible]] + [b''] * menu.WINDOW)

    def move(self, step):
        self.choice = max(0, min(len(self.rows()) - 1, self.choice + step))
        self.top = min(max(self.top, self.choice - self.visible + 1), self.choice)

    def ok(self):
        if not self.picker:
            # The picker opens on the held choice: the applied recipe's row, else the first row (choices.c clamps).
            rows, self.picker = self.rows(), 1
            self.held = self.choice = rows.index(self.applied_name) if self.applied_name in rows else 0
            self.top = max(0, self.choice - self.visible + 1)
            return
        row = menu.page_rows(len(self.names), self.current_page)[self.choice]
        if row in (menu.PREV, menu.NEXT):
            self.current_page += 1 if row == menu.NEXT else -1
            self.held = self.choice = self.top = 0
        elif self.choice == self.held:
            self.picker = 0  # xt3_menu_screen.c choose(): a choice already held is not applied again
        else:
            self.picker, self.apply_count = 0, self.apply_count + 1
            self.applied_recipe, self.applied_name = row, self.names[row]


class Camera:
    def __init__(self, chooser):
        self.chooser, self.guide, self.verified, self.pressed = chooser, None, [], []
        self.focalized_ui_menu = SimpleNamespace(state=lambda board: chooser.state())
        self.menu_coverage = SimpleNamespace(picker_item=lambda: menu.ITEM if chooser.picker else None)
        self.board = None

    def published_snapshot(self):
        return object() if self.chooser.open else None

    def mod_address(self, name):
        return {'xpp_menu_status': 0x1000}[name]

    def word(self, address):
        return {0x1000: 0}[address]             # lib/menu refused no row

    def page_kind(self):
        return 'picker' if self.chooser.picker else 'rows'

    def press(self, control, until=None, *, description=None, instruction_limit=None):
        self.pressed.append(control)
        chooser = self.chooser
        if control == 'menu_ok' and not chooser.open:
            chooser.open = True
        elif control == 'menu_ok':
            chooser.ok()
        elif control in ('up', 'down') and chooser.picker:
            chooser.move(1 if control == 'down' else -1)
        elif control == 'back':
            if chooser.picker:
                chooser.picker = 0
            else:
                chooser.open = False
        assert until is None or until(), description

    def wait_until(self, predicate, description, *, instruction_limit=None):
        assert predicate(), description

    def verify_option(self, item, option, verify):
        self.verified.append((item, option, self.chooser.current_page))
        verify(self, self.guide)

    def menu_open(self):
        return 0

    def ui_word(self):
        return 0

    def focal_health(self):
        return SimpleNamespace(error=0)


class Recipes:
    def __init__(self, camera):
        self.chooser = camera.chooser

    def names(self):
        return list(self.chooser.names)

    def page(self):
        return self.chooser.current_page

    def applied(self):
        return self.chooser.applied_recipe, self.chooser.applied_name


class Guide:
    def __init__(self):
        self.steps = []

    @contextmanager
    def step(self, title):
        yield
        self.steps.append(title)


def run(names, page=0, monkeypatch=None, visible=menu.WINDOW):
    monkeypatch.setattr(menu, 'Recipes', Recipes)
    camera, guide = Camera(Chooser(names, page, visible)), Guide()
    camera.guide = guide
    menu.recipes_paging(camera, guide)
    return camera, guide


def test_page_layout_follows_the_chooser():
    assert menu.page_rows(15, 0) == list(range(15))
    assert menu.page_rows(16, 1) == [menu.PREV, 14, 15]
    assert menu.page_rows(54, 0) == [*range(14), menu.NEXT]
    assert menu.page_rows(54, 1) == [menu.PREV, *range(14, 28), menu.NEXT]
    assert menu.page_rows(54, 3) == [menu.PREV, *range(42, 54)]
    assert menu.page_count(54) == 4 and menu.page_count(15) == 1 and menu.page_count(16) == 2
    # Slot 15 is only ever a middle page's NEXT row: the chooser's options are slots 0..14.
    assert menu.apply_plan(54) == {**{slot: (0, slot) for slot in range(14)}, 14: (1, 27)}
    assert menu.apply_plan(15) == {slot: (0, slot) for slot in range(15)}
    assert menu.apply_plan(17) == {slot: (0, slot) for slot in range(14)}


@pytest.mark.parametrize('count, start, visible', [(54, 0, 9), (54, 0, 7), (53, 2, 9), (17, 1, 7)])
def test_guide_applies_every_slot_on_the_catalog_the_card_holds(count, start, visible, monkeypatch):
    names = [f'RECIPE {index}' for index in range(count)]
    camera, guide = run(names, start, monkeypatch, visible)
    plan = menu.apply_plan(count)
    # Page 0 opens held on its first row, so slot 0 is applied once slot 1 has moved the held choice.
    order = [1, 0, *range(2, 14)] + ([14] if 14 in plan else [])
    assert camera.verified == [(menu.ITEM, slot, plan[slot][0]) for slot in order]
    assert camera.chooser.current_page == 0 and not camera.chooser.open
    applied = [step for step in guide.steps if step.startswith('View RECIPES > ')]
    assert applied == [f'View RECIPES > {names[plan[slot][1]]}' for slot in order]
    pages = menu.page_count(count)
    turns = [step for step in guide.steps if '> < PREV' in step or '> NEXT >' in step]
    assert len(turns) == start + 2 * (pages - 1)


def test_guide_refuses_a_catalog_that_does_not_page(monkeypatch):
    with pytest.raises(AssertionError, match='holds 15 recipes'):
        run([f'RECIPE {index}' for index in range(15)], 0, monkeypatch)


def test_the_applied_recipe_is_the_catalog_row_that_has_its_file(monkeypatch):
    from emulator.viewer.xt3_511 import focal_coverage
    files = (b'KCHROME.JSN', b'Portra.JSN', b'TRIX.JSN')
    refs = b''.join(file.ljust(menu.FILE_BYTES, b'\0') + b'\1' for file in files)
    assert len(refs) == menu.REF_BYTES * len(files)
    symbols = {('catalog.c', 'cached_refs'): (0x1000, menu.REF_BYTES * 96), ('catalog.c', 'cached_count'): (0x2000, 4),
               ('chooser.c', 'applied_file'): (0x3000, menu.FILE_BYTES), ('chooser.c', 'applied_name'): (0x4000, 32)}
    memory = {0x1000: refs, 0x2000: len(files).to_bytes(4, 'little'), 0x4000: b'PORTRA'.ljust(32, b'\0')}
    monkeypatch.setattr(focal_coverage, 'local_symbols', lambda path, wanted: symbols)
    camera = SimpleNamespace(inventory=SimpleNamespace(build='.'), read=lambda address, size: memory[address][:size])

    def applied(file, count=len(files)):
        memory[0x2000] = count.to_bytes(4, 'little')
        memory[0x3000] = file.ljust(menu.FILE_BYTES, b'\0')
        return menu.Recipes(camera).applied()
    assert applied(b'PORTRA.JSN') == (1, 'PORTRA')
    assert applied(b'TRIX.JSN') == (2, 'PORTRA')
    assert applied(b'TRIX.JSN', 2)[0] == -1      # a row past the published list
    assert applied(b'GONE.JSN')[0] == applied(b'')[0] == applied(b'', 0)[0] == -1
