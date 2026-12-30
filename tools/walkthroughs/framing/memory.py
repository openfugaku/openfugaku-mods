"""X70 stock main-image RAM reads for illustrated behavior assertions.

DisplaySavedImage offsets are the matching display_apply_saved_state at
0x962d54. No device or
output interface participates. Guide screenshots contain the native LCD
composition; overlay-only assertions read the separate stock OSD RAM.
"""
from types import SimpleNamespace
import struct

from emulator.display import render_rgb


def main_image(camera, *, pixels=True):
    if (video_plane := getattr(camera, 'video_plane', None)) is not None:
        # An X-Processor Pro body programs one video plane in its output controller.
        return video_plane(pixels=pixels)
    memory = camera.osd_memory
    output = getattr(camera, '_selected_output', 'lcd')
    if output not in ('lcd', 'hdmi', 'viewfinder'):
        raise ValueError('Main-image output must be lcd, hdmi or viewfinder')
    if output == 'hdmi' and not memory.hdmi_selected():
        return None
    instance = memory.lcd_instance() if output == 'lcd' else 0
    if instance is None:
        return None
    address = memory.layout.display_saved_bank + instance * 0x1a4
    saved = memory.raw(address, 0x50)
    word = lambda offset: struct.unpack_from('<I', saved, offset)[0]
    if not word(0) & 1:
        return None
    dimensions, canvas, origin = word(0x38), word(0x10), word(0x34)
    increments, phases, scaled_origin = word(0x44), word(0x48), word(0x4c)
    source, padding = word(0x3c), word(0x40)
    if (dimensions & 0xe000e000 or canvas & 0xf000f000 or origin & 0xf000f000
            or phases & 0xff00ff00 or scaled_origin & ~0x03ff03ff
            or padding & ~0xfff):
        raise ValueError('Unresolved stock main-image geometry')
    width, height = (dimensions >> 16) + 1, (dimensions & 0xffff) + 1
    canvas_width, canvas_height = (canvas >> 16) + 1, (canvas & 0xffff) + 1
    left = (origin >> 16) + (scaled_origin >> 16)
    top = (origin & 0xffff) + (scaled_origin & 0xffff)
    def extent(size, step, phase):
        remaining = (size - 1) * 4096 - phase * 16
        if not step or remaining < 0:
            raise ValueError('Unresolved stock main-image Q12 scale')
        return remaining // step + 1
    window = (extent(width, increments >> 16, phases >> 16),
              extent(height, increments & 0xffff, phases & 0xffff))
    clip_origin, clip_size = word(0x1c), word(0x20)
    clip = dict(x=clip_origin >> 16, y=clip_origin & 0xffff,
        width=(clip_size >> 16)+1, height=(clip_size & 0xffff)+1)
    if ((clip_origin | clip_size) & 0xf000f000
            or clip['x']+clip['width'] > canvas_width
            or clip['y']+clip['height'] > canvas_height):
        raise ValueError('Stock main-image clip exceeds the display canvas')
    if (not 0 < width <= 4096 or not 0 < height <= 2160
            or not 0 < canvas_width <= 4096 or not 0 < canvas_height <= 2160
            or left + window[0] > canvas_width or top + window[1] > canvas_height):
        raise ValueError(f'Stock main image exceeds the display canvas: '
                         f'source={width}x{height}, canvas={canvas_width}x{canvas_height}, '
                         f'origin=({left},{top}), window={window}, '
                         f'increments={increments:#010x}, phases={phases:#010x}')
    source = memory.physical(source)
    if not source:
        return None
    stride = (width + padding) * 2
    metadata=dict(instance=instance,source=hex(source),width=width,height=height,
        stride=stride,canvas=[canvas_width,canvas_height],window_origin=[left,top],
        window_size=list(window),source_kind='stock main-image memory',
        packing='yycbcr',matrix='bt601-full',clip_rectangle=clip)
    raw = memory.raw(source, (height - 1) * stride + width * 2) if pixels else None
    if memory.raw(address, 0x50) != saved:
        return None
    # The checked X70 preview profile interprets this source as Y0,Y1,Cb,Cr.
    # Decode only its RAM raster; do not compose or capture an output frame.
    rgb = None
    if raw is not None:
        rgb = render_rgb(raw, width, height, stride=stride, packing='yycbcr', matrix='bt601-full')
    return SimpleNamespace(rgb=rgb,state=metadata)


def compose_live_view(camera, osd):
    """Compose an observed OSD image over the native main-image RAM window."""
    from PIL import Image
    scene=main_image(camera)
    assert scene is not None and scene.rgb is not None,'No native live-view image'
    main = main_canvas(scene)
    assert osd.size == main.size, (osd.size, main.size)
    display = main.convert('RGBA')
    display.alpha_composite(osd.convert('RGBA'))
    return SimpleNamespace(image=display.convert('RGB'),main=main,state=scene.state)


def main_canvas(scene):
    """Place the observed RAM raster in its programmed display window."""
    from PIL import Image
    canvas = Image.new('RGB', tuple(scene.state['canvas']))
    image = Image.fromarray(scene.rgb)
    window = tuple(scene.state['window_size'])
    if image.size != window:
        image = image.resize(window, Image.Resampling.LANCZOS)
    canvas.paste(image, tuple(scene.state['window_origin']))
    clip = scene.state['clip_rectangle']
    x, y, width, height = (clip[key] for key in ('x', 'y', 'width', 'height'))
    visible = Image.new('RGB', canvas.size)
    visible.paste(canvas.crop((x, y, x+width, y+height)), (x, y))
    return visible


def main_frame_bytes(camera):
    """Read the selected native main raster without decoding it for a wait."""
    before=main_image(camera,pixels=False)
    if before is None:
        return None
    state=before.state
    size=(state['height']-1)*state['stride']+state['width']*2
    source=int(state['source'],16)
    raw=(camera.board.read_physical(source,size) if hasattr(camera,'video_plane')
         else camera.osd_memory.raw(source,size))
    after=main_image(camera,pixels=False)
    if after is None or after.state!=state:
        return None
    return bytes(raw)
