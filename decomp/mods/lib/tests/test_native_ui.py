"""Generated data hooks retain their declared reader phase."""
import sys
from pathlib import Path

import pytest

from decomp.mods.lib.native_ui import StockSite, word_hook


class Firmware:
    def u32(self, address):
        assert address == 0x1000
        return 0x2000


def test_word_hook_emits_phase_and_target_metadata_for_data():
    assembly, guards = [], []
    word_hook(Firmware(), assembly, guards, 'test', StockSite('node', 24, 0x1000),
              'replacement', 0x2000, target_offset=32, phase='startup')
    assert '.pushsection .x70mod.hook_phases,"a"' in assembly
    assert '.word .Ltest_word_1000, FM_PHASE_STARTUP' in assembly
    assert '.word .Ltest_word_1000, node+0x20' in assembly
    assert guards[0]['address'] == '0x1000'


def test_instruction_word_has_no_data_phase():
    assembly = []
    word_hook(Firmware(), assembly, [], 'test', StockSite('instruction', 0, 0x1000),
              '0x1234', 0x2000)
    assert not any('.x70mod.hook_phases' in row for row in assembly)


def test_unknown_data_phase_is_rejected():
    with pytest.raises(ValueError, match='Invalid data hook phase'):
        word_hook(Firmware(), [], [], 'test', StockSite('node', 24, 0x1000),
                  'replacement', 0x2000, phase='unknown')
