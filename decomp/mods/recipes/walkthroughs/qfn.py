"""Q/Fn: C1-C7 and NONE in both compact surfaces."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from emulator.viewer.native_menu import TICKS_PER_SECOND
from tools.walkthroughs.live_view import live_look
from tools.walkthroughs.text_entry import drawn_texts

from ._fixtures import WRITABLE_CARD, filename
from ._helpers import assign_fn, choose_row, current_file, open_q, shooting_film, status, wait_card


RECALL = 'recipes_recall'


@card_files(WRITABLE_CARD)
@walkthrough('Q tile: C1-C7 and NONE')
def q_values(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    with guide.step('The Q tile lists C1-C7 and NONE'):
        assert camera.inventory.items[camera.symbols[RECALL]]['choice_capacity'] == 8
    for index in (0, 1, 2, 3, 4, 5, 6, 7):
        # Each choice closes Q; it opens again for the next.
        before = shooting_film(camera)
        open_q(camera, guide)
        with guide.step('Choose NONE' if index == 7 else f'Preview C{index + 1}'):
            for _ in range(8):
                if camera.q_preview(RECALL) == index:
                    break
                camera.dial(1)
            assert camera.q_preview(RECALL) == index
            if index == 7:
                assert shooting_film(camera) == before
            else:
                assert shooting_film(camera) == ((0, 3, 1, 13, 12, 11, 7)[index])
        camera.half_press_shutter()
        camera.return_to_shooting()
        if index < 7:
            wait_card(camera)
            with guide.step(f'C{index + 1} is CURRENT'):
                assert status(camera)['current'] == index
                assert current_file(camera) == filename(index)


@card_files(WRITABLE_CARD)
@walkthrough('Fn: C1-C7 and NONE')
def fn_values(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    assign_fn(camera, guide)
    for index in (0, 7):
        # Each choice closes Fn's list; Fn opens it again for the next.
        camera.press('fn')
        with guide.step('Fn lists C1-C7 and NONE'):
            assert camera.menu()['pointer'] == camera.function_picker(RECALL)
            assert camera.inventory.items[camera.symbols[RECALL]]['choice_capacity'] == 8
        with guide.step('Choose NONE' if index == 7 else 'Preview C1'):
            if index == 7:
                camera.until('down', lambda menu: camera.word(camera.symbols['recipes_recall_preview']) == 7, 10)
            else:
                camera.until('up', lambda menu: camera.word(camera.symbols['recipes_recall_preview']) == 0, 10)
            assert camera.word(camera.symbols['recipes_recall_preview']) == index
        camera.press('menu')
        wait_card(camera)
        with guide.step('NONE keeps the entry settings' if index == 7 else 'C1 is CURRENT'):
            if index == 7:
                assert status(camera)['current'] == -1
            else:
                assert status(camera)['current'] == 0


def next_live_look(camera, description, predicate):
    """The live view's look once it satisfies predicate."""
    shown = None

    def ready():
        nonlocal shown
        shown = live_look(camera)
        return predicate(shown)
    camera.wait_until(ready, description, seconds=3)
    return shown


def steady_live_look(camera):
    """The live view's look once it has held for a second: after power on the
    metered exposure still settles while the recipes are already loaded."""
    shown = live_look(camera)
    for _ in range(10):
        held = camera.board.virtual_ticks + TICKS_PER_SECOND
        camera.wait_until(lambda: live_look(camera) != shown or camera.board.virtual_ticks >= held,
                          'a change of the live view, or a second without one', until_tick=held)
        now = live_look(camera)
        if now == shown:
            return shown
        shown = now
    raise AssertionError('the live view did not settle')


def dial_to(camera, index):
    for _ in range(8):
        if camera.q_preview(RECALL) == index:
            return
        camera.dial(1)
    assert camera.q_preview(RECALL) == index


@card_files(WRITABLE_CARD)
@walkthrough('Q tile: the live view shows each custom setting')
def q_live_view(camera, guide):
    camera.set_focus_mode('mf')
    wait_card(camera, count=7)
    entry = steady_live_look(camera)
    open_q(camera, guide)
    with guide.step('Preview C2: the live view shows it'):
        dial_to(camera, 1)
        c2 = next_live_look(camera, 'C2 in the live view', lambda look: look != entry)
    with guide.step('Preview C3: the live view shows it'):
        dial_to(camera, 2)
        c3 = next_live_look(camera, 'C3 in the live view', lambda look: look not in (entry, c2))
    with guide.step('BACK: the live view returns to the entry settings'):
        camera.press('back')
        camera.return_to_shooting()
        next_live_look(camera, 'the entry settings in the live view', lambda look: look == entry)
    open_q(camera, guide)
    with guide.step('Preview C3 again'):
        dial_to(camera, 2)
        next_live_look(camera, 'C3 in the live view', lambda look: look == c3)
    with guide.step('OK: the live view keeps C3'):
        camera.press('menu')
        camera.return_to_shooting()
        wait_card(camera)
        assert status(camera)['current'] == 2
        next_live_look(camera, 'C3 after OK', lambda look: look == c3)
