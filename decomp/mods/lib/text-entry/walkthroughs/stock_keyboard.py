"""Native keyboard cancellation and reopening through a real feature owner."""

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.framing.rows import ADD_RATIO, RATIO_EDITOR
from tools.walkthroughs.settings_save import wait_saved
from tools.walkthroughs.target import firmware_id
from tools.walkthroughs.text_entry import accept, keyboard, shown_texts, type_text
from tools.walkthroughs import saved_settings

SETTINGS = 'FUJIMOD/SETTINGS.JSN'


def _custom(camera):
    document = saved_settings.saved(camera)
    assert isinstance(document, dict), document
    return document.get('screen', {}).get('custom_aspect_ratios', [])


if firmware_id() == 'xe2-411':
    @needs_built('aspect-ratio')
    @card_files({SETTINGS: b'{}'})
    @walkthrough('Cancel and reopen the native ratio keyboard', role='test', feature='aspect_ratio')
    def cancel_reopen(camera, guide):
        camera.select_menu_item(RATIO_EDITOR)
        camera.open_menu_item(RATIO_EDITOR)
        camera.select_menu_item(ADD_RATIO)
        owner = camera.menu()['pointer']
        original = _custom(camera)
        with guide.step('Enter a ratio and cancel with DISP/BACK'):
            camera.press('menu')
            state = keyboard(camera)
            assert state.get('native') and state['text'] == ''
            assert 'ADD RATIO' in shown_texts(camera, title=True)
            type_text(camera, '3:4')
            assert keyboard(camera)['text'] == '3:4'
            camera.press('back')
            assert not keyboard(camera)['opened']
            camera.wait_until(lambda: camera.menu()['pointer'] == owner,
                              'the ratio editor after cancelling text entry', seconds=3)
            assert _custom(camera) == original, 'Cancelled text was saved'
        with guide.step('Reopen ADD RATIO with an empty field'):
            camera.press('menu')
            state = keyboard(camera)
            assert state.get('native') and state['text'] == '' and state['cursor'] == 0
            assert 'ADD RATIO' in shown_texts(camera, title=True)
        with guide.step('Accept a fresh ratio after cancellation'):
            type_text(camera, '2:1')
            assert keyboard(camera)['text'] == '2:1'
            accept(camera)
            assert not keyboard(camera)['opened']
            wait_saved(camera, 'shape_settings', lambda: _custom(camera) == [dict(width=2, height=1)],
                       'only the accepted ratio persisted')
            camera.wait_until(lambda: camera.menu()['pointer'] == owner,
                              'the ratio editor after accepting text entry', seconds=3)
