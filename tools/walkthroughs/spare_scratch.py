"""Camera RAM a guide lends itself for a guest call's results.

An image with an unplanned borrower links `x70_spare_memory_reserve`, and the
scratch is a lease of it. An image whose borrows are all planned links no such function: there the bytes
the plan leaves have no owner, so the guide uses them and puts them back.
"""
from pathlib import Path

RESERVE, RELEASE = 'x70_spare_memory_reserve', 'x70_spare_memory_release'
LINE = 64


def _call(camera, name, *arguments):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols[name], *arguments) & 0xffffffff


def _up(address):
    return (address + LINE - 1) & ~(LINE - 1)


def reserve(camera, size, *, call=_call):
    """The scratch's address (uncached where the body has the alias), or 0 without room."""
    if RESERVE in camera.symbols:
        return call(camera, RESERVE, size, 4)
    from tools import memory_guard
    board = camera.board
    layout = memory_guard.Image.load(Path(camera.inventory.build), camera.catalog.firmware_id)
    start, end = layout.unowned(lambda address, count: board.read_memory(address, count, 0))
    if not hasattr(camera, '_spare_scratch'):
        camera._spare_scratch = {}
    held = camera._spare_scratch
    address = max([_up(start), *(_up(at + len(kept)) for at, kept in held.items())])
    # lib/memory-guard's canary is the first word of each line, checked at every mode change: a scratch that fits
    # after it can be held across one.
    if size <= LINE - 4:
        address += 4
    if address + size > end:
        return 0
    held[address] = bytes(board.read_memory(address, size, 0))
    return address | memory_guard.ALIAS


def release(camera, address, *, call=_call):
    from tools import memory_guard
    kept = getattr(camera, '_spare_scratch', {}).pop(address & ~memory_guard.ALIAS, None)
    if kept is not None:
        camera.board.write_memory(address & ~memory_guard.ALIAS, kept)
    elif address and RELEASE in camera.symbols:
        call(camera, RELEASE, address)
