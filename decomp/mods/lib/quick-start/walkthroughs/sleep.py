"""QUICK START: POWER OFF requests stock's sleep with the chosen window.

Emulator scope. With QUICK START at 10 MIN and HIGH PERFORMANCE OFF, turning
POWER off reaches stock's sleep request, ui_sys_dsc_sleep (run only for exe 3,
UI_EXE_SYS_SLEEP_MODE, after a decider chose SLEEP), with a 600 s delay from
QUICK START, and FujiMod's state is intact at that moment. The guide stops
there: the emulator does not model the syscont sleep trampoline (SRAM copy to 0xffff8040, DRAM self-refresh, the
3.0003 MHz wake timer at 0xfff88088, WFI) or a wake by the POWER switch, so
"switch on again and FujiMod is still resident" is a camera test
(README.md, "Camera tests"). QUICK START OFF powering off fully is covered by
menu.py, whose power cycle requires the supply hold released.
"""
from contextlib import contextmanager

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.applicability import needs_linked

# ui_sys_dsc_sleep (0x0103b6ac): the instruction after its call of the sleep
# delay at 0x0103b6c8 (stock ui_calculate_mode_dependent_delay_value, wrapped
# by QUICK START); r0 is the delay it sends to syscont event 15 and the wake
# timer.
SLEEP_DELAY_RETURN = 0x0103b6cc
FRAME_POLICY = 0x00cb05d8            # frame_policy; +0xce14 is the requested UI mode
UI_MODE = 0xce14                     # (reported only: cleared once the exe runs)
TEN_MINUTES = 600
SETTINGS = b'{"menu":{"style":"stock","quick_start":10}}'


@contextmanager
def sleep_requests(camera, hits):
    """Record each stock sleep request; read-only, no execution changes."""
    from fujimod.emulator.registers import R0
    board = camera.board

    def observe(cpu, core, address):
        if address == SLEEP_DELAY_RETURN:
            hits.append(dict(delay=cpu.reg_read(R0), core=core, ticks=board.virtual_ticks,
                             mode=camera.word(FRAME_POLICY + UI_MODE)))

    with camera.pause_menu_probes():
        board.instruction_observer = observe
        for core in (0, 1):
            board.native.instruction_points(core, [SLEEP_DELAY_RETURN])
        try:
            yield
        finally:
            for core in (0, 1):
                board.native.instruction_points(core, [])
            board.instruction_observer = None


@needs_linked('quick_start_delay')
@card_files({'FUJIMOD/SETTINGS.JSN': SETTINGS})
@walkthrough('POWER OFF with QUICK START 10 MIN sleeps for 600 s with FujiMod resident')
def ten_minutes(camera, guide):
    seconds = camera.symbols['x70_quick_start_seconds']
    camera.wait_until(lambda: camera.word(seconds) == TEN_MINUTES, 'QUICK START 10 MIN loaded', seconds=15)
    camera.return_to_shooting()
    with guide.step('Live view with QUICK START 10 MIN and HIGH PERFORMANCE OFF'):
        assert camera.word(seconds) == TEN_MINUTES
    style = camera.word(camera.symbols['x70_menu_style_selected'])
    hits = []
    with sleep_requests(camera, hits):
        camera.set_input('power_switch', 'position', position='OFF', edge=True)
        camera.wait_until(lambda: hits, 'stock sleep request (ui_sys_dsc_sleep)', seconds=5)
    guide.report['sleep_requests'] = hits
    print('Sleep request', hits[0], flush=True)
    assert hits[0]['delay'] == TEN_MINUTES, hits
    # FujiMod is resident and its settings are unchanged when the camera sleeps.
    assert camera.word(seconds) == TEN_MINUTES
    assert camera.word(camera.symbols['x70_menu_style_selected']) == style
