"""Every AArch64 body's session arena (lib/memory, `shared_session_bytes`) holds its event log and the
work state beside it. A refused reservation only drops log records, so nothing else would notice."""
import json
from pathlib import Path
import re

import pytest

from decomp.mods.lib.log import ring

MODS = Path(__file__).resolve().parents[3]
HEADER = (MODS / 'lib/log/include/fm_log.h').read_text()
CORES = int(re.search(r'define FM_LOG_CORES (\d+)u', HEADER)[1])
TASKS = int(re.search(r'FM_LOG_TASKS = (\d+)', HEADER)[1])
POINTER_BYTES = 8
# struct FM_WorkState and two words per FM_Work item (lib/work), for over a hundred items.
WORK_STATE_BYTES = 1024
TARGETS = {path.stem: target for path in sorted((MODS / 'targets').glob('*.json'))
           if (target := json.loads(path.read_text())).get('arch') == 'aarch64'
           and 'shared_session_bytes' in target}


@pytest.mark.parametrize('name', TARGETS)
def test_session_arena_holds_the_log_and_work_state(name):
    target = TARGETS[name]
    log = (ring.HEADER.size + target['log_ring_capacity'] * ring.RECORD.size
           + CORES * (TASKS + 1) * POINTER_BYTES)
    assert log + WORK_STATE_BYTES <= target['shared_session_bytes']
