"""Power on with the Focalized UI: live view takes keys and the FUJIMOD menu draws.

The warm GL menu rasterizes its icons into the vector atlas right after boot.
lib/vectors saved the OpenVG state around that work by reading four
VG_SCISSOR_RECTS values; with no rectangle set (OpenVG's default) the read is
an ILLEGAL_ARGUMENT error, the atlas render failed, and focalized_ui's glyph job then
re-posted itself and a host step for ever: the UI task never read another key.
Whether the render met a context without rectangles depended on boot timing;
with FujiMod's card boot pump and framing-guideline it did on every boot, and
the first key after power on timed out ("Input task ... is not receiving").

power_cycle: idle REC can come before stock creates the overlay's UILIB task;
the walkthrough camera now waits for the input tasks before the power-on key.

first_shooting_display: stock drew its cross, focus frame and icons over live
view for up to 870 ms before Focal's first frame replaced them (X-E2S emulator:
live view 3.23 s, stock's OSD 3.29 s, focus frame alone 3.89 s, Focal 4.09 s).
Focal's first output is now the first OSD on the panel.

background_after_first_frame: FujiMod's Background callbacks run on the
flashloader task (priority 4) above UILIB (9), which rasterizes Focal's
glyphs. On the X-E2S camera Focal's first frame was ready to draw 0.7 s after
ScreenOn, but its glyph job waited 0.8 s for Background to end (first frame
+1.99 s). Background now starts after the first frame, still before REC, in
its unchanged order.
"""
import importlib.util
from pathlib import Path
import struct

from fujimod.walkthroughs import ref, walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs.menu_style import assert_owner, choose, reopen
from .hero import sectioned_menu

FUJIMOD = 5


def keys_work(camera, guide, label):
    with guide.step(label):
        camera.set_focus_mode('mf')
        camera.set_focus_mode('afs')


@sectioned_menu
@needs_linked('Focalized_observedMenuTree')
@walkthrough('Open the default FUJIMOD menu and FUJIMOD SET-UP', role='test')
def default_menu(camera, guide):
    wait_focalized_ui_started(camera)
    assert camera.word('x70_menu_style_selected') == FUJIMOD
    with guide.step('Press MENU/OK right after power on to open the SHOOTING MENU'):
        camera.press('menu', capture=False)
        ui, display = camera.focalized_ui_menu, camera.focalized_ui_display
        try:
            camera.wait_until(lambda: ui.open(camera.board) and display.owns_display(camera.board),
                              'Focalized UI shooting menu')
        except TimeoutError as error:
            from emulator.testbed.guest_calls import guest_call
            state = {name: camera.word(name) for name in (
                'Focalized_sessionPhase', 'session_error', 'Focalized_sessionAppChoice',
                'Focalized_startup',
                'ui_mode_current', 'FM_GLDisplayStatus',
            ) if name in camera.symbols}
            state['display'] = camera.render_probe()
            state['entry_predicates'] = {
                name: guest_call(camera.board, camera.symbols[name]) for name in (
                    'Focalized_sessionRegistered', 'Focalized_startingUp',
                    'Focalized_sessionStockFocus', 'FM_FocalHost_contextUsable',
                    'FM_FocalHost_outputIsStocks', 'FM_FocalHost_failed',
                ) if name in camera.symbols
            }
            guide.report['menu_entry_failure'] = state
            raise AssertionError(state) from error
        assert_owner(camera, FUJIMOD)
    from .hero import _page_title
    assert _page_title(ui.snapshot(camera.board)) == 'SHOOTING MENU'
    with guide.step('Open FUJIMOD SET-UP'):
        camera.open_menu_item(ref(menu='fujimod_setup_item'))
        assert_owner(camera, FUJIMOD)
    labels = drawn_texts(camera.board, camera.symbols)
    assert {'FIRMWARE', 'MODS', 'APPEARANCE'} <= set(labels), labels


@walkthrough('Power on: live view takes keys and the FUJIMOD menu draws', role='test')
def power_on(camera, guide):
    keys_work(camera, guide, 'Change the focus mode right after power on')
    if 'FM_XppFocal_root' in camera.symbols:
        from . import xpp_menu
        # Focalized UI replaces stock's menu styles here, so there is no MENU STYLE row to choose.
        xpp_menu.open_default(camera, guide)
        xpp_menu._close(camera, guide)
    elif 'x70_menu_style_focalized_only' in camera.symbols:
        default_menu(camera, guide)
        reopen(camera, guide, FUJIMOD, expect_save=False)
    else:
        choose(camera, guide, FUJIMOD)
        reopen(camera, guide, FUJIMOD)
    camera.return_to_shooting()
    keys_work(camera, guide, 'Change the focus mode after closing the FUJIMOD menu')


@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"fujimod"}}'})
@walkthrough('Power on with FUJIMOD saved: live view takes keys', role='test')
def saved_style(camera, guide):
    keys_work(camera, guide, 'Change the focus mode right after power on')
    with guide.step('FUJIMOD is the saved menu style'):
        assert camera.word('x70_menu_style_selected') == FUJIMOD


@walkthrough('Turn POWER off and on: live view takes keys and the default menu opens', role='test')
def power_cycle(camera, guide):
    keys_work(camera, guide, 'Change the focus mode right after power on')
    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle()
    keys_work(camera, guide, 'Change the focus mode after turning POWER off and on')
    default_menu(camera, guide)


@needs_linked('Focalized_sessionFollowStockClose')
@walkthrough('Turn POWER off with the FocalUI menu open and restart', role='test')
def power_off_open_menu(camera, guide):
    wait_focalized_ui_started(camera)
    with guide.step('Open the shooting menu and leave it on screen'):
        camera.press('menu', capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board) and
                          camera.focalized_ui_display.owns_display(camera.board),
                          'FocalUI owns the open menu')
    with guide.fixture('Switch off from the open menu and restart with the same card'):
        camera.power_cycle()
    keys_work(camera, guide, 'Change the focus mode after restarting')


LCD = 1  # scanout instance and image engine of the rear LCD
FOCUS_FRAME = 0x108  # the image engine's rectangle overlay (stock's focus frame)


def stock_osd_on_panel(board):
    """Stock's OSD windows (graphics layer 1) or its focus frame, as the LCD scans out."""
    output = board.scanout_state()['instances'][LCD]
    windows = [f"layer {layer['layer']} window {channel['channel']}" for layer in output['graphics']
               for channel in layer['channels'] if channel['enabled'] and channel['configured']]
    marks = [f'{address}={value}' for address, value in output['registers'].items()
             if int(address, 16) & 0xfff == FOCUS_FRAME and int(value, 16)]
    return windows + marks


def first_frame_is_focal(camera, guide):
    display, seen, samples = camera.focalized_ui_display, [], []

    def boot_until_focal(board):
        """Run the cold boot from its first instruction to Focal's first flip,
        sampling the LCD every 4 million instructions (X70: 14 ms, less than
        an output frame). The flip count holds what RAM held at power on until
        FujiMod's data is cleared, so the first flip is a count above zero
        after a zero. Once graphics show, boot_to_rec checks its status between
        steps of a million instructions, 46 ms each on the X70 (623 steps from Focal's
        first frame to its REC there), so later calls run the rest of the
        boot in longer steps."""
        if samples:
            board.run(24_000_000)
            return
        limit, cleared = board.instructions + 2_000_000_000, False
        while True:
            flips = display.frame_count(board)
            if cleared and flips:
                break
            cleared = cleared or flips == 0
            samples.append(cleared)
            if cleared and (shown := stock_osd_on_panel(board)):
                seen.append((round(board.virtual_ticks / 12e6, 3), shown))
            assert board.instructions < limit, 'no Focal frame within 2,000 M instructions'
            board.run(4_000_000)

    with guide.fixture('Turn POWER off and on'):
        camera.power_cycle(on_progress=boot_until_focal)
    with guide.step("Focal's first frame is the first shooting display on the panel"):
        assert any(samples), 'the cold boot was not observed with FujiMod loaded'
        assert not seen, f'stock OSD before Focal: {seen[:4]}'


@needs_linked('Focalized_sessionPlatformBoot')
@walkthrough("Power on without the settings copy: Focal's frame is the first shooting display", role='test')
def first_shooting_display(camera, guide):
    first_frame_is_focal(camera, guide)


@needs_linked('Focalized_sessionPlatformBoot')
@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@walkthrough("Power on with the settings copy: Focal's frame is the first shooting display", role='test')
def first_shooting_display_copy(camera, guide):
    first_frame_is_focal(camera, guide)


_LOG = Path(__file__).resolve().parents[2]/'lib/log'
_spec = importlib.util.spec_from_file_location('focalized_boot_log_decode', _LOG/'decode.py')
_decode = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_decode)
BACKGROUND = 2  # x70mod_run_boot_range's phase for FM_BootBackground


def boot_log(camera):
    """The event log's records and text lines, read from RAM with both CPUs stopped."""
    decoder = _decode.Build(camera.inventory.build/'mods.elf')
    try:
        block = struct.unpack('<I', camera.board.read_memory(camera.symbols['FM_Log_state'], 4, 0))[0]
        _, last, count, capacity = struct.unpack('<4I', camera.board.read_memory(block, 16, 0))
        raw = b''.join(camera.board.read_memory(block+16+(seq-1)%capacity*40, 40, 0)
                       for seq in range(last-count+1, last+1))
        records, lines = [], _decode.TextLines()
        texts = []
        for record in decoder.records(raw):
            if record['event'] == 'Log_Text':
                texts.extend(lines.add(record))
            else:
                records.append(record)
        texts.extend(lines.flush())
        return records, texts
    finally:
        decoder.close()


@needs_linked('x70mod_boot_background_first_frame')
@card_files({'FUJIMOD/SETTINGS.JSN': b'{}'})
@walkthrough("Power on: Background follows Focal's first frame unless that frame needs it, and ends before REC",
             role='test')
def background_after_first_frame(camera, guide):
    first_frame_is_focal(camera, guide)
    records, texts = boot_log(camera)
    entered = [record for record in records
               if record['event'] == 'Init_Enter' and record['argument1'] == BACKGROUND]
    held = [line for line in texts if line['text'] == 'startup Background after first frame']
    # Without SD boot v2's copy of SETTINGS.JSN (this emulator boot links the
    # image without stage 3's boot-file directory) HUD LAYOUT holds stock's
    # marks until the settings read, which runs in Background.
    needs = any(line['text'].startswith('hud-layout first frame: no SD boot copy') for line in texts)
    with guide.step("Background waits for Focal's first frame only when that frame needs no Background work"):
        assert entered, 'no Background callback in the log'
        if needs:
            assert not held, held
        else:
            shown = next(line for line in texts if line['text'] == 'FocalUI first frame')
            assert len(held) == 1 and held[0]['value'] == 0, f'the wait ended by its bound: {held}'
            assert shown['sequence'] < held[0]['sequence'] < entered[0]['sequence'], (shown, held, entered[0])
    with guide.step('Every Background callback ran before REC'):
        exited = {record['invocation'] for record in records if record['event'] == 'Init_Exit'}
        assert all(record['sequence'] in exited for record in entered), 'a Background callback had not returned at REC'
    default_menu(camera, guide)
