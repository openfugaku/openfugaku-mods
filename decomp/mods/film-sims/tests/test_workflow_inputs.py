"""C-slot recipe/photo branches select native still inputs before boot."""
from pathlib import Path
import pytest
from fujimod.walkthroughs import discover
from tools.walkthroughs.films.catalog import CARD_IDS, target_builtins
from tools.walkthroughs.target import selected
from tools.walkthroughs.fixtures import merged_profile

ROOT=Path(__file__).resolve().parents[4]


@pytest.mark.parametrize('firmware',['x70-110','xe2-411'])
@pytest.mark.parametrize('include_card_films',[False,True])
def test_every_custom_recipe_photo_branch_declares_native_sensor(firmware,include_card_films):
    # Exercise both the recipe-only profile and the complete card-film profile.
    # Built-in branches come from the independent target catalog.
    components=('recipes','card-films') if include_card_films else ('recipes',)
    with selected(firmware,components):
        builtins=target_builtins()
        guides=discover(ROOT/'decomp/mods/film-sims/walkthroughs')
    branches=[g for g in guides if g.source.stem=='custom_profile']
    expected={'c1_ready'}
    card_count=len(CARD_IDS) if include_card_films else 0
    for kind,count in (('builtin',len(builtins)),('card',card_count)):
        for index in range(1,count+1):
            expected.update((f'recall_{kind}_{index:02}',f'custom_{kind}_{index:02}'))
    assert {guide.name for guide in branches}==expected
    for guide in branches:
        chain=[];function=guide.function
        while function is not None:
            chain.append(function)
            function=getattr(function,'walkthrough_start_from',None)
        assert merged_profile(chain)=={'inputs':'ordinary-still'},guide.name
    prepared=next(g for g in guides if g.name=='films_ready')
    assert getattr(prepared.function,'walkthrough_board_profile',None)=={'inputs':'still-capture'}
