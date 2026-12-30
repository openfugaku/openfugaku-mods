"""Follow an edited stills film and retain explicit movie films under AUTO."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.films.choices import choose_film
from .choices import prepared
from .helpers import added_film,film_choice,SETTING,choose,listed_choice,movie,monochrome_choice,stills,ready
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.films.selection import selected_film

LEVER='control:auto_mode_selector_lever'


@walkthrough('Follow the stills film for movies',start_from=prepared)
def same_as_stills(camera,guide):
    choose_film(camera,guide,1)  # stock Velvia, native enum 3
    for index,label in ((1,'PROVIA'),(0,'SAME AS STILLS')):
        camera.open_menu_item(SETTING)
        with guide.step('Choose '+label):
            select_value(camera,index)
            assert camera.menu()['selected_item']['value']==index
        camera.press('menu')
        camera.half_press_shutter()
    def verify(camera,guide):
        movie(camera,guide,3,'Velvia from SAME AS STILLS')
        stills(camera)
        with guide.step('View Velvia in stills'):
            assert selected_film(camera)==3
    camera.verify_option('movie_film_item',0,verify)


@needs_capability(LEVER)
@walkthrough('Select an independent film before AUTO recording',start_from=prepared)
def auto_selected(camera,guide):
    choose(camera,guide,film_choice(camera,added_film(camera)[0]))
    with guide.step('Select AF-S'):
        camera.set_focus_mode('afs')
    with guide.step('Set the Auto mode selector lever to AUTO'):
        camera.set_control_position('auto_mode_selector_lever','AUTO',
            lambda:camera.word(camera.symbols['ui_input_settings']+0xc)==1 and ready(camera))
        assert camera.word('ui_input_settings')==1


@needs_capability(LEVER)
@walkthrough('Keep the independent movie film under AUTO',start_from=auto_selected)
def auto_lever(camera,guide):
    film,name=added_film(camera)
    movie(camera,guide,film,f'{name} under AUTO')
    assert camera.word(camera.symbols['ui_input_settings']+0xc)==1
    stills(camera)


@needs_capability(LEVER)
@walkthrough('Keep the movie film when returning the lever to manual',start_from=auto_lever)
def manual_lever(camera,guide):
    with guide.step('Set the Auto mode selector lever to manual'):
        camera.set_control_position('auto_mode_selector_lever','manual',
            lambda:camera.word(camera.symbols['ui_input_settings']+0xc)==0 and ready(camera))
    film,name=added_film(camera)
    movie(camera,guide,film,f'{name} with manual exposure')
    assert camera.word(camera.symbols['ui_input_settings']+0xc)==0
    stills(camera)


@needs_capability(LEVER)
@walkthrough('Select monochrome before AUTO recording',start_from=prepared)
def auto_monochrome_selected(camera,guide):
    choose(camera,guide,monochrome_choice(camera)[0])
    with guide.step('Select AF-S'):
        camera.set_focus_mode('afs')
    with guide.step('Set the Auto mode selector lever to AUTO'):
        camera.set_control_position('auto_mode_selector_lever','AUTO',
            lambda:camera.word(camera.symbols['ui_input_settings']+0xc)==1 and ready(camera))


@needs_capability(LEVER)
@walkthrough('Record the selected monochrome film under AUTO',start_from=auto_monochrome_selected)
def auto_monochrome(camera,guide):
    movie(camera,guide,monochrome_choice(camera)[1],'MONOCHROME under AUTO')
    assert camera.word(camera.symbols['ui_input_settings']+0xc)==1
    stills(camera)
