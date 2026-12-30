"""Keep the global movie choice while recalling the seven native profiles."""
import json
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.stock_settings import shooting_row,value as stock_value
from tools.walkthroughs.fixtures import card_files,movie_recording_inputs
from decomp.mods.recipes.walkthroughs._fixtures import FILMS,WRITABLE_CARD,document,filename
from decomp.mods.recipes.walkthroughs._helpers import (assigned_file,current_file,
    shooting_film,status,wait_card)
from .choices import prepared
from .helpers import added_film,film_choice,FILES,choose,listed_choice,movie,stills
from .persistence import _saved


def _card():
    """The seven recipes, with every film shown (FILES)."""
    settings='FUJIMOD/SETTINGS.JSN'
    merged={**json.loads(FILES[settings]),**json.loads(WRITABLE_CARD[settings])}
    return {**FILES,**WRITABLE_CARD,settings:json.dumps(merged).encode('ascii')}


@card_files(_card())
@movie_recording_inputs
@walkthrough('Select a global movie film before custom-profile recall')
def selected(camera,guide):
    prepared(camera,guide)
    if 'recipes_recall' in camera.symbols:
        wait_card(camera,count=7)
    film,name=added_film(camera)
    choose(camera,guide,film_choice(camera,film))
    camera.wait_until(lambda:_saved(camera).get('movie',{}).get('film_simulation')==name,
                      'the global movie film to save',seconds=15)


def _profile(slot,parent):
    @walkthrough(f'Keep the movie film after recalling C{slot}',start_from=parent)
    def recalled(camera,guide):
        if 'recipes_recall' in camera.symbols:
            # The previous slot's guide ends as its movie is saved; Q opens from the still view.
            camera.return_to_shooting()
            camera.press('q')
            camera.select_q_tile(1,1)
            with guide.step(f'Choose C{slot}'):
                for _ in range(8):
                    if camera.q_preview('recipes_recall')==slot-1:break
                    camera.dial(1)
                assert camera.q_preview('recipes_recall')==slot-1
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.wait_until(lambda:status(camera)['current']==slot-1,
                              f'C{slot} is CURRENT',seconds=30)
            wait_card(camera,count=7)
            assert current_file(camera)==filename(slot-1)
            assert assigned_file(camera,slot)==filename(slot-1)
            assert shooting_film(camera)==FILMS[slot-1][1]
            expected=document(slot-1)
            assert stock_value(camera,'iso')=={200:10,400:13,800:16}[expected['shooting']['iso']]
        else:
            camera.open_menu_item(shooting_row(camera,'UI_SETP_CUSTOM_SET_CALL'))
            rows=camera.menu()['raw_items']
            assert len(rows)==7, 'The stock custom-profile picker must expose C1 through C7'
            value=rows[slot-1]['value']
            with guide.step(f'Choose C{slot}'):
                select_value(camera,value)
                assert camera.menu()['selected_item']['value']==value
            camera.press('menu')
            camera.half_press_shutter()
        still_value=stock_value(camera,'fsim')
        film,name=added_film(camera)
        assert _saved(camera)['movie']['film_simulation']==name
        movie(camera,guide,film,f'{name} after C{slot}')
        stills(camera)
        assert stock_value(camera,'fsim')==still_value
        assert _saved(camera)['movie']['film_simulation']==name
    recalled.walkthrough_factory=True
    return recalled


_parent=selected
for _slot in range(1,8):
    _parent=globals()[f'c{_slot}']=_profile(_slot,_parent)
del _parent
