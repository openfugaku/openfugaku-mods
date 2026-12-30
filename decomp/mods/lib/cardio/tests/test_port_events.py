"""Port checks link the event ranges declared by the selected libraries."""
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[5]
from decomp.tools import mod_ninja, mod_ninja_check


def test_cardio_event_range_in_port_check(tmp_path):
    source = tmp_path / 'probe'
    source.mkdir()
    # The package names no sources or libraries: probe.c is its source, and the include selects cardio.
    (source / 'mod.json').write_text(json.dumps({'name': 'cardio-event-probe'}))
    (source / 'probe.c').write_text(
        '#include "fm_cardio.h"\nint probe(void) { return FM_Cardio_busy(); }\n')
    out = mod_ninja_check.build(mod_ninja_check.Request((str(source),), target='x30-103'))
    report = mod_ninja.read(out / 'check.json')
    assert report['ok'], report
    # Without this hook a write the SD card refused counts as done (lib/cardio/exr2/refused-writes).
    assert 'retried_write' in {hook['name'] for hook in report['hooks']}
    script = (out / 'check.ld').read_text()
    assert '__start_fm_ev_FM_CardJobCompleted' in script
    assert '__stop_fm_ev_FM_CardJobCompleted' in script
