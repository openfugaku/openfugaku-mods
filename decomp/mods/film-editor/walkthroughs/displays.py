"""Film Editor over every shooting display and in the viewfinder (issue 2996)."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.films.catalog import EDITOR_FILES
from tools.walkthroughs.films.observe import choose_editor_row, wait_editor, wait_loaded
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.live_view_displays import over_each_display

from .editor import film_editor

# The EXIT screen's rows: SAVE, SAVE AS NEW, DISCARD, KEEP EDITING.
DISCARD_ROW = 2


@card_files({**EDITOR_FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
@walkthrough('Edit a film over each shooting display', role='test')
def display_levels(camera, guide):
    """X-E2S camera report: the editor drew correctly only over live view with
    shooting information."""
    wait_loaded(camera, range(200, 215))
    host = camera.inventory.canvas['live_host']

    def open_editor():
        camera.select_menu_item(film_editor)
        camera.press('right', navigation=True)
        wait_editor(camera, 1, 0)
        choose_editor_row(camera, 1, 0)
        camera.press('menu')
        wait_editor(camera, 2, 0)

    def close_editor():
        # BACK on the film asks how to leave it: DISCARD (nothing changed),
        # then BACK leaves the list.
        camera.press('back', navigation=True)
        wait_editor(camera, 7)
        choose_editor_row(camera, 7, DISCARD_ROW)
        camera.press('menu')
        wait_editor(camera, 1)
        camera.press('back', navigation=True)
        camera.wait_until(lambda: not camera.word(host), 'Film Editor closed', seconds=15)

    over_each_display(camera, guide, 'Film Editor', open_editor, close_editor)
