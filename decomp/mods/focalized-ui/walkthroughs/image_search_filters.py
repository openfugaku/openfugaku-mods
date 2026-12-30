"""Exercise the camera's ordinary metadata filters without a stock cursor."""

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('MenuImageSearchFilter')
@walkthrough('Search by face, favorites and body-specific metadata with the stock cursor closed',
             role='test', feature='focalized_ui')
def filters(camera, guide):
    _capture_raw(camera, guide)
    photos = set(saved_photos(camera.board, strict=True))
    target = camera.catalog.entry['id']
    playback, results, filter_offset = {
        'x70-110': (240, 329, 0xf8b4),
        'xe2-411': (238, 327, 0xe734),
    }[target]
    predicate_word = camera.symbols['frame_policy'] + filter_offset
    cases = [
        ('BY FACE', ('ALL IMAGE', 'CLOSEUP', 'COUPLE', 'GROUP'), 3, 2, True),
    ]
    if target == 'x70-110':
        cases.append(('BY SCENE', ('LANDSCAPE', 'NIGHT', 'PORTRAIT', 'MACRO'), 6, 3, True))
    else:
        cases.append(('BY UPLOAD MARK', ('YouTube', 'Facebook', 'MyFinePix.com'), 0x27, 6, True))

    rating_options = tuple('\uf112' * count for count in range(5, 0, -1)) + ('NO',)
    cases.append(('BY \uf112FAVORITES', rating_options, 0x25, 5, False))

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels) <= set(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=15, track_frames=False)

    def wait_scene(scenes, description):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          description, seconds=20, track_frames=False)

    def categories():
        return _wait_focalized_ui_page(camera, 'Image Search choices',
                                      lambda page: page.depth == 2 and page.item_count > 0)

    def wait_picker(options):
        _wait_focalized_ui_page(camera, 'FocalUI filter picker',
                               lambda page: page.depth == 3)
        wait_text(*options, 'SEARCH')

    calls = []
    class Filters(CallTrace):
        def _hit(self, cpu, routine):
            calls.append((self.routines[routine], cpu.reg_read(registers.R0)))

    with _require_stock_cursor_inactive(camera), Filters(camera, {
        'predicate': camera.symbols['ui_frame_set_field_f8b4'],
        'group': camera.symbols['ui_frame_set_field_f8b8'],
    }):
        _press_camera_contact(camera, 'menu')
        root = _wait_focalized_ui_page(camera, 'FocalUI Playback',
                                      lambda page: page.depth == 1 and page.item_count > 0, settle=True)
        _select_row(camera, root, 'IMAGE SEARCH')
        for category, options, predicate, group, empty in cases:
            with guide.step(category.replace('\uf112', '')):
                _select_row(camera, categories(), category)
                wait_picker(options)
                calls.clear()
                _press_camera_contact(camera, 'ok')
                try:
                    camera.wait_until(lambda:
                        (camera.word(predicate_word), camera.word(predicate_word + 4)) == (predicate, group),
                        'firmware filter request', seconds=8, track_frames=False)
                except (TimeoutError, RuntimeError) as error:
                    raise AssertionError((category, calls, camera.render_probe()['current_page'],
                                          drawn_texts(camera.board, camera.symbols))) from error
                assert calls == [('predicate', predicate), ('group', group)], calls
                if empty:
                    wait_text('NO MATCHING IMAGES', 'BACK')
                else:
                    try:
                        wait_scene((results,), 'unrated photo in filtered Playback')
                        wait_text('NO', 'BACK')
                    except (TimeoutError, RuntimeError) as error:
                        raise AssertionError((category, calls, camera.render_probe()['current_page'],
                                              drawn_texts(camera.board, camera.symbols))) from error
                _press_camera_contact(camera, 'back')
                wait_picker(options)
                wait_scene((playback, playback + 4), 'ordinary Playback behind the picker')
                _press_camera_contact(camera, 'back')
                categories()
        assert set(saved_photos(camera.board, strict=True)) == photos
