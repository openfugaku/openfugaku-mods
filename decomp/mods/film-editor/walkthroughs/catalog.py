"""Catalog waits and explicit exits, with native editor input."""
from contextlib import contextmanager
from pathlib import Path
import re
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.catalog import EDITOR_FILES
from tools.walkthroughs.films.observe import editor, wait_editor, wait_loaded

from .editor import film_home, film_list, _change_tone, _exit_choice


# lib/films/files files.c: enum { WAIT, LISTING, READING, READ_FILE, DONE,
# FAILED, ... }. The struct's int fields are read from the source, so the guide
# cannot drift from the loader's layout (an offset typed here once poked `taken`
# instead of retry_ticks, and the delayed retry ran after 3 s).
LOADER_DONE, LOADER_FAILED = 4, 5
LOADER_SOURCE = Path(__file__).resolve().parents[2] / 'lib/films/files/include/fm_film_files.h'


def loader_offset(field, source=None):
    """Byte offset of one of `struct FM_FilmFilesState`'s 4-byte fields."""
    text = LOADER_SOURCE.read_text() if source is None else source
    body = re.search(r'struct FM_FilmFilesState \{(.*?)\n\};', text, re.S)[1]
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    offset = 0
    for declaration in body.split(';'):
        names = re.sub(r'^\s*(?:unsigned\s+)?int\s+', '', declaration.strip())
        if names == declaration.strip():
            assert not declaration.strip(), f'FM_FilmFilesState field is not a 4-byte int: {declaration.strip()!r}'
            continue
        for name in (item.strip() for item in names.split(',')):
            if name == field:
                return offset
            offset += 4
    raise ValueError(f'FM_FilmFilesState has no field {field}')


LOADER_RETRY_TICKS = loader_offset('retry_ticks')


@contextmanager
def unknown_catalog(camera, guide):
    # Declare a failed listing with its retry delayed. Do not replace any
    # editor state or callback; leaving the fixture lets the real loader retry
    # and read the actual emulated card before the editor can become ready.
    loader = camera.symbols['FM_filmFiles']
    with guide.fixture('Failed film catalog listing with a delayed retry'):
        camera.board.write_memory(loader, struct.pack('<i', LOADER_FAILED), 0)
        camera.board.write_memory(loader + LOADER_RETRY_TICKS, struct.pack('<i', 1000), 0)
        # A listing that fails inside a run leaves the retry armed on the
        # loader's own work; this write is outside one, so arm it.
        from emulator.testbed.guest_calls import guest_call
        guest_call(camera.board, camera.symbols['kick'])
    try:
        yield
    finally:
        with guide.fixture('Allow the failed film catalog listing to retry'):
            camera.board.write_memory(loader + LOADER_RETRY_TICKS, struct.pack('<i', 1), 0)


def assert_closed(camera):
    layout = camera.inventory.canvas
    camera.wait_until(lambda: not camera.word(layout['live_host']),
                      'Film Editor closed', seconds=15)


@card_files(EDITOR_FILES)
@walkthrough('Wait for the film catalog when opening Film Editor')
def entry_waits(camera, guide):
    wait_loaded(camera, range(200, 215))
    camera.set_focus_mode('mf')
    item = ref(menu='film_editor_item')
    camera.select_menu_item(item)
    with unknown_catalog(camera, guide):
        # Opening the editor while the catalog is in its failed/retry state
        # holds the live host busy before any list is bound: it draws no OSD
        # frame (and, on the X100T, no live-view frame) until the loader
        # recovers. The step only asserts the busy RAM state, so capture the
        # key's effect rather than a frame that does not exist yet.
        camera.press('right', navigation=True, capture=False)
        layout = camera.inventory.canvas
        camera.wait_until(lambda: camera.word(layout['live_host'])
                          and camera.word(layout['live_busy']),
                          'Film Editor waiting for the catalog', seconds=15)
        assert editor(camera)['mode'] == 0
        assert editor(camera)['pending'] != 0
    wait_editor(camera, 1, 0)
    with guide.step('Choose a film'):
        assert camera.word(layout['live_host'])
        assert camera.word(camera.symbols['FM_filmFiles']) == LOADER_DONE  # after a real reload
    camera.press('back', navigation=True)
    assert_closed(camera)


@walkthrough('Discard edits while the film catalog is unknown', start_from=film_home)
def discard_unknown(camera, guide):
    original = camera.card_file('FUJIMOD/FILMS/200.JSN')
    _change_tone(camera, guide)
    with unknown_catalog(camera, guide):
        _exit_choice(camera, guide, 2, 'DISCARD')
        assert_closed(camera)
        with guide.step('Return to shooting'):
            assert camera.card_file('FUJIMOD/FILMS/200.JSN') == original
            assert editor(camera)['dirty'] == 0


@walkthrough('Leave the film list while the catalog is unknown', start_from=film_list)
def back_unknown(camera, guide):
    with unknown_catalog(camera, guide):
        camera.press('back', navigation=True)
        assert_closed(camera)
        with guide.step('Return to shooting'):
            assert not camera.menu_is_open()
