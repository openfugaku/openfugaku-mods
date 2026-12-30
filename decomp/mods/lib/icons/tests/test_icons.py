"""Round-trip and emulator checks for generated OpenVG icons."""

from pathlib import Path
import re
import struct
import unittest

from elftools.elf.elffile import ELFFile
from PIL import Image, ImageChops

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest
from tools.focalized_ui import icons as generator

# struct x70_vector: id, height, width, page, paint_set, then x, y, w, h,
# canvas_w, canvas_h, origin_x, origin_y, padded to four bytes.
ENTRY_FORMAT = "<IHHBB8H2x"
ENTRY_BYTES = struct.calcsize(ENTRY_FORMAT)
# struct x70_vectors after its entries: count, shelf_x, shelf_y, shelf_height,
# page, textures[12], surface, page_size, format, page_limit, page_used[12],
# frame, evictions, then rows_bottom_up.
ROWS_BOTTOM_UP = 4 * (5 + 12 + 4 + 12 + 2)


def cache_entry(data, offset):
    """id, height, page, x, y, w, h, canvas_w, canvas_h, origin_x, origin_y."""
    entry = struct.unpack_from(ENTRY_FORMAT, data, offset)
    return (entry[0], entry[1], entry[3]) + entry[5:]

PROBE = LIB / "tests/probe"
PAGE = 256
GL_CLOSED = 0
GL_RUNNING = 2
GL_CLOSING = 3
GL_FRAMEBUFFER_COMPLETE = 0x8CD5


class IconGeneratorTests(unittest.TestCase):
    def test_generated_paths_round_trip(self):
        icon_set = generator.compile_icons()
        generator.validate_id_macros(icon_set)
        self.assertEqual(generator.generated_source(icon_set),
                         generator.GENERATED_C.read_text())
        names = [icon.name for icon in icon_set]
        self.assertEqual(names, sorted(path.stem for root in (generator.SVG_ROOT, LIB / "svg")
                                       for path in root.glob("*.svg")))
        self.assertLessEqual({"wb_ambience_priority", "wb_white_priority"}, set(names))
        self.assertEqual(generator.generated_source(generator.compile_preview_icons()),
                         generator.PREVIEW_GENERATED_C.read_text())
        generator.validate_id_macros(generator.compile_icons(generator.preview_svg_paths()),
                                     generator.PREVIEW_HEADER)
        for icon in icon_set:
            for path_index, path in enumerate(icon.paths):
                with self.subTest(icon=icon.name, path=path_index):
                    segments, coordinates = generator.encode_commands(path.commands)
                    self.assertEqual(segments, path.segments)
                    self.assertEqual(coordinates, path.coordinates)
                    self.assertEqual(
                        generator.decode_commands(segments, coordinates), path.commands)
                    self.assertGreater(path.path_data_bytes, 0)
        camera = next(icon for icon in icon_set if icon.name == "camera")
        playback = next(icon for icon in icon_set if icon.name == "playback")
        wrench = next(icon for icon in icon_set if icon.name == "wrench")
        self.assertTrue(any(path.fill_rule == 0x1900 for path in camera.paths))
        self.assertTrue(any(path.stroke_width == 0 for path in camera.paths))
        # The wrench is one filled shape whose small arcs turn both ways.
        self.assertTrue(all(path.paint_modes == 2 for path in wrench.paths))
        self.assertLessEqual({"SCW", "SCCW"}, {command.op for path in wrench.paths
                                               for command in path.commands})
        self.assertIn("LCW", {command.op for path in camera.paths
                              for command in path.commands})
        # Playback: an even-odd filled frame and a filled triangle.
        self.assertTrue(all(path.paint_modes == 2 for path in playback.paths))
        self.assertTrue(any(path.fill_rule == 0x1900 for path in playback.paths))
        self.assertTrue(any(command.op in generator.ARC_FLAGS
                            for path in wrench.paths for command in path.commands))

    def test_host_renderer_uses_the_generated_paths(self):
        for icon in generator.compile_icons():
            for size in (24, 32, 36):
                with self.subTest(icon=icon.name, size=size):
                    image = generator.render_icon(icon, size)
                    self.assertEqual(image.size, (size, size))
                    self.assertIsNotNone(image.getchannel("A").getbbox())
        camera = generator.render_icon(
            next(icon for icon in generator.compile_icons()
                 if icon.name == "camera"), 36)
        self.assertEqual(camera.getpixel((18, 14))[3], 0)
        sheet = generator.preview_sheet(generator.compile_icons())
        self.assertGreaterEqual(sheet.height, sum(size * 4 for size in (24, 32, 36)))


class StockTabIconTests(unittest.TestCase):
    """x70_icons_stock_tab and Focal_tabRole list stock's tabs in the order of enum
    FM_StockMenuTab, the numbers a body's catalog answers."""

    @staticmethod
    def tabs():
        header = (LIB.parent / "stock-menu/include/fm_stock_menu_pages.h").read_text()
        body = header[header.index("enum FM_StockMenuTab {"):]
        names = re.findall(r"FM_STOCK_MENU_TAB_(\w+)", body[:body.index("};")])
        assert names[0] == "NONE" and "FM_STOCK_MENU_TABS" in body
        return names[1:]

    def test_each_tab_has_its_icon_in_the_enums_order(self):
        header = (LIB / "include/x70_icons.h").read_text()
        table = header[header.index("x70_icons_stock_tab"):]
        table = table[table.index("{", table.index("icons[]")):table.index("};")]
        rows = re.findall(r"(X70_ICON_\w+|0u),\s*/\* FM_STOCK_MENU_TAB_(\w+) \*/", table)
        self.assertEqual([tab for _, tab in rows], self.tabs())
        icons = [icon for icon, _ in rows]
        self.assertEqual(len(set(icons)), len(icons))
        defined = set(re.findall(r"#define (X70_ICON_\w+) X70_ICON_ID", header))
        self.assertLessEqual(set(icons), defined)

    def test_each_tab_has_its_role_in_the_enums_order(self):
        header = (LIB.parent / "focal/components/include/focal_list_page.h").read_text()
        roles = header[header.index("enum Focal_AssetRole {"):]
        roles = re.findall(r"FOCAL_ASSET_(\w+),", roles[:roles.index("};")])
        first = roles.index("TAB_IMAGE_QUALITY")
        tabs = self.tabs()
        self.assertEqual(roles[first:first + len(tabs)], ["TAB_" + tab for tab in tabs])
        self.assertIn(f"identity <= {len(tabs)}u", header)


class IconAtlasEmulatorTests(unittest.TestCase):
    def setUp(self):
        from emulator.browser_factory import make_board
        from tools.continue_rec_scanout import load_profile

        self.build = modtest.runtime(str(PROBE))
        options = load_profile(
            ROOT / "tools/bringup/configurations/emulator/x70-110-rec/overlays/x70-110-recorded-rec.json",
            make_board)
        from tools.focalized_ui.emulator_states import REC_READY, board_at_state

        self.board = board_at_state(REC_READY, options=options).board
        self.symbols = modtest.install_runtime(self.board, self.build)

    def tearDown(self):
        if getattr(self, "board", None):
            self.board.close()

    def shared_address(self, symbol):
        return self.symbols[symbol] | 0x40000000

    def dispatch_posted_callbacks(self, guest_call):
        # Match struct posted in menu/arch/arm32/post.c, including its resend marker.
        posted = struct.Struct("<4I")
        queue = self.board.read_memory(self.shared_address("menu_post_slots"), 16 * posted.size)
        for slot, (occupied, generation, _resent, callback) in enumerate(posted.iter_unpack(queue)):
            if occupied == 2 and callback:
                argument = 0x50000000 | generation << 4 | slot
                guest_call(self.board, self.symbols["x70_menu_internal_posted"],
                           0x211, argument)

    def run_until(self, predicate, *, instructions=1_000_000,
                  limit=130_000_000):
        from emulator.testbed.guest_calls import guest_call

        end = self.board.instructions + limit
        while self.board.instructions < end:
            if predicate():
                return
            self.dispatch_posted_callbacks(guest_call)
            target = min(end, self.board.instructions + instructions)
            self.board.run(target, pause_after=target)
            self.assertIsNone(self.board.failure)
        result = struct.unpack("<4Ii3I", self.board.read_memory(
            self.shared_address("x70_icons_probe_result"), 32))
        self.fail(f"icon probe did not finish: result={result}, "
                  f"instructions={self.board.instructions}")

    def assert_icon_orientation(self, name, image):
        if name == "camera":
            top = image.crop((0, 0, 36, 10)).getbbox()
            self.assertIsNotNone(top, "camera viewfinder bump is missing")
            self.assertLessEqual(top[2] - top[0], 14,
                                 "camera top rows extend beyond the narrow viewfinder bump")
            self.assertGreaterEqual(top[0], 10)
            self.assertLessEqual(top[2], 26)
        elif name == "wrench":
            jaw = image.crop((24, 0, 36, 18)).getbbox()
            self.assertIsNotNone(jaw, "wrench open jaw is not in the top-right quadrant")
            self.assertEqual(image.getpixel((27, 8)), 0,
                             "wrench open jaw gap is filled")
            handle = image.crop((0, 20, 16, 36)).getbbox()
            self.assertIsNotNone(handle, "wrench handle is not in the bottom-left quadrant")

    def test_icons_rasterize_into_shared_atlas_at_requested_sizes(self):
        from emulator.testbed.guest_calls import guest_call
        from tools.focalized_ui.icons import compile_icons

        self.assertEqual(guest_call(self.board,
            self.symbols["x70_icons_probe_open"]), 0)
        result_address = self.shared_address("x70_icons_probe_result")
        self.run_until(lambda: struct.unpack("<4Ii3I",
            self.board.read_memory(result_address, 32))[2] != 0)
        result = struct.unpack("<4Ii3I", self.board.read_memory(
            result_address, 32))
        self.assertEqual(result[0], 1, result)
        self.assertEqual(result[1], 1, result)
        self.assertEqual(result[2], 1, result)
        self.assertEqual(result[4], 0, result)
        self.assertEqual(result[5], GL_FRAMEBUFFER_COMPLETE, result)
        self.assertGreater(result[6], 0, result)
        self.assertEqual(result[7], 0, result)

        cache_address = self.shared_address("x70_icons_probe_cache")
        cache_bytes = self.board.read_memory(cache_address, 64 * ENTRY_BYTES + ROWS_BOTTOM_UP + 4)
        count, _shelf_x, _shelf_y, shelf_height, page = struct.unpack_from(
            "<5I", cache_bytes, 64 * ENTRY_BYTES)
        rows_bottom_up, = struct.unpack_from("<I", cache_bytes, 64 * ENTRY_BYTES + ROWS_BOTTOM_UP)
        self.assertEqual(count, 2)
        self.assertGreater(shelf_height, 0)
        self.assertEqual(page, 0)
        self.assertGreater(struct.unpack_from("<I", cache_bytes, 64 * ENTRY_BYTES + 20)[0], 0)
        entries = []
        for index in range(count):
            entry = cache_entry(cache_bytes, index * ENTRY_BYTES)[:7]
            entries.append(entry)
        expected_ids = {icon.icon_id | 0xFE000000
                        for icon in compile_icons()
                        if icon.name in {"camera", "wrench"}}
        self.assertEqual({entry[0] for entry in entries}, expected_ids)
        self.assertEqual({entry[1] for entry in entries}, {36})

        pixels = self.board.read_memory(
            self.shared_address("x70_icons_probe_pixels"), PAGE * PAGE * 4)
        atlas = Image.frombytes("RGBA", (PAGE, PAGE), pixels)
        coverage = {}
        icons_by_id = {icon.icon_id | 0xFE000000: icon
                       for icon in compile_icons()}
        for icon_id, height, entry_page, x, y, width, entry_height in entries:
            self.assertEqual(entry_page, 0)
            self.assertEqual((width, entry_height), (height, height))
            # Read the cell as Focal's renderer samples it: a bottom-up cache
            # holds the icon's top row last.
            guest_alpha = atlas.crop((x, y, x + width, y + height)).getchannel("A")
            if rows_bottom_up:
                guest_alpha = guest_alpha.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            if height == 36:
                self.assert_icon_orientation(
                    icons_by_id[icon_id].name, guest_alpha)
            host_alpha = generator.render_icon(
                icons_by_id[icon_id], height).getchannel("A")
            alpha_difference = ImageChops.difference(guest_alpha, host_alpha)
            deltas = alpha_difference.tobytes()
            self.assertLessEqual(
                max(deltas, default=0), 140,
                f"icon {icons_by_id[icon_id].name} at {height}px has a "
                "per-pixel alpha difference beyond the antialiasing tolerance")
            self.assertLessEqual(
                sum(delta > 72 for delta in deltas), 2,
                f"icon {icons_by_id[icon_id].name} at {height}px has too many "
                "pixels beyond the antialiasing tolerance")
            alpha = guest_alpha.tobytes()
            self.assertGreater(sum(value != 0 for value in alpha), 0,
                               f"icon {icon_id:#x} at {height}px has no alpha coverage")
            coverage[(icon_id, height)] = alpha
        camera_id, wrench_id = sorted(expected_ids)
        self.assertNotEqual(coverage[(camera_id, 36)], coverage[(wrench_id, 36)])

        icon_data_bytes = {}
        with (self.build / "mods.elf").open("rb") as stream:
            symtab = ELFFile(stream).get_section_by_name(".symtab")
            for icon in compile_icons():
                own = re.compile(rf"x70_icon_{icon.name}_\d+_(segments|coordinates)")
                icon_data_bytes[icon.name] = sum(
                    symbol["st_size"] for symbol in symtab.iter_symbols()
                    if own.fullmatch(symbol.name) and
                    symbol["st_info"]["type"] == "STT_OBJECT")
                self.assertEqual(icon_data_bytes[icon.name], icon.path_data_bytes)

        guest_call(self.board, self.symbols["x70_icons_probe_close"])
        self.run_until(lambda: guest_call(
            self.board, self.symbols["x70_icons_probe_state"]) != GL_RUNNING)
        self.assertIn(guest_call(self.board,
            self.symbols["x70_icons_probe_state"]), (GL_CLOSING, GL_CLOSED))
        print("icon path-data bytes: " + ", ".join(
            f"{name}={size}" for name, size in icon_data_bytes.items()))


if __name__ == "__main__":
    unittest.main()
