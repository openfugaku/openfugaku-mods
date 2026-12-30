"""Who builds a film stage on each EXR II body, from its stock image: three capture callers, which
still_options.c gives the still's look, and two live view callers, which it must leave alone."""
from pathlib import Path
import re

import numpy as np
import pytest

from decomp.tools import mod_port

BUILDER = 'record_stage_submit_primary_request_helper_3'
CAPTURE = {'record_publish_scan_configuration', 'record_stage_submit_primary_request',
           'record_stage_submit_secondary_request'}
LIVE_VIEW = {'dcfu_import_scan_record', 's53c_submit_scan_request'}
BODIES = ('xe2s-111', 'xe2-411', 'x100t-111', 'x30-103')
LONGEST_CALLER = 0x480


def branches(stocks, target):
    """Addresses of every ARM branch to TARGET, and of every word that holds it."""
    calls, pointers = [], []
    for stock in stocks:
        data = stock['data']
        words = np.frombuffer(data[:len(data) & ~3], '<u4')
        addresses = stock['base'] + 4 * np.arange(len(words), dtype=np.int64)
        offsets = (words & 0xffffff).astype(np.int64)
        offsets = 4 * np.where(offsets & 0x800000, offsets - 0x1000000, offsets)
        branch = ((words >> 25) & 7 == 5) & (words >> 28 != 15) & (addresses + 8 + offsets == target)
        calls += addresses[branch].tolist()
        pointers += addresses[words == target].tolist()
    return calls, pointers


@pytest.mark.parametrize('column, body', [('x70_address', 'xe2s-111')] + [('other_address', body) for body in BODIES])
def test_five_callers_build_a_film_stage(column, body):
    _, stocks, rows, _ = mod_port.load_target(body)
    if column == 'x70_address':
        maps = mod_port.maps
        stocks = [dict(base=base, data=data) for base, data in maps.registry.regions(maps.registry.load('x70-110'))]
    entries = {name: int(rows[name][column], 0) for name in (*CAPTURE, *LIVE_VIEW)}
    calls, pointers = branches(stocks, int(rows[BUILDER][column], 0))
    callers = [max((entry, name) for name, entry in entries.items() if entry <= call) for call in calls]
    assert all(call - entry < LONGEST_CALLER for call, (entry, _) in zip(calls, callers)), 'Another stock caller'
    assert sorted(name for _, name in callers) == sorted(CAPTURE | LIVE_VIEW)
    assert not pointers, 'The builder is also called through a pointer'


def test_only_the_capture_callers_are_hooked():
    hooks = [hook for source in Path(__file__).parents[1].rglob('*.c')
             for hook in re.findall(r'FM_HOOK_CALL\(\s*(\w+),\s*(\w+),\s*\d+,\s*(\w+)\s*\)', source.read_text())
             if BUILDER in hook[:2]]
    assert sorted(hooks) == sorted((caller, BUILDER, 'serialize_still') for caller in CAPTURE)
