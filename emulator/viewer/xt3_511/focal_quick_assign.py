"""EDIT/SAVE QUICK MENU on the X-Processor 4 Focal Q screen: a tile takes the function stock's own list gives it.

Holding Q, or a long press on a Q tile, opens Focal's sixteen slots at the tile in focus, and MENU/OK on a slot opens
the list of the functions it can hold; a row chosen there is stored in the slot. The checks hold Q. Stock's own
screen for this is SET UP > BUTTON/DIAL SETTING > EDIT/SAVE QUICK MENU: on a tile MENU/OK opens stock's function
list on the function the tile holds, and a row chosen there changes one byte of settings bank 0, the tile's slot.

A body names what stock's own screen did (`StockChoice`, from a stock boot without mods): the tile, the row stock's
list opened on, the step taken, the row chosen and the byte stock changed. The checks repeat each choice on Focal's
list with the same keys and compare the list row Focal opens on, the row it chooses and every byte of the bank that
differs afterward. They read the bank and the state the Focalized UI publishes; they never call the firmware and
never use the mapping the Focal model uses."""
import ctypes
from dataclasses import dataclass


CLOSED, SLOTS, CHOICES = 0, 1, 2       # xt3_look.h XT3_QUICK_EDIT_*
HOLD = 4_000_000_000                   # instructions a Q hold may take to open the page (Focalized_inputQEditHoldMs)


class EditState(ctypes.Structure):
    """struct Focalized_Xt3QuickEditState (decomp/mods/focalized-ui/xt3_look.h)."""
    _fields_ = [(name, ctypes.c_uint32) for name in 'page slot cursor count apply_count apply_refused'.split()] + [
        ('current', ctypes.c_int32), ('held_ms', ctypes.c_uint32), ('released_ms', ctypes.c_uint32)]


@dataclass(frozen=True)
class StockChoice:
    """One choice on stock's own EDIT/SAVE QUICK MENU screen: on `tile` stock's list opened on row `held`, `step`
    (down or up) moved it to `row`, and MENU/OK changed bank byte `offset` from `before` to `after`."""
    tile: int
    held: int
    step: str
    row: int
    offset: int
    before: int
    after: int


@dataclass(frozen=True)
class QuickTiles:
    """A body's Q tiles: settings bank 0 (`bank`, `bank_bytes` long), the rows of stock's function list (`rows`;
    the rows FujiMod's mods add to that list follow them) and each tile's slot byte as a bank offset (`slots`, by
    tile)."""
    bank: int
    bank_bytes: int
    rows: int
    slots: tuple


def edit_state(camera):
    address = camera.mod_address('Focalized_xt3QuickEditState')
    return EditState.from_buffer_copy(camera.read(address, ctypes.sizeof(EditState)))


def titles(camera):
    state = camera.quick_state()
    return [bytes(state.titles[tile]).split(b'\0')[0].decode() for tile in range(len(state.titles))]


def open_list(camera, body, tile):
    """The functions of `tile`: RIGHT or LEFT moves the Q focus to it, holding Q opens the slots there and MENU/OK the
    slot's list."""
    for _ in range(len(body.slots)):
        focus = camera.quick_state().focus
        if focus == tile:
            break
        camera.press('right' if focus < tile else 'left', until=lambda: camera.quick_state().focus != focus,
                     description=f'the Q focus toward tile {tile}')
    assert camera.quick_state().focus == tile, (camera.quick_state().focus, tile)
    camera.hold_until('quick', lambda: edit_state(camera).page == SLOTS, instruction_limit=HOLD,
                      description=f'EDIT/SAVE QUICK MENU at tile {tile}')
    camera.press('menu_ok', until=lambda: edit_state(camera).page == CHOICES,
                 description=f'the functions of tile {tile}')
    return edit_state(camera)


def choose(camera, body, choice):
    """Repeat one stock choice on Focal's list. Returns what Focal did, in the shape of what stock did: the rows of
    the list, the row it opened on, the row chosen and the (offset, before, after) of every bank byte that
    differs."""
    before = camera.read(body.bank, body.bank_bytes)
    opened = open_list(camera, body, choice.tile)
    assert opened.slot == choice.tile and opened.cursor == opened.current, (opened.slot, opened.cursor,
                                                                            opened.current, choice)
    camera.press(choice.step, until=lambda: edit_state(camera).cursor != opened.cursor,
                 description=f'{choice.step} in the function list of tile {choice.tile}')
    chosen = edit_state(camera).cursor
    camera.press('menu_ok', until=lambda: edit_state(camera).page == SLOTS,
                 description=f'OK on row {chosen} of the function list')
    after = camera.read(body.bank, body.bank_bytes)
    camera.press('back', until=lambda: edit_state(camera).page == CLOSED, description='BACK to the Q tiles')
    return dict(rows=opened.count, held=opened.cursor, row=chosen,
                stored=[(offset, before[offset], after[offset]) for offset in range(body.bank_bytes)
                        if before[offset] != after[offset]])


def stock(body, choice):
    """What stock's own screen did for `choice`, in the shape `choose` returns without its row count."""
    return dict(held=choice.held, row=choice.row, stored=[(choice.offset, choice.before, choice.after)])


def check_choices(camera, guide, body, choices):
    """Each stock choice repeated on Focal's list stores what stock's own screen stored. A tile shows one title per
    function: two tiles that hold the same function are titled alike, and a tile whose function changed is titled
    otherwise."""
    shown = {}

    def title_by_function():
        tiles, codes = titles(camera), camera.read(body.bank, body.bank_bytes)
        for tile, offset in enumerate(body.slots):
            if not tiles[tile]:
                continue  # a slot whose function has no Q popup shows no tile
            known = shown.setdefault(codes[offset], tiles[tile])
            assert known == tiles[tile], (tile, codes[offset], known, tiles[tile])
        assert len(set(shown.values())) == len(shown), shown
        return tiles

    title_by_function()
    for choice in choices:
        was = titles(camera)[choice.tile]
        did = choose(camera, body, choice)
        rows = did.pop('rows')
        tiles = title_by_function() if did == stock(body, choice) else titles(camera)
        with guide.step(f'Tile {choice.tile + 1}: {was} to {tiles[choice.tile]}',
                        f'{choice.step.upper()} and OK in EDIT/SAVE QUICK MENU store what stock\'s own list stores.'):
            assert rows >= body.rows, (rows, body.rows)
            assert did == stock(body, choice), dict(focal=did, stock=stock(body, choice))
            assert tiles[choice.tile] != was, (choice, tiles)
