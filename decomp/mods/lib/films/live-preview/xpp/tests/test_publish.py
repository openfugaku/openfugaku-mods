"""Host check of the X-Processor Pro live color library (xpp/publish.c) around a still, and broken variants it must reject."""
from pathlib import Path
import shutil
import subprocess

import pytest

HERE = Path(__file__).resolve().parent
FILMS = HERE.parents[2]
SOURCE = HERE.parent / 'publish.c'

HOOK = '''#define FM_HOOK_ENTRY_ARGS(target, handler)
static inline void *stock_entry(void (*entry)(void)) { return (void *)entry; }
#define FM_ENTRY_ARGS_STOCK(handler, type) ((__typeof__(type) *)stock_entry(handler##_stock))
'''
# The two ARM register reads, and the stock mask, which the target links as an address.
HOST = {
    '__asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));': 'mpidr = 0;',
    '__asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));': 'cpsr = 0x1f;',
    '__asm__ volatile("mrs %0, cpsr" : "=r"(film_live_last_cpsr));': 'film_live_last_cpsr = 0x1f;',
    'extern const unsigned char colour_unit_live_mask[];': '#define colour_unit_live_mask 0x1ffdfu',
    'extern const unsigned char colour_unit_shadow_bytes[];': '#define colour_unit_shadow_bytes 0x320u',
}
BROKEN = {
    'RAW CONVERSION restores the live colors': (
        'if (*ui_mode != 3 || !still_users) return 0;\n    FM_ENTRY',
        'if ((*ui_mode != 3 && *ui_mode != 4) || !still_users) return 0;\n    FM_ENTRY'),
    'a shot restores nothing': (
        'if (*ui_mode != 3 || !still_users) return 0;\n    FM_ENTRY', 'return 0;\n    FM_ENTRY'),
    'a restore outside a development': (
        'if (*ui_mode != 3 || !still_users) return 0;\n    FM_ENTRY',
        'if (*ui_mode != 3) return 0;\n    FM_ENTRY'),
}


def replaced(source, old, new):
    assert source.count(old) == 1, old
    return source.replace(old, new)


def run(source, directory):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('host C compiler unavailable')
    for old, new in HOST.items():
        source = replaced(source, old, new)
    (directory / 'fm_hook.h').write_text(HOOK)
    (directory / 'x70mod.h').write_text('')
    (directory / 'publish.c').write_text(source)
    (directory / 'live_policy.c').write_text((FILMS / 'live-policy/live_policy.c').read_text())
    executable = directory / 'publish'
    subprocess.run([compiler, '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                    '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
                    '-DX70_SHARED=', f'-I{directory}', f'-I{FILMS}/live-policy/include',
                    str(directory / 'publish.c'), str(directory / 'live_policy.c'), str(HERE / 'publish_check.c'),
                    '-o', str(executable)], check=True)
    return subprocess.run([str(executable)], capture_output=True, text=True, timeout=20)


def test_still_developments(tmp_path):
    result = run(SOURCE.read_text(), tmp_path)
    assert result.returncode == 0 and result.stdout == 'ok\n', result.stderr


@pytest.mark.parametrize('name', BROKEN)
def test_a_broken_restore_is_rejected(name, tmp_path):
    result = run(replaced(SOURCE.read_text(), *BROKEN[name]), tmp_path)
    assert result.returncode == 1, result.stdout + result.stderr
