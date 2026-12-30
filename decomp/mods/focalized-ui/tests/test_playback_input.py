"""Run the production MENU entry profile on ARM without a GPU."""
import json
from pathlib import Path
import struct

import pytest

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]

from decomp.mods.lib.tests import modtest
from elftools.elf.elffile import ELFFile
from tools import firmware_registry
from tools.emulator.prepare.harness import FirmwareHarness

PROBE = MOD / "tests/input-profile-probe"
# Stock's control-lock hold: frame_policy (0x00cb05d8) timer_c5bc[15], set
# while stock's MENU/OK press in REC waits to lock the controls.
KEY_LOCK_TIMER = 0xcb05d8 + 0xc5bc + 15 * 4


def test_playback_menu_entry_profile():
    build = modtest.runtime(PROBE)
    with (build / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        entry = next(symbol["st_value"] for symbol in
                     elf.get_section_by_name(".symtab").iter_symbols()
                     if symbol.name == "Focalized_inputProfileProbeEnters")
        section = next(section for section in elf.iter_sections()
                       if section["sh_addr"] <= entry < section["sh_addr"] + section["sh_size"])
        payload = (section["sh_addr"], section.data())
    harness = FirmwareHarness(firmware="x70-110", sections=("section4", "section5"),
                              ram_fixture=(), payloads=(payload,))
    try:
        # Public focus enum: shooting, stock screen, rail, content, playback.
        for hold in (0, 1):
            harness.board.write_memory(KEY_LOCK_TIMER, struct.pack("<I", hold))
            for focus in range(5):
                for key in (1, 5, 9, 49):
                    for phase in (0, 0x40, 0x80):
                        # MENU/OK opens over playback on its press, over the
                        # shooting display on its release while stock's hold
                        # runs; an open stock menu is taken over at
                        # registration instead.
                        expected = key == 1 and (focus == 4 and phase == 0 or
                                                 focus == 0 and phase == 0x80 and hold)
                        result = harness.call(entry, (key, phase, focus))
                        assert result["returned"], result
                        assert result["return_value"] == int(expected), (key, phase, focus, hold, result)
    finally:
        harness.board.close()


# Each offset fact and the stock instruction that proves it on each body: the
# movw r2 of the offset, after a movw/movt of frame_policy's address into r3.
# Key lock: ui_cancel_timer15. Q edit: ui_machine_70_action_511, which sets
# the word. Playback busy: the ldrd of cat_bits[2] at X70 0x008fa2f8 and its
# identical pairs.
OFFSET_WITNESSES = {
    (MOD, 'focalized_ui_key_lock_timer_offset'):
        {'x70-110': 0x0103c9f0, 'xe2s-111': 0x01060c2c, 'xe2-411': 0x01051fcc},
    (MOD, 'focalized_ui_q_edit_offset'):
        {'x70-110': 0x00fd58e0, 'xe2s-111': 0x00ffb1d8, 'xe2-411': 0x00fec578},
    (MOD, 'focalized_ui_playback_busy_offset'):
        {'x70-110': 0x008fa2f8, 'xe2s-111': 0x008f9700, 'xe2-411': 0x008f9628},
    (ROOT / 'decomp/mods/lib/menu-driver', 'menu_driver_playback_busy_offset'):
        {'x70-110': 0x008fa2f8, 'xe2s-111': 0x008f9700, 'xe2-411': 0x008f9628},
}
FRAME_POLICY = {'x70-110': 0x00cb05d8, 'xe2s-111': 0x00cd16a0, 'xe2-411': 0x00cc89a0}


def movw_value(word, register):
    assert word & 0xfff0f000 == 0xe3000000 | register << 12, hex(word)
    return word >> 4 & 0xf000 | word & 0xfff


@pytest.mark.parametrize(('owner', 'fact', 'firmware'), [
    (owner, fact, path.stem) for (owner, fact) in OFFSET_WITNESSES
    for path in sorted((owner / 'target-facts').glob('*.json'))])
def test_offset_fact_is_the_one_stock_uses(owner, fact, firmware):
    """A stock structure offset taken from another body's header reads or writes another word."""
    witnesses = OFFSET_WITNESSES[owner, fact]
    assert firmware in witnesses, f'Find the stock instruction that proves {fact} on {firmware}'
    address = witnesses[firmware]
    code = next(data[address - 16 - base:][:20]
                for base, data in firmware_registry.mapped_regions(firmware_registry.load(firmware))
                if base <= address < base + len(data))
    words = struct.unpack('<5I', code)
    low = [w for w in words[:4] if w & 0xfff0f000 == 0xe3003000]
    high = [w for w in words[:4] if w & 0xfff0f000 == 0xe3403000]
    assert len(low) == len(high) == 1, [hex(w) for w in words]
    assert movw_value(low[0], 3) | movw_value(high[0] & ~0x00400000, 3) << 16 == FRAME_POLICY[firmware]
    offset = words[4]
    facts = json.loads((owner / f'target-facts/{firmware}.json').read_text())['facts']
    assert facts[fact]['value'] == movw_value(offset, 2)
