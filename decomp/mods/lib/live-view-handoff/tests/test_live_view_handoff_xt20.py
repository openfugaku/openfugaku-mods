"""Exercise the XPP frame dispatch through its isolated ARM callback."""

from pathlib import Path
import struct

import pytest

from decomp.mods.lib.live_view_handoff.tests.arm_probe import build_probe, isolated_routine
from tools import firmware_registry as registry

HERE = Path(__file__).resolve().parent
MODS = registry.ROOT / 'decomp/mods'
CALLER = 0x12340
STOCK_FRAME = 0x03000000
PRIVATE_FRAME = 0x03100000


@pytest.fixture(scope='module', params=('both', 'presenter', 'painter', 'observer', 'none'))
def handoff_kernel(request, tmp_path_factory):
    mode = request.param
    image, symbols = build_probe(
        tmp_path_factory.mktemp('live-view-handoff-' + mode),
        (HERE.parent / 'xpp/handoff.c', MODS / 'lib/event/dispatch.c', HERE / 'handoff_probe.c'),
        (MODS / 'include', HERE.parent / 'include'),
        events=('FM_XppLiveViewObserved', 'FM_XppLiveViewStream', 'FM_XppLiveViewGrayAsked'),
        extra_flags=(f'-I{MODS / "lib/event/include"}', f'-DXPP_PEAKING_CALLER_RETURN={CALLER}', '-DFM_STOCK_WORD_lv_display_prepare=0xe92d4010',
                 f'-DPROBE_PRESENTER={int(mode in ("both", "presenter"))}',
                 f'-DPROBE_OBSERVER={int(mode in ("both", "observer"))}',
                 f'-DPROBE_PAINTER={int(mode in ("both", "painter"))}'),
        entry='probe_handoff', symbols={'lv_display_prepare': 0x10000},
    )
    return mode, image, symbols


def call(harness, symbols, caller, should_present):
    stack_args = harness.alloc(24, align=4)
    harness.write(stack_args, struct.pack('<6I', caller, int(should_present), STOCK_FRAME, PRIVATE_FRAME, 0, 0))
    result = harness.call(symbols['probe_handoff'], (stack_args + 4,), max_instructions=1000, inject_interrupts=False)
    assert result['returned'] and not result['failure'], result
    assert result['return_value'] == 0
    return struct.unpack('<6I', harness.read(stack_args, 24))[2:]


def test_only_checked_caller_dispatches(handoff_kernel):
    _, image, symbols = handoff_kernel
    with isolated_routine(image) as harness:
        assert call(harness, symbols, CALLER + 4, True) == (STOCK_FRAME, PRIVATE_FRAME, 0, 0)


@pytest.mark.parametrize('should_present', (False, True))
def test_painter_observes_presenter_decision(handoff_kernel, should_present):
    mode, image, symbols = handoff_kernel
    with isolated_routine(image) as harness:
        presented = mode in ('both', 'presenter') and should_present
        replaced = presented
        stamp = (2 if presented else 1) if mode in ('both', 'painter') else 0
        observed = 0
        if mode in ('both', 'observer'):
            observed = (32 if replaced else 31) if presented else (22 if replaced else 21)
        assert call(harness, symbols, CALLER, should_present) == (
            PRIVATE_FRAME if presented else STOCK_FRAME, PRIVATE_FRAME, stamp, observed,
        )
