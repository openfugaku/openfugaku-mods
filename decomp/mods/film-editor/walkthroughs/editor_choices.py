"""Every inline source and icon choice continues through save and its result."""
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.fixtures import card_files as _film_visibility_fixture
from tools.walkthroughs.films.selection import picker, selected_film
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.per_theme import for_each_theme

from tools.walkthroughs.films.catalog import (BUILTIN_CARD_CAPACITY, EDITOR_FILES, ICON_ONLY,
                                             KNOWN_BUILTINS, catalog)
from tools.walkthroughs.films.choices import film_setting
from tools.walkthroughs.films.effects import photo_workflow
from tools.walkthroughs.films.icons import assert_picker_icon, assert_q_icon
from tools.walkthroughs.films.observe import (assert_recipe_applied, assert_saved_recipe,
                       choose_editor_row, editor, editor_sources, equal_group, memory, sources,
                       open_film_q, wait_editor)
from .editor import _exit_choice, film_editor, film_home


GROUP_LABELS = ('TONE CURVE', 'COLOR', 'SATURATION', 'BRIGHT SAT')


def _save_and_close(camera, guide, expected):
    _exit_choice(camera, guide, 0, 'SAVE')
    wait_editor(camera, 1)
    with guide.step('View the saved film'):
        assert_saved_recipe(camera, camera.card_file('FUJIMOD/FILMS/200.JSN'), expected)
        assert selected_film(camera) == 200
    camera.press('back', navigation=True)


def _source_guide(group, first):
    @still_capture_inputs
    @_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @walkthrough(f'{GROUP_LABELS[group]} source {first+1}', start_from=film_home)
    def choose_sources(camera, guide):
        entries = list(enumerate(catalog(camera).editor_sources))
        if first >= len(entries):
            # The guide rows cover the most sources a build can offer; this
            # build has fewer (the X-E2 has no built-in card film slots).
            with guide.step(f'{GROUP_LABELS[group]} has no source {first+1} in this build'):
                assert len(entries) <= first
        for target, film in entries[first:first+1]:
            with guide.step(f'Choose {GROUP_LABELS[group]}'):
                choose_editor_row(camera, 2, group)
            camera.press('right')
            wait_editor(camera, 2, group)
            for _ in range(len(catalog(camera).editor_sources) + 1):
                if editor(camera)['sources'][group] == target:
                    break
                camera.press('right')
                wait_editor(camera, 2, group)
            else:
                raise AssertionError(f'Native source selector cannot reach {film.label}')
            with guide.step(f'{GROUP_LABELS[group]}: {film.label}'):
                state = editor(camera)
                assert state['sources'][group] == target
                assert equal_group(state['recipe'], editor_sources(camera)[target], group)
                assert_recipe_applied(camera, state['recipe'])
            expected = editor(camera)['recipe']
            def verify_result(camera, guide):
                _save_and_close(camera, guide, expected)
                photo_workflow(camera, guide, value=200,
                               label=f'Desert 01 with {film.label} {GROUP_LABELS[group]}',
                               expected_recipe=expected)
            camera.verify_option(('film_tone_source', 'film_colour_source',
                                  'film_chroma_source', 'film_luma_source')[group],
                                 target, verify_result)
    choose_sources.__name__ = ('tone_sources', 'color_sources', 'chroma_sources', 'luma_sources')[group] + f'_{first+1:02}'
    return choose_sources


# The 21 film_sources, then the built-in card films (LEICA X); a build without
# one has no guide rows past its last source.
for _group in range(4):
    for _first in range(len(KNOWN_BUILTINS) + BUILTIN_CARD_CAPACITY):
        _guide = _source_guide(_group, _first)
        globals()[_guide.__name__] = _guide
del _guide


def _icons(camera):
    base = camera.symbols['film_icon_names']
    return tuple(struct.unpack('<2I', memory(camera, base + index * 12 + 4, 8))
                 for index in range(len(catalog(camera).icons)))


def _wait_picker_drawn(camera):
    """Each move along the film picker applies its film to the live image
    before the new menu draws again, so its last drawn frame can still be the
    page under the picker, quiet for several frames, while it already reports
    the picker and its cursor. Waits for the frame that shows the last key."""
    from tools.focalized_ui.host_status import host_word

    menu = getattr(camera, 'focalized_ui_menu', None)
    if menu is None or not menu.open(camera.board):
        return  # Stock draws its own picker before its navigation reports the move.

    def drawn():
        laid_out, requested, presented, last_input = (
            host_word(camera, name) for name in ('laid_out', 'requested', 'presented', 'last_input'))
        return (menu.popup_state(camera.board) == 'open'
                and laid_out == requested == presented
                and (presented - last_input) & 0xffffffff < 0x80000000
                and not camera.word(camera.symbols['FM_FocalHost_animationRunning']))
    camera.wait_until(drawn, 'the film picker to be drawn', seconds=15, track_frames=False)


def _icon_guide(first):
    @_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @walkthrough(f'Film icon {first+1} in the picker and Q', start_from=film_home)
    def icon(camera, guide):
        custom = editor(camera)['icons']
        choices = (*_icons(camera), custom)
        for target in range(first, first+1):
            icons = catalog(camera).icons
            slug = icons[target].slug if target < len(icons) else 'custom'
            label = icons[target].label if target < len(icons) else 'CARD FILM'
            with guide.step('Choose ICON'):
                choose_editor_row(camera, 2, 4)
            camera.press('right')
            for _ in range(len(icons) + 1):
                if editor(camera)['icons'] == choices[target]:
                    break
                camera.press('right')
            else:
                raise AssertionError(f'Native icon selector cannot reach {label}')
            with guide.step(f'ICON: {label}'):
                assert editor(camera)['icons'] == choices[target]
            expected = editor(camera)['recipe']
            def verify_result(camera, guide):
                _save_and_close(camera, guide, expected)
                saved = card_json(camera.card_file('FUJIMOD/FILMS/200.JSN'))
                assert saved.get('icon', 'custom') == slug.replace('_', '-')
                film_row = film_setting(camera)
                with guide.step(t'Choose {film_row.path()}'):
                    camera.select_menu_item(film_row)
                camera.open_menu_item(film_row)
                films = catalog(camera)
                card_key = films.films[len(films.builtins)].key
                camera.until('down', lambda menu: menu['selected_item']['value'] == card_key, len(films.films)+1)
                _wait_picker_drawn(camera)
                with guide.step(f'Desert 01: {label}'):
                    assert camera.menu()['selected_item']['value'] == card_key
                assert_picker_icon(camera, guide, card_key, slug)
                camera.press('menu')
                camera.return_to_shooting()
                tile = open_film_q(camera)
                with guide.step(f'Desert 01 Q icon: {label}'):
                    camera.select_q_tile(tile // 4 + 1, tile % 4 + 1)
                    assert camera.menu()['selected_item']['child_pointer'] == picker(camera,'film_q_picker')['node']
                    assert selected_film(camera) == 200
                assert_q_icon(camera, guide, card_key, slug, tile)
                camera.half_press_shutter()
                with guide.step('View Desert 01 in shooting'):
                    assert_recipe_applied(camera, expected)
            camera.verify_option('film_icon_choice', target, verify_result)
    icon.walkthrough_factory = True
    return icon


for _first in range(len(KNOWN_BUILTINS)+len(ICON_ONLY)+1):
    globals()[f'film_icons_{_first+1:02}'] = _icon_guide(_first)


# HIDE FILMS hides MONOCHROME (+Ye/R/G) and SEPIA from the film pickers by
# default. FILM EDITOR copies recipe groups and selects no film, so every
# built-in film stays a source: the default settings must offer all of them,
# the built-in card films (ACROS +Ye/R/G, LEICA X) included, even though the
# card's 200-214 files override those films in the pickers.
DEFAULT_HIDDEN = (7, 9, 8, 10, 5)


def _default_sources(groups):
    @card_files(EDITOR_FILES)
    @walkthrough('Every built-in film is a source with default HIDE FILMS: ' +
                 ', '.join(GROUP_LABELS[g] for g in groups))
    def run(camera, guide):
        from tools.walkthroughs.films.observe import loaded_ids, wait_loaded
        wait_loaded(camera, range(200, 215))
        bits = camera.symbols['FM_Films_list']
        camera.wait_until(lambda: camera.word(bits) & 0xffffff == sum(1 << i for i in DEFAULT_HIDDEN),
                          'default hidden films loaded', seconds=10)
        camera.set_focus_mode('mf')
        with guide.step(t'Choose {film_editor.path()}'):
            camera.select_menu_item(film_editor)
        camera.press('right', navigation=True)
        wait_editor(camera, 1, 0)
        assert loaded_ids(camera) == tuple(range(200, 215))
        choose_editor_row(camera, 1, 0)
        camera.press('menu')
        wait_editor(camera, 2, 0)
        films = catalog(camera).editor_sources
        assert len(films) == len(KNOWN_BUILTINS) + len(catalog(camera).builtin_cards), len(films)
        for group in groups:
            with guide.step(f'Choose {GROUP_LABELS[group]}'):
                choose_editor_row(camera, 2, group)
            start = editor(camera)['sources'][group]
            seen = []
            for _ in range(len(films)):
                camera.press('right')
                wait_editor(camera, 2, group)
                seen.append(editor(camera)['sources'][group])
                if group == 0 and films[seen[-1]].value in (*DEFAULT_HIDDEN, 18, 20, 213):
                    with guide.step(f'{GROUP_LABELS[group]}: {films[seen[-1]].label}'):
                        assert equal_group(editor(camera)['recipe'], editor_sources(camera)[seen[-1]], group)
            with guide.step(f'{GROUP_LABELS[group]}: all {len(films)} built-in films'):
                # One full turn visits each source once, in order, back to the start.
                first = 0 if start < 0 else (start + 1) % len(films)
                assert seen == [(first + i) % len(films) for i in range(len(films))], (group, seen)
                assert sorted(seen) == list(range(len(films)))
    run.walkthrough_factory = True
    run.__name__ = 'default_sources' if groups[0] == 0 else f'default_sources_{groups[0]+1}'
    return run


# One group per guide keeps 22 sources within the per-guide CPU budget.
default_sources = _default_sources((0,))
default_sources_2 = _default_sources((1,))
default_sources_3 = _default_sources((2,))
default_sources_4 = _default_sources((3,))


for_each_theme(default_sources)
