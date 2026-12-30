"""The XP5 key read hook and key codes, read from each selected body's stock image bytes and its
control catalog.

The UI loop's message step (X-E5 1.12 0x02f40664) calls the UI receive and then reads the message
through x19: the hooked word, the retry address and the phase bits the step splits off are checked
here, and every key code field against the name stock's own key table gives that code. A body that
selects the part adds its row to BODIES."""

import csv
import json
import struct
from pathlib import Path

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage
from tools import stock_facts

# Firmware: the stock symbol of the UI receive the step calls.
BODIES = {
    "xe5-112": "ui_receive_event",
    "xs20-330": "ui_receive_wrapper",
}
# Target field: the name of the key in stock's key name table.
KEY_NAMES = {
    "ui_key_menu_ok": "EXE_M",
    "ui_key_disp_back": "DISP_B",
    "ui_key_play": "K_PLAY",
    "ui_key_q": "K_Q",
    "ui_key_shutter_half": "S1",
    "ui_key_stick_up": "8DIR_U",
    "ui_key_stick_right": "8DIR_R",
    "ui_key_stick_down": "8DIR_D",
    "ui_key_stick_left": "8DIR_L",
    "ui_key_stick_push": "8DIR_PUSH",
    "ui_key_rear_dial_left": "CMD_LEFT",
    "ui_key_rear_dial_right": "CMD_RIGHT",
    "ui_key_rear_dial_push": "CMD_PUSH",
    "ui_key_front_dial_left": "CMD2_L",
    "ui_key_front_dial_right": "CMD2_R",
    "ui_key_front_dial_push": "CMD2_PUSH",
}
# Target field of a button with no role (FM_Input_buttonCode): the names stock gives the button
# on the bodies. A body with one AEL/AFL button names that; the movie record button posts the
# function-button code on a body whose record button is assignable.
BUTTON_NAMES = {
    "ui_key_ae_lock": {"KEY_FUNC_AE_LOCK", "KEY_FUNC_AEAF_LOCK"},
    "ui_key_movie_rec": {"KEY_MOVIE_REC", "KEY_FUNC_REC"},
}
# A dial's push has stock's code on every body; a body whose dial has no push switch has no
# physical key that posts it.
PUSH_DIALS = {"ui_key_rear_dial_push": "rear_command_dial", "ui_key_front_dial_push": "front_command_dial"}
HERE = Path(__file__).resolve().parent


class Body:
    def __init__(self, firmware):
        self.firmware = firmware
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.site = int(self.target["ui_key_receive_site"], 0)
        self.word = int(self.target["ui_key_receive_word"], 0)
        self.again = int(self.target["ui_key_receive_again"], 0)
        self.leave = int(self.target["ui_key_receive_leave"], 0)
        self.image = FirmwareImage(firmware)

    def symbol(self, name):
        with stock_facts.ledger_file(self.firmware, 'symbols.tsv').open(newline="") as rows:
            for row in csv.reader(rows, delimiter="\t"):
                if len(row) > 2 and row[2] == name:
                    return int(row[0], 0)
        raise KeyError(name)

    def push_switch(self, dial):
        """Whether the body's command dial has a push switch (its control record)."""
        record = json.loads((mod.ROOT / f"fujimod/catalog/bodies/{self.firmware.split('-')[0]}/controls.json").read_text())
        return record["controls"][dial]["pushable"]

    def post_code(self):
        """The code mods post functions to the UI task with, on a body that posts them so."""
        code = self.target.get("ui_event_post_code")
        return None if code is None else int(code, 0)

    def controls(self):
        for path in (mod.ROOT / "fujimod/catalog/firmware").glob("*/*/control-ids.generated.json"):
            document = json.loads(path.read_text())
            if document.get("firmware_id") == self.firmware:
                return document
        raise KeyError(self.firmware)


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def test_the_site_follows_the_call_of_the_ui_receive(body):
    """The thunk runs at the return of the receive: the instruction before the site is the direct
    call, and the hooked word copies the status into a callee-saved register, so it can be replayed
    anywhere."""
    call, word = struct.unpack("<II", body.image.read(body.site - 4, 8))
    assert word == body.word
    assert call >> 26 == 0x25
    offset = call & 0x03FFFFFF
    offset -= (offset & 0x02000000) << 1
    assert body.site - 4 + offset * 4 == body.symbol(BODIES[body.firmware])
    # mov wN, w0 (orr wN, wzr, w0) with N callee-saved
    assert word & 0xFFFFFFE0 == 0x2A0003E0
    assert 19 <= word & 0x1F <= 28


def test_the_retry_address_loads_the_receive_argument(body):
    """A kept key goes back to the instruction that loads the receive's one argument from the
    step's frame; nothing between it and the site but the call."""
    assert body.again == body.site - 8
    (word,) = struct.unpack("<I", body.image.read(body.again, 4))
    # add x0, sp, #imm12
    assert word & 0xFFC003FF == 0x910003E0


def test_the_step_reads_the_message_through_x19_and_splits_the_phase_bits(body):
    """After the site the step loads the message word from [x19], tests it without bits 0x400 and
    0x800 against 0x5fff and stores those two bits apart: the layout and constants of keys.h."""
    header = (HERE.parent / "keys.h").read_text()
    assert "FM_INPUT_XP5_MESSAGE_REPEAT 0x400u" in header
    assert "FM_INPUT_XP5_MESSAGE_RELEASE 0x800u" in header
    assert "FM_INPUT_XP5_KEY_CODE_MAX 0x5fffu" in header
    text = [f"{instruction.mnemonic} {instruction.op_str}"
            for instruction in body.image.decoder.disasm(body.image.read(body.site, 0x100), body.site)]
    load = text.index("ldr w0, [x19]")
    assert text[load + 1] == "and w2, w0, #0xfffff3ff"
    assert text[load + 2] == "mov w1, #0x5fff"
    assert text[load + 3] == "cmp w2, w1"
    assert "and w1, w0, #0xc00" in text
    assert "strh w1, [x19, #8]" in text
    # The message is still whole at the site: x19 and x0 are not written before that load.
    for line in text[:load]:
        assert not line.startswith(("str w", "strh w")) or "[x19" not in line


def step_function(body):
    """The start of the message step: the nearest frame push before the site."""
    address = body.site
    while struct.unpack("<I", body.image.read(address, 4))[0] & 0xFFC07FFF != 0xA9807BFD:
        address -= 4
    return address


def test_a_status_that_is_not_zero_leaves_the_step_with_no_message(body):
    """The thunk ends a receive whose kept message began a wait with a status of its own, at the
    leave address. After the site the step tests the copied status before it reads the message,
    and the branch it takes returns that status with the frame restored, on some bodies after it
    reports the failed receive. The leave address is the instruction after the site where the
    branch goes straight to that return, and the return itself where a report comes first."""
    register = body.word & 0x1F
    text = [f"{instruction.mnemonic} {instruction.op_str}"
            for instruction in body.image.decoder.disasm(body.image.read(body.site, 0x40), body.site)]
    load = text.index("ldr w0, [x19]")
    tests = [line for line in text[:load] if line.startswith(f"cbnz w{register}, #")]
    assert len(tests) == 1
    leave = int(tests[0].rsplit("#", 1)[1], 0)
    tail = [f"{instruction.mnemonic} {instruction.op_str}".strip()
            for instruction in body.image.decoder.disasm(body.image.read(leave, 0x14), leave)]
    if tail[0] == f"mov w0, w{register}":
        assert body.leave == body.site + 4
    else:
        # The branch reports first (a call with a string argument); the return follows.
        assert tail[0].startswith("adrp x0, #") and tail[2].startswith("bl #")
        assert body.leave != body.site + 4
        tail = [f"{instruction.mnemonic} {instruction.op_str}".strip()
                for instruction in body.image.decoder.disasm(body.image.read(body.leave, 0x14), body.leave)]
        # No frame slot is saved between the site and the test, so the return restores what the
        # step's entry pushed.
        between = text[:text.index(tests[0])]
        assert not any(line.startswith(("stp ", "str x")) for line in between)
    assert tail[0] == f"mov w0, w{register}"
    assert tail[-1] == "ret"
    assert all(line.startswith("ldp ") for line in tail[1:-1])


def test_the_waiting_mark_is_the_byte_the_ui_loop_tests_before_it_receives(body):
    """The UI loop calls the message step at two places, each with the UI message in x19 as the
    argument. Before the receive of a pass it loads one byte at a fixed distance from the message
    and, when the byte is set, goes to the first of the two calls (its waiting mode); otherwise it
    reaches the second. The field is that byte's address."""
    step = step_function(body)
    sites = sorted(body.image.direct_call_sites(step))
    assert len(sites) == 2
    loop = sites[0]
    while struct.unpack("<I", body.image.read(loop, 4))[0] & 0xFFC07FFF != 0xA9807BFD:
        loop -= 4
    text = [(instruction.address, f"{instruction.mnemonic} {instruction.op_str}")
            for instruction in body.image.decoder.disasm(body.image.read(loop, sites[1] + 0x400 - loop), loop)]
    lines = [line for _, line in text]
    for site in sites:
        assert lines[[address for address, _ in text].index(site) - 1] == "mov x0, x19"
    page = next(line for line in lines if line.startswith("adrp x19, #"))
    low = next(line for line in lines if line.startswith("add x19, x19, #"))
    message = int(page.rsplit("#", 1)[1], 0) + int(low.rsplit("#", 1)[1], 0)
    marks = []
    for index, (_, line) in enumerate(text[:-2]):
        if not (line.startswith("add x0, x19, #") and ", lsl #12" in line):
            continue
        load, branch = lines[index + 1], lines[index + 2]
        if load.startswith("ldrb w0, [x0, #") and branch.startswith("cbnz w0, #"):
            target = int(branch.rsplit("#", 1)[1], 0)
            if target == sites[0] - 4:
                high = int(line.split("#")[1].split(",")[0], 0) << 12
                marks.append(message + high + int(load.rsplit("#", 1)[1].rstrip("]"), 0))
    assert marks == [int(body.target["ui_loop_waiting"], 0)]


def test_each_key_code_is_the_code_stocks_key_table_names(body):
    document = body.controls()
    names = {key["name"]: key["event"] for key in document["debug_keys"]}
    posted = {row["event"] for row in document["event_translation"]["rows"]}
    codes = {}
    for field, name in KEY_NAMES.items():
        code = int(body.target[field], 0)
        assert code == names[name], field
        dial = PUSH_DIALS.get(field)
        if dial is None or body.push_switch(dial):
            assert code in posted, f"no physical key of the body posts {field}"
        assert 0 < code <= 0x5FFF
        codes[field] = code
    assert len(set(codes.values())) == len(codes)


def test_each_button_code_is_a_key_of_the_table_that_stock_names_as_that_button(body):
    names = event_names(body.image)
    codes = set(table_codes(body))
    roles = {int(body.target[field], 0) for field in KEY_NAMES}
    states = {int(code, 0) for code in body.target["ui_key_states"]}
    for field, allowed in BUTTON_NAMES.items():
        code = int(body.target[field], 0)
        assert names[code] in allowed, field
        assert code in codes and code < position_code_min(), field
        assert code not in roles | states, field


def test_the_key_table_is_stocks_translation_table(body):
    """A code is a key when stock's translation table (rows of the physical key, its UI code and a
    flag) posts it: the address and row count are the catalog's, the rows in the image carry the
    catalog's codes, and the code mods post functions to the UI task with is not among them."""
    table = body.controls()["event_translation"]
    address = int(body.target["ui_key_table"], 0)
    rows = int(body.target["ui_key_table_rows"])
    assert table["stride"] == 12
    assert address == table["address"]
    assert rows == len(table["rows"])
    words = struct.unpack(f"<{3 * rows}I", body.image.read(address, 12 * rows))
    assert [{"physical_key": words[3 * row], "event": words[3 * row + 1]} for row in range(rows)] == table["rows"]
    codes = {words[3 * row + 1] for row in range(rows)}
    for field in KEY_NAMES:
        dial = PUSH_DIALS.get(field)
        if dial is None or body.push_switch(dial):
            assert int(body.target[field], 0) in codes, field
    assert body.post_code() not in codes


# Stock's names of the key table rows below the position codes: the states of the body (a
# detection line, a sensor, a selector's position), and the keys someone presses. A body whose
# table has a row with a name in neither set fails here until the row is put in one.
STATE_NAMES = {
    "KEY_USB", "KEY_CARD_DET", "KEY_CARD2_DET", "KEY_HDTV", "KEY_FOCUS_AF", "KEY_FOCUS_CAF",
    "KEY_FOCUS_MF", "KEY_EYE_SENSOR", "KEY_FLASH_EXT", "KEY_EXT_MICROPHONE", "KEY_HEADPHONE_ON",
    "KEY_LENS_DET", "KEY_MA_MENU", "KEY_XLR_DETECT", "KEY_EXT_TERMINAL_DETECT",
    "KEY_EXT_3_5_DETECT",
    # The X-S20's table also carries its power switch, the adapter, flash and finder
    # detections, and the positions of the screen hinge and the grip's levers.
    "KEY_POWER", "KEY_ADP_DET", "KEY_FLASH_POPUP", "KEY_EVF_EXT", "KEY_HEADPHONE_OFF",
    "KEY_LCD_VARI_NORMAL", "KEY_LCD_VARI_MIRROR", "KEY_LCD_VARI_ROTATE", "KEY_LCD_VARI_OFF",
    "KEY_GRIP_BOOST_ON", "KEY_GRIP_BOOST_ECO", "KEY_GRIP_BOOST_NORMAL",
    "KEY_BOOST_LEVER_ON", "KEY_BOOST_LEVER_OFF", "KEY_BOOST_LEVER_NONE",
}
PRESSED_NAMES = {
    "KEY_S1", "KEY_S2", "KEY_MOVIE_REC", "KEY_REMOTE_SG_ZOOM_TELE", "KEY_REMOTE_SG_ZOOM_TELE2",
    "KEY_REMOTE_SG_ZOOM_WIDE", "KEY_REMOTE_SG_ZOOM_WIDE2", "KEY_OK", "KEY_DISP_BACK", "KEY_PLAY",
    "KEY_Q", "KEY_CMD2_LEFT", "KEY_CMD2_RIGHT", "KEY_CMDL_LEFT", "KEY_CMDL_RIGHT", "KEY_CMDL_PUSH",
    "KEY_CMD2_PUSH", "KEY_8DIR_PUSH", "KEY_8DIR_UP", "KEY_8DIR_DOWN", "KEY_8DIR_LEFT",
    "KEY_8DIR_RIGHT", "KEY_8DIR_LEFT_DOWN", "KEY_8DIR_LEFT_UP", "KEY_8DIR_RIGHT_UP",
    "KEY_8DIR_RIGHT_DOWN", "KEY_DRIVE", "KEY_FUNCTION", "KEY_FUNCTION2", "KEY_FUNC_AEAF_LOCK",
    "KEY_EVF_OVF", "KEY_ND_FILTER", "KEY_BOTTOM",
    "KEY_UP", "KEY_DOWN", "KEY_LEFT", "KEY_RIGHT", "KEY_EXPOSURE", "KEY_FUNCTION3", "KEY_LIGHT",
    "KEY_FUNC_REC", "KEY_FUNC_ISO", "KEY_FUNC_WB", "KEY_FUNC_AE_LOCK", "KEY_FUNC_AF_ON",
    "KEY_ZOOM_TELE", "KEY_ZOOM_WIDE", "KEY_ZOOM_TELE2", "KEY_ZOOM_WIDE2",
    "KEY_FUNC_DIAL_RIGHT", "KEY_FUNC_DIAL_LEFT",
}
POSITION_NAMES = ("KEY_SHUTTER_DIAL_", "KEY_EXP_DIAL_", "KEY_ISO_DIAL_", "KEY_FSIM_")
MODE_DIAL_SUFFIX = "_MODE"      # a mode dial's positions (KEY_PROGRAM_MODE, KEY_C1_MODE)


def event_names(image):
    """Stock's routine that names a UI code for its log: a chain of comparisons of w0 with a
    constant, each with a branch to `adrp x0; add x0; ret`. It is found from the eye sensor's
    name: the chain is the code before the place that returns that string."""
    stubs = []
    for text in image.patterns(b"KEY_EYE_SENSOR\0"):
        add = struct.pack("<I", 0x91000000 | (text & 0xFFF) << 10)
        for address in image.patterns(add):
            page = next(image.decoder.disasm(image.read(address - 4, 4), address - 4), None)
            if page is not None and page.mnemonic == "adrp" and page.op_str == f"x0, #{text & ~0xFFF:#x}":
                stubs.append(address)
    assert len(stubs) == 1
    start = stubs[0]
    # The chain begins with the comparison with 1.
    while struct.unpack("<I", image.read(start, 4))[0] != 0x7100041F:
        start -= 4
    instructions = list(image.decoder.disasm(image.read(start, stubs[0] + 0x4000 - start), start))
    index = {instruction.address: place for place, instruction in enumerate(instructions)}
    names, constant, code = {}, None, None
    for instruction in instructions:
        mnemonic, operands = instruction.mnemonic, instruction.op_str
        if mnemonic == "ret":
            break
        if mnemonic == "mov" and operands.startswith("w1, #"):
            constant = int(operands.split("#")[1], 0)
        elif mnemonic == "movk" and operands.startswith("w1, #"):
            parts = operands.split(",")
            shift = int(parts[2].split("#")[1], 0) if len(parts) > 2 else 0
            constant = (constant or 0) & ~(0xFFFF << shift) | int(parts[1].strip().lstrip("#"), 0) << shift
        elif mnemonic == "cmp" and operands.startswith("w0, #"):
            parts = operands.split(",")
            code = int(parts[1].strip().lstrip("#"), 0) << (int(parts[2].split("#")[1], 0) if len(parts) > 2 else 0)
        elif mnemonic == "cmp" and operands == "w0, w1":
            code = constant
        elif mnemonic == "b.eq" and code is not None:
            place = index.get(int(operands.lstrip("#"), 0))
            if place is not None and instructions[place].mnemonic == "adrp" and instructions[place + 1].mnemonic == "add":
                address = (int(instructions[place].op_str.split("#")[1], 0)
                           + int(instructions[place + 1].op_str.split("#")[1], 0))
                names[code] = image.read(address, 48).split(b"\0")[0].decode("ascii")
    return names


def table_codes(body):
    rows = int(body.target["ui_key_table_rows"])
    words = struct.unpack(f"<{3 * rows}I", body.image.read(int(body.target["ui_key_table"], 0), 12 * rows))
    return [words[3 * row + 1] for row in range(rows)]


def position_code_min():
    header = (HERE.parent / "keys.h").read_text()
    return int(header.split("FM_INPUT_XP5_POSITION_CODE_MIN ")[1].split("u")[0], 0)


def test_the_states_are_the_table_rows_stock_names_as_detections_sensors_and_selectors(body):
    """A filter may not keep a state of the body (keys.h, FM_InputXp5_isState). Below the position
    codes the states are a list of the body: exactly the codes of stock's key table rows that
    stock's own log names as a detection line, a sensor or a selector position; every other row
    there has the name of a key someone presses."""
    names = event_names(body.image)
    limit = position_code_min()
    states = [int(code, 0) for code in body.target["ui_key_states"]]
    assert states == sorted(set(states))
    low = sorted({code for code in table_codes(body) if code < limit})
    for code in low:
        assert names.get(code) in STATE_NAMES | PRESSED_NAMES, hex(code)
    assert states == [code for code in low if names[code] in STATE_NAMES]
    assert names[0x2D] == "KEY_EYE_SENSOR" and 0x2D in states
    assert body.post_code() not in states


def test_the_power_switch_is_no_row_of_the_key_table(body):
    """The power switch's message is no key of the body (FM_Input_codeKind answers OTHER or STATE,
    so a page that keeps the body's keys leaves it to stock). Stock's translation keeps the switch in the row
    just before the table the catalog names, which its search skips and compares by the physical
    key instead: that row's code is the one stock's key names call POWER, and no row of the table
    carries it. The emulator's trace of the switch set to OFF showed that code's release."""
    names = {key["name"]: key["event"] for key in body.controls()["debug_keys"]}
    address = int(body.target["ui_key_table"], 0)
    if names["POWER"] in table_codes(body):
        # A body whose table carries the switch as a row lists it as a state: STATE, also left
        # to stock.
        assert names["POWER"] in [int(code, 0) for code in body.target["ui_key_states"]]
        return
    physical, code, flag = struct.unpack("<3I", body.image.read(address - 12, 12))
    assert code == names["POWER"] and flag == 0
    assert physical not in {row["physical_key"] for row in body.controls()["event_translation"]["rows"]}
    assert code not in table_codes(body)


def test_the_position_codes_are_the_table_rows_from_the_constant_up(body):
    """Stock's names end the key codes below FM_INPUT_XP5_POSITION_CODE_MIN and the position
    codes above it, and every row of the key table at or above it is a dial's or the film
    selector's position; none of them is one of the key roles."""
    names = event_names(body.image)
    limit = position_code_min()
    by_name = {name: code for code, name in names.items()}
    assert by_name["KEYEVENT_KEY_END"] < by_name["KEYEVENT_KEY_UNUSED_END"] < limit
    assert limit < by_name["KEYEVENT_MODE_END"] < by_name["KEYEVENT_MODE_UNUSED_END"] <= 0x5FFF
    high = sorted({code for code in table_codes(body) if limit <= code <= 0x5FFF})
    assert high
    for code in high:
        assert names[code].startswith(POSITION_NAMES) or names[code].endswith(MODE_DIAL_SUFFIX), hex(code)
    for field in KEY_NAMES:
        assert int(body.target[field], 0) < limit


def instructions(body, address, size):
    return [(i.address, i.mnemonic, i.op_str) for i in body.image.decoder.disasm(body.image.read(address, size), address)]


def call_target(op_str):
    return int(op_str.lstrip("#"), 0)


def test_the_idle_restart_deletes_and_creates_stocks_timer_3_whose_end_posts_user3(body):
    # Stock's UI one-shot timers keep their handles in a table of the UI work area; the restart
    # first deletes timer 3 (a helper that loads 3 and calls the delete) and then creates it anew
    # with index 3 and a callback that posts USER3 (0xa002), stock's inactivity end.
    restart = int(body.target["ui_idle_restart"], 0)
    code = instructions(body, restart, 0x214)
    calls = [call_target(op) for _, mnemonic, op in code if mnemonic == "bl"]
    helper = instructions(body, calls[0], 0x18)
    assert [(m, op) for _, m, op in helper[2:3]] == [("mov", "w0, #3")]
    delete = call_target(helper[3][2])
    assert helper[3][1] == "bl"
    creates = [index for index, (_, m, op) in enumerate(code) if m == "bl" and
               any(line[1:] == ("mov", "w3, #3") for line in code[max(0, index - 8):index])]
    assert creates
    # The create's first argument is stock's UI timer kind (0x152 or 0x150 by firmware).
    assert any(line[1:] in (("mov", "w0, #0x152"), ("mov", "w0, #0x150")) for line in code[creates[0] - 4:creates[0]])
    callback = None
    for _, m, op in code[creates[0] - 8:creates[0]]:
        if m == "adrp" and op.startswith("x2, #"):
            callback = int(op.split("#")[1], 0)
        elif m == "add" and op.startswith("x2, x2, #") and callback is not None:
            callback += int(op.rsplit("#", 1)[1], 0)
    posted = instructions(body, callback, 0x20)
    assert ("mov", "w0, #0xa002") in [line[1:] for line in posted]

    # The timer word: the delete loads entry `index` of the table at 4 * (base offset + index).
    lines = instructions(body, delete, 0x30)
    offset = next((int(op.rsplit("#", 1)[1], 0) for _, m, op in lines if m == "mov" and op.startswith("x1, #")), None)
    if offset is not None:
        page = next(int(op.split("#")[1], 0) for _, m, op in lines if m == "adrp" and op.startswith("x0, #"))
        low = next(int(op.rsplit("#", 1)[1], 0) for _, m, op in lines if m == "add" and op.startswith("x0, x0, #"))
        assert int(body.target["ui_idle_timer"], 0) == page + low + 4 * (offset + 3)
        return
    # The other form: 4 * index plus a distance in two adds, the work area's address, and the
    # load's own offset.
    operands = [(m, op) for _, m, op in lines]
    assert operands[4][0] == "ubfiz" and operands[4][1].startswith("x1, x19, #2")
    high = next(int(op.split("#")[1].split(",")[0], 0) << 12 for m, op in operands
                if m == "add" and op.startswith("x0, x1, #") and op.endswith("lsl #12"))
    middle = next(int(op.rsplit("#", 1)[1], 0) for m, op in operands if m == "add" and op.startswith("x0, x0, #"))
    page = next(int(op.split("#")[1], 0) for m, op in operands if m == "adrp" and op.startswith("x1, #"))
    low = next(int(op.rsplit("#", 1)[1], 0) for m, op in operands if m == "add" and op.startswith("x1, x1, #"))
    load = next(int(op.rsplit("#", 1)[1].rstrip("]"), 0) for m, op in operands if m == "ldr" and op.startswith("w0, [x1, #"))
    assert int(body.target["ui_idle_timer"], 0) == page + low + high + middle + load + 4 * 3


def test_the_part_declares_exactly_the_fields_checked_here():
    # ui_event_send, stock's UI message sender FM_Input_keyToStock posts a key with, is the
    # field lib/tasks/xp5/stock posts through; its test reads the sender's code.
    fields = json.loads((HERE.parent / "lib.json").read_text())["target_fields"]
    assert sorted(fields) == sorted([*KEY_NAMES, *BUTTON_NAMES, "ui_key_receive_site", "ui_key_receive_word",
                                     "ui_key_receive_again", "ui_key_receive_leave", "ui_key_table", "ui_key_table_rows",
                                     "ui_key_states", "ui_loop_waiting", "ui_event_send",
                                     "ui_idle_timer", "ui_idle_restart"])
    tasks = json.loads((mod.LIBS / "tasks/xp5/stock/lib.json").read_text())["target_fields"]
    assert "ui_event_send" in tasks
