"""Focalized UI builds for a second body and refuses only by named, owned inputs.

The rule, not one body's current list: focalized_ui's own sources compile for
xe2s-111, every refusal names its owner and the missing fact or library,
and no refusal comes from focalized_ui's own code. The build manifests and the
bring-up scorecard track which inputs each body still lacks.
"""

import json
from pathlib import Path
import subprocess
import sys

import pytest

ROOT = Path(__file__).resolve().parents[4]


@pytest.mark.requires_mod_image
def test_xe2s_focalized_ui_refuses_only_by_named_library_inputs(tmp_path: Path) -> None:
    # A compile error in focalized_ui's own sources fails the build itself.
    result = subprocess.run(
        [sys.executable, 'decomp/tools/mod.py', 'build', '--target', 'xe2s-111',
         '--mode', 'image', '--mod', 'focalized-ui', '--no-in-place',
         '--out', str(tmp_path / 'mods')],
        cwd=ROOT, capture_output=True, text=True, check=True,
    )
    outputs = [line.removeprefix(prefix).strip()
               for line in result.stdout.splitlines()
               for prefix in ('published ', 'reused ') if line.startswith(prefix)]
    assert outputs, result.stdout + result.stderr
    manifest = json.loads((Path(outputs[-1]) / 'manifest.json').read_text())
    decision = next(item for item in manifest['availability'] if item['name'] == 'focalized-ui')
    assert decision['sources'], 'focalized_ui compiled no sources for xe2s-111'
    for reason in decision['reasons']:
        owner = reason.get('owner')
        assert owner, reason
        assert owner != 'focalized-ui', f'focalized_ui refuses from its own code: {reason}'
        if reason['kind'] == 'symbol':
            assert reason.get('symbol'), reason
        else:
            assert reason['kind'] == 'resource', reason
            assert reason['message'].startswith(owner + ':'), reason
