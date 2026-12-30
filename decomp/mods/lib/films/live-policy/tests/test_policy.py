"""Registration failures and arbitration using the actual shared C registry."""
from pathlib import Path
import shutil
import subprocess

import pytest


def test_live_policy_registration_and_priority(tmp_path):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('host C compiler unavailable')
    films = Path(__file__).resolve().parents[2]
    executable = tmp_path/'live-policy'
    subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-I'+str(films/'live-policy/include'), '-I'+str(films.parents[1]/'include'),
                    str(films/'live-policy/live_policy.c'), str(Path(__file__).with_name('policy_test.c')),
                    '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
