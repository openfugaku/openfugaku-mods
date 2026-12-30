"""lib/menu/screen-overlays on the X-Processor 4, on the host: the registry, the present hook's
frame bracketing and the screen-cache shim, built from the library's own sources."""
import ctypes
import shutil
import subprocess
from pathlib import Path

import pytest

OVERLAYS = Path(__file__).resolve().parents[2]
LIB = OVERLAYS.parents[1]
HOST = Path(__file__).resolve().parent / 'host'
pytestmark = pytest.mark.skipif(shutil.which('gcc') is None, reason='needs a host C compiler')

PAINTER = ctypes.CFUNCTYPE(None)
VISIBLE = ctypes.CFUNCTYPE(ctypes.c_int)
RECT_COLOR = 0xff30c060
RECT_FRAME = 0x30c060ff    # RECT_COLOR in the frame's byte order: alpha, blue, green, red
SOURCES = [OVERLAYS / 'registry.c', OVERLAYS / 'xp4/overlay.c', LIB / 'osd-image/xp4/osd_image.c',
           LIB / 'screen-cache/no_retention.c', LIB / 'screen-cache/xp4/screen_cache_mode.c',
           LIB / 'screen-cache/xp4/tests/host/menu.c', Path(__file__).resolve().parent / 'host/stock.c']


@pytest.fixture()
def overlays(tmp_path, request):
    # dlopen retains the old library when pytest reuses a temporary directory.
    target = tmp_path / f'{request.node.name}.so'
    includes = [HOST, OVERLAYS / 'xp4/include', LIB / 'osd-image/xp4/include', LIB / "screen-cache/include",
                LIB / 'screen-cache/xp4/tests/host', LIB / 'actions/include', LIB / 'menu/include', LIB / 'menu-kind/include',
                LIB / 'menu-tree/include', LIB.parent / 'include']
    subprocess.run(['gcc', '-shared', '-fPIC', '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                    *getattr(request, 'param', ()), *(f'-I{i}' for i in includes),
                    *map(str, SOURCES), '-o', str(target)], check=True)
    lib = ctypes.CDLL(str(target))
    lib.x70_screen_overlay_register.argtypes = [PAINTER]
    lib.x70_screen_overlay_register_foreground.argtypes = [PAINTER, VISIBLE]
    lib.x70_osd_fill_rect.argtypes = [ctypes.c_int] * 4 + [ctypes.c_uint]
    lib.x70_osd_fill_rect.restype = ctypes.c_uint
    lib.screen_overlay_present.argtypes = [ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]
    lib.screen_overlay_present.restype = ctypes.c_int
    lib.x70_osd_frame_active.restype = ctypes.c_int
    for name in ('x70_osd_frame_display', 'x70_osd_frame_width', 'x70_osd_frame_height'):
        getattr(lib, name).restype = ctypes.c_uint
    return lib


def present(lib, display, width, height, pixels):
    size = (ctypes.c_ushort * 2)(width, height)
    return lib.screen_overlay_present(display, size, pixels)


def frame(width=720, height=480):
    return (ctypes.c_uint * (((width + 15) & ~15) * height))()


def test_painters_run_once_per_lcd_frame_inside_the_frame(overlays):
    calls = []
    painter = PAINTER(lambda: calls.append(overlays.x70_osd_frame_active()) or overlays.x70_osd_fill_rect(2, 3, 4, 5, RECT_COLOR))
    assert overlays.x70_screen_overlay_register(painter) == 0
    assert overlays.x70_screen_overlay_register(painter) == 0     # again: still one registration
    pixels = frame()
    assert present(overlays, 0, 720, 480, pixels) == 0            # stock runs afterwards
    assert calls == [1]
    assert [pixels[y * 720 + x] for y, x in ((3, 2), (7, 5), (2, 2), (8, 6))] == [RECT_FRAME, RECT_FRAME, 0, 0]
    assert overlays.x70_osd_frame_active() == 0
    present(overlays, 0, 720, 480, pixels)
    assert calls == [1, 1]
    passes = (ctypes.c_uint * 2).in_dll(overlays, 'x70_screen_overlay_passes')
    assert list(passes) == [2, 0]


def test_viewfinder_frames_run_the_painters_at_their_own_size(overlays):
    """The X-T3 viewfinder is display 1 with a 1280x960 pixmap. Camera run ar-full-6 (2026-11-12):
    the surround view and BUILD OVERLAY drawn on the rear screen were absent from the viewfinder."""
    sizes = []
    painter = PAINTER(lambda: sizes.append((overlays.x70_osd_frame_display(), overlays.x70_osd_frame_width(),
                                            overlays.x70_osd_frame_height()))
                      or overlays.x70_osd_fill_rect(1270, 950, 20, 20, RECT_COLOR))
    overlays.x70_screen_overlay_register(painter)
    pixels = frame(1280, 960)
    assert present(overlays, 1, 1280, 960, pixels) == 0
    assert sizes == [(1, 1280, 960)]
    assert [pixels[y * 1280 + x] for y, x in ((950, 1270), (959, 1279), (949, 1269))] == [RECT_FRAME, RECT_FRAME, 0]


def test_viewfinder_menus_take_the_rear_screen_layout(overlays):
    """With a menu open the viewfinder shows the 720x480 menu stretched to 1280x960 (emulated stock
    menu: BACK EXIT at x 523..650, rows 449..474 on the rear screen, x 928..1155, rows 898..949 in the
    viewfinder). Camera run ar-full-7 (2026-11-12): the BUILD OVERLAY footer, placed for the rear
    screen's help bar, floated in the middle of the viewfinder instead of its help bar."""
    menu_open = ctypes.c_ubyte.in_dll(overlays, 'menu_open')
    painter = PAINTER(lambda: overlays.x70_osd_fill_rect(9, 450, 18, 24, RECT_COLOR))
    overlays.x70_screen_overlay_register(painter)
    lit = lambda pixels, width: [(i % width, i // width) for i, word in enumerate(pixels) if word]
    menu_open.value = 1
    pixels = frame(1280, 960)
    present(overlays, 1, 1280, 960, pixels)
    spots = lit(pixels, 1280)
    assert (min(spots), max(spots)) == ((16, 900), (47, 947))
    assert len(spots) == 32 * 48
    pixels = frame()                                   # the rear screen keeps its own coordinates
    present(overlays, 0, 720, 480, pixels)
    assert (min(lit(pixels, 720)), max(lit(pixels, 720))) == ((9, 450), (26, 473))
    menu_open.value = 0                                # viewfinder live view: frame coordinates
    pixels = frame(1280, 960)
    present(overlays, 1, 1280, 960, pixels)
    assert (min(lit(pixels, 1280)), max(lit(pixels, 1280))) == ((9, 450), (26, 473))


def test_other_displays_and_sizes_are_untouched(overlays):
    calls = []
    painter = PAINTER(lambda: calls.append(1))
    overlays.x70_screen_overlay_register(painter)
    for display, width, height in ((4, 960, 544), (0, 960, 544), (1, 720, 480), (6, 720, 480), (3, 1920, 1080)):
        assert present(overlays, display, width, height, frame(width, height)) == 0
    assert present(overlays, 0, 720, 480, None) == 0
    overlays.screen_overlay_present(0, None, None)
    overlays.screen_overlay_present(0, None, frame(720, 480))
    assert calls == []


@pytest.mark.parametrize('overlays', [
    (),
    ('-DXPP_OVERLAY_PRESENT_ENABLE=1',),
    ('-DXPP_OVERLAY_PRESENT_ENABLE=1', '-DXPP_OVERLAY_LCD_WIDTH=900', '-DXPP_OVERLAY_LCD_HEIGHT=600',
     '-DXPP_OVERLAY_EVF_WIDTH=1024', '-DXPP_OVERLAY_EVF_HEIGHT=768'),
], indirect=True)
def test_idle_osd_only_enabled_for_frames_with_overlay_pixels(overlays, request):
    flags = dict(flag[2:].split('=', 1) for flag in request.node.callspec.params['overlays'])
    enabled = 'XPP_OVERLAY_PRESENT_ENABLE' in flags
    lcd = (int(flags.get('XPP_OVERLAY_LCD_WIDTH', 720)), int(flags.get('XPP_OVERLAY_LCD_HEIGHT', 480)))
    evf = (int(flags.get('XPP_OVERLAY_EVF_WIDTH', 1280)), int(flags.get('XPP_OVERLAY_EVF_HEIGHT', 960)))
    visible = [True]
    color = [RECT_COLOR]
    draw = PAINTER(lambda: overlays.x70_osd_fill_rect(2, 3, 4, 5, color[0]))
    active = VISIBLE(lambda: visible[0])
    assert overlays.x70_screen_overlay_register_foreground(draw, active) == 0
    for display, width, height in ((0, *lcd), (1, *evf)):
        stride = (width + 15) & ~15
        visible[0] = True
        for _ in range(3):
            pixels = frame(width, height)
            assert present(overlays, display, width, height, pixels) == int(enabled)
            assert pixels[3 * stride + 2] == RECT_FRAME
        assert present(overlays, 4, width, height, pixels) == 0
        assert present(overlays, display, width, height, None) == 0
        visible[0] = False
        assert present(overlays, display, width, height, frame(width, height)) == 0
        visible[0] = True
        color[0] = 0x0030c060
        assert present(overlays, display, width, height, frame(width, height)) == 0
        color[0] = RECT_COLOR


def test_registry_refuses_the_seventeenth_painter(overlays):
    keep = [PAINTER(lambda: None) for _ in range(17)]
    assert [overlays.x70_screen_overlay_register(p) for p in keep] == [0] * 16 + [-1]
    assert overlays.x70_screen_overlay_register(PAINTER(0)) == -1


def test_visible_foreground_painter_replaces_the_passive_ones(overlays):
    order = []
    visible = [0]
    passive = PAINTER(lambda: order.append('passive'))
    foreground = PAINTER(lambda: order.append('foreground') or order.append(overlays.x70_menu_foreground_is_drawing()))
    overlays.x70_screen_overlay_register(passive)
    is_visible = VISIBLE(lambda: visible[0])
    assert overlays.x70_screen_overlay_register_foreground(foreground, is_visible) == 0
    pixels = frame()
    present(overlays, 0, 720, 480, pixels)
    visible[0] = 1
    present(overlays, 0, 720, 480, pixels)
    assert order == ['passive', 'foreground', 1]


def test_foreground_painters_draw_in_registration_order(overlays):
    order = []
    visible = [0, 1]
    first = PAINTER(lambda: order.append('first'))
    second = PAINTER(lambda: order.append('second') or order.append(overlays.x70_menu_foreground_is_drawing()))
    first_visible = VISIBLE(lambda: visible[0])
    second_visible = VISIBLE(lambda: visible[1])
    assert overlays.x70_screen_overlay_register_foreground(first, first_visible) == 0
    assert overlays.x70_screen_overlay_register_foreground(second, second_visible) == 0
    pixels = frame()
    present(overlays, 0, 720, 480, pixels)
    assert order == ['second', 1]
    visible[0] = 1
    present(overlays, 0, 720, 480, pixels)
    assert order == ['second', 1, 'first', 'second', 1]
    assert overlays.x70_menu_foreground_is_drawing() == 0
    assert overlays.FM_ScreenOverlay_foregroundVisible() == 1
    visible[0] = visible[1] = 0
    assert overlays.FM_ScreenOverlay_foregroundVisible() == 0


def test_foreground_registry_refuses_null_and_overflow(overlays):
    painters = [PAINTER(lambda: None) for _ in range(5)]
    visible = VISIBLE(lambda: 0)
    assert overlays.x70_screen_overlay_register_foreground(PAINTER(0), visible) == -22
    assert [overlays.x70_screen_overlay_register_foreground(painter, visible)
            for painter in painters] == [0, 0, 0, 0, -28]


def test_screen_cache_presents_by_running_the_painter_every_frame(overlays):
    class Object(ctypes.Structure):
        _fields_ = [('object', ctypes.c_void_p), ('kind', ctypes.c_uint), ('group', ctypes.c_uint)]

    class Cache(ctypes.Structure):
        _fields_ = [('revision', ctypes.c_uint), ('valid', ctypes.c_uint), ('width', ctypes.c_uint), ('height', ctypes.c_uint),
                    ('capacity', ctypes.c_uint * 2), ('allocation', ctypes.c_uint * 2), ('front', ctypes.c_uint),
                    ('x', ctypes.c_int), ('y', ctypes.c_int), ('count', ctypes.c_uint), ('ready', ctypes.c_uint),
                    ('renders', ctypes.c_uint), ('error', ctypes.c_int), ('raster_x', ctypes.c_int), ('raster_y', ctypes.c_int),
                    ('objects', Object * 128), ('storage', ctypes.c_void_p), ('shows_screen', ctypes.c_uint)]
    cache = Cache(storage=ctypes.addressof(ctypes.c_uint.in_dll(overlays, 'x70_screen_cache_object_storage')))
    drawn = []
    cached = PAINTER(lambda: drawn.append(1) or overlays.x70_osd_fill_rect(0, 0, 2, 2, RECT_COLOR))
    overlays.x70_screen_cache_present.argtypes = [ctypes.POINTER(Cache), ctypes.c_uint, ctypes.c_int, ctypes.c_int,
                                                  ctypes.c_uint, ctypes.c_uint, PAINTER]
    painter = PAINTER(lambda: overlays.x70_screen_cache_present(ctypes.byref(cache), 7, 0, 0, 2, 2, cached))
    overlays.x70_screen_overlay_register(painter)
    pixels = frame()
    present(overlays, 0, 720, 480, pixels)
    present(overlays, 0, 720, 480, pixels)
    assert (len(drawn), cache.renders, cache.revision, cache.valid, cache.ready) == (2, 2, 7, 1, 1)
    assert pixels[0] == RECT_FRAME
    assert overlays.x70_screen_cache_set_mode(2) == 0             # OFF draws nothing
    present(overlays, 0, 720, 480, pixels)
    assert len(drawn) == 2
    assert overlays.x70_screen_cache_set_mode(3) == -1


def test_the_frame_observer_sees_every_frame_after_its_last_painter(overlays):
    """bug-report's picture: a passive overlay misses the frames a foreground painter (a Focal page) is in."""
    observer_type = ctypes.CFUNCTYPE(None, ctypes.c_int)
    overlays.FM_ScreenFrames_observe.argtypes = [observer_type]
    order, visible = [], [0]
    observer = observer_type(lambda finished: order.append(('finished' if finished else 'started',
                                                            overlays.x70_osd_frame_display())))
    passive = PAINTER(lambda: order.append('passive'))
    foreground, shown = PAINTER(lambda: order.append('foreground')), VISIBLE(lambda: visible[0])
    overlays.x70_screen_overlay_register(passive)
    overlays.x70_screen_overlay_register_foreground(foreground, shown)
    assert overlays.FM_ScreenFrames_observe(observer) == 0
    assert overlays.FM_ScreenFrames_observe(observer) == 0          # again: the same one
    assert overlays.FM_ScreenFrames_observe(observer_type(lambda _finished: None)) == -28
    present(overlays, 0, 720, 480, frame())
    visible[0] = 1
    present(overlays, 0, 720, 480, frame())
    present(overlays, 1, 1280, 960, frame(1280, 960))
    assert order == [('started', 0), 'passive', ('finished', 0), ('started', 0), 'foreground', ('finished', 0),
                     ('started', 1), 'foreground', ('finished', 1)]
