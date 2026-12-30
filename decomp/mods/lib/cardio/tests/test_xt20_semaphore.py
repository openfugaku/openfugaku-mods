"""Finite real-kernel contention: the owned worker issues, so the shared timer goes on."""
from copy import deepcopy
from dataclasses import replace
import hashlib
import json
import os
from pathlib import Path
import struct
import time

import pytest

from decomp.tools import mod_ninja_xpp
from decomp.tools.ninja_artifacts import clone_generation
from tools import firmware_registry as registry
from tools.sd_boot import xpp_audit_run as audit, xpp_mods

GRAPH = os.environ.get('FUJIMOD_XT20_GRAPH_TEST') == '1'
HERE = Path(__file__).parent
ROOT = registry.ROOT
PROBE = HERE / 'xt20-semaphore-probe'


REQUEST = mod_ninja_xpp.Request((PROBE,), target='xt20-211', bare_image=True)


def manual_focus(definition, assets):
    """Physical focus-selector input at boot; no firmware RAM or code patch."""
    from fujimod.emulator.board import make_board
    devices = deepcopy(definition.devices)
    gpio = next(node['model'] for node in devices['nodes'] if node['name'] == 'gpio')
    gpio['inputs'][10] = (gpio['inputs'][10] & ~(1 << 9)) | (1 << 10)
    return make_board(replace(definition, devices=devices), assets)


@pytest.mark.skipif(not GRAPH, reason='set FUJIMOD_XT20_GRAPH_TEST=1')
@pytest.mark.ninja_build(REQUEST)
@pytest.mark.slow
@pytest.mark.timeout(1800, method='thread')
def test_native_semaphore_overlap_keeps_timer_available(tmp_path):
    entry = registry.load('xt20-211')
    assert registry.file_sha256(registry.source_path(entry)) == entry['source']['sha256']
    generation = mod_ninja_xpp.build(REQUEST, jobs=4)
    build = clone_generation(generation, tmp_path / 'build')
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(row['available'] for row in manifest['availability']), manifest['availability']
    linked = {row['name'] for row in manifest['mods']}
    assert 'lib-cardio/xpp/worker' in linked
    xpp_mods.compose_card('xt20-211', build, tmp_path / 'sd-card')
    selected = audit.existing_card(tmp_path / 'sd-card')
    observations = []
    key_scans = []

    class Observed(audit.Session):
        def on_trace_entry(self, core, pc):
            if pc == 0xc8cc40:
                key_scans.append(self.clock())
            else:
                native = self.board.native
                if native.reg_read(core, audit.REGS[0]) == 0x47:
                    thread = self.current_thread(core)
                    observations.append(dict(instructions=self.clock(), core=core,
                        timeout=native.reg_read(core, audit.REGS[1]),
                        pc=hex(pc),
                        task=audit.thread_name(lambda a, n: bytes(self.board.read_memory(a, n, 0)), thread)))
            # Entry observations only; do not instrument every unrelated
            # semaphore call or add return breakpoints to hot scan paths.

    session = Observed(selected, persistent=False, board_factory=manual_focus,
        trace_sites={'allocator-take': '0x966c34', 'key-scan': '0xc8cc40'})

    def word(name):
        return struct.unpack('<I', session.board.native.physical_inspect(selected.symbols[name], 4))[0]

    def run_until(predicate, budget):
        for _ in range(budget // 10_000_000):
            if predicate():
                return True
            session.run(10_000_000)
            assert session.failure is None, session.failure
            assert word('FM_probe_error') == 0
        return bool(predicate())

    started = time.monotonic()
    report = dict(status='running', limits=[
        'Deliberate finite native semaphore contention, not a camera hang reproduction.',
        'Physical MF selector and S1/S2 GPIO inputs; no RAM patch, callee stub, or lost-request injection.',
    ])
    def milestone(phase):
        report.update(phase=phase, instructions=session.clock(),
            kernel_ticks=struct.unpack('<I', session.board.native.physical_inspect(0x5c56c, 4))[0],
            timer_ticks=word('FM_probe_timer_ticks'), key_scans=len(key_scans),
            pcs=session.pcs(), cpsr=[session.board.native.reg_read(core, audit.CPSR_JSON) for core in range(2)],
            hold_ms=[word('FM_probe_acquired_ms'), word('FM_probe_released_ms')])
        (tmp_path / 'progress.json').write_text(json.dumps(report, indent=2) + '\n')
    try:
        assert run_until(lambda: word('FM_probe_acquired'), 2_000_000_000)
        milestone('acquired')
        assert not word('FM_probe_released')
        session.gpio(audit.S1, False)
        session.run(20_000_000)
        session.gpio(audit.S2, False)
        def blocked():
            return (any(row['task'] == 'FM_CARDIO' and row['timeout'] == 0xffffffff
                        and row['pc'] == '0x966c34' for row in observations)
                    and any('dcfcc' in (row['task'] or '').lower() and row['timeout'] == 0xffffffff
                            and row['pc'] == '0x966c34' for row in observations))
        assert run_until(blocked, 800_000_000), observations
        milestone('both-native-allocator-paths')
        assert word('FM_probe_still_names') and not word('FM_probe_released')
        before = dict(timer=word('FM_probe_timer_ticks'), keys=len(key_scans), instructions=session.clock())
        session.run(120_000_000)
        after = dict(timer=word('FM_probe_timer_ticks'), keys=len(key_scans), instructions=session.clock())
        assert not word('FM_probe_released')
        report.update(before=before, after=after, issued=word('FM_probe_issued'))
        milestone('contention-window')
        assert after['timer'] > before['timer'] and after['keys'] > before['keys']
        assert word('FM_probe_issued') == 1
        session.gpio(audit.S2, True)
        session.gpio(audit.S1, True)
        assert run_until(lambda: word('FM_probe_released'), 3_000_000_000)
        assert word('FM_probe_give_status') == 0
        milestone('released')
        assert run_until(lambda: word('FM_probe_issued'), 500_000_000)
        session.run(400_000_000)
        # The worker path remains usable throughout contention and recovers.
        assert word('FM_probe_timer_ticks') > after['timer']
        data = bytes(session.board.native.card_read('sd', 'FUJIMOD/CONTEND.TXT'))
        assert data == bytes(ord('A') + i % 26 for i in range(64))
        tree = json.loads(session.board.native.card_tree('sd'))
        def photo_paths(node):
            # Any string naming a DCIM JPEG, wherever the tree places it.
            if isinstance(node, dict):
                for value in node.values():
                    yield from photo_paths(value)
            elif isinstance(node, list):
                for value in node:
                    yield from photo_paths(value)
            elif isinstance(node, str) and 'DCIM' in node.upper() and node.upper().endswith('.JPG'):
                yield node
        photos = sorted(set(photo_paths(tree)))
        assert photos, tree
        jpeg = bytes(session.board.native.card_read('sd', photos[-1]))
        assert len(jpeg) > 20 and jpeg[:2] == b'\xff\xd8' and jpeg[-2:] == b'\xff\xd9'
        report.update(status='passed', file_sha256=hashlib.sha256(data).hexdigest(),
                      photos=tree, jpeg=dict(path=photos[-1], bytes=len(jpeg), sha256=hashlib.sha256(jpeg).hexdigest()))
    finally:
        if report['status'] == 'running':
            report['status'] = 'failed'
        milestone(report.get('phase', 'failed'))
        report.update(seconds=round(time.monotonic() - started, 3), failure=session.failure,
            instructions=session.clock(), take_calls=observations,
            timer_ticks=word('FM_probe_timer_ticks'), key_scans=len(key_scans),
            hold_ms=[word('FM_probe_acquired_ms'), word('FM_probe_released_ms')],
            tokens=list(struct.unpack('<16I', session.board.native.physical_inspect(0x9c054c, 64))),
            build_sha256=hashlib.sha256((build / 'manifest.json').read_bytes()).hexdigest())
        (tmp_path / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
        session.board.close()
