"""Run every Slide Show choice and keep the native menu cursor closed."""

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import still_capture_inputs

from .hero import _wait_focalized_ui_page
from .menu_walk import _focus_option, _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('MenuSlideShow')
@walkthrough('Start and stop all five Slide Show modes with the stock cursor closed',
             role='test', feature='focalized_ui')
def slide_show(camera, guide):
    _capture_raw(camera, guide)
    target = camera.catalog.entry['id']
    playback, running, setting, setter = {
        'x70-110': (240, 294, 0x306, 0x008a090c),
        'xe2-411': (238, 292, 0x300, 0x008a08fc),
    }[target]
    writes, starts = [], []

    class Requests(CallTrace):
        def _hit(self, cpu, address):
            selector = cpu.reg_read(registers.R0)
            if address == setter:
                if selector == setting:
                    writes.append(cpu.reg_read(registers.R1))
            elif selector in (0xc9, 0xcf):
                starts.append(selector)

    def wait_scene(scenes, description):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          description, seconds=20, track_frames=False)

    def wait_menu():
        return _wait_focalized_ui_page(camera, 'FocalUI Playback',
                                      lambda p: p.depth == 1 and p.item_count > 0,
                                      settle=True)

    wait_scene((playback,), 'settled Playback display')
    with _require_stock_cursor_inactive(camera), Requests(camera, {
        'slide show setting': setter,
        'playback execution': camera.symbols['ui_machine_76_event_dispatch'],
    }):
        _press_camera_contact(camera, 'menu')
        root = wait_menu()
        for option, label in enumerate(('Normal short', 'Normal long', 'Fade-in short',
                                        'Fade-in long', 'Multiple')):
            with guide.step(f'Start {label}'):
                _select_row(camera, root, 'SLIDE SHOW')
                _focus_option(camera, 5, option, 'Slide Show choices')
                writes.clear()
                starts.clear()
                _press_camera_contact(camera, 'ok')
                wait_scene((running, running + 1), 'Fuji Slide Show display')
                _wait_focalized_ui_page(camera, 'FocalUI Slide Show',
                                       lambda p: p.depth == 2 and p.item_count == 0, settle=True)
                assert writes and writes[0] == option, (label, writes)
                assert starts and starts[0] == (0xcf if option == 4 else 0xc9), (label, starts)
            with guide.step(f'Stop {label} and return to Playback'):
                _press_camera_contact(camera, 'back' if option in (1, 4) else 'ok')
                root = wait_menu()
                wait_scene((playback,), 'Playback after Slide Show')
