"""All editor workflows that save a photograph declare the native sensor input."""
from pathlib import Path
from fujimod.walkthroughs import discover
from tools.walkthroughs.films.catalog import BUILTIN_CARD_CAPACITY, KNOWN_BUILTINS
from tools.walkthroughs.target import selected

ROOT=Path(__file__).resolve().parents[4]


def test_every_editor_photo_workflow_declares_native_still_inputs():
    with selected('xe2-411', components=('film-editor', 'film-sims', 'card-films')):
        guides=discover(ROOT/'decomp/mods/film-editor/walkthroughs')
    source_prefixes = ('tone_sources_', 'color_sources_', 'chroma_sources_', 'luma_sources_')
    captures = [guide for guide in guides
                if guide.name in ('save_film', 'save_as_new', 'new_film')
                or (guide.source.stem == 'editor_choices' and guide.name.startswith(source_prefixes))]
    assert len(captures) == 3 + len(source_prefixes) * (len(KNOWN_BUILTINS) + BUILTIN_CARD_CAPACITY)
    for guide in guides:
        if guide.name.endswith('_ready'):
            assert getattr(guide.function,'walkthrough_board_profile',None) is None,guide.name
    for guide in captures:
        assert guide.function.walkthrough_board_profile=={'inputs':'still-capture'},guide.name
    for name in ('film_list','film_home','discard_changes','keep_editing'):
        guide=next(g for g in guides if g.name==name)
        assert getattr(guide.function,'walkthrough_board_profile',None) is None,name
