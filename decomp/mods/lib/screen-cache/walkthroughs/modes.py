"""Apply all retained-overlay presentation choices through native menu input."""
from io import BytesIO
import numpy as np
from PIL import Image
from fujimod.walkthroughs import ref,walkthrough
from tools.walkthroughs.build_overlay import identity_pixels
from tools.walkthroughs.fixtures import card_files, settings_loaded
from tools.walkthroughs import saved_settings

ITEM=ref(menu='screen_overlay_rendering_item')


def identity(camera,visible):
    pixels=np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    points,expected,text=identity_pixels(camera,live=False)
    fraction=float((np.abs(pixels[points[:,0],points[:,1]].astype(int)-expected).max(axis=1)<5).mean())
    assert fraction>.98 if visible else fraction<.2,(visible,fraction,text)


def saved(camera,label):
    value=saved_settings.saved(camera)
    if not isinstance(value,dict):return False
    return value.get('dev_tools',{}).get('overlay_rendering','copy')==label.lower()


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"dev_tools":{"build_overlay":true}}'})
@walkthrough('Compare cached overlay presentation')
def modes(camera,guide):
    settings_loaded(camera, 'build_overlay_settings')
    assert camera.word('x70_screen_cache_mode')==1,'COPY must be the default'
    for index,label in ((0,'COMPOSITOR'),(2,'OFF'),(1,'COPY')):
        with guide.step(t'Choose {ITEM.path()}'):
            camera.select_menu_item(ITEM)
        camera.open_menu_item(ITEM)
        with guide.step(f'Choose {label}'):
            current=camera.menu()['selected_item']['value']
            camera.until('up' if index<current else 'down',lambda menu:menu['selected_item']['value']==index,4)
        camera.press('menu')
        def verify(camera,guide):
            with guide.step(f'View {label}'):
                assert camera.word('x70_screen_cache_mode')==index
                identity(camera,index!=2)
            camera.return_to_shooting()
            camera.wait_until(lambda:saved(camera,label),'overlay rendering preference save',seconds=10)
        camera.verify_option('screen_overlay_rendering_item',index,verify)
