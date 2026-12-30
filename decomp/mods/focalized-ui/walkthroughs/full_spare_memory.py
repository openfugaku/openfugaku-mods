"""The menu draws its text while spare memory is full.

Focal rasterizes text with scratch from its own arena. When the rasterizer
gave that scratch away after its first text, every later text needed 10,000
bytes of spare memory, and with none free MENU stopped taking keys. Text the
font refuses is a fault, and must not stop the menu either."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from .hero import SECTIONED_MENU
from .menu_walk import TAB_COUNT, _press_camera_contact, _press_focalized_ui, _start_menu

# X70_GLYPHS_SCRATCH_BYTES (lib/glyphs/include/x70_glyphs.h).
SCRATCH_BYTES = 100 * 100
LARGEST_BYTES = 4 << 20
# FM_FocalRenderer_glyphFrameProbe[1] (renderer.c): the last build's blank glyphs.
BLANK_GLYPHS = 4
# FM_FOCAL_ARENA_GLYPH_SCRATCH (lib/focal-host/exr2/include/fm_focal_arena.h).
GLYPH_SCRATCH_PART = 7


def _fill(guest):
    """Take spare memory, largest blocks first, until the scratch no longer fits."""
    held, size = [], LARGEST_BYTES
    while size >= SCRATCH_BYTES // 2:
        block = guest('x70_spare_memory_reserve', size, 4)
        if block:
            held.append(block)
        else:
            size //= 2
    return held


def _guest(camera):
    from emulator.testbed.guest_calls import guest_call
    return lambda name, *arguments: guest_call(camera.board, camera.symbols[name],
                                               *arguments) & 0xffffffff


def _late_frames(camera):
    """FM_FocalRenderer_glyphLate[2] (renderer.c): frames that waited out their glyphs."""
    return camera.word(camera.symbols['FM_FocalRenderer_glyphLate'] + 8)


@needs_linked(SECTIONED_MENU, 'FM_FocalArena_init', 'FM_FocalRenderer_glyphsRefused',
              'x70_spare_memory_reserve', 'x70_spare_memory_release')
@walkthrough('The menu draws every tab while spare memory is full', role='test',
             feature='focalized_ui')
def menu_with_spare_memory_full(camera, guide):
    guest = _guest(camera)

    def assert_text_drawn(where):
        refused = camera.word('FM_FocalRenderer_glyphsRefused')
        blank = camera.word(camera.symbols['FM_FocalRenderer_glyphFrameProbe'] + BLANK_GLYPHS)
        assert not refused and not blank, f'{where}: {refused} glyphs refused, {blank} blank'

    camera.return_to_shooting()
    late_before = _late_frames(camera)
    held = _fill(guest)
    try:
        assert held and not guest('x70_spare_memory_reserve', SCRATCH_BYTES, 4), held
        page = _start_menu(camera, guide)
        assert_text_drawn('MENU')
        for tab in range(page.tab + 1, TAB_COUNT):
            with guide.step(f'Tab {tab + 1} with spare memory full'):
                page = _press_focalized_ui(camera, 'down', f'Tab {tab + 1}', settle=True)
                assert page.tab == tab, (page.tab, tab)
                assert_text_drawn(f'tab {tab + 1}')
        assert _late_frames(camera) == late_before
        assert not guest('x70_spare_memory_reserve', SCRATCH_BYTES, 4), 'spare memory was not full'
    finally:
        for block in held:
            guest('x70_spare_memory_release', block)
    _press_camera_contact(camera, 'back')


@needs_linked(SECTIONED_MENU, 'FM_FocalArena_init', 'FM_FocalRenderer_glyphsRefused', 'FM_FocalArena_part',
              'FM_FocalArena_budget', 'x70_glyphs_setScratch', 'x70_spare_memory_reserve', 'x70_spare_memory_release')
@walkthrough('The menu keeps working while the font refuses every glyph', role='test',
             feature='focalized_ui')
def menu_with_refused_text(camera, guide):
    """Takes the lent scratch away with spare memory full, so every text is refused."""
    guest = _guest(camera)
    camera.return_to_shooting()
    late_before, refused_before = _late_frames(camera), camera.word('FM_FocalRenderer_glyphsRefused')
    # FM_FocalArenaPartSpec: bytes, alignment, uncached.
    assert camera.word(camera.symbols['FM_FocalArena_budget'] + GLYPH_SCRATCH_PART * 12) == SCRATCH_BYTES
    lent = guest('FM_FocalArena_part', GLYPH_SCRATCH_PART)
    held = _fill(guest)
    try:
        guest('x70_glyphs_setScratch', 0)
        page = _start_menu(camera, guide)
        for tab in range(page.tab + 1, TAB_COUNT):
            with guide.step(f'Tab {tab + 1} without text'):
                page = _press_focalized_ui(camera, 'down', f'Tab {tab + 1}', settle=True)
                assert page.tab == tab, (page.tab, tab)
        assert camera.word('FM_FocalRenderer_glyphsRefused') - refused_before > 16
        assert _late_frames(camera) == late_before, 'a frame waited for refused glyphs'
    finally:
        guest('x70_glyphs_setScratch', lent)
        for block in held:
            guest('x70_spare_memory_release', block)
    _press_camera_contact(camera, 'back')
