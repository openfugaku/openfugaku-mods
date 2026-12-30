"""Loss, token and cancellation behavior under the production X-T20 switches."""
from pathlib import Path

import pytest

from decomp.mods.lib.cardio.tests.test_host_guarded import build_harness


@pytest.fixture(scope='module')
def harness():
    return build_harness(Path(__file__).parent / 'host_guarded/xt20_target.h')


@pytest.mark.parametrize('case', (
    'task-issue', 'zero-handle', 'foreign-handle', 'zero-budget', 'lost-open', 'gates',
    'lost-latch', 'checked-write', 'append-probe-reopen', 'exec-gate', 'many-completed', 'owned-batch', 'range-batch',
    'ota-batch',
    'settled-quiet', 'protect-continuation',
    'global-continuation', 'continuation-idle-stale', 'continuation-idle-malformed',
    'continuation-active-unknown', 'continuation-active-malformed', 'continuation-predecessor',
    'continuation-stamp-order', 'continuation-failure', 'continuation-absent', 'continuation-unobserved',
    'continuation-lost-restart', 'continuation-epoch', 'continuation-admission-race', 'continuation-other-gates',
    'continuation-competing-admission',
    'blocked-worker', 'queued-abandon', 'queued-media-replaced',
    'submitted-abandon', 'submitted-media-replaced',
    'delete-worker', 'delete-queued-abandon', 'delete-queued-media-replaced',
    'delete-submitted-abandon', 'delete-submitted-media-replaced',
    'delete-submitted-media-absent', 'delete-timeout',
    'session-write', 'session-read', 'session-checkpoint', 'session-checkpoint-foreign',
    'session-bulk', 'session-foreign',
    'session-medium', 'session-quiesce', 'session-close-budget', 'session-lost-dma',
    'session-short-first', 'session-lost-seek',
    'session-parked-abandon', 'session-running-abandon', 'session-queued-resume-abandon',
    'session-stale-resume', 'session-lost-close',
    'list-times', 'list-plain-guard', 'list-restart',
    'list-folders', 'list-folder-selection', 'list-skip-metadata', 'list-folder-capacity',
))
def test_xt20_guarded_request(harness, case):
    import subprocess
    subprocess.run([str(harness), case], check=True)

