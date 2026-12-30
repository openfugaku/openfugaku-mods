"""Native handoffs reset GL flips; only the latest published model proves return."""
from types import SimpleNamespace

from . import hero, submenu_types


def test_picker_key_waits_for_fresh_publication_after_flip_reset(monkeypatch):
    # Ownership can close and reopen between observer reads. Revisions still
    # distinguish the retained pre-handoff picture from the newly drawn menu.
    states = [
        dict(owns=True, frames=36, requested=77, rendered=77, presented=77),
        dict(owns=False, frames=0, requested=82, rendered=77, presented=77),
        dict(owns=True, frames=1, requested=83, rendered=77, presented=77),
        dict(owns=True, frames=2, requested=83, rendered=83, presented=83),
    ]
    active = {'index': 0}
    accepted = []
    presses = []
    page = SimpleNamespace(popup_open=False)
    display = SimpleNamespace(
        owns_display=lambda board: states[active['index']]['owns'],
        session_generation=lambda board: 1,  # no observed ownership gap
        presented_after=lambda board, before: states[active['index']]['frames'] > before,
    )

    def wait_until(predicate, description, **kwargs):
        for index in range(1, len(states)):
            active['index'] = index
            if predicate():
                accepted.append(index)
                return
        raise AssertionError(description)

    def counters(camera):
        state = states[active['index']]
        return dict(requested=state['requested'], laid_out=state['rendered'],
                    last_input=state['requested'],
                    presented=state['presented'])

    camera = SimpleNamespace(
        board=object(), focalized_ui_display=display,
        focalized_ui_menu=SimpleNamespace(open=lambda board: states[active['index']]['owns']),
        symbols={'FM_FocalHost_animationRunning': 0x1000}, word=lambda address: 0,
        press=lambda key, **kwargs: presses.append((key, kwargs)), wait_until=wait_until,
    )
    monkeypatch.setattr(hero, '_session_counter_snapshot', counters)
    monkeypatch.setattr(hero, '_app_snapshot', lambda camera: page)
    monkeypatch.setattr(hero, '_page_title', lambda page: 'SHOOTING MENU')
    result = submenu_types._press_picker_key(
        camera, 'left', 'menu after setting white balance', lambda page: not page.popup_open)
    assert result is page and accepted == [3]
    assert presses == [('left', dict(navigation=True, capture=False))]
