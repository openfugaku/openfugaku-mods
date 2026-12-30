"""The generated table answers every word it holds and leaves every other word stock's; broken searches are rejected."""
from pathlib import Path
import shutil
import subprocess

import pytest

from decomp.mods.lib.development.headroom import tables

BASE = 0x1000
DRIVER = '''
#include <stdio.h>
#include "headroom_tables.h"
int main(void)
{
    unsigned int i, address, expected;
    for (address = 0xff0; address < 0x1000 + 60 * HEADROOM_WORD_COUNT; address += 4) {
        expected = 7;
        for (i = 0; i < HEADROOM_WORD_COUNT; ++i)
            if (headroom_words[i].address == address) expected = (headroom_words[i].value & 0xfff0u) | 7;
        if (headroom_table_word(address, 7) != expected) return printf("%x\\n", address), 1;
    }
    return 0;
}
'''
BROKEN = {'a word skipped above': ('low = index + 1u', 'low = index + 2u'),
          'a word skipped below': ('high = index;', 'high = index ? index - 1u : 0u;'),
          'an unknown word changed': ('return stock;', 'return 0;')}


def run(count, directory, old='', new=''):
    compiler = shutil.which('cc')
    if compiler is None:
        pytest.skip('host C compiler unavailable')
    offsets = [4 * (i + i // 3 + i * i // 50) for i in range(count)]
    tables.write_tables(directory, {offset: 0x5a00 + 16 * i for i, offset in enumerate(offsets)},
                        masks=dict.fromkeys(offsets, 0xfff0), base=BASE, width_codes=[])
    header = directory / 'headroom_tables.h'
    text = header.read_text()
    assert not old or text.count(old) == 1
    header.write_text(text.replace(old, new) if old else text)
    (directory / 'driver.c').write_text(DRIVER)
    subprocess.run([compiler, '-std=gnu11', '-Wall', str(directory / 'driver.c'), str(directory / 'headroom_tables.c'),
                    '-o', str(directory / 'driver')], check=True, timeout=60)
    return subprocess.run([str(directory / 'driver')], timeout=20).returncode


@pytest.mark.parametrize('count', [1, 2, 3, 89, 90])
def test_every_word(count, tmp_path):
    assert run(count, tmp_path) == 0


@pytest.mark.parametrize('name', BROKEN)
def test_a_broken_search_is_rejected(name, tmp_path):
    assert run(89, tmp_path, *BROKEN[name]) == 1
