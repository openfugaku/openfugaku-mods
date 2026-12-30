"""Host check of the X-Processor 4 live colour publication (xp4/publish.c), and broken variants it must reject."""
from pathlib import Path
import shutil
import subprocess

import pytest

HERE = Path(__file__).resolve().parent
FILMS = HERE.parents[2]
SOURCE = HERE.parent / 'publish.c'

HOOK = '''#define FM_HOOK_ENTRY_ARGS(target, handler)
#define FM_ENTRY_ARGS_STOCK(handler, type) film_live_publish_stock
void film_live_publish_stock(unsigned int, unsigned int);
'''
BROKEN = {
    'stock words overwritten': ('live_colour_blocks + block * BLOCK_BYTES', 'live_colour_blocks + 0 * block'),
    'switching off republishes nothing': ('stages |= POLICY_STAGES', 'stages |= 0'),
    'no movie rule': ('*live_params_movie_cache == 1 ? 0 : ', ''),
    'the LUT of a spare block': ('(stages & ~(STAGE_LUT | STAGE_AXES))', 'stages'),
    'the enable words left out': (' | STAGE_WHITE_BALANCE;', ';'),
    'the service publishes into an unfinished build': (' && !live_colour_changed', ''),
    'overlapping publications are not repeated': ('__sync_fetch_and_or(&again, stages);', '(void)turn;'),
    'the service never asks': ('live_colour_due = 1;', 'live_colour_due = 0;'),
}


def run(source, directory):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('host C compiler unavailable')
    (directory / 'fm_hook.h').write_text(HOOK)
    (directory / 'x70mod.h').write_text('')
    (directory / 'publish.c').write_text(source.replace('void film_live_publish_stock(void);\n', ''))
    (directory / 'live_policy.c').write_text((FILMS / 'live-policy/live_policy.c').read_text())
    executable = directory / 'publish'
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-DXPP_LIVE_COLOR_BASE=0xfff68000u', '-DX70_SHARED=',
                    f'-I{directory}', f'-I{FILMS}/live-policy/include', f'-I{FILMS}/live-preview/include',
                    str(directory / 'publish.c'), str(directory / 'live_policy.c'), str(HERE / 'publish_check.c'),
                    '-o', str(executable)], check=True)
    return subprocess.run([str(executable)], capture_output=True, text=True, timeout=20)


def test_publication(tmp_path):
    result = run(SOURCE.read_text(), tmp_path)
    assert result.returncode == 0 and result.stdout == 'ok\n', result.stderr


@pytest.mark.parametrize('name', BROKEN)
def test_a_broken_publication_is_rejected(name, tmp_path):
    old, new = BROKEN[name]
    source = SOURCE.read_text()
    assert source.count(old) == 1
    result = run(source.replace(old, new), tmp_path)
    assert result.returncode != 0, result.stdout
