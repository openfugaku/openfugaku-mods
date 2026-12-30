"""Select, accept and illustrate every compiled movie-film choice."""
from contextlib import nullcontext
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files,movie_recording_inputs
from tools.walkthroughs.films.catalog import CARD_IDS,catalog,target_builtins
from tools.walkthroughs.films import xpp
from tools.walkthroughs.films.choices import picker_order
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.target import built_symbols_or_none
from .helpers import FILES,choose,movie,stills
from .trace import film_publications
from tools.walkthroughs.films.selection import selected_film

# The target's built-in films and the 16 card films FILES declares.
FILM_COUNT = len(target_builtins()) + len(CARD_IDS)
# lib/film-groups FM_FILM_HIDDEN_DEFAULTS: HIDE FILMS starts with MONOCHROME,
# its filters and SEPIA hidden, so the picker lists the rest.
HIDDEN_DEFAULTS = {5, 7, 8, 9, 10}
SHOWN_COUNT = FILM_COUNT - sum(film.value in HIDDEN_DEFAULTS for film in target_builtins())


@card_files(FILES)
@movie_recording_inputs
@walkthrough('Load movie film choices')
def prepared(camera,guide):
    camera.set_focus_mode('mf')
    wait_loaded(camera,range(200,216))
    camera.return_to_shooting()
    with guide.step('Movie films loaded'):
        assert len(catalog(camera).films)==FILM_COUNT


def _choice(index):
    @walkthrough(f'Choose movie film {index}',start_from=prepared)
    def selected(camera,guide):
        # The trace names X70 1.10 stock routines by address.
        traced=index==2 and camera.catalog.firmware_id=='x70-110'
        with film_publications(camera,guide) if traced else nullcontext():
            _selected(camera,guide,index)
    selected.walkthrough_factory=True
    return selected


def _selected(camera,guide,index):
    # The movie picker lists the stills picker's shown films in its order
    # (color films first, hidden films left out), not catalog enum order.
    films=picker_order(camera)
    expected=selected_film(camera) if index==0 else films[index-1].value
    label='SAME AS STILLS' if index==0 else films[index-1].label
    still_value=selected_film(camera)
    # A default needs a real commit too: first choose another value.
    if index==0:
        choose(camera,guide,1)
    choose(camera,guide,index)
    assert selected_film(camera)==still_value
    def verify(camera,guide):
        movie(camera,guide,expected,label)
        guide.report['before_stills'] = dict(mode=camera.word('ui_input_settings'),film=selected_film(camera))
        stills(camera)
        guide.report['after_stills'] = dict(mode=camera.word('ui_input_settings'),film=selected_film(camera))
        with guide.step('Return to stills'):
            assert selected_film(camera)==still_value,(still_value,guide.report['before_stills'],guide.report['after_stills'])
    camera.verify_option('movie_film_item',index,verify)


if xpp.built_choices(built_symbols_or_none()):
    from . import _xpp
    for _index in range(len(_xpp.SLUGS) + 1):
        _guide=_xpp.choice(_index)
        _guide.walkthrough_module=__name__
        globals()[f'film_{_index:02}']=_guide
    del _guide
else:
    for _index in range(SHOWN_COUNT + 1):
        globals()[f'film_{_index:02}']=_choice(_index)
