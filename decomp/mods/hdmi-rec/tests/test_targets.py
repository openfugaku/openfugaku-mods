"""Compiled HDMI hook ABI checks against the selected stock firmware bodies."""
import importlib.util
import json
from pathlib import Path
import re
import struct
import tempfile
import unittest

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[4]
MIRROR_DIR = ROOT / "decomp/mods/lib/screen/exr2/panel-mirror"
from decomp.mods.lib.tests import modtest  # noqa: E402
from emulator.boards.boot_profile import resolve_boot  # noqa: E402
from tools import firmware_registry  # noqa: E402
from tools.bringup.emulator_target import RECIPES  # noqa: E402
from tools.emulator.prepare.harness import STACK_POINTER, FirmwareHarness  # noqa: E402

_GENERATOR_SPEC = importlib.util.spec_from_file_location("hdmi_rec_target_generator", MIRROR_DIR / "generate.py")
_GENERATOR = importlib.util.module_from_spec(_GENERATOR_SPEC)
_GENERATOR_SPEC.loader.exec_module(_GENERATOR)

TARGETS = ("x70-110",)
STOCK_FUNCTIONS = (
    "record_build_display_config",
    "operation_start_through_4002",
    "operation_start_preview_stage_4003",
    "operation_start_extended_stage_4004",
    "s54_configure_auxiliary_profile_mode",
)
HOOK_THUNKS = {
    "record_build_display_config": ("hdmi_rec_format_thunk", False),
    "operation_start_through_4002": ("hdmi_rec_movdc_thunk", False),
    "operation_start_preview_stage_4003": ("hdmi_rec_movdc4003_thunk", False),
    "operation_start_extended_stage_4004": ("hdmi_rec_movdc4004_thunk", False),
    "s54_configure_auxiliary_profile_mode": ("hdmi_rec_cold_thunk", False),
}
MOD_ID = "hdmi-rec"


def _number(value):
    return int(value, 0) if isinstance(value, str) else int(value)


def _decode_branch(word, address):
    if (word >> 25) & 0b111 != 0b101:
        return None
    offset = word & 0x00ffffff
    if offset & 0x00800000:
        offset -= 0x01000000
    return ((address + 8 + 4 * offset) & 0xffffffff, bool(word & 0x01000000))


def _option(name):
    source = (MIRROR_DIR / "hdmi_rec.h").read_text()
    match = re.search(rf"^#define\s+HDMI_REC_OPT_{name}\s+(0x[0-9a-fA-F]+|[0-9]+)u?\b",
                      source, re.MULTILINE)
    if match is None:
        raise AssertionError(f"Missing HDMI_REC_OPT_{name} declaration")
    return int(match.group(1), 0)


def _symbol_table(build):
    manifest = modtest.load_manifest(build)
    symbols = {row["name"]: row for row in manifest["symbols"]}
    with (Path(build) / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        elf_symbols = {symbol.name: int(symbol["st_value"])
                       for symbol in elf.get_section_by_name(".symtab").iter_symbols()
                       if symbol.name}
    return manifest, symbols, elf_symbols


def _selected_sections(entry, proof, manifest):
    """Select main stock images containing the checked bodies and hook sites."""
    mapped = firmware_registry.mapped_manifest(entry)
    candidates = mapped["sections"]
    spans = [span for name in STOCK_FUNCTIONS for span in proof["functions"][name]["ranges"]]
    policy_map = manifest["availability"]
    hdmi = next(row for row in policy_map if row["name"] == MOD_ID)
    policy_address = _number(hdmi["stock_symbols"]["ui_hdmi_allowed_in_current_mode"]["address"])
    points = [policy_address]
    for name in STOCK_FUNCTIONS:
        fn = proof["functions"][name]
        hook = proof["hooks"][name]
        points.extend((fn["entry"] + hook["site"], fn["entry"] + hook["resume_offset"]
                       if "resume_offset" in hook else
                       fn["entry"] + hook["mapped_resume_offset"],))
        if name == "record_build_display_config":
            points.append(fn["entry"] + hook["default_resume_offset"])

    selected = []
    for section in candidates:
        low, high = section["address"], section["address"] + section["size"]
        contains_span = any(low <= start and end <= high for start, end in spans)
        contains_point = any(low <= point < high for point in points)
        if contains_span or contains_point:
            selected.append(section)

    for start, end in spans:
        if not any(section["address"] <= start and end <= section["address"] + section["size"]
                   for section in selected):
            raise AssertionError(f"Selected stock profile does not map checked body {start:#x}..{end:#x}")
    for point in points:
        if not any(section["address"] <= point < section["address"] + section["size"]
                   for section in selected):
            raise AssertionError(f"Selected stock profile does not map checked hook/continuation {point:#x}")
    return tuple(row["name"] for row in selected), tuple(
        (section["address"], section["address"] + section["size"]) for section in selected)


class HdmiRecTargetTests(unittest.TestCase):
    def test_compiled_hooks_use_checked_target_abi_and_resume(self):
        for firmware in TARGETS:
            with self.subTest(firmware=firmware):
                self._check_firmware(firmware)

    def _check_firmware(self, firmware):
        build = modtest.runtime(MOD_ID)
        manifest, symbols, elf_symbols = _symbol_table(build)
        self.assertEqual(manifest["target"], firmware)
        selected_mod = [row for row in manifest["availability"] if row["name"] == MOD_ID]
        self.assertEqual(len(selected_mod), 1)
        self.assertTrue(selected_mod[0]["available"], selected_mod[0])

        with tempfile.TemporaryDirectory(prefix="hdmi-rec-target-abi-") as temporary:
            _GENERATOR.generate(temporary, firmware)
            proof = json.loads((Path(temporary) / "hdmi_rec_abi.generated.json").read_text())
            self.assertEqual(proof["firmware_id"], firmware)
            self.assertEqual(proof["firmware_sha256"], manifest["firmware_sha256"])
            self._check_patch_sites(proof, manifest, elf_symbols)

            entry = firmware_registry.load(firmware)
            recipe = RECIPES[firmware]
            profile = resolve_boot(firmware, configuration_id=recipe.configuration_id,
                                   overlays=recipe.overlays)
            section_names, section_spans = _selected_sections(entry, proof, manifest)
            patches = tuple(
                (_number(row["address"]), struct.pack("<I", _number(row["new"])))
                for row in manifest["words"]
                if any(start <= _number(row["address"]) < end for start, end in section_spans)
            )
            payloads = []
            for region in manifest["regions"]:
                data = (Path(build) / region["file"]).read_bytes()
                self.assertEqual(len(data), region["size"])
                self.assertEqual(modtest.sha256(data), region["sha256"])
                payloads.append((_number(region["address"]), data))

            harness = FirmwareHarness(profile=profile, sections=section_names,
                ram_fixture=(), payloads=tuple(payloads), patches=patches,
                fetch_guard=True, stock_units=())
            try:
                self._check_policy(harness, proof, manifest, symbols)
                self._check_format(harness, proof, symbols, elf_symbols)
                self._check_movdc(harness, proof, symbols, elf_symbols)
                self._check_cold(harness, proof, symbols, elf_symbols)
            finally:
                harness.board.close()

    def _check_patch_sites(self, proof, manifest, elf_symbols):
        words = {_number(row["address"]): row for row in manifest["words"]}
        for function, (thunk, link_expected) in HOOK_THUNKS.items():
            body = proof["functions"][function]
            hook = proof["hooks"][function]
            site = body["entry"] + hook["site"]
            row = words.get(site)
            self.assertIsNotNone(row, f"No built patch at checked {function} site {site:#x}")
            self.assertEqual(_number(row["old"]), hook["site_word"], function)
            branch = _decode_branch(_number(row["new"]), site)
            self.assertIsNotNone(branch, f"Built hook at {site:#x} is not an ARM branch")
            self.assertEqual(branch[0], elf_symbols[thunk], function)
            self.assertEqual(branch[1], link_expected, function)

        hdmi = next(row for row in manifest["availability"] if row["name"] == MOD_ID)
        policy_address = _number(hdmi["stock_symbols"]["ui_hdmi_allowed_in_current_mode"]["address"])
        policy = words[policy_address]
        branch = _decode_branch(_number(policy["new"]), policy_address)
        self.assertIsNotNone(branch)
        self.assertEqual(branch[0], elf_symbols["ui_hdmi_allowed_in_current_mode"])
        self.assertFalse(branch[1])

    @staticmethod
    def _set_payload_word(harness, symbols, name, value):
        symbol = symbols[name]
        if symbol["size"] != 4:
            raise AssertionError(f"{name} is not one word")
        harness.replace_payload(_number(symbol["address"]), struct.pack("<I", value),
                                reason=f"test input for {name}")

    @staticmethod
    def _var_word(harness, symbols, name):
        symbol = symbols[name]
        return int.from_bytes(harness.read(_number(symbol["address"]), symbol["size"]), "little")

    @staticmethod
    def _call(harness, entry, args=(), *, registers=None, stop=None):
        if stop is not None:
            harness.stop_at(stop, label="checked HDMI stock continuation")
        try:
            result = harness.call(entry, args=tuple(args), registers=registers or {},
                                  stack_pointer=STACK_POINTER, max_instructions=20_000)
        finally:
            if stop is not None:
                harness.remove(stop)
        if result["failure"] is not None:
            raise AssertionError(result["failure"])
        if stop is None:
            if not result["returned"]:
                raise AssertionError(f"call did not return: {result['stop']}")
        else:
            if result["stopped_at"] != stop:
                raise AssertionError(f"call did not reach continuation {stop:#x}: {result['stop']}")
            if result["returned"]:
                raise AssertionError("continuation stop was reported as a normal return")
        if result["transactions"]:
            raise AssertionError(f"unexpected device transactions: {result['transactions']}")
        return result

    def _configure(self, harness, symbols, enabled, options):
        self._set_payload_word(harness, symbols, "hdmi_rec_enabled", enabled)
        self._set_payload_word(harness, symbols, "hdmi_rec_options", options)

    def _check_policy(self, harness, proof, manifest, symbols):
        native_mode = proof["native_mode"]["address"]
        policy = proof["policy"]
        self.assertEqual(native_mode, policy["root"] + policy["ui_mode_offset"])
        self.assertEqual(proof["roots"]["frame_policy"]["address"], policy["root"])
        frame = policy["root"]
        key_offset = proof["abi"]["frame_policy"]["current_setting_word"]
        key_state_offset = proof["abi"]["frame_policy"]["sub_8"]
        key, key_state = 0x41, 0x8a
        harness.write(native_mode, struct.pack("<I", 4))
        harness.write(frame + policy["inhibit_offset"], struct.pack("<I", 0))
        harness.write(frame + key_offset, struct.pack("<I", key))
        harness.write(frame + key_state_offset, struct.pack("<H", key_state))

        hdmi = next(row for row in manifest["availability"] if row["name"] == MOD_ID)
        policy_entry = _number(hdmi["stock_symbols"]["ui_hdmi_allowed_in_current_mode"]["address"])
        cases = ((0, 0, 4, 1), (1, 0, 4, 0), (0, 1, 4, 0),
                 (0, 0, 5, 0), (0, 0, 6, 1), (2, 0, 6, 1))
        granted = 0
        for case_number, (enabled, inhibit, mode, expected) in enumerate(cases, 1):
            self._configure(harness, symbols, enabled, 0)
            harness.write(native_mode, struct.pack("<I", mode))
            harness.write(frame + policy["inhibit_offset"], struct.pack("<I", inhibit))
            key += 1
            key_state += 1
            harness.write(frame + key_offset, struct.pack("<I", key))
            harness.write(frame + key_state_offset, struct.pack("<H", key_state))
            result = self._call(harness, policy_entry)
            self.assertEqual(result["return_value"], expected)
            granted += expected
            log = symbols["hdmi_rec_policy_log"]
            values = struct.unpack("<8I", harness.read(_number(log["address"]), log["size"]))
            self.assertEqual(values[:5], (case_number, granted, mode, inhibit, expected))
            self.assertEqual(values[5:7], (key, key_state))

    def _check_format(self, harness, proof, symbols, elf_symbols):
        abi = proof["abi"]
        native_bridge = proof["roots"]["display_configuration_selection"]["address"] + \
            abi["DisplayConfigurationSelection"]["bridge_mode"]
        op_state = proof["roots"]["operation_preview_state"]["address"] + \
            abi["operation_preview_state"]["state"]
        harness.write(native_bridge, struct.pack("<I", 1))
        harness.write(op_state, struct.pack("<I", 3))
        entry = elf_symbols["hdmi_rec_record_format"]
        output = harness.alloc(16)
        cases = ((1, _option("FORMAT8"), 8, 1, 8),
                 (1, 0, 9, 1, 9),
                 (1, _option("FORMAT8"), 8, 0, 0xffffffff),
                 (0, _option("FORMAT8"), 9, 1, 0xffffffff))
        for enabled, options, index, av, expected in cases:
            self._configure(harness, symbols, enabled, options)
            harness.write(output, struct.pack("<4I", 0, 0, 0, av))
            result = self._call(harness, entry, (index, output, 0x98))
            self.assertEqual(result["return_value"], expected)

        hook = proof["hooks"]["record_build_display_config"]
        body = proof["functions"]["record_build_display_config"]
        thunk = elf_symbols["hdmi_rec_format_thunk"]
        for index, resume_key, expected_r3 in ((8, "mapped_resume_offset", 8),
                                                (10, "default_resume_offset", 10)):
            self._configure(harness, symbols, 1, _option("FORMAT8"))
            resume = body["entry"] + hook[resume_key]
            registers = {"r4": output, "r5": 0x55555555, "r6": 0x98,
                         "r7": 0x77777777, "r8": 0x88888888, "r9": 0x99999999,
                         "r10": 0xaaaaaaaa, "r11": 0xbbbbbbbb, "r12": 0xcccccccc}
            result = self._call(harness, thunk, (0x11111111, 0x22222222, 0x33333333, index),
                                registers=registers, stop=resume)
            regs = result["registers"]
            self.assertEqual((regs["r0"], regs["r1"], regs["r2"], regs["r3"]),
                             (0x11111111, 0x22222222, 0x33333333, expected_r3))
            for name, value in registers.items():
                self.assertEqual(regs[name], value, name)
            self.assertEqual(regs["sp"], STACK_POINTER)

    def _check_movdc(self, harness, proof, symbols, elf_symbols):
        option_immediate = _option("IMMEDIATE")
        option_alt = _option("MOVDCALL")
        bridge = proof["roots"]["display_configuration_selection"]["address"] + \
            proof["abi"]["DisplayConfigurationSelection"]["bridge_mode"]
        movdc = proof["roots"]["operation_preview_state"]["address"]
        offsets = proof["abi"]["operation_preview_state"]
        body = proof["functions"]["operation_start_through_4002"]
        hook = proof["hooks"]["operation_start_through_4002"]
        resume = body["entry"] + hook["resume_offset"]
        regs = {"r4": 0x44444444, "r5": 0x55555555, "r6": 0x66666666,
                "r7": 0x77777777, "r8": 0x88888888, "r9": 0x99999999,
                "r10": 0xaaaaaaaa, "r11": 0xbbbbbbbb, "r12": 0xcccccccc}
        movdc_log = symbols["hdmi_rec_movdc_log"]
        immediate_log = symbols["hdmi_rec_immediate_log"]
        through_cases = (
            # enabled, option, bridge, panel, tv_type, state, accepted, clears
            (1, option_immediate, 1, 0, 0x31, 4, 1, 1),
            (1, 0, 1, 0, 0x32, 5, 1, 0),
            (0, option_immediate, 1, 0, 0x33, 6, 0, 0),
            (1, option_immediate, 0, 0, 0x34, 7, 0, 0),
            (1, option_immediate, 1, 1, 0x35, 8, 0, 0),
        )
        accepted_total = cleared_total = 0
        for call_number, (enabled, options, av, panel, tv_type, state, accepted, cleared) in enumerate(
                through_cases, 1):
            self._configure(harness, symbols, enabled, options)
            harness.write(bridge, struct.pack("<I", av))
            harness.write(movdc + offsets["state"], struct.pack("<I", state))
            harness.write(movdc + offsets["tv_type"], struct.pack("<I", tv_type))
            harness.write(movdc + offsets["display_reconfigured"], struct.pack("<I", 1))
            result = self._call(harness, elf_symbols["hdmi_rec_movdc_thunk"],
                                (0x11111111, 0x22222222, 0, panel), registers=regs, stop=resume)
            final = result["registers"]
            self.assertEqual((final["r0"], final["r1"], final["r2"], final["r3"]),
                             (0x11111111, 0x22222222, 0, panel))
            for name, value in regs.items():
                self.assertEqual(final[name], value, name)
            self.assertEqual(final["sp"], STACK_POINTER)
            expected_nzcv = 0x80000000 if accepted else (0x60000000 if panel == 0 else 0x20000000)
            self.assertEqual(final["cpsr"] & 0xf0000000, expected_nzcv)
            accepted_total += accepted
            cleared_total += cleared
            state_words = struct.unpack("<6I", harness.read(_number(movdc_log["address"]), movdc_log["size"]))
            self.assertEqual(state_words, (call_number, accepted_total, panel, av, tv_type, state))
            immediate_words = struct.unpack("<2I", harness.read(
                _number(immediate_log["address"]), immediate_log["size"]))
            self.assertEqual(immediate_words, (cleared_total, 1 if accepted else
                                              (1 if accepted_total else 0)))
            self.assertEqual(int.from_bytes(harness.read(movdc + offsets["display_reconfigured"], 4), "little"),
                             0 if cleared else 1)

        for function, thunk_name, name in (
                ("operation_start_preview_stage_4003", "hdmi_rec_movdc4003_thunk", "hdmi_rec_movdc4003_log"),
                ("operation_start_extended_stage_4004", "hdmi_rec_movdc4004_thunk", "hdmi_rec_movdc4004_log")):
            body = proof["functions"][function]
            hook = proof["hooks"][function]
            resume = body["entry"] + hook["resume_offset"]
            log = symbols[name]
            cases = (
                # enabled, option, bridge, panel, state, accepted
                (1, option_alt, 1, 0, 0x41, 1),
                (1, 0, 1, 0, 0x42, 0),
                (0, option_alt, 1, 0, 0x43, 0),
                (1, option_alt, 0, 0, 0x44, 0),
                (1, option_alt, 1, 1, 0x45, 0),
            )
            accepted_total = 0
            for call_number, (enabled, options, av, panel, state, accepted) in enumerate(cases, 1):
                self._configure(harness, symbols, enabled, options)
                harness.write(bridge, struct.pack("<I", av))
                harness.write(movdc + offsets["state"], struct.pack("<I", state))
                result = self._call(harness, elf_symbols[thunk_name],
                                    (0x11111111, 0x22222222, 0, panel), registers=regs, stop=resume)
                final = result["registers"]
                self.assertEqual((final["r0"], final["r1"], final["r2"], final["r3"]),
                                 (0x11111111, 0x22222222, 0, panel))
                for register, value in regs.items():
                    self.assertEqual(final[register], value, register)
                self.assertEqual(final["sp"], STACK_POINTER)
                expected_nzcv = 0x80000000 if accepted else (0x60000000 if panel == 0 else 0x20000000)
                self.assertEqual(final["cpsr"] & 0xf0000000, expected_nzcv)
                accepted_total += accepted
                log_words = struct.unpack("<4I", harness.read(_number(log["address"]), log["size"]))
                self.assertEqual(log_words, (call_number, accepted_total, panel, state))

    def _check_cold(self, harness, proof, symbols, elf_symbols):
        cold = _option("COLD")
        bridge = proof["roots"]["display_configuration_selection"]["address"] + \
            proof["abi"]["DisplayConfigurationSelection"]["bridge_mode"]
        self._configure(harness, symbols, 1, cold)
        harness.write(bridge, struct.pack("<I", 1))
        request = harness.alloc(16)
        harness.write(request, struct.pack("<4I", 0x11, 0x22, 0x33, 2))

        body = proof["functions"]["s54_configure_auxiliary_profile_mode"]
        hook = proof["hooks"]["s54_configure_auxiliary_profile_mode"]
        resume = body["entry"] + hook["resume_offset"]
        registers = {"r4": request, "r5": 0x55555555, "r6": 0x66666666,
                     "r7": 0x77777777, "r8": 0x88888888, "r9": 0x99999999,
                     "r10": 0xaaaaaaaa, "r11": 0xbbbbbbbb, "r12": 0xcccccccc,
                     "cpsr": 0xd3 | 0x60000000}
        args = (0x11111111, 0x22222222, 0x33333333, 0x44444444)
        result = self._call(harness, elf_symbols["hdmi_rec_cold_thunk"],
                            args, registers=registers, stop=resume)
        final = result["registers"]
        self.assertEqual((final["r0"], final["r1"], final["r2"], final["r3"]),
                         (args[0], 0, args[2], args[3]))
        self.assertEqual(final["r4"], request)
        for register, value in registers.items():
            if register != "cpsr":
                self.assertEqual(final[register], value, register)
        self.assertEqual(final["sp"], STACK_POINTER)
        self.assertEqual(final["cpsr"] & 0xf8000000, registers["cpsr"] & 0xf8000000)
        self.assertEqual(int.from_bytes(harness.read(request + 12, 4), "little"), 0)
        self.assertEqual(struct.unpack("<4I", harness.read(
            _number(symbols["hdmi_rec_cold_log"]["address"]), symbols["hdmi_rec_cold_log"]["size"]))[:3],
            (1, 1, 2))

        self._configure(harness, symbols, 1, 0)
        harness.write(request + 12, struct.pack("<I", 2))
        result = self._call(harness, elf_symbols["hdmi_rec_cold_thunk"],
                            args, registers=registers, stop=resume)
        final = result["registers"]
        self.assertEqual((final["r0"], final["r1"], final["r2"], final["r3"]),
                         (args[0], 2, args[2], args[3]))
        for register, value in registers.items():
            if register != "cpsr":
                self.assertEqual(final[register], value, register)
        self.assertEqual(final["sp"], STACK_POINTER)
        self.assertEqual(final["cpsr"] & 0xf8000000, registers["cpsr"] & 0xf8000000)
        self.assertEqual(int.from_bytes(harness.read(request + 12, 4), "little"), 2)


if __name__ == "__main__":
    unittest.main()
