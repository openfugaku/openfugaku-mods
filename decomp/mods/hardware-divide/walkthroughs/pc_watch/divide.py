"""Stock 64-bit divides with 32-bit operands run the hardware UDIV of FM_hardwareDivide64, and return right.

hardware-divide has no settings and draws nothing, so the guide observes its one hook through settled live view,
where exposure code divides all the time. lib/stock-routines/exr2 replaces the first word of stock __aeabi_uldivmod
(the target's stock_aeabi_uldivmod, `cmp r3, #0`) with an ARM branch to FM_hardwareDivide64. When both high words are
0 and the divisor is not, the thunk switches to Thumb, divides with UDIV and takes the remainder with MLS; every other
input replays `cmp r3, #0` and continues in stock.

The guide reads the patched stock word, which must branch to FM_hardwareDivide64, and checks the thunk's words it
watches. It then watches, through a stretch of settled live view:
- stock_aeabi_uldivmod's entry and FM_hardwareDivide64's entry, which must both run;
- the thunk's MLS, where r0 holds the numerator, r1 the UDIV quotient and r2 the divisor;
- the instruction after it, where r2 holds the remainder;
- the slow path's replayed `cmp r3, #0`, which only inputs the thunk does not take reach.
The board records the registers of each watched instruction's first run on each processor, so every processor that
took the fast path gives one divide, which must equal exact integer division. The equivalence of the two paths for
676 inputs is the Cortex-A7 harness's (tests/test_divide_xt30.py), and the X-S10 target facts are
tests/test_xs10_target.py's; this guide shows the patched path runs on the camera's processors and returns right.
The guide uses the board's PC watch, as the X-S10 live-view-speedups and eye-sensor-delay guides do."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.named_checks import Checks

# FM_hardwareDivide64 (lib/stock-routines/exr2/divide.S): the watched instructions and their words.
MLS = (0x20, 0x0212fb01)            # Thumb mls r2, r1, r2, r0
AFTER = (0x24, 0x4608, 2)           # Thumb mov r0, r1: a halfword
SLOW = (0x2c, 0xe3530000)           # ARM cmp r3, #0, replayed for the inputs the thunk does not take
SETTLE_INSTRUCTIONS = 200_000_000   # live view before the watch starts
WATCH_INSTRUCTIONS = 400_000_000    # live view watched


def _run(camera, instructions, description):
    end = camera.board.instructions + instructions
    camera.wait_until(lambda: camera.board.instructions >= end, description, instruction_limit=2 * instructions)


def _branch_target(address, word):
    """Where an ARM `b` (condition AL) at `address` goes, or None for another instruction."""
    if word >> 24 != 0xea:
        return None
    offset = word & 0xffffff
    if offset & 0x800000:
        offset -= 1 << 24
    return (address + 8 + 4 * offset) & 0xffffffff


@walkthrough('Live view divides through FM_hardwareDivide64, and each divide returns the exact result', role='test')
def divide(camera, guide):
    camera.return_to_shooting()
    stock = camera.stock_address('stock_aeabi_uldivmod')
    thunk = camera.mod_address('FM_hardwareDivide64')
    mls, after, slow = thunk + MLS[0], thunk + AFTER[0], thunk + SLOW[0]
    with guide.step('Stock __aeabi_uldivmod branches to FM_hardwareDivide64'):
        word = camera.u32(stock)
        assert _branch_target(stock, word) == thunk, (hex(stock), hex(word), hex(thunk))
        assert camera.u32(mls) == MLS[1], hex(camera.u32(mls))
        assert int.from_bytes(camera.read(after, AFTER[2]), 'little') == AFTER[1]
        assert camera.u32(slow) == SLOW[1], hex(camera.u32(slow))
    _run(camera, SETTLE_INSTRUCTIONS, 'live view to settle')
    watched = (stock, thunk, mls, after, slow)
    native = camera.board.native
    start, before = camera.board.virtual_ticks, camera.board.instructions
    native.watch_pcs(sorted(watched))
    _run(camera, WATCH_INSTRUCTIONS, 'watched live view')
    rows = [row for row in json.loads(native.pc_entries()) if row['pc'] in watched and row['tick'] >= start]
    native.watch_pcs([])
    entered = {row['pc'] for row in rows}
    by_core = {}
    for row in rows:
        by_core.setdefault(row['core'], {})[row['pc']] = row['arguments']
    divides = []
    for core, seen in sorted(by_core.items()):
        if mls in seen and after in seen:
            numerator, quotient, divisor, _ = seen[mls]
            again, same, remainder, _ = seen[after]
            divides.append(dict(core=core, numerator=numerator, divisor=divisor, quotient=quotient,
                                remainder=remainder, same_call=(again, same) == (numerator, quotient)))
    slow_inputs = [dict(core=core, arguments=seen[slow]) for core, seen in sorted(by_core.items()) if slow in seen]
    with guide.step('Settled live view calls the patched divide'):
        assert camera.mode() == camera.catalog.modes['record'], camera.mode()
        assert stock in entered, rows
        assert thunk in entered, rows
    checks = Checks(guide)
    with guide.step('Each processor\'s first hardware divide returns the exact quotient and remainder'):
        calls = [call for call in divides if call['same_call']]
        assert calls, divides
        for call in calls:
            numerator, divisor, quotient, remainder = (call[key] for key in
                                                       ('numerator', 'divisor', 'quotient', 'remainder'))
            exact = None not in (numerator, divisor) and divisor != 0 and (quotient, remainder) == divmod(
                numerator, divisor)
            checks.check(f'processor {call["core"]}: {numerator} / {divisor} = {quotient} remainder {remainder}',
                         exact, **call)
        checks.require()
    with guide.step('Only inputs the thunk does not take reach the stock path'):
        for call in slow_inputs:
            low, high, divisor, divisor_high = call['arguments']
            known = None not in (low, high, divisor, divisor_high)
            words = (f'{high:#x}:{low:#x} by {divisor_high:#x}:{divisor:#x}' if known
                     else str(call['arguments']))
            checks.check(f'processor {call["core"]}: stock divides {words}',
                         known and bool(high or divisor_high or divisor == 0), **call)
        checks.require()
    guide.report['hardware_divide'] = dict(
        stock=stock, thunk=thunk, stock_word=word, entries=rows, divides=divides, slow_inputs=slow_inputs,
        ticks=camera.board.virtual_ticks - start, guest_instructions=camera.board.instructions - before,
        limits='First run of each watched instruction on each processor, in the emulator; no physical camera timing')
