"""X-S10 3.11: live view runs the CLZ exponent of s53c_logarithm32 instead of the stock shift loop.

live-view-speedups has no settings and draws nothing, so the guide observes its one hook. The `insn` hook
at s53c_logarithm32+0x1c (stock `mov r2, r0`, the loop's first instruction) branches to FM_logarithmExponent,
which resumes the routine at +0x3c (`cmp r3, #8`). Exposure code calls the routine during live view
(lib/stock-routines/xp4/live-view/logarithm.S). The guide watches three program counters through a stretch of settled live view:
- s53c_logarithm32's entry, which must run, so the watch covers calls of the routine;
- FM_logarithmExponent's entry, which must run;
- s53c_logarithm32+0x20, the stock loop's second instruction, which only the stock loop reaches.
The X-Processor 4 board keeps no guest block profile, so the guide uses the board's PC watch, as the X-S10
eye-sensor-delay guide does. The equivalence of the two paths for every input is checked by
tests/test_xs10_logarithm.py and tests/test_speedups.py, not here."""
import json

from fujimod.walkthroughs import walkthrough

LOOP = 0x20                         # the stock loop's second instruction; the hooked one is +0x1c
SETTLE_INSTRUCTIONS = 200_000_000   # live view before the watch starts
WATCH_INSTRUCTIONS = 400_000_000    # live view watched


def _run(camera, instructions, description):
    end = camera.board.instructions + instructions
    camera.wait_until(lambda: camera.board.instructions >= end, description, instruction_limit=2 * instructions)


@walkthrough('Live view on the X-S10 runs the CLZ logarithm exponent, not the stock shift loop', role='test')
def live_view(camera, guide):
    camera.return_to_shooting()
    _run(camera, SETTLE_INSTRUCTIONS, 'live view to settle')
    thunk = camera.symbols['FM_logarithmExponent']
    routine = camera.symbols['s53c_logarithm32']
    loop = routine + LOOP
    native = camera.board.native
    start, before = camera.board.virtual_ticks, camera.board.instructions
    native.watch_pcs(sorted((routine, thunk, loop)))
    _run(camera, WATCH_INSTRUCTIONS, 'watched live view')
    rows = [row for row in json.loads(native.pc_entries())
            if row['pc'] in (routine, thunk, loop) and row['tick'] >= start]
    native.watch_pcs([])
    entered = {row['pc'] for row in rows}
    with guide.step('Settled live view runs FM_logarithmExponent'):
        assert camera.mode() == camera.catalog.modes['record'], camera.mode()
        assert routine in entered, rows
        assert thunk in entered, rows
    with guide.step('The stock shift loop of s53c_logarithm32 does not run'):
        assert loop not in entered, rows
    guide.report['live_view_speedups'] = dict(
        routine=routine, thunk=thunk, stock_loop=loop, entries=rows,
        ticks=camera.board.virtual_ticks - start, guest_instructions=camera.board.instructions - before,
        limits='First-entry PC watch in the emulator; no physical camera timing claim')
