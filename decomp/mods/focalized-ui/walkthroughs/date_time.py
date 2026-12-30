"""DATE/TIME and TIME DIFFERENCE open from their rows, edit and keep their values."""
from fujimod.walkthroughs import ref, walkthrough

from .hero import TIME_DIFFERENCE_EDITOR

DATE_TIME = ref(menu=0x4d)


def _field(camera):
    menu = camera.menu()
    return menu['screen_kind'], menu['selected_item']['current_value']


@walkthrough('DATE/TIME opens with OK, sets the date and BACK cancels', role='test')
def date_time(camera, guide):
    camera.open_menu_item(DATE_TIME)
    _, year = _field(camera)
    camera.press('back', navigation=True)
    camera.press('ok', navigation=True)
    with guide.step('OK on DATE/TIME opens its editor'):
        assert _field(camera) == ('editor', year)
    camera.press('up', navigation=True)
    camera.press('ok', navigation=True)
    camera.press('ok', navigation=True)
    with guide.step('OK sets the new year'):
        assert _field(camera) == ('editor', year + 1)
    camera.press('down', navigation=True)
    camera.press('back', navigation=True)
    camera.press('ok', navigation=True)
    with guide.step('BACK keeps the set year'):
        assert _field(camera) == ('editor', year + 1)
    camera.press('down', navigation=True)
    camera.press('ok', navigation=True)
    # After a date change, stock too leaves a UI readiness pending that
    # return_to_shooting waits on in the emulator; leave with BACK.
    camera.press('back', navigation=True)
    with guide.step('BACK closes the menu'):
        assert not camera.menu_is_open()


@walkthrough('TIME DIFFERENCE LOCAL sets its offset', role='test')
def time_difference(camera, guide):
    camera.open_menu_item(TIME_DIFFERENCE_EDITOR)
    _, sign = _field(camera)
    camera.press('up', navigation=True)
    camera.press('ok', navigation=True)
    camera.press('ok', navigation=True)
    with guide.step('OK sets the LOCAL sign'):
        assert _field(camera) == ('editor', 1 - sign)
    camera.press('up', navigation=True)
    camera.press('ok', navigation=True)
    camera.return_to_shooting()
