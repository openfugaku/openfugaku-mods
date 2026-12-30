"""The XP5 widget draw hook, read from each selected body's stock image bytes.

The stock widget draw (X-E5 1.12 0x06094410, X-S20 3.30 0x04ea70f8, in the UI runtime segment) takes one record in x0:
the hooked word and every offset the draw reads through the record are checked here. A body that
selects the part adds its row to BODIES."""

import json
import re
import struct
from pathlib import Path

import pytest

from decomp.tools import mod
from tools import firmware_registry as registry, stock_facts
from tools.bringup.locators.firmware_image import FirmwareImage

HERE = Path(__file__).resolve().parent
RECORD_BYTES = 0x68
# Firmware: the UI runtime segment and the end of the widget draw, the address after its last
# instruction (an unconditional branch back into the body).
BODIES = {
    "xe5-112": ("stream-01b002bc", 0x06095484),
    "xs20-330": ("stream-00f40274", 0x04EA80B4),
}


def symbol_address(firmware, name):
    ledger = stock_facts.registered_ledger_file(registry.load(firmware), "symbols.tsv")
    rows = (line.split("\t") for line in ledger.read_text().splitlines())
    (address,) = [int(row[0], 0) for row in rows if len(row) > 2 and row[2] == name]
    return address


class Body:
    def __init__(self, firmware):
        unit, self.draw_end = BODIES[firmware]
        target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.site = symbol_address(firmware, "uilib_draw_widget")
        self.word = int(target["stock_draw_word"], 0)
        self.overlays = target["stock_overlays"]
        self.unit = unit
        self.image = FirmwareImage(firmware, unit=unit)

    def read(self, address, size):
        return self.image.read(address, size)


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def locates_pictures(firmware):
    """Whether the body's target file carries the facts xp5/update and xp5/image read."""
    return "stock_image_create" in json.loads((mod.MODS / f"targets/{firmware}.json").read_text())


# The tests of xp5/update's site and of xp5/image's facts run for the bodies whose pictures are
# located. A body gets them with those facts in its target file.
@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name))
                                        for name in BODIES if locates_pictures(name)])
def picture_body(request):
    return Body(request.param)


def test_the_build_proves_the_hooked_word_in_the_ui_runtime_segment(body):
    assert body.unit in body.overlays


def test_the_hooked_word_is_the_stock_stack_allocation(body):
    (word,) = struct.unpack("<I", body.read(body.site, 4))
    assert word == body.word
    # sub sp, sp, #imm12 (sf=1, no shift): position independent, so the chain may replay it.
    assert body.word & 0xFFC003FF == 0xD10003FF
    assert (body.word >> 10) & 0xFFF == 0x160


def test_the_entry_leaves_the_chain_registers_free(body):
    """The chain passes its continuation in x1 and resumes through x16: the draw must write x1
    before reading it and must not read x16, and the record is its only argument."""
    written = set()
    for instruction in body.image.decoder.disasm(body.read(body.site + 4, 0x80), body.site + 4):
        read, write = instruction.regs_access()
        names = {instruction.reg_name(register) for register in read}
        for number in (1, 2, 3, 16):
            if number not in written:
                assert not names & {f"x{number}", f"w{number}"}, f"{instruction.address:#x} reads x{number}"
        for register in write:
            name = instruction.reg_name(register)
            if name[0] in "wx" and name[1:].isdigit():
                written.add(int(name[1:]))
        if instruction.mnemonic in ("b", "bl", "br", "blr", "ret") or instruction.mnemonic.startswith(("b.", "cb", "tb")):
            break
    else:
        pytest.fail("no branch in the first words of the draw")


def record_reads(body):
    """Every load and store through the record pointer: x0 until the draw overwrites it, and
    x19 after `mov x19, x0`."""
    reads = {}
    site = body.site
    holders = {"x0"}
    for instruction in body.image.decoder.disasm(body.read(site, body.draw_end - site), site):
        for register in holders:
            match = re.search(rf"\[{register}(?:, #(-?0x[0-9a-f]+|-?\d+))?\]", instruction.op_str)
            if match and instruction.mnemonic.startswith(("ldr", "str")):
                offset = int(match.group(1), 0) if match.group(1) else 0
                reads.setdefault(offset, set()).add(instruction.mnemonic)
        if (instruction.mnemonic, instruction.op_str) == ("mov", "x19, x0") and "x0" in holders:
            holders.add("x19")
        elif {instruction.reg_name(register) for register in instruction.regs_access()[1]} & {"x0", "w0"}:
            holders.discard("x0")
    assert holders == {"x19"}
    return reads


def test_the_draw_reads_the_record_the_packet_header_describes(body):
    reads = record_reads(body)
    assert max(reads) < RECORD_BYTES and max(reads) >= RECORD_BYTES - 8
    assert reads[0x08] == {"ldr"}      # handle or text pointer
    assert reads[0x18] == {"ldr"}      # kind, before the first branch
    assert reads[0x24] == {"ldrh"}     # width
    assert reads[0x26] == {"ldrh"}     # height
    assert reads[0x1C] == reads[0x1E] == {"ldrsh"}
    header = (HERE.parent / "include/target/fm_stock_display_packet.h").read_text()
    assert int(re.search(r"PACKET_BYTES (\w+)", header).group(1), 0) == RECORD_BYTES
    assert int(re.search(r"PACKET_ID (\w+)", header).group(1), 0) == 0x08
    assert int(re.search(r"PACKET_KIND (\w+)", header).group(1), 0) == 0x18
    assert int(re.search(r"PACKET_SIZE (\w+)", header).group(1), 0) == 0x24


def test_the_update_end_site_follows_the_call_of_the_screen_draw(picture_body):
    """xp5/update hooks the instruction after an indirect call, where the caller-saved registers
    are dead, and replays it: it must load through a register, so it is position independent."""
    target = json.loads((mod.MODS / f"targets/{picture_body.image.entry['id']}.json").read_text())
    site = int(target["stock_update_end_site"], 0)
    expected = int(target["stock_update_end_word"], 0)
    call, word = struct.unpack("<II", picture_body.read(site - 4, 8))
    assert word == expected
    # blr xN
    assert call & 0xFFFFFC1F == 0xD63F0000
    # ldr wT, [xN, #imm12 * 4] (unsigned offset, 32-bit): no PC-relative operand.
    assert word & 0xFFC00000 == 0xB9400000


def test_the_image_routines_are_function_entries(picture_body):
    """xp5/image calls three located routines: the display task's image node create in the main
    image, and the UI library's show and destroy wrappers in the UI runtime segment, each of which
    calls one routine of the main image and then asks for a redraw."""
    firmware = picture_body.image.entry["id"]
    target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
    main = FirmwareImage(firmware)
    (create,) = struct.unpack("<I", main.read(int(target["stock_image_create"], 0), 4))
    # stp x29, x30, [sp, #-imm]!
    assert create & 0xFFC07FFF == 0xA9807BFD
    for field in ("stock_image_show", "stock_image_destroy"):
        entry, _, call = struct.unpack("<III", picture_body.read(int(target[field], 0), 12))
        assert entry & 0xFFC07FFF == 0xA9807BFD
        # bl
        assert call >> 26 == 0x25


def test_the_compose_busy_word_sits_beside_the_redraw_word(picture_body):
    """FM_StockDisplay_imagesSettle sleeps with stock's task delay while the UI library's
    composition-under-way word is 1. That word is 0x14 below the redraw word the show wrapper
    sets, in the same block, and the UI library polls it with the same delay routine."""
    firmware = picture_body.image.entry["id"]
    target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
    busy = int(target["stock_compose_busy_word"], 0)
    delay = int(target["stock_task_delay"], 0)
    main = FirmwareImage(firmware)
    (entry,) = struct.unpack("<I", main.read(delay, 4))
    assert entry & 0xFFC07FFF == 0xA9807BFD

    # The show wrapper: adrp, add, add, mov, str w, [x, #offset] of the redraw word.
    show = int(target["stock_image_show"], 0)
    address = None
    for instruction in picture_body.image.decoder.disasm(picture_body.read(show + 0x10, 0x14), show + 0x10):
        numbers = [int(text, 0) for text in re.findall(r"#(0x[0-9a-f]+|\d+)", instruction.op_str)]
        if instruction.mnemonic == "adrp":
            address = numbers[0]
        elif instruction.mnemonic == "add":
            address += numbers[0] << (numbers[1] if len(numbers) > 1 else 0)
        elif instruction.mnemonic == "str":
            address += numbers[0]
    assert busy == address - 0x14

    # A poll of the busy word: ldr w1, [x19, #offset]; cmp w1, #1; b.eq back to the delay call.
    offset = (busy & 0xFFF) - (address & 0xFFF) + 0x1964
    polls = 0
    for base, data in picture_body.image.regions:
        for position in range(0, len(data) - 15, 4):
            call, load, compare, branch = struct.unpack_from("<4I", data, position)
            if (call >> 26 == 0x25 and load & 0xFFFFFC00 == 0xB9400000 | (offset // 4) << 10
                    and compare & 0xFFFFFC1F == 0x7100041F and branch & 0xFF00001F == 0x54000000):
                target_address = base + position + ((call & 0x3FFFFFF) - (1 << 26 if call >> 25 & 1 else 0)) * 4
                polls += target_address == delay
    assert polls >= 1
    assert int(target["stock_image_canvas_width"]) > 0 and int(target["stock_image_canvas_height"]) > 0


def branch_target(address, word):
    """The target of a b or bl word at address."""
    offset = word & 0x3FFFFFF
    return address + (offset - (1 << 26 if offset >> 25 else 0)) * 4


def calls(image, start, limit=0x400):
    """(site, target) of every bl of the routine at start, in order: up to the next routine's
    register save or limit words. A routine may test an argument before it saves its own."""
    targets = []
    for index in range(limit):
        address = start + index * 4
        (word,) = struct.unpack("<I", image.read(address, 4))
        if index > 1 and word & 0xFFC07FFF == 0xA9807BFD:
            break
        if word >> 26 == 0x25:
            targets.append((address, branch_target(address, word)))
    return targets


class Pictures:
    """The located values xp5/image reads for a body, with its two images."""

    def __init__(self, body):
        firmware = body.image.entry["id"]
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.main = FirmwareImage(firmware)
        self.ui = body.image

    def __getitem__(self, field):
        return int(self.target[field], 0)

    def exported(self, name):
        """The function the vector graphics library's name table gives for name: a pair of
        pointers, to the name and to the function."""
        needle = name.encode() + b"\0"
        found = set()
        for base, data in self.main.regions:
            position = data.find(b"\0" + needle)
            while position >= 0:
                pointer = struct.pack("<Q", base + position + 1)
                for table_base, table in self.main.regions:
                    entry = table.find(pointer)
                    while entry >= 0:
                        if entry % 8 == 0:
                            found.add(struct.unpack_from("<Q", table, entry + 8)[0])
                        entry = table.find(pointer, entry + 8)
                position = data.find(b"\0" + needle, position + 1)
        assert len(found) == 1, f"{name}: {sorted(map(hex, found))}"
        return found.pop()


@pytest.fixture(scope="module")
def pictures(picture_body):
    return Pictures(picture_body)


def test_the_picture_lock_is_the_one_the_create_takes_and_releases(pictures):
    """FM_StockDisplay_imageUpdate takes the display task's lock around the upload. The lock and
    its release are the first call of the image node create and a later one; both pass the same
    kernel object, and the lock waits without a limit."""
    lock, unlock = pictures["stock_image_lock"], pictures["stock_image_unlock"]
    create = calls(pictures.main, pictures["stock_image_create"])
    assert create[0][1] == lock
    assert unlock in [target for _, target in create[1:]]
    objects = []
    for routine in (lock, unlock):
        text = [f"{i.mnemonic} {i.op_str}" for i in pictures.main.decoder.disasm(pictures.main.read(routine, 0x18), routine)]
        assert text[0].startswith("stp x29, x30")
        call = [index for index, line in enumerate(text) if line.startswith("bl ")]
        assert len(call) == 1
        objects.append([line for line in text[:call[0]] if line.startswith("mov w0, #")])
    assert objects[0] == objects[1] and len(objects[0]) == 1
    lock_text = [f"{i.mnemonic} {i.op_str}" for i in pictures.main.decoder.disasm(pictures.main.read(lock, 0x18), lock)]
    assert "mov w1, #-1" in lock_text


def test_the_update_is_the_upload_of_the_create(pictures):
    """The node keeps its image handle where the create's upload routine stores the result of
    vgCreateImage, and that routine uploads with vgImageSubData, the one call of it in the image:
    handle, pixels, bytes per row, format 1, at 0, 0."""
    sub_data = pictures["stock_vg_image_sub_data"]
    assert sub_data == pictures.exported("vgImageSubData")
    create_image = pictures.exported("vgCreateImage")
    sites = []
    for base, data in pictures.main.regions:
        for position in range(0, len(data) - 3, 4):
            (word,) = struct.unpack_from("<I", data, position)
            if word >> 26 == 0x25 and branch_target(base + position, word) == sub_data:
                sites.append(base + position)
    assert len(set(sites)) == 1
    site = sites[0]
    # The create calls the routine that holds the site.
    upload = [target for _, target in calls(pictures.main, pictures["stock_image_create"])
              if target <= site < target + 0x200]
    assert upload
    text = [(i.address, i.mnemonic, i.op_str)
            for i in pictures.main.decoder.disasm(pictures.main.read(upload[0], site + 4 - upload[0]), upload[0])]
    created = [index for index, (address, mnemonic, operands) in enumerate(text)
               if mnemonic == "bl" and int(operands.lstrip("#"), 0) == create_image]
    assert len(created) == 1
    _, mnemonic, operands = text[created[0] + 1]
    match = re.fullmatch(r"w0, \[(x\d+), #(0x[0-9a-f]+)\]", operands)
    assert mnemonic == "str" and match
    assert int(match.group(2), 0) == pictures["stock_image_handle_offset"]
    arguments = {operands.split(",")[0]: operands for _, mnemonic, operands in text[created[0] + 2:-1]
                 if mnemonic == "mov"}
    assert arguments["w3"] == "w3, #1" and arguments["w4"] == "w4, #0" and arguments["w5"] == "w5, #0"
    # vgCreateImage(format 1, width, height, quality): the same pixel format.
    before = {operands.split(",")[0]: operands for _, mnemonic, operands in text[created[0] - 4:created[0]]
              if mnemonic == "mov"}
    assert before["w0"] == "w0, #1"


def test_the_layer_list_routines_are_the_ones_create_and_destroy_use(pictures):
    """Keeping a picture on top unlinks its node and appends it again. The append is the call the
    create makes with the attribute block's layer byte; the unlink is the second call, after the
    lock, of the routine the destroy wrapper calls. Neither takes the lock itself."""
    lock = pictures["stock_image_lock"]
    add, remove = pictures["stock_image_layer_add"], pictures["stock_image_layer_remove"]
    create = pictures["stock_image_create"]
    text = [(i.mnemonic, i.op_str) for i in pictures.main.decoder.disasm(pictures.main.read(create, 0x100), create)]
    index = text.index(("bl", f"#{add:#x}"))
    assert ("mov", "x1, x20") in text[index - 3:index]
    assert any(mnemonic == "ldrb" and operands.endswith("#0x14]") and operands.startswith("w0")
               for mnemonic, operands in text[index - 3:index])
    (_, wrapper_call), *_ = calls(pictures.ui, pictures["stock_image_destroy"])
    destroy = calls(pictures.main, wrapper_call)
    assert [target for _, target in destroy[:2]] == [lock, remove]
    for routine in (add, remove):
        assert lock not in [target for _, target in calls(pictures.main, routine, 0x40)]
    # The append refuses a layer above 23.
    text = [f"{i.mnemonic} {i.op_str}" for i in pictures.main.decoder.disasm(pictures.main.read(add, 0x20), add)]
    assert "cmp w19, #0x17" in text


def test_the_compose_hook_replaces_the_composing_routines_call_of_the_lock(pictures):
    """xp5/image hooks the first call of a routine in the main image: a bl of the display task's
    lock, right after the routine saves its registers, and the routine releases the lock again."""
    site, word = pictures["stock_compose_lock_site"], pictures["stock_compose_lock_word"]
    lock, unlock = pictures["stock_image_lock"], pictures["stock_image_unlock"]
    entry, frame, saved, call = struct.unpack("<4I", pictures.main.read(site - 12, 16))
    assert call == word and word >> 26 == 0x25
    assert branch_target(site, word) == lock
    assert entry & 0xFFC07FFF == 0xA9807BFD      # stp x29, x30, [sp, #-imm]!
    assert frame == 0x910003FD                    # mov x29, sp
    assert saved & 0xFFC003E0 == 0xA90003E0      # stp xN, xM, [sp, #imm]
    routine = calls(pictures.main, site - 12, 0x800)
    assert routine[0] == (site, lock)
    assert unlock in [target for _, target in routine]
    # Not one of the routines the display task itself calls: nothing in either image calls it
    # directly, it is reached through the composing task's handler table.
    entry_address = site - 12
    for image in (pictures.main, pictures.ui):
        for base, data in image.regions:
            for position in range(0, len(data) - 3, 4):
                (other,) = struct.unpack_from("<I", data, position)
                if other >> 26 in (0x05, 0x25):
                    assert branch_target(base + position, other) != entry_address


def test_the_compose_request_reads_the_redraw_word(pictures, picture_body):
    """FM_StockDisplay_imagesCompose sets the redraw word and calls the UI library's request,
    unless a display update is under way. The request polls the busy word with the task delay,
    reads the redraw word and clears it. One caller of the request skips it while the
    update-active word is set and passes no callback; the other, the end of a display update,
    clears that word afterwards."""
    flush = pictures["stock_compose_flush"]
    redraw, active = pictures["stock_redraw_word"], pictures["stock_update_active_word"]
    busy, delay = pictures["stock_compose_busy_word"], pictures["stock_task_delay"]

    def words(start, size):
        """(address, mnemonic, operands, data address) with the block base followed through
        adrp and add."""
        out, base = [], {}
        for i in pictures.ui.decoder.disasm(pictures.ui.read(start, size), start):
            numbers = [int(text, 0) for text in re.findall(r"#(-?0x[0-9a-f]+|-?\d+)", i.op_str)]
            register = i.op_str.split(",")[0]
            touched = None
            if i.mnemonic == "adrp":
                base[register] = numbers[0]
            elif i.mnemonic == "add" and len(i.op_str.split(",")) >= 3:
                source = i.op_str.split(",")[1].strip()
                if source in base and numbers:
                    base[register] = base[source] + (numbers[0] << (numbers[1] if len(numbers) > 1 else 0))
            elif i.mnemonic == "mov" and i.op_str.split(",")[1].strip() in base:
                base[register] = base[i.op_str.split(",")[1].strip()]
            elif i.mnemonic in ("ldr", "str"):
                match = re.search(r"\[(x\d+), #(0x[0-9a-f]+|\d+)\]", i.op_str)
                if match and match.group(1) in base:
                    touched = base[match.group(1)] + int(match.group(2), 0)
            out.append((i.address, i.mnemonic, i.op_str, touched))
        return out

    (entry,) = struct.unpack("<I", pictures.ui.read(flush, 4))
    assert entry & 0xFFC07FFF == 0xA9807BFD
    body_words = words(flush, 0xFC)
    assert ("ldr", busy) in [(m, t) for _, m, _, t in body_words]
    assert ("ldr", redraw) in [(m, t) for _, m, _, t in body_words]
    assert any(m == "str" and o.startswith("wzr") and t == redraw for _, m, o, t in body_words)
    assert any(m == "str" and t == busy for _, m, _, t in body_words)
    assert f"#{delay:#x}" in [o for _, m, o, _ in body_words if m == "bl"]
    # The show wrapper sets the same redraw word.
    show = words(pictures["stock_image_show"], 0x28)
    assert any(m == "str" and t == redraw for _, m, _, t in show)

    sites = []
    for base, data in pictures.ui.regions:
        for position in range(0, len(data) - 3, 4):
            (word,) = struct.unpack_from("<I", data, position)
            if word >> 26 == 0x25 and branch_target(base + position, word) == flush:
                sites.append(base + position)
    sites = sorted(set(sites))
    assert len(sites) == 2
    guarded, ending = 0, 0
    for site in sites:
        before = words(site - 0x40, 0x40)
        after = words(site, 0x20)
        if any(m == "ldr" and t == active for _, m, _, t in before):
            assert before[-1][1:3] == ("mov", "x0, #0")
            guarded += 1
        if any(m == "str" and o.startswith("wzr") and t == active for _, m, o, t in after):
            ending += 1
    assert (guarded, ending) == (1, 1)


def frame_sizes(image, routine, size=0x11C):
    """(width, height) pairs the display task's frame size routine stores through x2 and x3:
    each a single-precision number moved into w0 as its bit pattern."""
    pairs, value, width = set(), None, None
    for (word,) in struct.iter_unpack("<I", image.read(routine, size)):
        if word & 0xFFE0001F == 0x52A00000:          # movz w0, #imm16, lsl #16
            (value,) = struct.unpack("<f", struct.pack("<I", (word >> 5 & 0xFFFF) << 16))
        elif word == 0xB9000040:                      # str w0, [x2]
            width = value
        elif word == 0xB9000060:                      # str w0, [x3]
            pairs.add((width, value))
    return pairs


def test_the_output_is_the_property_the_display_task_takes_over_when_asked_to_compose(pictures):
    """FM_StockDisplay_imageOutput reads the display task's output as its client set it. The
    located routine copies a property by number; for the located number it copies four bytes from
    one word. The display task's handler of a composition request loads that same word through a
    one-instruction reader and stores it as the output to change to, and the composing routine
    (the one the compose hook sits in) compares that with its current output before it draws."""
    get, number = pictures["stock_display_property_get"], int(pictures.target["stock_display_output_property"])
    main = pictures.main
    text = [(i.address, i.mnemonic, i.op_str) for i in main.decoder.disasm(main.read(get, 0x94), get)]
    assert text[0][1:] == ("stp", "x29, x30, [sp, #-0x10]!")
    assert ("mov", "w2, w0") in [t[1:] for t in text[:4]] and ("mov", "x0, x1") in [t[1:] for t in text[:5]]
    # cmp w2, #number; b.ne elsewhere; mov w2, #4; adrp x1, page; add x1, x1, #offset; bl copy
    index = next(i for i, t in enumerate(text) if t[1:] == ("cmp", f"w2, #{number}"))
    assert text[index + 1][1] == "b.ne"
    assert text[index + 2][1:] == ("mov", "w2, #4")
    assert text[index + 3][1] == "adrp" and text[index + 4][1] == "add" and text[index + 5][1] == "bl"
    page = int(text[index + 3][2].split("#")[1], 0)
    word = page + int(text[index + 4][2].split("#")[1], 0)

    # The reader: adrp x0, page; ldr w0, [x0, #offset]; ret.
    readers = []
    for base, data in main.regions:
        for position in range(0, len(data) - 11, 4):
            adrp, load, ret = struct.unpack_from("<3I", data, position)
            if ret != 0xD65F03C0 or adrp & 0x9F00001F != 0x90000000 or load & 0xFFC003FF != 0xB9400000:
                continue
            offset = (adrp >> 3 & 0x1FFFFC | adrp >> 29 & 3) << 12
            if offset >> 32:
                offset -= 1 << 33
            address = ((base + position) & ~0xFFF) + offset + (load >> 10 & 0xFFF) * 4
            if address == word:
                readers.append(base + position)
    assert len(set(readers)) == 1
    reader = readers[0]

    # The composing routine reads the output to change to and the current one from two adjacent
    # words of the display task's state: ldr w19, [x0, #to]; ldr w0, [x0, #to + 4]; cmp w19, w0.
    compose = pictures["stock_compose_lock_site"] - 12
    text = [(i.mnemonic, i.op_str) for i in main.decoder.disasm(main.read(compose, 0x40), compose)]
    index = text.index(("cmp", "w19, w0"))
    to = int(re.search(r"#(0x[0-9a-f]+)\]", text[index - 2][1]).group(1), 0)
    assert text[index - 2] == ("ldr", f"w19, [x0, #{to:#x}]")
    assert text[index - 1] == ("ldr", f"w0, [x0, #{to + 4:#x}]")

    # A caller of the reader stores its answer at that offset alone: the request handler.
    latches = 0
    for base, data in main.regions:
        for position in range(0, len(data) - 7, 4):
            call, store = struct.unpack_from("<2I", data, position)
            if call >> 26 == 0x25 and branch_target(base + position, call) == reader:
                (after,) = struct.unpack_from("<I", data, position + 8)
                if store & 0xFFFFFC1F == 0xB9000000 | (to // 4) << 10 and after & 0xFFFFFC1F != 0xB9000000 | (to // 4 + 1) << 10:
                    latches += 1
    assert latches == 1


def test_the_frame_size_routine_is_the_one_a_picture_node_is_drawn_with(pictures):
    """FM_StockDisplay_imageCanvas asks the display task how large an output's frame is. The
    located routine maps an output to a frame, among them the viewfinder's 1024 by 768 and the
    rear screen's 720 by 480. The draws of the display task's nodes call it with the task's
    current output, which is why a node's place is in the pixels of that frame."""
    size = pictures["stock_display_mode_size"]
    main = pictures.main
    sizes = frame_sizes(main, size)
    assert (1024.0, 768.0) in sizes
    assert (720.0, 480.0) in sizes
    assert all(width and height and width == int(width) and height == int(height) and width < 65536
               for width, height in sizes)

    sites = []
    for base, data in main.regions:
        for position in range(0, len(data) - 3, 4):
            (word,) = struct.unpack_from("<I", data, position)
            if word >> 26 == 0x25 and branch_target(base + position, word) == size:
                sites.append(base + position)
    sites = sorted(set(sites))
    assert sites
    # Every caller sits in the display task's block of code, the located create's.
    create = pictures["stock_image_create"]
    assert all(abs(site - create) < 0x8000 for site in sites)
    # Each asks the current output first: a call some instructions before whose target (through
    # one wrapper) loads a word and stores it through x0.
    for site in sites:
        before = [branch_target(site - 4 - index * 4, word)
                  for index, (word,) in enumerate(reversed(list(struct.iter_unpack("<I", main.read(site - 0x40, 0x40)))))
                  if word >> 26 == 0x25]
        found = False
        for target in before:
            inner = calls(main, target, 8)
            leaf = inner[0][1] if inner else target
            adrp, load, store = struct.unpack("<3I", main.read(leaf, 12))
            found |= (adrp & 0x9F00001F == 0x90000001 and load & 0xFFC003FF == 0xB9400021 and store == 0xB9000001)
        assert found, hex(site)


def test_the_canvas_rule_gives_the_units_stock_designs_its_screens_in(pictures):
    """The canvas has stock_image_canvas_height rows on every output and as many columns as keep
    its units square on the output's frame. The UI library has the same two answers as constants:
    a routine that gives 640 columns for the viewfinder's two values of its output word and 720
    otherwise, followed by one that gives 480 rows always."""
    height = int(pictures.target["stock_image_canvas_height"])
    width = int(pictures.target["stock_image_canvas_width"])
    pattern = struct.pack(
        "<8I",
        0x51000400,   # sub w0, w0, #1
        0x7100081F,   # cmp w0, #2
        0x52805001,   # mov w1, #0x280
        0x52805A00,   # mov w0, #0x2d0
        0x1A803020,   # csel w0, w1, w0, lo
        0xD65F03C0,   # ret
        0x52803C00,   # mov w0, #0x1e0
        0xD65F03C0,   # ret
    )
    found = {base + position for base, data in pictures.ui.regions
             for position in range(0, len(data) - len(pattern) + 1, 4)
             if data[position:position + len(pattern)] == pattern}
    assert len(found) == 1
    assert (width, height) == (0x2D0, 0x1E0)
    columns = {(frame_width * height + frame_height // 2) // frame_height
               for frame_width, frame_height in ((1024, 768), (720, 480))}
    assert columns == {0x280, 0x2D0}


def disassembly(image, start, size):
    return [(i.address, i.mnemonic, i.op_str) for i in image.decoder.disasm(image.read(start, size), start)]


def method_stores(image, method, size=0x14):
    """The stores of a node method up to its ret, as (register, offset)."""
    found = []
    for _, mnemonic, operands in disassembly(image, method, size):
        if mnemonic == "ret":
            break
        match = re.fullmatch(r"([ws]\d+), \[x0(?:, #(0x[0-9a-f]+|\d+))?\]", operands)
        if mnemonic == "str" and match:
            found.append((match.group(1), int(match.group(2) or "0", 0)))
    return found


def method_loads(image, method, size=0x34):
    found = []
    for _, mnemonic, operands in disassembly(image, method, size):
        if mnemonic == "ret":
            break
        match = re.fullmatch(r"([ws]\d+), \[x0(?:, #(0x[0-9a-f]+|\d+))?\]", operands)
        if mnemonic == "ldr" and match:
            found.append(int(match.group(2) or "0", 0))
    return found


def test_the_node_fields_are_the_ones_the_create_sets_and_the_draw_reads(pictures):
    """xp5/image/order places a picture for another output by writing four fields of its node:
    its place (two single-precision numbers), its scale (shown size over image size, two), its
    clip (four words), and it reads the image size. The create applies the attribute block
    through the node's methods (the table at +0xc0): the place from the block's +0 and +4 through
    the method at +0x30, the scale through +0x20 after dividing the shown size at +8 and +0xa by
    the image size the method at +0x48 gives, the clip from +0xc..+0x12 through +0x90. The table
    is the base node's (the image node's copy replaces only its draw at +0x140 and +0x148), and
    those methods are plain stores and loads of the located offsets. The image node's draw reads
    the same fields through the matching getters on every composition."""
    main = pictures.main
    create = pictures["stock_image_create"]
    position = pictures["stock_image_node_position"]
    pixels = pictures["stock_image_node_pixels"]
    scale = pictures["stock_image_node_scale"]
    clip = pictures["stock_image_node_clip"]
    targets = [target for _, target in calls(main, create)]

    # The attribute apply: the routine the create calls that loads the block's +0 and +4 into
    # s0 and s1 right before the call of the method at +0x30.
    def applies(routine):
        text = disassembly(main, routine, 0x1d8)
        return ("ldr", "s1, [x20, #4]") in [(m, o) for _, m, o in text] and \
            ("ldr", "s0, [x20]") in [(m, o) for _, m, o in text]
    apply = [target for target in targets if applies(target)]
    assert len(apply) == 1
    text = [(m, o) for _, m, o in disassembly(main, apply[0], 0x1d8)]
    # The method loads, leaving out the loads of the table itself (+0xc0 of the node).
    slots = [int(o.split("#")[1].rstrip("]"), 0) for m, o in text
             if m == "ldr" and re.fullmatch(r"x\d+, \[x0, #0x[0-9a-f]+\]", o) and not o.startswith("x0,")]
    # Image size first, then scale, place, clip.
    assert slots[:4] == [0x48, 0x20, 0x30, 0x90]
    index = text.index(("ldr", "s0, [x20]"))
    assert text[index - 1] == ("ldr", "s1, [x20, #4]")
    assert ("ldrh", "w4, [x20, #0x12]") in text and ("ldrsh", "w1, [x20, #0xc]") in text
    divide = [target for m, o in text if m == "bl" for target in [int(o.lstrip("#"), 0)]]
    assert disassembly(main, divide[0], 4)[0][1:] == ("fdiv", "s0, s1, s0")

    # The base node's method table, set by the routine the node init calls first.
    # (The create calls it on two paths, by pixel format.)
    init = sorted({target for target in targets
            if any(m == "str" and o.startswith("x22, [x19, #0xc0]") for _, m, o in disassembly(main, target, 0x80))})
    assert len(init) == 1
    init_text = disassembly(main, init[0], 0x80)
    base_init = int(init_text[[m for _, m, _ in init_text].index("bl")][2].lstrip("#"), 0)
    base_text = disassembly(main, base_init, 0xa8)
    store = [i for i, (_, m, o) in enumerate(base_text) if m == "str" and o.startswith("x0, [x19, #0xc0]")]
    assert len(store) == 1
    (_, adrp, adrp_operands), (_, add, add_operands) = base_text[store[0] - 2], base_text[store[0] - 1]
    assert adrp == "adrp" and add == "add"
    table = int(adrp_operands.split("#")[1], 0) + int(add_operands.split("#")[1], 0)
    # The image node's copy of the table changes only the draw's two slots.
    copy_stores = [o for _, m, o in init_text if m == "str" and o.startswith("x0, [x22, #")]
    assert copy_stores == ["x0, [x22, #0x140]", "x0, [x22, #0x148]"]

    def slot(offset):
        return struct.unpack("<Q", main.read(table + offset, 8))[0]
    assert method_stores(main, slot(0x30)) == [("s0", position), ("s1", position + 4)]
    assert method_stores(main, slot(0x20)) == [("s0", scale), ("s1", scale + 4)]
    assert method_stores(main, slot(0x90)) == [("w1", clip), ("w2", clip + 4), ("w3", clip + 8),
                                               ("w4", clip + 12)]
    assert method_loads(main, slot(0x48))[:2] == [pixels, pixels + 4]
    # The image size setter the node init calls with the image's width and height.
    assert method_stores(main, slot(0x40)) == [("s0", pixels), ("s1", pixels + 4), ("s2", pixels + 8)]

    # The draw: the getters it calls read the same fields.
    draw = [o for _, m, o in init_text if m == "add" and o.startswith("x0, x0, #")]
    draw_address = int(init_text[[o for _, _, o in init_text].index(draw[0]) - 1][2].split("#")[1], 0) + \
        int(draw[0].split("#")[1], 0)
    draw_slots = [int(o.split("#")[1].rstrip("]"), 0) for _, m, o in disassembly(main, draw_address, 0x110)
                  if m == "ldr" and re.fullmatch(r"x\d+, \[x0, #0x[0-9a-f]+\]", o) and not o.startswith("x0,")]
    assert {0x38, 0x28, 0x48} <= set(draw_slots)
    assert method_loads(main, slot(0x38))[:2] == [position, position + 4]
    assert method_loads(main, slot(0x28)) == [scale, scale + 4]
    assert method_loads(main, slot(0x98), 0x30)[:4] == [clip, clip + 4, clip + 8, clip + 12]


def needle_records(body, target):
    """{address: resource} of every static record in the UI runtime segment of the needle's kind
    and size whose resource is an atlas frame (0xff000000 | frame)."""
    kind = int(target["stock_exposure_needle_kind"], 0)
    size = struct.pack("<HH", int(target["stock_exposure_needle_width"]), int(target["stock_exposure_needle_height"]))
    found = {}
    for base, data in body.image.regions:
        for match in re.finditer(re.escape(size), data):
            start = match.start() - 0x24
            if start < 0 or (base + start) % 8:
                continue
            resource, = struct.unpack_from("<Q", data, start + 0x08)
            record_kind, = struct.unpack_from("<I", data, start + 0x18)
            if record_kind == kind and resource >> 16 == 0xFF00:
                found[base + start] = resource
    return found


def references(body, address):
    """Sites of `adrp x0, page; add x0, x0, #offset` that form address."""
    add = struct.pack("<I", 0x91000000 | (address & 0xFFF) << 10)  # add x0, x0, #lo12
    sites = []
    for base, data in body.image.regions:
        position = data.find(add)
        while position >= 0:
            site = base + position
            if position % 4 == 0 and position >= 4:
                adrp, = struct.unpack_from("<I", data, position - 4)
                if adrp & 0x9F00001F == 0x90000000:
                    immediate = (adrp >> 29 & 3) | (adrp >> 5 & 0x7FFFF) << 2
                    immediate -= 1 << 21 if immediate >> 20 else 0
                    if ((site - 4) & ~0xFFF) + (immediate << 12) == address & ~0xFFF:
                        sites.append(site - 4)
            position = data.find(add, position + 1)
    return sites


def routine_start(body, site, limit=0x1000):
    """The register save that opens the routine containing site."""
    for index in range(limit):
        address = site - index * 4
        (word,) = struct.unpack("<I", body.read(address, 4))
        if word & 0xFFC07FFF == 0xA9807BFD:  # stp x29, x30, [sp, #-imm]!
            return address
    raise AssertionError(hex(site))


def replaces_the_needle(firmware):
    """Whether the body's target file carries the facts xp5/replace reads for the meter's needle."""
    return "stock_exposure_needle_off_scale" in json.loads((mod.MODS / f"targets/{firmware}.json").read_text())


# The needle tests run for the bodies whose needle pictures are located.
@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name))
                                        for name in BODIES if replaces_the_needle(name)])
def needle_body(request):
    return Body(request.param)


def test_the_needle_has_three_sets_of_pictures_and_no_other(needle_body):
    """xp5/replace owns the needle in every picture stock shows it with: each static record of the
    needle's kind and size is a frame of the narrow scale, of the wide scale, or the empty scale
    picture, and each of the 19 + 31 frames and the empty scale has a record. A fourth picture would
    show through unreplaced, as the empty scale did on the camera (2026-12-12)."""
    body = needle_body
    firmware = body.image.entry["id"]
    target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
    center, reach = int(target["stock_exposure_needle_center"], 0), int(target["stock_exposure_needle_reach"])
    wide_center = int(target["stock_exposure_needle_wide_center"], 0)
    wide_reach = int(target["stock_exposure_needle_wide_reach"])
    off_scale = int(target["stock_exposure_needle_off_scale"], 0)
    narrow = set(range(center - reach, center + reach + 1))
    wide = set(range(wide_center - wide_reach, wide_center + wide_reach + 1))
    resources = set(needle_records(body, target).values())
    assert resources == narrow | wide | {off_scale}
    assert not narrow & wide and off_scale not in narrow | wide


def test_the_position_reader_is_the_one_the_meter_draw_chooses_by(needle_body):
    """For the empty scale xp5/replace asks stock_exposure_needle_position for the side. The routine
    that draws the empty scale's record (stock's meter draw) calls that reader, and chooses a narrow
    frame only for the positions wide_reach - reach .. wide_reach + reach (6..24), the middle one
    through a separate test of the raw value for 0: the empty scale is shown for the positions off
    the narrow scale, and for position wide_reach with a raw value other than 0, which is what the
    reader returns past the wide scale. In manual exposure the reader's raw value is the signed byte
    at stock_exposure_needle_deviation_offset in the block stock_exposure_needle_deviation_base
    points to: `ldr x0, base; add x0, x0, #offset & ~0xfff; ldrsb w19, [x0, #offset & 0xfff]`,
    then position = value + wide_reach within the table, wide_reach past it."""
    body = needle_body
    firmware = body.image.entry["id"]
    target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
    reader = int(target["stock_exposure_needle_position"], 0)
    off_scale = int(target["stock_exposure_needle_off_scale"], 0)
    reach, wide_reach = int(target["stock_exposure_needle_reach"]), int(target["stock_exposure_needle_wide_reach"])
    records = [address for address, resource in needle_records(body, target).items() if resource == off_scale]
    draws = {routine_start(body, site) for address in records for site in references(body, address)}
    assert len(draws) == 1
    draw = draws.pop()
    targets = [called for _, called in calls(body.image, draw, limit=0x1000)]
    assert reader in targets
    # The reader's result is compared with each narrow position: cmp x19, #imm (sf=1, subs xzr).
    compared = set()
    for index in range(0x1000):
        (word,) = struct.unpack("<I", body.read(draw + index * 4, 4))
        if index and word & 0xFFC07FFF == 0xA9807BFD:
            break
        if word & 0xFFC003FF == 0xF100027F:
            compared.add(word >> 10 & 0xFFF)
    assert set(range(wide_reach - reach, wide_reach + reach + 1)) - {wide_reach} <= compared
    base = int(target["stock_exposure_needle_deviation_base"], 0)
    offset = int(target["stock_exposure_needle_deviation_offset"], 0)
    text = [f"{ins.mnemonic} {ins.op_str}" for ins in body.image.instructions(reader, 0x60)]
    assert f"adrp x0, #{base & ~0xFFF:#x}" in text
    assert f"ldr x0, [x0, #{base & 0xFFF:#x}]" in text
    assert f"add x0, x0, #{offset >> 12}, lsl #12" in text
    assert f"ldrsb w19, [x0, #{offset & 0xFFF:#x}]" in text
    assert f"add w1, w19, #{wide_reach:#x}" in text
    assert f"cmp w1, #{2 * wide_reach:#x}" in text


def readout_records(body, target):
    """{address: foreground bytes} of every static record in the UI runtime segment of the digits
    kind (the Classic Display's readouts are its only users): a record on the items' layer with a
    visible foreground and a size that fits a display."""
    kind = struct.pack("<I", int(target["stock_item_digits_kind"], 0))
    layer = int(target["stock_item_layer"], 0)
    found = {}
    for base, data in body.image.regions:
        for match in re.finditer(re.escape(kind), data):
            start = match.start() - 0x18
            if start < 0 or (base + start) % 8 or start + RECORD_BYTES > len(data):
                continue
            width, height = struct.unpack_from("<HH", data, start + 0x24)
            if data[start + 0x48] == layer and data[start + 0x4C] == 100 and 0 < width <= 1024 and 0 < height <= 768:
                found[base + start] = data[start + 0x4C:start + 0x50]
    return found


def test_the_classic_display_color_is_the_foreground_of_its_readouts(needle_body):
    """xp5/replace answers FM_StockDisplay_styleColor with stock_classic_display_color (red, green,
    blue from bit 16 down) while stock draws the needle. That is the color of the Classic Display's
    own indicators: every static record of the digits kind, the display's readouts, carries it as
    its foreground (+0x4c: alpha 100, then blue, green, red), and none carries another. The
    needle's records do not tell it: their foreground is black, the color is in their pictures."""
    body = needle_body
    firmware = body.image.entry["id"]
    target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
    color = int(target["stock_classic_display_color"], 0)
    foreground = bytes([100, color & 0xFF, color >> 8 & 0xFF, color >> 16])
    readouts = readout_records(body, target)
    assert len(readouts) >= 10
    assert set(readouts.values()) == {foreground}
    black = bytes([100, 0, 0, 0])
    assert {body.read(address + 0x4C, 4) for address in needle_records(body, target)} == {black}


def routine_entry(image, site, limit=0x400):
    """The address of the register save (stp x29, x30, [sp, #-imm]!) at or before site."""
    for address in range(site, site - limit, -4):
        (word,) = struct.unpack("<I", image.read(address, 4))
        if word & 0xFFC07FFF == 0xA9807BFD:
            return address
    raise AssertionError(f"no routine entry before {site:#x}")


def composition_facts(pictures):
    """The tests of the composition request run for the bodies whose target file carries its
    facts (a body may locate the pictures without them)."""
    if "stock_update_end_semaphore" not in pictures.target:
        pytest.skip("the body's target file has no facts of the composition request")


def test_the_update_end_holds_its_semaphore_around_its_request(pictures):
    """FM_StockDisplay_imagesComposeIfFree takes the semaphore of stock's update end without
    waiting. The end of a display update (the caller of the request that clears the update-active
    word) calls two routines of the main image around everything it does: one takes the located
    semaphore and waits for it without limit, the other gives it back. The first poll of the busy
    word, the request and the clearing of the update word all lie between the two."""
    composition_facts(pictures)
    flush, active = pictures["stock_compose_flush"], pictures["stock_update_active_word"]
    take, give = pictures["stock_semaphore_take"], pictures["stock_semaphore_give"]
    semaphore = pictures["stock_update_end_semaphore"]
    ending = None
    for base, data in pictures.ui.regions:
        for position in range(0, len(data) - 3, 4):
            (word,) = struct.unpack_from("<I", data, position)
            if word >> 26 == 0x25 and branch_target(base + position, word) == flush:
                entry = routine_entry(pictures.ui, base + position)
                text = [(i.mnemonic, i.op_str) for i in pictures.ui.decoder.disasm(pictures.ui.read(entry, 0x30), entry)]
                if ("mov", "w0, #0") in text[:6]:
                    ending = entry if ending is None else ending
    assert ending is not None
    order = [target for _, target in calls(pictures.ui, ending)]

    def wrapper(routine):
        """(semaphore, ticks or None, callee) of a routine of the main image that only loads
        constants and calls."""
        try:
            pictures.main.read(routine, 0x1C)
        except ValueError:
            return None, None, None
        text = [(i.mnemonic, i.op_str) for i in pictures.main.decoder.disasm(pictures.main.read(routine, 0x1C), routine)]
        moves = {o.split(",")[0]: int(o.split("#")[1], 0) for m, o in text if m == "mov" and "#" in o}
        callee = [int(o.lstrip("#"), 0) for m, o in text if m == "bl"]
        return moves.get("w0"), moves.get("w1"), callee[0] if callee else None

    takes = [index for index, target in enumerate(order) if wrapper(target) == (semaphore, -1, take)
             or wrapper(target) == (semaphore, 0xFFFFFFFF, take)]
    gives = [index for index, target in enumerate(order) if wrapper(target)[::2] == (semaphore, give)]
    assert len(takes) == 1 and len(gives) == 1
    assert takes[0] < order.index(flush) < gives[0]
    # Nothing else in either image takes this semaphore: the part's take with no wait is the
    # only other one.
    other = set()
    for image in (pictures.main, pictures.ui):
        for base, data in image.regions:
            for position in range(8, len(data) - 3, 4):
                (word,) = struct.unpack_from("<I", data, position)
                if word >> 26 == 0x25 and branch_target(base + position, word) == take:
                    before = struct.unpack_from("<2I", data, position - 8)
                    if 0x52800000 | semaphore << 5 in before:     # mov w0, #semaphore
                        other.add(base + position)
    assert len(other) == 1
    # The take answers 0 or the kernel's timeout without a report; the part reads only 0 as taken.
    text = [f"{i.mnemonic} {i.op_str}" for i in pictures.main.decoder.disasm(pictures.main.read(take, 0x60), take)]
    assert "mov w0, #-0x32" in text and any(line.startswith("ccmp w") for line in text)
    assert active  # located beside the busy word, checked above


def test_the_display_end_takes_its_user_count_to_zero_under_the_lock(pictures):
    """Both requests refuse once the word at stock_display_open_count is 0. One routine of the
    main image takes the display task's lock, loads that word, subtracts one, stores it, and only
    when it reached 0 goes on to destroy the nodes: the count is 0 before stock touches anything
    a composition needs."""
    composition_facts(pictures)
    lock, count = pictures["stock_image_lock"], pictures["stock_display_open_count"]
    found = []
    for base, data in pictures.main.regions:
        for position in range(0, len(data) - 23, 4):
            (word,) = struct.unpack_from("<I", data, position)
            if word >> 26 != 0x25 or branch_target(base + position, word) != lock:
                continue
            text = [(i.mnemonic, i.op_str) for i in
                    pictures.main.decoder.disasm(data[position + 4:position + 24], base + position + 4)]
            if len(text) < 5 or text[0][0] != "adrp":
                continue
            page = int(text[0][1].split("#")[1], 0)
            offset = f"#{count - page:#x}]"
            if (text[1][0] == "ldr" and text[1][1].endswith(offset) and text[2][0] == "sub" and
                    text[2][1].endswith("#1") and text[3][0] == "str" and text[3][1].endswith(offset) and
                    text[4][0] == "cbnz"):
                found.append(base + position)
    assert len(found) == 1


def test_the_counted_sleeps_are_all_of_stocks_waits_for_the_busy_word(pictures):
    """xp5/image/waits replaces the call of the task delay in each loop in which stock waits for
    the busy word. Each located site is that call: the next three instructions load the busy
    word, compare it with 1 and branch back to the load of the delay's argument, which is 3.
    No other call of the delay in either image is followed by a load of that word: the four
    are all the waits there are."""
    composition_facts(pictures)
    delay = pictures["stock_task_delay"]
    names = ("flush", "item", "request", "end")
    sites = {pictures[f"stock_compose_wait_{name}_site"]: pictures[f"stock_compose_wait_{name}_word"]
             for name in names}
    assert len(sites) == 4

    def loop(image, site):
        """The load offset when site is the call of the delay in a loop that sleeps three ticks
        while a word is 1, else None."""
        try:
            words = struct.unpack("<12I", image.read(site - 32, 48))
        except ValueError:
            return None
        call, load, compare, back = words[8:12]
        if call >> 26 != 0x25 or branch_target(site, call) != delay:
            return None
        if load & 0xFFC00000 != 0xB9400000:                       # ldr wT, [xN, #offset]
            return None
        if compare & 0xFFFFFC1F != 0x7100041F or compare >> 5 & 31 != load & 31:   # cmp wT, #1
            return None
        if back & 0xFF00001F != 0x54000000:                       # b.eq
            return None
        offset = back >> 5 & 0x7FFFF
        target = site + 12 + (offset - (1 << 19 if offset >> 18 else 0)) * 4
        if target != site - 4:                                    # mov w0, wM
            return None
        if not any(word & 0xFFFFFFE0 == 0x52800060 for word in words[:8]):   # mov wM, #3
            return None
        return (load >> 10 & 0xFFF) * 4

    offsets = set()
    for site, word in sites.items():
        image = pictures.ui
        (found,) = struct.unpack("<I", image.read(site, 4))
        assert found == word
        offset = loop(image, site)
        assert offset is not None, hex(site)
        offsets.add(offset)
    assert len(offsets) == 1
    (offset,) = offsets
    every = set()
    for image in (pictures.main, pictures.ui):
        for base, data in image.regions:
            for position in range(32, len(data) - 15, 4):
                (word,) = struct.unpack_from("<I", data, position)
                if word >> 26 == 0x25 and branch_target(base + position, word) == delay:
                    if loop(image, base + position) == offset:
                        every.add(base + position)
    assert every == set(sites)
