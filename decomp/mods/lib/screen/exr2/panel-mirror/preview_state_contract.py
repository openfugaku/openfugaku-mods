"""Check HDMI preview-state fields through pinned stock writers and consumers."""

from __future__ import annotations

import hashlib
import json
import capstone
from capstone import arm

SOURCE = "x70-110"
FIRMWARES = (SOURCE, "xe2-411", "xe2s-111")

# Complete, independently mapped bodies for the state/output consumers and
# copy wrapper. Each entry pins the canonical source entry plus the selected
# body entry, byte extent, and complete-body SHA-256.
BODY_PINS = {
    "operation_start_through_4002": {
        SOURCE: (0x01325EB0, 864, "d13f4ea51b380a150f37458ca9ab856b40fcad957fc1fa6deb08e202fc31f009"),
        "xe2-411": (0x01347A04, 860, "50077746d6b6c7dec0ce0e52e8b20aef29e3434754b12d1968e29cb35758c593"),
        "xe2s-111": (0x013567E0, 860, "564c85f71b2fbb117a55bf90d376f38b58ec9bd1d17a14565683aa54620c626e"),
    },
    "operation_start_preview_stage_4003": {
        SOURCE: (0x013268B8, 744, "ce09ba6aac1b3e1169f18321c60171d015fcdef7f313b5fe4cb7bb3ce6050b0d"),
        "xe2-411": (0x01348408, 744, "0d63bda0a8ce3510909f8d58325def2c8462df9cb21ddf13f137b934baf848e8"),
        "xe2s-111": (0x013571E4, 744, "977aaab393111379eb4a3c739bacc183b25f952ac4131b6049329f267da153bb"),
    },
    "operation_start_extended_stage_4004": {
        SOURCE: (0x0132729C, 644, "80718cad7216d46d207b21d1a1e4c90bc9084f8cd3d109bbdf07a04cbd005a7c"),
        "xe2-411": (0x01348DEC, 644, "ae02ce975c8834cafc806749b80d71cc46d52c8300a4fe9390afc7b85cda2e70"),
        "xe2s-111": (0x01357BC8, 644, "cf5a8ee16452588196aafb3f3c820cf9e388c977447183984f0f5c0a229f1c77"),
    },
    "operation_advance_capture_stage": {
        SOURCE: (0x013254CC, 372, "505db519dbc522f0e87060f094bd19e816efd0ce872325a7ffa760c0d21a5454"),
        "xe2-411": (0x01347020, 372, "bcc0374cb5c1afb66ef2de7ae80728b1c54496cf0262ce7463e4f99cc02d2570"),
        "xe2s-111": (0x01355DFC, 372, "8dcebddcf86363a33ecca3f6e4a80cdd6cc1cbb88f8584c112fc7cdf6e25da7c"),
    },
    "result_dispatch_pending_capture_hook": {
        SOURCE: (0x01325480, 76, "07fcf9addc6bf0fdccb4f6a1639472b29dd6f287726253030c9777ba0d853c6a"),
        "xe2-411": (0x01346FD4, 76, "59fb162ad116933cab2f1806d0c25e4ff005ec238c152a92723aa2889b9ce74a"),
        "xe2s-111": (0x01355DB0, 76, "c46903887cc4f6d208549abc4c90b399e03d55db703ddf4bc7590948635d8dc1"),
    },
    "operation_advance_capture_frame": {
        SOURCE: (0x013267B4, 120, "47328c179d10566fd09cf80e6984ea1ad3cae9af2f7d8f48803a0779679afbf8"),
        "xe2-411": (0x01348304, 120, "ae0c4c5def932d4e2755914e3e62dadb266619573800dc67528247a8cc33658c"),
        "xe2s-111": (0x013570E0, 120, "78b40916f6200d0f8668d7830bf929521e51fd51500c86f3303b43d3931818d2"),
    },
    "result_handle_modes_five_six": {
        SOURCE: (0x01326768, 76, "b1bc2294c7849c46c436da99d4563bde71a094f08a883302e2a03edda5b2376d"),
        "xe2-411": (0x013482B8, 76, "59ba0b2ddc924a2cf861e9af27a65a8cb337ffb8a29356a4769b3bbe326ea920"),
        "xe2s-111": (0x01357094, 76, "e4f1da8eb876352ead005d508e09f2f3080bcfd983dcc9f2b26bf0291b4d66de"),
    },
    "operation_advance_preview_stage": {
        SOURCE: (0x01327184, 280, "0e164358f06019ca1171b9f8f84bc1a44d75d3831d7f1add97523eef5ad9d21b"),
        "xe2-411": (0x01348CD4, 280, "f187420418e81193abd403e7d33876bdc775c180321a2a39a894d2521caffee1"),
        "xe2s-111": (0x01357AB0, 280, "bfb748004328fdee0805c4ae60a105d6996c3e0d3b64e88a40d4d6526b333cf1"),
    },
    "result_handle_modes_seven_eight": {
        SOURCE: (0x01326F9C, 76, "8346c4a75cbe1b668fda3dbda5ccda25ffa87177961c0d304c43014b869159e5"),
        "xe2-411": (0x01348AEC, 76, "e25fbcb6d916f4ea892719e6059c6df9dbb811e99b9ef805a6d601d10e148667"),
        "xe2s-111": (0x013578C8, 76, "5c6b82a0275d5e6f8964e7a7bd734f26b22c53d1a4ccb60a7fcdcf1a5962add4"),
    },
    "s54hx_configure_result_output": {
        SOURCE: (0x0131EEFC, 796, "542d091af71df5c9da6755cd93c4d1a66df1cd01075ab208de34a84b082f80a2"),
        "xe2-411": (0x01340AD4, 796, "44aed422f592c7c16fcdedde8df47d6d41509967731cae13eb4e2cb8187f278c"),
        "xe2s-111": (0x0134F8B0, 796, "873c8a7829296846ab5013fdafefed32ca623c9b54a22aba74eed5c3645eadf8"),
    },
    "result_build_output_settings": {
        SOURCE: (0x01321360, 464, "ae6a55a1d55a964dd2f8567c6c58562293b08d1b7d1f68777fcea7dbb87c8145"),
        "xe2-411": (0x01342F38, 464, "f0d0a866c21f5a6eec432d4dba9ffe18c58fd963ba9c55d64c8dd926815ace68"),
        "xe2s-111": (0x01351D14, 464, "79d0a03528cec113b518cfec4bdafae0c7feb72d7092d67e37057680ab298ced"),
    },
    "interface_copy_memory": {
        SOURCE: (0x009E0314, 24, "d2f8a54ee6854345da4893ee83094872fab9e210f7ddffae75431c63c9a39658"),
        "xe2-411": (0x009EE984, 24, "b23518a97645a05b07203f92270f3efc56a797caf6b44670590659879abc99e9"),
        "xe2s-111": (0x009EE984, 24, "b23518a97645a05b07203f92270f3efc56a797caf6b44670590659879abc99e9"),
    },
}

START_VALUES = {
    "operation_start_through_4002": 3,
    "operation_start_preview_stage_4003": 5,
    "operation_start_extended_stage_4004": 7,
}
BODY_NAMES = tuple(BODY_PINS)

# Exact instruction locations are relative to the ordinary mapped body entry.
STATE_WRITER_SITES = {
    SOURCE: {
        "operation_start_through_4002": (0x2AC, "r3", 0x2B4, "r2", 0x2B8),
        "operation_start_preview_stage_4003": (0x1E4, "r3", 0x1F8, "r2", 0x1FC),
        "operation_start_extended_stage_4004": (0x240, "r4", 0x248, "r3", 0x24C),
    },
    "xe2-411": {
        "operation_start_through_4002": (0x2A8, "r3", 0x2B0, "r2", 0x2B4),
        "operation_start_preview_stage_4003": (0x1E4, "r3", 0x1F8, "r2", 0x1FC),
        "operation_start_extended_stage_4004": (0x240, "r4", 0x248, "r3", 0x24C),
    },
    "xe2s-111": {
        "operation_start_through_4002": (0x2A8, "r3", 0x2B0, "r2", 0x2B4),
        "operation_start_preview_stage_4003": (0x1E4, "r3", 0x1F8, "r2", 0x1FC),
        "operation_start_extended_stage_4004": (0x240, "r4", 0x248, "r3", 0x24C),
    },
}
COPY_SITES = {
    "operation_start_through_4002": (0x44, 0x38),
    "operation_start_preview_stage_4003": (0x34, 0x24),
    "operation_start_extended_stage_4004": (0x34, 0x38),
}
READER_SITES = {
    "result_dispatch_pending_capture_hook": (0x08, 0x10, 0x14, 3),
    "operation_advance_capture_stage": (0x54, 0x5C, 0x60, 4),
    "operation_advance_capture_frame": (0x08, 0x1C, 0x20, 5),
    "result_handle_modes_five_six": (0x08, 0x10, 0x14, 5),
    "operation_advance_preview_stage": (0x34, 0x3C, 0x40, 8),
    "result_handle_modes_seven_eight": (0x08, 0x10, 0x14, 7),
}


# The start-payload tv_type/panel fields, the display_reconfigured source read
# and the output consumer's stack offsets are per body (assets.json
# c_abi.operation_preview_state and preview_state_offsets). Bodies that moved
# the fields keep tv_type=0x11c / panel=0x120 and read the reconfigure flag at
# request+0x1c0 (corpus bodies 013107f0 / 01312bf8 and 01317088 / 01317a04 /
# 01318394; start-payload flag source 01316fac vs x70 01325f3c); the others
# keep tv_type=0x124 / panel=0x128 and read it at request+0x1c8.
class PreviewStateContractError(ValueError):
    """Raised when a selected complete body or checked field site differs."""


def preview_state_offsets(firmware_id: str, assets: dict) -> dict:
    """The selected body's preview-state field offsets and request pins."""
    try:
        abi = assets["c_abi"]["operation_preview_state"][firmware_id]
        offsets = assets["preview_state_offsets"][firmware_id]
        return dict(tv_type=abi["tv_type"], panel=abi["panel"],
                    flag_writer_request=offsets["flag_writer_request"],
                    request_literal=offsets["request_literal"],
                    frame_tv=offsets["frame_tv"], frame_panel=offsets["frame_panel"])
    except (KeyError, TypeError) as error:
        raise PreviewStateContractError(
            "HDMI preview-state contract lacks the selected body's field offsets") from error


def _signed_hex(value: int) -> str:
    return f"-{abs(value):#x}" if value < 0 else f"{value:#x}"


def _fail(message: str) -> None:
    raise PreviewStateContractError("HDMI preview-state contract " + message)


def _number(value, label: str) -> int:
    try:
        return int(value, 0) if isinstance(value, str) else int(value)
    except (TypeError, ValueError) as error:
        raise PreviewStateContractError("HDMI preview-state contract invalid " + label) from error


def _read_ranges(row, side: str, name: str) -> list[list[int]]:
    try:
        ranges = json.loads(row.get(side + "_ranges", ""))
    except (TypeError, json.JSONDecodeError) as error:
        raise PreviewStateContractError(
            "HDMI preview-state contract has no complete map for " + name) from error
    if (not isinstance(ranges, list) or not ranges
            or any(type(span) is not list or len(span) != 2
                   or type(span[0]) is not int or type(span[1]) is not int
                   or span[0] % 4 or span[1] <= span[0]
                   or (span[1] - span[0]) % 4
                   for span in ranges)
            or any(left[1] > right[0] for left, right in zip(ranges, ranges[1:]))):
        _fail(name + " does not map a complete ordered A32 body")
    return ranges


def _load_rows(firmware_id: str, rows: dict) -> dict:
    # The generator loads and verifies the ordinary map once for all HDMI
    # contracts. Exact body pins below independently constrain these rows.
    missing = [name for name in BODY_NAMES if name not in rows]
    if missing:
        _fail("checked map is missing " + ", ".join(missing))
    return {name: rows[name] for name in BODY_NAMES}


def _body(firmware_id: str, name: str, row: dict, read) -> dict:
    if row is None or row.get("kind") != "function":
        _fail(name + " is not mapped as a function")
    if row.get("other_unit", "main") != "main":
        _fail(name + " is not a main-unit body")
    entry = _number(row.get("other_address"), name + " entry")
    ranges = _read_ranges(row, "other", name)
    if ranges[0][0] != entry:
        _fail(name + " entry differs from its mapped body extent")
    raw = b"".join(read(start, end - start) for start, end in ranges)
    digest = hashlib.sha256(raw).hexdigest()
    expected_source_entry, expected_source_size, expected_source_hash = BODY_PINS[name][SOURCE]
    expected_entry, expected_size, expected_hash = BODY_PINS[name][firmware_id]
    if ranges != [[expected_entry, expected_entry + expected_size]]:
        _fail(name + " complete contiguous extent differs from its pin")
    if entry != expected_entry:
        _fail(name + " selected complete-body entry differs from its pin")
    if firmware_id == SOURCE and entry != expected_source_entry:
        _fail(name + " source canonical entry changed")
    if firmware_id != SOURCE:
        if (sum(end - start for start, end in ranges) != expected_size
                or row.get("other_sha256") != expected_hash or digest != expected_hash):
            _fail(name + " complete target body differs from its independent pin")
        source_entry = _number(row.get("x70_address"), name + " source entry")
        if source_entry != expected_source_entry:
            _fail(name + " target pair names a different source canonical entry")
        source_hash = row.get("x70_sha256")
        if source_hash is not None and source_hash != expected_source_hash:
            _fail(name + " target pair names a different complete source body")
    else:
        if (sum(end - start for start, end in ranges) != expected_source_size
                or digest != expected_source_hash):
            _fail(name + " complete source body differs from its independent pin")
        source_entry = entry
        source_hash = digest
    return {
        "entry": entry,
        "source_entry": source_entry,
        "ranges": ranges,
        "size": sum(end - start for start, end in ranges),
        "sha256": digest,
        "source_sha256": source_hash,
        "grade": row.get("tier"),
        "unit": "main",
    }


def _start_body(firmware_id: str, name: str, row: dict, supplied, read, assets) -> dict:
    body = _body(firmware_id, name, row, read)
    try:
        expected = assets["hook_function_pins"][name][firmware_id]
        expected_source = assets["hook_function_pins"][name][SOURCE]["entry"]
    except (KeyError, TypeError) as error:
        raise PreviewStateContractError(
            "HDMI preview-state contract lacks the selected start-handler pin") from error
    ranges = _read_ranges(row, "other", name)
    if (body["entry"] != _number(expected["entry"], name + " pinned entry")
            or ranges != expected["ranges"]
            or body["sha256"] != expected["sha256"]
            or body["source_entry"] != _number(expected_source, name + " source entry")):
        _fail(name + " complete body differs from the checked hook pin")
    if supplied is not None:
        for key in ("entry", "source_entry", "ranges", "size", "sha256"):
            given = supplied.get(key)
            if key == "ranges" and given is not None:
                given = [list(pair) for pair in given]
            if given != body[key]:
                _fail(name + " supplied body differs from the recomputed complete body")
    return body


def _decoder():
    decoder = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    decoder.detail = True
    return decoder


def _decode(read, body: dict):
    decoder = _decoder()
    instructions = []
    for start, end in body["ranges"]:
        chunk = read(start, end - start)
        part = list(decoder.disasm(chunk, start))
        if len(part) * 4 != len(chunk) or any(ins.size != 4 for ins in part):
            _fail("complete A32 function body no longer decodes")
        instructions.extend(part)
    return instructions


def _at(read, body: dict, offset: int):
    decoder = _decoder()
    address = body["entry"] + offset
    instructions = list(decoder.disasm(read(address, 4), address))
    if len(instructions) != 1 or instructions[0].size != 4:
        _fail(f"instruction at {address:#x} does not decode as A32")
    return instructions[0]


def _expect(read, body: dict, offset: int, mnemonic: str, operands: str):
    ins = _at(read, body, offset)
    if ins.mnemonic != mnemonic or ins.op_str != operands:
        _fail(f"{body['entry'] + offset:#x} changed from {mnemonic} {operands}")
    return {"address": ins.address, "mnemonic": ins.mnemonic,
            "operands": ins.op_str, "bytes": ins.bytes.hex()}


def _expect_root(read, body: dict, offset: int, register: str, root: int):
    return [
        _expect(read, body, offset, "movw", f"{register}, #{root & 0xFFFF:#x}"),
        _expect(read, body, offset + 4, "movt", f"{register}, #{root >> 16:#x}"),
    ]


def _no_branch_or_clobber(read, body: dict, start: int, end: int, register: str,
                          *, call_target: int | None = None):
    """Check a straight-line register lifetime; never infer across a branch."""
    for offset in range(start, end, 4):
        ins = _at(read, body, offset)
        is_call = ins.group(capstone.CS_GRP_CALL)
        if ins.group(capstone.CS_GRP_JUMP) and not is_call:
            _fail("field proof crosses a branch or jump")
        if ins.cc != arm.ARM_CC_AL:
            _fail("field proof crosses a conditional instruction")
        if is_call:
            if (call_target is None or ins.mnemonic != "bl" or not ins.operands
                    or ins.operands[0].type != arm.ARM_OP_IMM
                    or (ins.operands[0].imm & 0xFFFFFFFF) != call_target):
                _fail("field proof crosses a call outside the checked copy wrapper")
        try:
            _, writes = ins.regs_access()
        except capstone.CsError:
            _fail("field proof cannot inspect instruction register effects")
        if any(ins.reg_name(reg) == register for reg in writes):
            _fail("field proof register is overwritten before its use")


def _copy_wrapper(read, body: dict):
    instructions = _decode(read, body)
    expected = [
        ("push", "{r3, r4, fp, lr}"),
        ("add", "fp, sp, #0xc"),
        ("mov", "r4, r0"),
        ("bl", None),
        ("mov", "r0, r4"),
        ("pop", "{r3, r4, fp, pc}"),
    ]
    if len(instructions) != len(expected):
        _fail("interface_copy_memory complete wrapper changed")
    for ins, (mnemonic, operands) in zip(instructions, expected):
        if ins.mnemonic != mnemonic or (operands is not None and ins.op_str != operands):
            _fail("interface_copy_memory argument-forwarding bytes changed")
    if instructions[3].operands[0].type != arm.ARM_OP_IMM:
        _fail("interface_copy_memory implementation call is not direct")
    return {"callsite": instructions[3].address,
            "target": instructions[3].operands[0].imm & 0xFFFFFFFF,
            "forwarded_argument_registers": ["r0", "r1", "r2"],
            "preserved_registers": ["r4"]}


def _check_state_writers(firmware_id: str, read, bodies: dict, root: int):
    result = []
    for name, state_value in START_VALUES.items():
        pair_offset, pointer_reg, value_offset, value_reg, store_offset = (
            STATE_WRITER_SITES[firmware_id][name])
        root_pair = _expect_root(read, bodies[name], pair_offset, pointer_reg, root)
        _expect(read, bodies[name], value_offset, "mov", f"{value_reg}, #{state_value}")
        _no_branch_or_clobber(read, bodies[name], pair_offset + 8,
                              store_offset, pointer_reg)
        store = _expect(read, bodies[name], store_offset, "str",
                        f"{value_reg}, [{pointer_reg}, #0x1c]")
        result.append({"handler": name, "stored_value": state_value,
                       "root_offset": 0x1C, "root_pair": root_pair,
                       "store": store})
    return result


def _check_flag_writer(firmware_id: str, read, body: dict, root: int,
                       assets: dict):
    root_pair = _expect_root(read, body, 0x74, "r4", root)
    request_offset = preview_state_offsets(firmware_id, assets)["flag_writer_request"]
    source_load = _expect(read, body, 0x8C, "ldr",
                          f"r3, [r5, #{request_offset:#x}]")
    _no_branch_or_clobber(read, body, 0x7C, 0x90, "r4")
    store = _expect(read, body, 0x90, "str", "r3, [r4, #0x90]")
    return {"root_offset": 0x90, "root_pair": root_pair,
            "request_load": source_load, "store": store}


def _literal_word(read, body: dict, instruction_offset: int,
                  register: str, expected_pool_address: int):
    ins = _at(read, body, instruction_offset)
    if (ins.mnemonic != "ldr" or len(ins.operands) != 2
            or ins.operands[0].type != arm.ARM_OP_REG
            or ins.reg_name(ins.operands[0].reg) != register
            or ins.operands[1].type != arm.ARM_OP_MEM
            or ins.reg_name(ins.operands[1].mem.base) != "pc"
            or ins.operands[1].mem.index != 0):
        _fail("start-handler root literal load changed")
    pool_address = (ins.address + 8 + ins.operands[1].mem.disp) & 0xFFFFFFFF
    if pool_address != expected_pool_address:
        _fail("start-handler literal no longer reads its pinned trailing pool word")
    value_bytes = read(pool_address, 4)
    value = int.from_bytes(value_bytes, "little")
    return {"instruction": ins.address, "instruction_bytes": ins.bytes.hex(),
            "pool_address": pool_address, "pool_word": value,
            "pool_bytes": value_bytes.hex()}


def _check_copy_site(firmware_id: str, read, body: dict, name: str, root: int,
                     copy_wrapper_entry: int, assets: dict):
    call_offset, source_offset = COPY_SITES[name]
    pool_start = body["entry"] + body["size"]
    root_word = _literal_word(read, body, 0x0C, "r4", pool_start)
    input_word = _literal_word(read, body, 0x10, "r5", pool_start + 4)
    offsets = preview_state_offsets(firmware_id, assets)
    tv_type_offset = offsets["tv_type"]
    # The start handler's r4 points at the copied tv_type/panel pair, i.e.
    # root + (tv_type - 0x70).
    if root_word["pool_word"] != root + tv_type_offset - 0x70:
        _fail(name + " copied tv_type/panel source literal word changed")
    if input_word["pool_word"] != offsets["request_literal"]:
        _fail(name + " request literal word differs from its pinned neighboring input pointer")
    _no_branch_or_clobber(read, body, 0x10, call_offset, "r4",
                          call_target=copy_wrapper_entry)
    setup = [
        _expect(read, body, call_offset, "add", "r0, r4, #0x70"),
        _expect(read, body, call_offset + 4, "add", f"r1, r5, #{source_offset:#x}"),
        _expect(read, body, call_offset + 8, "mov", "r2, #0xc"),
    ]
    call = _at(read, body, call_offset + 12)
    if (call.mnemonic != "bl" or not call.operands
            or call.operands[0].type != arm.ARM_OP_IMM
            or (call.operands[0].imm & 0xFFFFFFFF) != copy_wrapper_entry):
        _fail(name + " output selection does not call the mapped copy wrapper")
    return {"handler": name, "root_offset": tv_type_offset, "size": 12,
            "setup": setup,
            "call": {"address": call.address, "target": copy_wrapper_entry,
                     "bytes": call.bytes.hex()},
            "root_literal": root_word, "input_literal": input_word}


def _check_reader(read, body: dict, name: str, root: int):
    pair_offset, load_offset, compare_offset, state_value = READER_SITES[name]
    root_pair = _expect_root(read, body, pair_offset, "r3", root)
    load = _at(read, body, load_offset)
    if (load.mnemonic != "ldr" or load.op_str != "r3, [r3, #0x1c]"):
        _fail(name + " state load uses a different field or indexed operand")
    _no_branch_or_clobber(read, body, pair_offset + 8, load_offset, "r3")
    compare = _expect(read, body, compare_offset, "cmp", f"r3, #{state_value}")
    if compare_offset != load_offset + 4:
        _fail(name + " state comparison is not adjacent to the checked load")
    return {"root_offset": 0x1C, "state_value": state_value,
            "root_pair": root_pair,
            "load": {"address": load.address, "operands": load.op_str,
                     "bytes": load.bytes.hex()},
            "compare": compare,
            "body_role": name}


def _check_flag_reader(read, body: dict, root: int):
    checks = []
    for pair_offset, load_offset, compare_offset, value in (
            (0x08, 0x10, 0x14, 0), (0xE4, 0xEC, 0xF0, 1)):
        pair = _expect_root(read, body, pair_offset, "r3", root)
        load = _expect(read, body, load_offset, "ldr", "r3, [r3, #0x90]")
        _no_branch_or_clobber(read, body, pair_offset + 8, load_offset, "r3")
        compare = _expect(read, body, compare_offset, "cmp", f"r3, #{value}")
        if compare_offset != load_offset + 4:
            _fail("display-reconfigured comparison is not adjacent to its field load")
        checks.append({"value": value, "root_pair": pair,
                       "load": load, "compare": compare})
    return {"root_offset": 0x90, "checks": checks}


def _check_output_consumer(firmware_id: str, read, body: dict,
                           name: str, root: int, assets: dict):
    offsets = preview_state_offsets(firmware_id, assets)
    tv_field, panel_field = offsets["tv_type"], offsets["panel"]
    if name == "s54hx_configure_result_output":
        pair_offset, tv_offset, panel_offset = 0xA8, 0x124, 0x12C
        fp_tv, fp_panel = (_signed_hex(offsets["frame_tv"]),
                           _signed_hex(offsets["frame_panel"]))
        output_stores = ((0x128, "str", f"r3, [fp, #{fp_tv}]"),
                         (0x130, "str", f"r3, [fp, #{fp_panel}]"))
    else:
        pair_offset, tv_offset, panel_offset = 0xB0, 0xD0, 0xD8
        output_stores = ((0xD4, "str", "r3, [r5, #0x50]"),
                         (0xDC, "str", "r3, [r5, #0x54]"))
    pair = _expect_root(read, body, pair_offset, "r4", root)
    _no_branch_or_clobber(read, body, pair_offset + 8, panel_offset + 4, "r4")
    tv_load = _expect(read, body, tv_offset, "ldr", f"r3, [r4, #{tv_field:#x}]")
    tv_store = _expect(read, body, *output_stores[0])
    panel_load = _expect(read, body, panel_offset, "ldr", f"r3, [r4, #{panel_field:#x}]")
    panel_store = _expect(read, body, *output_stores[1])
    if (tv_offset + 4 != output_stores[0][0]
            or panel_offset + 4 != output_stores[1][0]):
        _fail(name + " output words are not copied directly to their consumer result")
    return {"root_pair": pair,
            "tv_type": {"root_offset": tv_field, "load": tv_load, "store": tv_store},
            "panel": {"root_offset": panel_field, "load": panel_load, "store": panel_store},
            "body_role": name}


def qualify_preview_state_fields(firmware_id: str, bodies: dict, rows: dict,
                                 read, roots: dict, assets: dict) -> dict:
    """Check field offsets through pinned handlers and independent consumers."""
    if firmware_id not in FIRMWARES:
        _fail("unsupported firmware identity")
    try:
        selected_root = roots["operation_preview_state"]
        root = _number(selected_root["address"], "selected root")
        source_root = _number(
            assets["root_pins"][SOURCE]["operation_preview_state"], "source root")
        target_root = _number(
            assets["root_pins"][firmware_id]["operation_preview_state"], "selected root pin")
    except (KeyError, TypeError) as error:
        raise PreviewStateContractError(
            "HDMI preview-state contract has no ordinary selected root pin") from error
    if root != target_root:
        _fail("ordinary selected data root differs from its firmware pin")
    if ("source_address" in selected_root
            and _number(selected_root["source_address"], "selected source root") != source_root):
        _fail("ordinary selected root names a different source data root")

    selected = _load_rows(firmware_id, rows)
    body_proofs = {}
    for name in BODY_NAMES:
        if name in START_VALUES:
            body_proofs[name] = _start_body(
                firmware_id, name, selected.get(name), bodies.get(name), read, assets)
        else:
            body = _body(firmware_id, name, selected.get(name), read)
            expected_entry, expected_size, expected_hash = BODY_PINS[name][firmware_id]
            if (body["entry"] != expected_entry or body["size"] != expected_size
                    or body["sha256"] != expected_hash):
                _fail(name + " complete body differs from its reviewed pin")
            body_proofs[name] = body

    offsets = preview_state_offsets(firmware_id, assets)
    state_writers = _check_state_writers(firmware_id, read, body_proofs, root)
    flag_writer = _check_flag_writer(
        firmware_id, read, body_proofs["operation_start_through_4002"], root, assets)
    state_readers = {
        name: _check_reader(read, body_proofs[name], name, root)
        for name in READER_SITES
    }
    flag_reader = _check_flag_reader(
        read, body_proofs["operation_advance_capture_stage"], root)
    copy_wrapper = _copy_wrapper(read, body_proofs["interface_copy_memory"])
    copy_sites = [
        _check_copy_site(firmware_id, read, body_proofs[name], name, root,
                         body_proofs["interface_copy_memory"]["entry"], assets)
        for name in START_VALUES
    ]
    output_consumers = {
        name: _check_output_consumer(firmware_id, read, body_proofs[name], name, root, assets)
        for name in ("s54hx_configure_result_output", "result_build_output_settings")
    }
    return {
        "root": {
            "address": root,
            "source_address": source_root,
            "unit": selected_root.get("unit", "main"),
            "grade": selected_root.get("grade"),
        },
        "fields": {
            "state": {"offset": 0x1C, "writers": state_writers,
                      "readers": state_readers},
            "display_reconfigured": {
                "offset": 0x90,
                "writer": flag_writer,
                "reader": flag_reader,
            },
            "output_selection": {
                "tv_type_offset": offsets["tv_type"],
                "panel_offset": offsets["panel"],
                "copy_size": 12,
                "copy_wrapper": body_proofs["interface_copy_memory"],
                "copy_implementation_call": copy_wrapper,
                "copy_sites": copy_sites,
                "consumers": output_consumers,
            },
        },
        "bodies": body_proofs,
    }
