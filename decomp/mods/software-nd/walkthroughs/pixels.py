"""Identify the native Q tile's published ink, independently of staged RAM."""
from tools.walkthroughs.card_json import card_json
from functools import lru_cache
from pathlib import Path
import numpy as np
from tools.gvff import render
from tools.walkthroughs.display import capture_display
from PIL import Image
from io import BytesIO

def published_pixels(camera):
    frame=capture_display(camera)
    assert frame is not None,'No published LCD scanout'
    return np.asarray(Image.open(BytesIO(frame.png())).convert('RGB'))

@lru_cache(maxsize=2)
def templates(width):
    """Each option's value artwork (the right half, beside the shared ND badge)."""
    from tools.fdl import stock_firmware
    from tools.gvff import GVFF, catalog
    from tools.gvff_from_svg import compile_svg
    mod=Path(__file__).parents[1]
    icons=card_json((mod/'assets.json').read_text())['actions']
    firmware=stock_firmware();stock=catalog(firmware)
    def value(name):
        source=icons['software_nd.'+name+'.qtile.icon']
        if 'stock' in source:return GVFF.parse(stock[int(source['stock'],16)].read(firmware))
        return compile_svg(mod/source['svg'])
    def ink(vector):
        # Stock values paint an opaque white cell (transparent on the LCD)
        # behind a black glyph with a red-slot outline.
        rgba=np.asarray(render(vector).resize((width,48)))
        return (rgba[:,:,3]>128)&(rgba[:,:,1]<128)
    return tuple(ink(value(name)) for name in ('off','auto','nd2','nd4','nd8','nd16'))

def q_value(camera,index):
    pixels=published_pixels(camera)
    width=pixels.shape[1]
    assert width in (640,720),width
    # Native row 2, column 4: logical value origin (520,168), 80x48; the
    # option's value fills the right 40 beside the ND badge.
    left=560*width//640;right=600*width//640
    ink=pixels[168:216,left:right,:3].mean(axis=2)<128
    errors=[float(np.mean(ink!=expected)) for expected in templates(right-left)]
    winner=min(range(6),key=errors.__getitem__)
    # The reference render closes the hairline gaps inside AUTO and OFF: up to a tenth of the cell.
    return winner==index and errors[index]<.12 and errors[index]*2<min(errors[:index]+errors[index+1:])

def assert_q_value(camera,index):
    camera.wait_until(lambda:q_value(camera,index),'published Software ND Q artwork',seconds=3)
    assert q_value(camera,index)
