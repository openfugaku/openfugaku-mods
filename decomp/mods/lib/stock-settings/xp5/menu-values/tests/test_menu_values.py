"""The stock facts of the XP5 menu-values part, read from each selected body's stock image and
symbol table.

The part reads a setting's value and list through stock's menu routines and changes it the way
stock's shooting code does: it records one "change a setting" command and runs the shooting
display's command step. The checks here hold the target fields to the named stock symbols and to
a place in stock's own code that makes the same pair of calls with the same source word. What the
calls do at run time is shown by the app's emulator runs, not
here. A body that selects the part adds its row to BODIES."""

import csv
import json
import struct

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage
from tools import stock_facts

# Firmware: target field -> stock symbol.
BODIES = {
    "xe5-112": {
        "stock_setting_list_info": "menu_node_list_info",
        "stock_setting_row": "menu_node_row_descriptor_get",
        "stock_setting_value_get": "menu_setting_value_get",
        "stock_setting_change": "menu_setting_commit",
        "stock_setting_command": "menu_msg_send",
    },
}
# The symbol of stock's registry of menus: {int number; node *} rows.
REGISTRY = "menu_registry"
# The state table's symbol, and the places in it of the "change a setting" machine of the
# shooting display and of the shooting display's own screen state.
STATE_TABLE = "ui_current_operation_status"
CHANGE_MACHINE = 0x1C
SCREEN_MACHINE = 0x46


class Body:
    def __init__(self, firmware):
        self.firmware = firmware
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.image = FirmwareImage(firmware)

    def field(self, name):
        value = self.target[name]
        return int(value, 0) if isinstance(value, str) else value

    def symbol(self, name):
        with stock_facts.ledger_file(self.firmware, 'symbols.tsv').open(newline="") as rows:
            for row in csv.reader(rows, delimiter="\t"):
                if len(row) > 2 and row[2] == name:
                    return int(row[0], 0)
        raise KeyError(name)

    def text(self, address, size):
        return [f"{instruction.mnemonic} {instruction.op_str}".strip()
                for instruction in self.image.instructions(address, size)]


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def test_the_routines_are_the_named_stock_symbols(body):
    for field, name in BODIES[body.firmware].items():
        assert body.field(field) == body.symbol(name), field


def test_the_state_words_are_places_of_stocks_state_table(body):
    table = body.symbol(STATE_TABLE)
    assert body.field("stock_setting_change_state") == table + 2 * CHANGE_MACHINE
    assert body.field("stock_setting_screen_state") == table + 2 * SCREEN_MACHINE


def test_stock_makes_the_same_pair_of_calls_with_the_same_source(body):
    """Stock's shooting code changes a setting with change(setting, key, source, 0) followed at
    once by the command step. One such place passes the part's source word: the instruction
    before the step's call calls the change (or its wrapper that only clears the fourth
    argument), and w2 is loaded with the source just before."""
    change = body.field("stock_setting_change")
    run = body.field("stock_setting_change_run")
    source = body.field("stock_setting_change_source")
    wrappers = {change}
    for site in body.image.direct_call_sites(change):
        before = body.text(site - 12, 12)
        if before[0].startswith("stp x29, x30, [sp, #-") and before[1:] == ["mov x29, sp", "mov w3, #0"]:
            wrappers.add(site - 12)
    found = []
    for site in body.image.direct_call_sites(run):
        (call,) = body.text(site - 4, 4)
        if not call.startswith("bl #"):
            continue
        if int(call[4:], 0) not in wrappers:
            continue
        if f"mov w2, #{source:#x}" in body.text(site - 16, 12):
            found.append(site)
    assert found, "no stock place changes a setting with this source and runs the step"


def test_stocks_menu_changes_a_setting_with_the_menu_source(body):
    """Stock's menu changes the setting of the open list to the key under its cursor with
    change(setting, key, source of the menu) and calls a step at once that is not the shooting
    display's. The setting and the key are answers of two calls just before."""
    change = body.field("stock_setting_change")
    run = body.field("stock_setting_change_run")
    source = body.field("stock_setting_change_source_menu")
    assert source != body.field("stock_setting_change_source")
    wrappers = {change}
    for site in body.image.direct_call_sites(change):
        before = body.text(site - 12, 12)
        if before[0].startswith("stp x29, x30, [sp, #-") and before[1:] == ["mov x29, sp", "mov w3, #0"]:
            wrappers.add(site - 12)
    found = []
    for wrapper in wrappers:
        for site in body.image.direct_call_sites(wrapper):
            before = body.text(site - 24, 24)
            (after,) = body.text(site + 4, 4)
            if (f"mov w2, #{source:#x}" in before[-3:] and sum(line.startswith("bl #") for line in before) == 2
                    and after.startswith("bl #") and int(after[4:], 0) != run):
                found.append(site)
    assert found


def test_stock_names_the_source_words_and_the_parts_is_its_other(body):
    """Stock's image names the source words in one routine (word in w0, the name's address out):
    UI_SETP_KIND_MENU for the menu's and UI_SETP_KIND_OTHER for the one the part's own change
    carries, which is neither the menu's nor the shooting display's."""
    menu = body.field("stock_setting_change_source_menu")
    other = body.field("stock_setting_change_source_other")
    assert other not in (menu, body.field("stock_setting_change_source"))
    (menu_name,) = body.image.strings("UI_SETP_KIND_MENU")
    (other_name,) = body.image.strings("UI_SETP_KIND_OTHER")
    found = []
    for site in body.image.patterns(struct.pack("<I", 0x52800002 | other << 5)):  # mov w2, #other
        text = body.text(site - 0x40, 0x64)
        if text[0] != f"cmp w0, #{menu >> 12:#x}, lsl #12" or text[16:19] != [f"mov w2, #{other:#x}", "cmp w0, w2", "csel x0, x1, xzr, eq"]:
            continue
        names = []
        for page, add in ((text[14], text[15]), (text[20], text[21])):
            assert page.startswith("adrp x") and add.startswith("add x")
            names.append(int(page.split("#")[1], 0) + int(add.split("#")[1], 0))
        assert text[1] == f"b.eq #{site - 0x40 + 0x50:#x}"
        found.append(names)
    assert found == [[other_name, menu_name]]


def test_only_the_menus_source_ends_a_change_with_the_menus_routine(body):
    """After the step has applied a change, a routine of stock's takes the event (0x805b), reads
    the kept command's source word and compares it with the menu's. For the menu's word, and
    for no other, it goes to a place that calls one routine with the event and leaves: the
    menu's (it redraws the menu screen stock's menu cursor names, the one shown last). The part's word is not the menu's, so its change never
    comes there."""
    menu = body.field("stock_setting_change_source_menu")
    found = []
    for site in body.image.patterns(struct.pack("<I", 0x52800000 | 0x805B << 5)):  # mov w0, #0x805b
        text = body.text(site, 0x38)
        compares = [i for i, line in enumerate(text[:-1]) if line.startswith("cmp w")
                    and line.endswith(f", #{menu >> 12:#x}, lsl #12") and text[i + 1].startswith("b.eq #")]
        if not text[1].startswith("cmp w") or not text[2].startswith("b.ne #") or not compares:
            continue
        place = body.text(int(text[compares[0] + 1][6:], 0), 12)
        if place[0].startswith("mov w0, w") and place[1].startswith("bl #") and place[2].startswith("b #"):
            found.append(site)
    assert len(found) == 1, [hex(site) for site in found]
    assert body.field("stock_setting_change_source_other") != menu


def _menu_lists(body, root_field):
    """The settings of the nodes with rows below one of stock's menus."""
    registry = body.symbol(REGISTRY)
    root = None
    while root is None:
        number, node = struct.unpack("<i4xQ", body.image.read(registry, 16))
        assert node
        if number == body.field(root_field):
            root = node
        registry += 16
    lists, seen, stack = set(), set(), [root]
    while stack:
        address = stack.pop()
        if address in seen:
            continue
        seen.add(address)
        (setting,) = struct.unpack("<i", body.image.read(address + 8, 4))
        (children,) = struct.unpack("<Q", body.image.read(address + 0x20, 8))
        rows = 0
        while children and rows < 256:
            key, child = struct.unpack("<i4xQ", body.image.read(children + 16 * rows, 16))
            if key == 0x7FFFFFFE:
                break
            rows += 1
            if child:
                stack.append(child)
        if rows:
            lists.add(setting)
    return lists


def test_the_settings_changed_by_the_command_alone_are_lists_of_the_still_menu(body):
    """Each setting the part hands to the command by stock's own number is the setting of a node
    with rows below the still menu's root, and none is the setting of the menu's pages. Which of
    the still menu's lists are named is a result of emulator runs,
    not of this check."""
    listed = [int(value, 0) for value in body.target["stock_setting_change_plain"]]
    assert listed == sorted(set(listed)) and len(listed) > 100
    assert set(listed) <= _menu_lists(body, "stock_menu_root_still")
    assert body.field("stock_setting_menu_page_setting") not in listed


def test_the_settings_changed_in_movie_mode_are_lists_of_the_movie_menu(body):
    """The movie mode's list holds only settings of lists below the movie menu's root. Which are
    named is the result of a run in movie mode (not in the tree), not of this check."""
    listed = [int(value, 0) for value in body.target["stock_setting_change_plain_movie"]]
    assert listed == sorted(set(listed)) and len(listed) > 50
    assert set(listed) <= _menu_lists(body, "stock_menu_root_movie")


def test_the_command_step_takes_no_argument_and_reads_the_pending_command(body):
    """The step starts by saving its frame and clearing a local: it uses no argument register
    before its first call."""
    text = body.text(body.field("stock_setting_change_run"), 20)
    assert text[0].startswith("stp x29, x30, [sp, #-")
    for line in text[1:]:
        if line.startswith("bl "):
            break
        assert not any(f" {register}" in line.split(",", 1)[-1] for register in ("w1", "x1", "w2", "x2"))


def test_the_settings_and_their_rows_are_distinct(body):
    settings = [body.field(f"setting_{name}") for name in ("film_simulation", "white_balance", "dynamic_range")]
    rows = [body.field(f"setting_{name}_row") for name in ("film_simulation", "white_balance", "dynamic_range")]
    assert len(set(settings)) == 3 and len(set(rows)) == 3
    assert body.field("stock_setting_menu_page_setting") not in settings


def test_the_change_writes_its_command_with_the_command_routine(body):
    """The change hands its four arguments on to the command routine behind the number of the
    command "change a setting"."""
    command = body.field("stock_setting_command")
    text = body.text(body.field("stock_setting_change"), 0x80)
    call = text.index(f"bl #{command:#x}")
    assert text[call - 1] == "mov w0, #0x31"
    assert sorted(line.split(",")[0] for line in text[call - 5:call - 1]) == ["mov w1", "mov w2", "mov w3", "mov w4"]


def test_stocks_ui_loop_clears_the_command_with_five_zeros_before_it_receives(body):
    """The part clears the command after the step the way stock's UI loop does between two
    messages: one call of the command routine with all five arguments zero, followed by the
    loop's test of a byte (its waiting mark) that decides how it receives."""
    command = body.field("stock_setting_command")
    zeros = {f"mov w{register}, #0" for register in range(5)}
    found = []
    for site in body.image.direct_call_sites(command):
        if set(body.text(site - 20, 20)) != zeros:
            continue
        after = body.text(site + 4, 0x20)
        tests = [index for index, line in enumerate(after[:-1])
                 if line.startswith("ldrb w0, [x0, #") and after[index + 1].startswith("cbnz w0, #")]
        if tests:
            found.append(site)
    assert len(found) == 1


def test_the_step_takes_the_command_before_the_camera_sides_replies(body):
    """The step compares the UI loop's current message with the camera side's replies (live view
    stopped, the parameter set) only behind its test of the pending command, which is why a
    command left written loses a reply. The replies are stock's own to handle: the part names
    none of them."""
    text = body.text(body.field("stock_setting_change_run"), 0xE00)
    command = next(index for index, line in enumerate(text) if line.startswith("cmp w") and line.endswith("#0x31"))
    replies = [index for index, line in enumerate(text) if line in ("mov w1, #0x805b", "mov w1, #0x802d")]
    assert len(replies) >= 2
    assert command < min(replies)
    fields = json.loads((mod.MODS / "lib/stock-settings/xp5/menu-values/lib.json").read_text())["target_fields"]
    assert "stock_setting_command" in fields
    assert not [field for field in fields if "reply" in field or "message" in field]
