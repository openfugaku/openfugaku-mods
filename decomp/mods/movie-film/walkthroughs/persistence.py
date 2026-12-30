"""Native selection, canceled previews and a retained-card cold boot."""
from tools.walkthroughs.card_json import card_json
import json
from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy,CardFiles
from tools.walkthroughs.navigation import menu_key,select_value
from tools.walkthroughs.fixtures import card_files,movie_recording_inputs,replacement_card
from tools.walkthroughs.films.observe import wait_loaded
from .choices import prepared
from .helpers import FILES,SETTING,choose,film_choice,monochrome_choice,movie,stills
from tools.walkthroughs.films.selection import selected_film


def _saved(camera):
    media=CardFiles.for_board(camera.board)
    tree=media.tree()
    return card_json(media.read('FUJIMOD/SETTINGS.JSN',revision=tree['revision']))


def _saved_when_idle(camera):
    """The saved settings, or {} while the camera writes the card (a later save can start after the first)."""
    try:
        return _saved(camera)
    except CardBusy:
        return {}


@walkthrough('Save a card film as the movie choice',start_from=prepared)
def card_selected(camera,guide):
    choice=film_choice(camera,200)  # the first loaded card film
    assert choice is not None,'card film 200 is not in the movie picker'
    choose(camera,guide,choice)
    media=CardFiles.for_board(camera.board)
    camera.wait_until(lambda:not media.state()['busy'],'saved movie preference')
    camera.wait_until(lambda:_saved_when_idle(camera).get('movie',{}).get('film_simulation')=='200.JSN',
                      'movie film filename persisted',seconds=15)


@walkthrough('Save the movie film and cancel a change',start_from=card_selected)
def cancel(camera,guide):
    camera.select_menu_item(SETTING)
    camera.open_menu_item(SETTING)
    choice,_,label=monochrome_choice(camera)
    with guide.step(f'Preview {label}'):
        select_value(camera,choice)
    with guide.step('Press DISP/BACK to cancel'):
        camera.press('back')
    movie(camera,guide,200,'Desert 01')
    assert _saved(camera)['movie']['film_simulation']=='200.JSN'
    stills(camera)


@walkthrough('Restore the movie film after power off',start_from=cancel)
def cold_boot(camera,guide):
    still_value=selected_film(camera)
    with guide.fixture('Native POWER shutdown and cold boot with retained SD and NAND'):
        camera.power_cycle()
    wait_loaded(camera,range(200,216))
    with guide.step('View the restored movie choice'):
        camera.select_menu_item(SETTING)
        assert _saved(camera)['movie']['film_simulation']=='200.JSN'
    movie(camera,guide,200,'Desert 01')
    stills(camera)
    with guide.step('View the retained stills choice'):
        assert selected_film(camera)==still_value


@card_files({'FUJIMOD/SETTINGS.JSN':b'{"movie":{"film_simulation":"200.JSN"}}'})
@movie_recording_inputs
@walkthrough('Load an unavailable movie film reference')
def unavailable_ready(camera,guide):
    from io import BytesIO
    import numpy as np
    from PIL import Image
    camera.set_focus_mode('mf')
    wait_loaded(camera,[])
    camera.return_to_shooting()
    with guide.step('View the retained film filename'):
        camera.select_menu_item(SETTING)
        assert _saved(camera)['movie']['film_simulation']=='200.JSN'
        rows=camera.menu()['raw_items']
        statuses=camera.menu()['item_statuses']
        key=menu_key(camera,SETTING)
        index=next(index for index,row in enumerate(rows) if row['value']==key)
        assert statuses[index]==0
        camera.press('up',navigation=True)
        assert camera.menu()['selected_item']['value']!=key
        rgb=np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'),dtype=int)
        value=rgb[100+48*index:140+48*index,480:665]
        assert int((value.max(axis=2)>40).sum())>100,'Unavailable film filename is blank'
        assert int(np.ptp(value,axis=2).max())<4,'Unavailable film filename is not gray'


@walkthrough('Retain an unavailable movie film reference',start_from=unavailable_ready)
def unavailable(camera,guide):
    movie(camera,guide,0,'PROVIA while the card film is unavailable')
    stills(camera)
    assert _saved(camera)['movie']['film_simulation']=='200.JSN'


def _replace_card(camera,guide,films):
    files={**films,'FUJIMOD/SETTINGS.JSN':json.dumps(_saved(camera)).encode('ascii')}
    with guide.fixture('Native POWER shutdown, replace external SD contents, then cold boot'):
        camera.power_cycle(card_medium=replacement_card(camera,files),card_present=True)


@walkthrough('Reload the catalog without the saved card film',start_from=cancel)
def card_removed_ready(camera,guide):
    _replace_card(camera,guide,{})
    wait_loaded(camera,[])
    with guide.step('View the retained film filename'):
        camera.select_menu_item(SETTING)
        assert _saved(camera)['movie']['film_simulation']=='200.JSN'


@walkthrough('Record after removing the saved card film',start_from=card_removed_ready)
def card_removed(camera,guide):
    movie(camera,guide,0,'PROVIA after removing Desert 01')
    stills(camera)
    assert _saved(camera)['movie']['film_simulation']=='200.JSN'


@walkthrough('Reload the catalog with the saved card film restored',start_from=card_removed)
def card_restored_ready(camera,guide):
    _replace_card(camera,guide,FILES)
    wait_loaded(camera,range(200,216))
    with guide.step('View the restored movie film'):
        camera.select_menu_item(SETTING)
        assert _saved(camera)['movie']['film_simulation']=='200.JSN'


@walkthrough('Record the restored card film',start_from=card_restored_ready)
def card_restored(camera,guide):
    movie(camera,guide,200,'Desert 01 after restoring its file')
    stills(camera)
    assert _saved(camera)['movie']['film_simulation']=='200.JSN'
