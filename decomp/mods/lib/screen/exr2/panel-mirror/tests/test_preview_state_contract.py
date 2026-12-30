"""Checked native preview-state writer, copy, and consumer contracts."""

from __future__ import annotations

from copy import deepcopy
from functools import lru_cache
from importlib import import_module
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[7]
CONTRACT_DIR = Path(__file__).resolve().parents[1]

from decomp.mods.lib.screen.exr2.panel_mirror import preview_state_contract as contract

generate = import_module("decomp.mods.lib.screen.exr2.panel-mirror.generate")


STARTS = {
    "operation_start_through_4002": 3,
    "operation_start_preview_stage_4003": 5,
    "operation_start_extended_stage_4004": 7,
}


class MutatedRead:
    def __init__(self, read, address, word):
        self.read_base = read
        self.patch_start = address
        self.patch = int(word).to_bytes(4, "little")

    def __call__(self, address, size):
        data = bytearray(self.read_base(address, size))
        start = max(address, self.patch_start)
        end = min(address + size, self.patch_start + len(self.patch))
        if start < end:
            data[start - address:end - address] = self.patch[
                start - self.patch_start:end - self.patch_start]
        return bytes(data)


@lru_cache(maxsize=3)
def context(firmware_id):
    assets = generate._load_assets()
    _, _, rows, read = generate._read_rows(firmware_id, assets)
    root = generate._root(
        firmware_id, "operation_preview_state", rows["operation_preview_state"], assets)
    bodies = {
        name: generate._body(firmware_id, name, rows[name], read, assets, pinned=True)
        for name in STARTS
    }
    return assets, rows, read, {"operation_preview_state": root}, bodies


@lru_cache(maxsize=3)
def stock_proof(firmware_id):
    assets, rows, read, roots, bodies = context(firmware_id)
    return contract.qualify_preview_state_fields(firmware_id, bodies, rows, read, roots, assets)


class PreviewStateContractChecks:
    def test_pinned_contract(self):
        firmware_id = self.firmware_id
        proof = stock_proof(firmware_id)
        root = proof["root"]["address"]
        fields = proof["fields"]
        self.assertEqual(fields["state"]["offset"], 0x1C)
        self.assertEqual(fields["display_reconfigured"]["offset"], 0x90)
        self.assertEqual(fields["output_selection"]["tv_type_offset"], 0x124)
        self.assertEqual(fields["output_selection"]["panel_offset"], 0x128)

        writers = fields["state"]["writers"]
        self.assertEqual({writer["stored_value"] for writer in writers}, {3, 5, 7})
        self.assertEqual({writer["root_offset"] for writer in writers}, {0x1C})
        self.assertEqual({writer["handler"] for writer in writers}, set(STARTS))
        self.assertEqual(fields["display_reconfigured"]["writer"]["root_offset"], 0x90)
        self.assertEqual(
            [item["value"] for item in fields["display_reconfigured"]["reader"]["checks"]],
            [0, 1],
        )
        self.assertEqual(
            {item["body_role"] for item in fields["state"]["readers"].values()},
            {"result_dispatch_pending_capture_hook",
             "operation_advance_capture_stage",
             "operation_advance_capture_frame",
             "result_handle_modes_five_six",
             "operation_advance_preview_stage",
             "result_handle_modes_seven_eight"},
        )
        self.assertEqual(
            {site["root_offset"] for site in fields["output_selection"]["copy_sites"]},
            {0x124},
        )
        self.assertEqual(
            {site["size"] for site in fields["output_selection"]["copy_sites"]}, {12})
        self.assertEqual(
            set(fields["output_selection"]["consumers"]),
            {"s54hx_configure_result_output", "result_build_output_settings"},
        )
        for consumer in fields["output_selection"]["consumers"].values():
            self.assertEqual(consumer["tv_type"]["root_offset"], 0x124)
            self.assertEqual(consumer["panel"]["root_offset"], 0x128)
        frame_consumer = fields["output_selection"]["consumers"][
            "s54hx_configure_result_output"]
        expected_stack = (("r3, [fp, #-0x8c]", "r3, [fp, #-0x88]")
                          if firmware_id == "x70-110" else
                          ("r3, [fp, #-0x90]", "r3, [fp, #-0x8c]"))
        self.assertEqual(frame_consumer["tv_type"]["store"]["operands"],
                         expected_stack[0])
        self.assertEqual(frame_consumer["panel"]["store"]["operands"],
                         expected_stack[1])
        for name, body in proof["bodies"].items():
            self.assertEqual(len(body["sha256"]), 64, name)
            self.assertGreater(body["size"], 0, name)
            self.assertEqual(body["unit"], "main", name)
        self.assertTrue(all(
            site["root_literal"]["pool_word"] == root + 0xB4
            for site in fields["output_selection"]["copy_sites"]))

    def test_state_writer_bytes_are_pinned(self):
        firmware_id = self.firmware_id
        proof = stock_proof(firmware_id)
        writer = proof["fields"]["state"]["writers"][0]
        assets, rows, read, roots, _ = context(firmware_id)
        mutated = MutatedRead(read, writer["store"]["address"], 0xE1A00000)
        with self.assertRaises(contract.PreviewStateContractError):
            contract.qualify_preview_state_fields(
                firmware_id, {}, rows, mutated, roots, assets)

    def test_root_plus_b4_pool_word_is_checked(self):
        firmware_id = self.firmware_id
        proof = stock_proof(firmware_id)
        site = proof["fields"]["output_selection"]["copy_sites"][0]
        root = proof["root"]["address"]
        assets, rows, read, roots, _ = context(firmware_id)
        mutated = MutatedRead(read, site["root_literal"]["pool_address"], root + 0xB8)
        with self.assertRaises(contract.PreviewStateContractError):
            contract.qualify_preview_state_fields(
                firmware_id, {}, rows, mutated, roots, assets)

    def test_native_request_pointer_literal_is_pinned_separately(self):
        firmware_id = self.firmware_id
        proof = stock_proof(firmware_id)
        assets, rows, read, roots, _ = context(firmware_id)
        site = proof['fields']['output_selection']['copy_sites'][0]['input_literal']
        self.assertEqual(site['pool_word'],
                         contract.preview_state_offsets(firmware_id, assets)['request_literal'])
        mutated = MutatedRead(read, site['pool_address'], site['pool_word'] + 4)
        with self.assertRaisesRegex(contract.PreviewStateContractError, 'request literal word'):
            contract.qualify_preview_state_fields(
                firmware_id, {}, rows, mutated, roots, assets)

    def test_root_pin_and_independent_output_read_are_checked(self):
        firmware_id = self.firmware_id
        proof = stock_proof(firmware_id)
        assets, rows, read, roots, _ = context(firmware_id)
        changed_assets = deepcopy(assets)
        changed_assets["root_pins"][firmware_id]["operation_preview_state"] += 4
        with self.assertRaises(contract.PreviewStateContractError):
            contract.qualify_preview_state_fields(
                firmware_id, {}, rows, read, roots, changed_assets)

        body = proof["bodies"]["s54hx_configure_result_output"]
        site = proof["fields"]["output_selection"]["consumers"][
            "s54hx_configure_result_output"]["tv_type"]["load"]["address"]
        # LDR r3,[r4,r2]: an indexed operand must not be mistaken for
        # the checked constant root+0x124 access.
        mutated = MutatedRead(read, site, 0xE7943002)
        with self.assertRaises(contract.PreviewStateContractError):
            contract._expect(mutated, body, site - body["entry"],
                             "ldr", "r3, [r4, #0x124]")


class X70PreviewStateTests(PreviewStateContractChecks, unittest.TestCase):
    firmware_id = "x70-110"


class Xe2PreviewStateTests(PreviewStateContractChecks, unittest.TestCase):
    firmware_id = "xe2-411"


class Xe2sPreviewStateTests(PreviewStateContractChecks, unittest.TestCase):
    firmware_id = "xe2s-111"


class PreviewStateContractTests(unittest.TestCase):
    def test_field_register_proof_refuses_a_conditional_branch(self):
        firmware_id = "x70-110"
        _, rows, read, roots, _ = context(firmware_id)
        root = roots["operation_preview_state"]["address"]
        body = contract._body(firmware_id, "operation_advance_capture_frame",
                              rows["operation_advance_capture_frame"], read)
        # Replace the harmless counter increment between the root pair and the
        # state load with BEQ. The helper must refuse to carry the root register
        # fact across a conditional path.
        mutated = MutatedRead(read, body["entry"] + 0x14, 0x0A000000)
        with self.assertRaises(contract.PreviewStateContractError):
            contract._no_branch_or_clobber(mutated, body, 0x10, 0x1C, "r3")

    def test_copy_register_proof_refuses_an_unrelated_call(self):
        firmware_id = "x70-110"
        proof = stock_proof(firmware_id)
        _, _, read, _, _ = context(firmware_id)
        body = proof["bodies"]["operation_start_through_4002"]
        wrapper = proof["fields"]["output_selection"]["copy_implementation_call"]["target"]
        # A BL with zero displacement is direct but does not call the checked
        # copy wrapper, so it cannot preserve the root through the proven ABI.
        mutated = MutatedRead(read, body["entry"] + 0x20, 0xEB000000)
        with self.assertRaises(contract.PreviewStateContractError):
            contract._no_branch_or_clobber(
                mutated, body, 0x10, 0x44, "r4", call_target=wrapper)


if __name__ == "__main__":
    unittest.main()
