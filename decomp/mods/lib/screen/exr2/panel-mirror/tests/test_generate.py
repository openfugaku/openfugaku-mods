"""Selected-firmware HDMI ABI generator contract tests."""
from copy import deepcopy
import importlib.util
import json
from pathlib import Path
import sys
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import pytest

from decomp.tools import stock_code
from tools import stock_facts

ROOT = Path(__file__).resolve().parents[7]

GENERATOR_PATH = ROOT / "decomp/mods/lib/screen/exr2/panel-mirror/generate.py"
spec = importlib.util.spec_from_file_location("hdmi_rec_generate", GENERATOR_PATH)
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class HdmiRecAssetGeneratorTests(unittest.TestCase):
    def test_actual_abi_body_mutation_refuses_even_with_updated_map_digest(self):
        assets = generator._load_assets()
        _, _, rows, read = generator._read_rows('xe2-411', assets)
        name = 'display_set_primary_registration'
        row = deepcopy(rows[name])
        entry = int(row['other_address'], 0)
        def changed(address, size):
            result = bytearray(read(address, size))
            if address <= entry < address + size:
                result[entry - address] ^= 1
            return bytes(result)
        row['other_sha256'] = stock_code.range_hash(
            changed, json.loads(row['other_ranges']))
        with self.assertRaisesRegex(generator.StockInputError, 'complete body differs'):
            generator._body('xe2-411', name, row, changed, assets)

    def test_field_check_refuses_changed_root_materialization(self):
        assets = generator._load_assets()
        _, _, rows, read = generator._read_rows('xe2s-111', assets)
        roots = {name: generator._root('xe2s-111', name, rows[name], assets)
                 for name in generator.ROOT_NAMES}
        names = set(generator.ABI_FUNCTIONS) | set(assets['hook_function_pins'])
        bodies = {name: generator._body('xe2s-111', name, rows[name], read, assets)
                  for name in names}
        at = bodies['display_set_primary_registration']['entry'] + 0x10
        def changed(address, size):
            result = bytearray(read(address, size))
            if address <= at < address + size:
                result[at - address] ^= 1
            return bytes(result)
        with self.assertRaisesRegex(generator.StockInputError, 'bound instruction changed'):
            generator._verify_abi_bodies(bodies, changed, roots, assets)

    def test_native_mode_fact_must_match_policy_reader(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'facts.json'
            path.write_text(json.dumps(dict(facts=dict(ui_mode=dict(
                value=0x1024, locator='checked-mode')))))
            with patch.object(stock_facts, 'firmware_file', return_value=path), \
                    self.assertRaisesRegex(generator.StockInputError, 'native mode fact differs'):
                generator._native_mode({'_dir': directory}, dict(root=0x1000, ui_mode_offset=0x20))

    def test_generated_offsets_assemble_for_native_thunk(self):
        from elftools.elf.elffile import ELFFile
        proof = generator._proof('xe2-411', generator._load_assets())
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            (path / 'hdmi_rec_abi.generated.h').write_text(generator._header(proof))
            source = path / 'offsets.S'
            source.write_text('#include "hdmi_rec_abi.generated.h"\n.syntax unified\n.arm\n.text\n'
                              '.word FUJIMOD_HDMI_REC_THROUGH_4002_RESUME_OFFSET\n')
            result = subprocess.run([generator.mod_symbols.build.CC, '-marm', '-c', str(source),
                                     '-o', str(path / 'offsets.o')], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            with (path / 'offsets.o').open('rb') as stream:
                self.assertEqual(ELFFile(stream).get_section_by_name('.text').data(), b'\x88\x02\x00\x00')

    def test_refuses_native_table_load_that_reads_the_key(self):
        assets = generator._load_assets()
        firmware_id = "xe2-411"
        _, _, rows, read = generator._read_rows(firmware_id, assets)
        body = generator._body(
            firmware_id, "display_build_hardware_configuration",
            rows["display_build_hardware_configuration"], read, assets)
        mutated_address = body["entry"] + 0x64

        def key_load_read(address, size):
            data = bytearray(read(address, size))
            if address <= mutated_address and mutated_address + 4 <= address + size:
                offset = mutated_address - address
                word = int.from_bytes(data[offset:offset + 4], "little")
                data[offset:offset + 4] = (word & ~0xfff).to_bytes(4, "little")
            return bytes(data)

        with self.assertRaisesRegex(generator.StockInputError,
                                    "source native table load/store sequence changed"):
            generator._table_contract(firmware_id, body, key_load_read, assets,
                                      assets["follow_request"])

    def test_refuses_changed_pinned_body(self):
        assets = deepcopy(generator._load_assets())
        assets["hook_function_pins"]["operation_start_through_4002"]["xe2-411"]["sha256"] = "0" * 64
        with self.assertRaisesRegex(generator.StockInputError, "complete body differs"):
            generator._proof("xe2-411", assets)

    def test_refuses_changed_root_binding(self):
        assets = deepcopy(generator._load_assets())
        assets["root_pins"]["xe2s-111"]["display_runtime_bank"] += 4
        with self.assertRaisesRegex(generator.StockInputError, "selected root differs"):
            generator._proof("xe2s-111", assets)

    def test_refuses_changed_fixed_follow_request(self):
        assets = deepcopy(generator._load_assets())
        assets["follow_request"][0] += 1
        with self.assertRaisesRegex(generator.StockInputError, "follow request differs"):
            generator._proof("xe2-411", assets)

    def test_refuses_input_change_during_generation(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            with patch.object(generator, "_input_snapshot", side_effect=[{"input": "before"},
                                                                          {"input": "after"}]), \
                    patch.object(generator, "_proof", return_value={"firmware_id": "xe2-411"}):
                with self.assertRaisesRegex(generator.StockInputError, "changed during generation"):
                    generator.generate(out, "xe2-411")
            self.assertFalse((out / "hdmi_rec_abi.generated.json").exists())
            self.assertFalse((out / "hdmi_rec_abi.generated.h").exists())


@pytest.mark.parametrize("firmware_id", sorted(generator.TARGETS))
def test_generated_hdmi_abi_and_follow_packet(firmware_id, tmp_path):
    inputs = generator.generate(tmp_path, firmware_id)
    header = (tmp_path / "hdmi_rec_abi.generated.h").read_text()
    proof = json.loads((tmp_path / "hdmi_rec_abi.generated.json").read_text())

    assert proof["firmware_id"] == firmware_id
    assert proof["proof_kind"] == (
        "checked-source-contract" if firmware_id == generator.SOURCE else "checked-target-contract")
    assert proof["inputs"] == inputs
    assert "FUJIMOD_HDMI_REC_MODE_ADDRESS FUJIMOD_NATIVE_MODE_ADDRESS" in header
    assert "FUJIMOD_HDMI_REC_THROUGH_4002_COMPARE_OFFSET" in header
    assert "FUJIMOD_HDMI_REC_THROUGH_4002_RESUME_OFFSET" in header
    offsets = generator._load_assets()["policy_offsets"][firmware_id]
    assert proof["policy"]["inhibit_offset"] == offsets["inhibit"]
    assert "task/channel 99" in proof["limits"]
    assert "opaque runtime references" in proof["limits"]

    builder = proof["builder"]
    assert builder["selected_route"] == 2
    expected_offsets = {
        "source": [4, 8, 12, 16, 20],
        "route": [4, 8, 12, 16],
        "timing": [4, 8],
        "hardware": [4, 8, 12],
        "transition": [4],
    }
    for name, offsets in expected_offsets.items():
        fields = builder["table_rows"][name]["loaded_fields"]
        assert [field["table_offset"] for field in fields] == offsets
    assert builder["table_rows"]["source"]["words"][0] == 2
    packet = builder["packet"]
    assert packet["words"] == [2, 2, 1, 2, 2, 1, 2, 2, 1, 2,
                               0, 2, 0, 0, 2, 2, 1, 0, 0, 7]
    assert packet["source"] == 0
    assert packet["graphic"]["route"] == 2
    assert packet["transition"] == 7


if __name__ == "__main__":
    raise SystemExit(pytest.main([__file__, *sys.argv[1:]]))
