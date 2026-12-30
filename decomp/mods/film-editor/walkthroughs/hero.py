from tools.walkthroughs.fixtures import card_files, card_files as _film_visibility_fixture
from fujimod.walkthroughs import ref,walkthrough
from . import _xpp
from .editor import _exit_choice, film_home
from tools.walkthroughs.films import xpp
from tools.walkthroughs.films.catalog import catalog
from tools.walkthroughs.films.observe import (assert_recipe_applied, assert_saved_recipe,
    choose_editor_row, editor, editor_sources, equal_group, wait_editor)
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.target import built_symbols_or_none

FILM_EDITOR=ref(menu='film_editor_item')
SATURATION=2

@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Editing a film', start_from=film_home, role='hero',
             feature='film_editor', hero=FILM_EDITOR)
def film_editor(camera, guide):
    """Preview and apply every saturation source, then save the last one.

    Saving each source and reopening the film costs a full editor round trip
    per option, which pushed this guide past its CPU budget. The SAVE and
    reopen workflows have their own guides; every source still commits through
    native input, changes only SATURATION, and is asserted on the result.
    """
    builtins = catalog(camera).editor_sources
    for target, source in enumerate(builtins):
        choose_editor_row(camera, 2, SATURATION)
        camera.press('right')
        wait_editor(camera, 2, SATURATION)
        for _ in range(len(builtins) + 1):
            if editor(camera)['sources'][SATURATION] == target:
                break
            camera.press('right')
            wait_editor(camera, 2, SATURATION)
        else:
            raise AssertionError(f'Native saturation source cannot reach {source.label}')
        def verify(camera, guide, target=target, source=source):
            with guide.step(f'SATURATION from {source.label}', hold=1.2,
                            still=target == 1):
                state = editor(camera)
                assert state['sources'][SATURATION] == target
                assert equal_group(state['recipe'], editor_sources(camera)[target], SATURATION)
                assert_recipe_applied(camera, state['recipe'])
            return state['recipe']

        camera.verify_option('film_chroma_source', target, verify)
    expected = editor(camera)['recipe']
    _exit_choice(camera, guide, 0, 'SAVE')
    wait_editor(camera, 1)
    with guide.step('Saved SATURATION from ' + builtins[-1].label):
        assert_saved_recipe(camera, camera.card_file('FUJIMOD/FILMS/200.JSN'), expected)
        assert selected_film(camera) == 200
        assert_recipe_applied(camera, expected)
    choose_editor_row(camera, 1, 0)
    camera.press('menu')
    wait_editor(camera, 2, 0)
    with guide.step('Reopen the saved Desert 01'):
        assert editor(camera)['dirty'] == 0
        assert equal_group(editor(camera)['recipe'], expected, SATURATION)
        assert_recipe_applied(camera, expected)


# The X-T20 has an editor of its own, without film_home's canvas screens.
if xpp.built_choices(built_symbols_or_none()):
    @card_files({**_xpp.FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
    @walkthrough('Editing a film', role='hero', feature='film_editor', hero=FILM_EDITOR)
    def film_editor(camera, guide):
        """Preview every saturation source, then save one of them and open the film again."""
        _, chroma = _xpp.copy_every_source(camera, guide, _xpp.prepare(camera, guide))
        _xpp.save(camera, guide, chroma)
