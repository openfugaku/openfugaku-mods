"""Native stock captions and movie-menu presentation regressions."""
from io import BytesIO
import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref,walkthrough
from tools.walkthroughs.films.catalog import target_builtins
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.observe import assert_recipe_applied
from tools.walkthroughs.films.choices import expected_recipe
from .choices import prepared
from .helpers import NEUTRAL,film_choice,SETTING,choose,listed_choice,monochrome_choice
from .recording import _toggle_f_log
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.stock_settings import shooting_row


@walkthrough('View the stock monochrome menu value',start_from=prepared)
def stock_monochrome(camera,guide):
    choose_film(camera,guide,monochrome_choice(camera)[1])
    with guide.step('View stock FILM SIMULATION'):
        camera.select_menu_item(shooting_row(camera,'UI_SETP_FILM_SIM'))
        resources=camera._menu_references().resources
        guide.report['stock_monochrome_captions']={hex(resource):resources.text(resource)
            for resource in (0x3ed,0x402,0x403,0x406)}
        # Stock X70 1.10 caption resources; other bodies number their stock captions differently.
        if camera.catalog.firmware_id=='x70-110':
            assert resources.text(0x3ed)==('',(0xf06d,))
            assert resources.text(0x403)==('B&W',())


@walkthrough('View the stock monochrome badge for movies',start_from=prepared)
def movie_monochrome(camera,guide):
    choose(camera,guide,monochrome_choice(camera)[0])
    with guide.step('View the native monochrome value'):
        camera.select_menu_item(SETTING)
        rgb=np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'),dtype=int)
        assert int(rgb[60:370,712:720].max())<50,'Movie film close left an outgoing pane'


# Neutral's own regressions, on the bodies whose build offers it.
if NEUTRAL in {film.value for film in target_builtins()}:
    @walkthrough('Keep the F-Log selection white beside disabled Neutral',start_from=prepared)
    def disabled_neutral(camera,guide):
        choose(camera,guide,film_choice(camera,NEUTRAL))
        _toggle_f_log(camera,guide,1)

    @walkthrough('Show Neutral without an empty description panel',start_from=prepared)
    def neutral_picker(camera,guide):
        setting=shooting_row(camera,'UI_SETP_FILM_SIM')
        camera.select_menu_item(setting)
        camera.open_menu_item(setting)
        with guide.step('Choose Neutral'):
            camera.until('down',lambda menu:menu['selected_item']['value']==19,34)
            rgb=np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'),dtype=int)
            Image.fromarray(rgb.astype(np.uint8)).save(camera.output/'neutral-picker.png')
            area=rgb[280:350,230:500]
            gray_box=float(((np.ptp(area,axis=2)<3)&(area.min(axis=2)>80)).mean())
            # Dark help-font text inside the panel: Neutral has a description (descriptions.json).
            text=float((area.max(axis=2)<60).mean())
            guide.report['neutral_empty_panel_fraction']=gray_box
            guide.report['neutral_panel_text_fraction']=text
            assert gray_box<.1 or text>.01,'The empty description resource still draws its gray panel'
        camera.press('menu')
        camera.return_to_shooting()
        def verify(camera,guide):
            with guide.step('View Neutral in shooting'):
                assert selected_film(camera)==19
                assert_recipe_applied(camera,expected_recipe(camera,16))
        camera.verify_option('film_picker',16,verify)
