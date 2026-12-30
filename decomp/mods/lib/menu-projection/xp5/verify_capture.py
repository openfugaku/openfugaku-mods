"""Linked X-E5 capture menus on the stock registry, with a synthetic cursor.

Exercise the actual selection and confirmation hooks. The frame renderer,
level change, background settings task, LUT timer and caption publisher are boundaries.

"""
import argparse
import json
import struct
from pathlib import Path

from elftools.elf.elffile import ELFFile
from fujimod.emulator.aarch64_harness import (
    Aarch64DriverHarness,
    Aarch64Image,
    Aarch64Inputs,
)

from tools import firmware_registry
from tools.bringup.locators.firmware_image import FirmwareImage


def verify(build: Path):
    """Check the combined capture profile with its linked code and registry."""
    manifest = json.loads((build / "manifest.json").read_text())
    if manifest["target"] != "xe5-112" or manifest["mode"] != "runtime":
        raise ValueError("Expected an X-E5 1.12 runtime build")
    base = int(manifest["region"]["address"], 0)
    data = (build / "region.bin").read_bytes()
    with (build / "mods.elf").open("rb") as stream:
        elf = ELFFile(stream)
        writable = elf.get_section_by_name(".data")["sh_addr"]
        symbols = {s.name: s["st_value"] for s in elf.get_section_by_name(".symtab").iter_symbols()}

    firmware = FirmwareImage(manifest["target"])
    registry, stock = next((addr, bytes(region)) for addr, region in firmware.regions
                           if addr <= 0x0193E1E0 < addr + len(region))
    entry = firmware_registry.load(manifest["target"])
    overlay = (firmware_registry.path(entry, "mapped") / "stream-01b002bc.bin").read_bytes()
    move, redraw, cursor = 0x02DD50A0, 0x0611CDA0, 0x0263EF30
    inputs = Aarch64Inputs((
        Aarch64Image("capture", base, data[:writable - base]),
        Aarch64Image("stock-menu", registry, stock, executable=False),
        Aarch64Image("level-change", move, firmware.read(move, 4)),
        Aarch64Image("list-draw", redraw, overlay[redraw - 0x06091000:][:4]),
    ), stack=(0x180000, 0x190000), stack_pointer=0x18F000,
        return_address=0x1A0000, scratch=(0x1B0000, 0x1C0000))
    fixtures = [(writable, data[writable - base:]), (cursor, bytes(64)), (0x05F8DC08, b"\x01")]
    with Aarch64DriverHarness(inputs, ram_fixture=fixtures) as run:
        saves, captions, tables = [], [], []

        def save(context):
            saves.append(context.arg(0))
            return 0

        def publish(context):
            first = 0x1385 + sum(captions)
            tables.append(context.arg(0))
            captions.append(context.arg(1))
            assert sum(captions) <= 173
            return first

        run.stub(move, returns=1, label="stock level change")
        run.stub(redraw, returns=0, label="stock redraw")
        for name, result in (("x70_timer_start", 0), ("FM_MenuStock_prepareChoices", 0), ("x70_settings_start", 0),
                             ("FM_NativeSettingsRequestSave", save), ("FM_UilibText_publish", publish)):
            run.stub(symbols[name], returns=result, label=name)

        focal = any(mod["name"] == "focalized-ui" for mod in manifest["mods"])
        if focal:
            run.stub(symbols["FM_TimerClock_milliseconds"], returns=0, label="timer clock")

        def call(name, *args):
            # The first lookup constructs all projected rows and interns their captions.
            budget = 500_000 if name == "menu_registry_lookup" and args == (0,) else 300_000
            result = run.call(symbols[name], args=args, max_instructions=budget,
                              allowed_stores=[inputs.stack, (writable, base + len(data))])
            assert not result.get("error"), (name, result.get("error"))
            assert not result.get("failure"), (name, result.get("failure"))
            return result["return_value"]

        def read(address, size=8):
            return int.from_bytes(run.read(address, size), "little")

        def child(node, index):
            return read(read(node + 0x20) + 16 * index + 8)

        def select(node, row):
            run.board.write_memory(cursor, struct.pack("<QII", node, read(node, 4), row))

        call("FM_CaptureFormats_bindSelection", symbols["FM_Aspect_saved"])
        root = call("menu_registry_lookup", 0)
        page = child(child(root, 2), 17)
        counts = ((2, 4, 7, 14, 6, 3, 7, 5, 6, 7), (8, 3, 3), (4, 3, 9, 8), (9, 5, 7, 7, 9, 9))
        if focal:
            # MENU STYLE and STOCK MENU belong to the app. Verify their placement
            # and exercise the capture rows across the two setting pools.
            counts = (counts[0][:8], counts[0][8:], *counts[1:])
        shape_group = len(counts)
        span = symbols["__fm_feature_registry_end"] - symbols["__fm_feature_registry_start"]
        features, remainder = divmod(span, struct.calcsize("<I4xQ"))
        assert not remainder and 14 <= features <= 30
        counts += tuple((2,) * min(10, features - first) for first in range(0, features, 10))
        # Keep a different last value for the same ID in each list, then
        # re-enter every list after all the others have been changed.
        retained = []
        ratio = symbols["ratios"] + 12 * 4
        expected = [220, 100]
        steps = (-1000, -100, -10, -1, 0, 1, 10, 100, 1000)
        assert run.read(ratio, 4) == struct.pack("<HH", *expected)
        for group, options in enumerate(counts, 1):
            menu = child(page, group)
            assert read(menu + 0x18) == page
            start = 2 if focal and group == 1 else 0
            if start:
                assert [read(child(menu, i) + 0x38, 4) for i in range(start)] == [2, 1]
            for row, count in enumerate(options, start):
                detail = child(menu, row)
                assert read(detail + 0x38, 4) == count
                setting = read(detail + 8, 4)
                select(menu, row)
                assert call("retain_list_key", 0x17, 0x17, 169, 10) == setting
                current = call("menu_setting_get_raw", setting, 0)
                for index in range(count):
                    select(detail, index)
                    assert call("menu_registry_lookup", 286) == detail
                    assert call("menu_registry_lookup", 169) == menu
                    assert call("FM_MenuStock_choiceValidityEntry", 3, setting, index) == 1
                    assert call("FM_MenuStock_choiceValidityEntry", 3, setting, count) == 0
                    before = len(saves)
                    assert call("choice_message", 0x31, setting, index, 0xF000, 0) == 0
                    assert call("confirm_choice", 0x17, 0x17, 286, 0x1D, 0x22) == 1
                    assert call("menu_setting_get_raw", setting, 0) == current
                    assert len(saves) == before
                    assert run.read(ratio, 4) == struct.pack("<HH", *expected)
                    assert call("confirm_choice", 0x17, 0x17, 286, 0x1D, 0x25) == 1
                    # The two relative ranges recenter on the applied value.
                    after = index
                    if group == shape_group and row >= 4:
                        side = row - 4
                        expected[side] = (expected[side] - 1 + steps[index]) % 9999 + 1
                        assert run.read(ratio, 4) == struct.pack("<HH", *expected)
                        assert read(symbols["FM_Aspect_saved"], 4) == 12
                        after = 4
                    assert call("menu_setting_get_raw", setting, 0) == after
                    if current != index:
                        assert len(saves) == before + 1
                    current = after
                retained.append((menu, row, setting, current))
        for menu, row, setting, value in retained:
            if menu == child(page, shape_group) and row == 0:
                value = 3
            select(menu, row)
            assert call("menu_setting_get_raw", setting, 0) == value
        # Editing adds one sorted custom row. Reopen the picker and
        # check its stock terminator, selection and the original last row.
        menu = child(page, shape_group)
        detail = child(menu, 0)
        select(menu, 0)
        setting = read(detail + 8, 4)
        assert call("menu_setting_get_raw", setting, 0) == 3
        assert read(detail + 0x38, 4) == 10
        children = read(detail + 0x20)
        assert read(children + 16 * 9, 4) == 9
        assert read(children + 16 * 10, 4) == 0x7ffffffe
        # Capture the published table addresses inside the stub, then read
        # the strings after control has returned to the harness.
        def caption(detail, index):
            record = read(detail + 0x28) + index * 0x60
            label = read(record + 8, 4)
            assert label == read(record + 16, 4)
            slot = label - 0x1385
            for table, size in zip(tables, captions, strict=True):
                if 0 <= slot < size:
                    address = read(table + 8 * slot)
                    text = run.read(address, 52).decode("utf-16-le").split("\0", 1)[0]
                    return label, text
                slot -= size
            raise AssertionError(f"Unpublished caption {label:#x}")

        # The preview's 17:6 is immutable. The same caption moves inside
        # the saved picker as the catalog grows, reorders and shrinks.
        preview = child(child(page, 1), 5 if focal else 3)
        original = caption(preview, 1)
        assert original[1] == "17:6"
        assert caption(detail, 0) == original
        # Exercise edits on the UI task. SD card file parsing runs in the
        # full-board replay, outside the instruction harness.
        def pair(width, height=1):
            return width | (height << 16)

        def remove(index):
            item = call("AspectRatioEditor_item", 0, index) if focal else index + 1
            assert item == index + 1
            call("AspectRatioEditor_delete", item)

        # Remove the custom ratio just made by the two ranges. Enable
        # both optional presets before inserting eight wider ratios.
        remove(4)
        assert call("shape_aspect_ratio_count", 0) == 11
        for item in (3, 5):
            call("AspectRatioEditor_toggle", item)
        assert call("shape_aspect_ratio_count", 1) == 11
        assert call("FM_CaptureFormats_select", 6) == 1
        presets = ["17:6", "65:24 TX-1 (XPAN)", "2.39:1 (ANAMORPHIC)", "2.35:1 (CINEMASCOPE)",
                   "1.85:1 (CINEMA)", "16:9", "3:2", "4:3", "5:4", "7:6", "1:1"]
        for widths in (range(3, 11), range(2, 10), ()):
            if not widths:
                for _ in range(7):
                    remove(0)
                remove(4)
            elif 10 in widths:
                for width in widths:
                    assert call("shape_aspect_ratio_edit", 0, pair(width)) == 1
            else:
                assert call("shape_aspect_ratio_edit", pair(10), pair(2)) == 1
            labels = [f"{w}:1" for w in reversed(widths) if w > 2] + presets
            if 2 in widths:
                labels.insert(labels.index("1.85:1 (CINEMA)"), "2:1")
            assert call("menu_setting_get_raw", setting, 0) == labels.index("3:2")
            assert read(detail + 0x38, 4) == len(labels)
            assert read(children + 16 * len(labels), 4) == 0x7ffffffe
            actual = [caption(detail, i) for i in range(len(labels))]
            assert [text for _, text in actual] == labels, actual
            assert actual[labels.index("17:6")] == original == caption(preview, 1)
        print(f"{sum(map(sum, counts))} options, {sum(captions)} captions, {len(saves)} save requests")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    verify(parser.parse_args().build)
