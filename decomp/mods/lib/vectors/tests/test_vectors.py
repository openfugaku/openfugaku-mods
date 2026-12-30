"""Stock GVFF vectors rasterize through a minimal lib/gl view.

The Cairo reference uses the stock atlas geometry and coverage sample grid.
Ink bounds must match exactly. The channel tolerance covers small renderer
differences at edges.
"""
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
from decomp.mods.lib.tests import modtest

# struct x70_vector: id, height, width, page, paint_set, then x, y, w, h,
# canvas_w, canvas_h, origin_x, origin_y, padded to four bytes.
ENTRY_FORMAT = "<IHHBB8H2x"
ENTRY_BYTES = struct.calcsize(ENTRY_FORMAT)


def cache_entry(data, offset):
    """id, height, page, x, y, w, h, canvas_w, canvas_h, origin_x, origin_y."""
    entry = struct.unpack_from(ENTRY_FORMAT, data, offset)
    return (entry[0], entry[1], entry[3]) + entry[5:]

PROBE = LIB / "tests/probe"
VECTOR_IDS = (0xFF00036A, 0xFF00036B, 0xFF00036C, 0xFF00036D,
              0xFF00036E, 0xFF000377, 0xFF000378, 0xFF000379)
VECTOR_HEIGHT = 72
PAGE = 256
PAGES = 12
GL_CLOSED = 0
GL_RUNNING = 2
GL_RGBA = 4
COVERAGE_SAMPLES = 4


def alpha_bounds(pixels, width, height):
    points = [(x, y) for y in range(height) for x in range(width)
              if pixels[(y * width + x) * 4 + 3] != 0]
    if not points:
        return None
    xs, ys = zip(*points)
    return min(xs), min(ys), max(xs) + 1, max(ys) + 1


def sample_grid_ink_bounds(sample_grid, width, height):
    sample_width = width * COVERAGE_SAMPLES
    alpha = sample_grid.getchannel("A").tobytes()
    points = [(x, y) for y in range(height) for x in range(width)
              if any(alpha[((y * COVERAGE_SAMPLES + sample_y) * sample_width +
                            x * COVERAGE_SAMPLES + sample_x)] != 0
                     for sample_y in range(COVERAGE_SAMPLES)
                     for sample_x in range(COVERAGE_SAMPLES))]
    if not points:
        return None
    xs, ys = zip(*points)
    return min(xs), min(ys), max(xs) + 1, max(ys) + 1


def render_atlas_sample_grid(vector, canvas_size, crop):
    from tools.gvff import render

    scale = COVERAGE_SAMPLES
    sampled = render(vector, size=canvas_size, scale=scale, antialias=False)
    return sampled.crop(tuple(coordinate * scale for coordinate in crop))


def render_atlas_reference(vector, canvas_size, crop):
    from PIL import Image
    from tools.gvff import render

    # Atlas rendering requests VG quality 0x1202. Its 4x4 coverage grid
    # samples the eighth-pixel offsets 1, 3, 5, and 7 along each axis.
    # Give each sample an odd number of high-resolution Cairo pixels so
    # nearest-neighbor reduction selects the center before averaging.
    samples = COVERAGE_SAMPLES
    pixels_per_sample = 3
    scale = samples * pixels_per_sample
    fine = render(vector, size=canvas_size, scale=scale)
    fine = fine.crop(tuple(coordinate * scale for coordinate in crop))
    sampled = fine.resize((fine.width // pixels_per_sample, fine.height // pixels_per_sample),
                          resample=Image.Resampling.NEAREST)
    return sampled.reduce(samples)


class VectorAtlasTests(unittest.TestCase):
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

    def run_until(self, predicate, *, instructions=1_000_000, limit=130_000_000):
        from emulator.testbed.guest_calls import guest_call
        end = self.board.instructions + limit
        while self.board.instructions < end:
            if predicate():
                return
            self.dispatch_posted_callbacks(guest_call)
            target = min(end, self.board.instructions + instructions)
            self.board.run(target, pause_after=target)
            self.assertIsNone(self.board.failure)
        result = struct.unpack(
            "<4I2i4I", self.board.read_memory(
                self.shared_address("x70_vectors_probe_result"), 40))
        state = guest_call(self.board, self.symbols["x70_vectors_probe_state"])
        self.fail(f"GL vectors probe did not reach its requested state: "
                  f"result={result}, gl_state={state}, "
                  f"instructions={self.board.instructions}")

    def dispatch_posted_callbacks(self, guest_call):
        # The REC fixture leaves the native UI task idle, so pump the same
        # generation-checked callback receiver used by the UI event hook.
        # Read the library's queue state to avoid guessing whether a callback
        # was posted or dispatching stale queue messages.
        queue = self.board.read_memory(self.shared_address("menu_post_slots"), 16 * 12)
        for slot in range(16):
            occupied, generation, callback = struct.unpack_from(
                "<3I", queue, slot * 12)
            if occupied != 2 or not callback:
                continue
            argument = 0x50000000 | generation << 4 | slot
            guest_call(self.board, self.symbols["x70_menu_internal_posted"],
                       0x211, argument)

    def test_atlas_ignores_and_restores_editor_clip_mask_and_color_transform(self):
        self.board.write_memory(self.shared_address("x70_vectors_probe_inherited_state"),
                                struct.pack("<I", 1))
        self.test_setup_vectors_and_chrome_match_host_raster()
        restored = struct.unpack("<I", self.board.read_memory(
            self.shared_address("x70_vectors_probe_restored_state"), 4))[0]
        self.assertEqual(restored, 7, "the editor's VG state must be restored")

    def test_setup_vectors_and_chrome_match_host_raster(self):
        from emulator.testbed.guest_calls import guest_call
        from tools.film_sim_recipes import DEFAULT_ELF, Firmware
        from tools.gvff import GVFF, catalog

        queued = guest_call(self.board, self.symbols["x70_vectors_probe_open"])
        self.assertEqual(queued, 0)
        result_address = self.shared_address("x70_vectors_probe_result")

        def drawn():
            raw = self.board.read_memory(result_address, 40)
            return struct.unpack("<4I2i4I", raw)[2] != 0

        self.run_until(drawn)
        result = struct.unpack("<4I2i4I", self.board.read_memory(result_address, 40))
        self.assertEqual(result[4], 0, result)
        self.assertEqual(result[5], 0, result)
        self.assertEqual(result[6], 0x8CD5, result)
        self.assertEqual(result[9], 0, result)

        cache_address = self.shared_address("x70_vectors_probe_cache")
        cache_bytes = self.board.read_memory(
            cache_address, 64 * ENTRY_BYTES + 20 + PAGES * 4 + 4)
        count, shelf_x, shelf_y, shelf_height, page = struct.unpack_from(
            "<5I", cache_bytes, 64 * ENTRY_BYTES)
        self.assertEqual(count, len(VECTOR_IDS))
        self.assertGreater(shelf_height, 0)
        self.assertLess(page, PAGES)
        textures = struct.unpack_from(f"<{PAGES}I", cache_bytes, 64 * ENTRY_BYTES + 20)
        self.assertTrue(all(textures[:page + 1]), textures)
        self.assertTrue(all(value == 0 for value in textures[page + 1:]), textures)
        cache_entries = []
        for index in range(count):
            start = index * ENTRY_BYTES
            entry = cache_entry(cache_bytes, start)
            cache_entries.append(entry)
        self.assertEqual([entry[0] for entry in cache_entries], list(VECTOR_IDS))
        self.assertTrue(all(entry[1] == VECTOR_HEIGHT for entry in cache_entries))
        used_pages = sorted({entry[2] for entry in cache_entries})
        self.assertEqual(used_pages, list(range(page + 1)))
        for index, left in enumerate(cache_entries):
            for right in cache_entries[index + 1:]:
                if left[2] != right[2]:
                    continue
                self.assertTrue(
                    left[3] + left[5] + 2 <= right[3] or
                    right[3] + right[5] + 2 <= left[3] or
                    left[4] + left[6] + 2 <= right[4] or
                    right[4] + right[6] + 2 <= left[4],
                    f"tab vectors {left[0]:#x} and {right[0]:#x} share an atlas cell")

        firmware = Firmware(DEFAULT_ELF)
        resources = catalog(firmware)
        disagreements = []
        for page in used_pages:
            if page:
                self.board.write_memory(result_address + 8, struct.pack("<I", 0))
                self.board.write_memory(result_address + 40, struct.pack("<I", page))
                # The readback page is new probe content in a retained GL view.
                guest_call(self.board, self.symbols["x70_vectors_probe_request"])
                self.run_until(drawn)
                result = struct.unpack("<4I2i4I", self.board.read_memory(
                    result_address, 40))
                self.assertEqual(result[4], 0, result)
                self.assertEqual(result[6], 0x8CD5, result)
                self.assertEqual(result[9], 0, result)
            pixels = self.board.read_memory(
                self.shared_address("x70_vectors_probe_pixels"), PAGE * PAGE * 4)
            for (vector_id, height, vector_page, x, y, width, vector_height,
                 canvas_width, canvas_height, origin_x, origin_y) in cache_entries:
                if vector_page != page:
                    continue
                with self.subTest(vector=hex(vector_id)):
                    resource = resources[vector_id]
                    vector = GVFF.parse(resource.read(firmware))
                    # The LCD is 720 pixels wide for 640 stock layout units.
                    stock_width = (resource.width * height * 9 + resource.height * 4) // (resource.height * 8)
                    canvas_size = stock_width, height
                    self.assertEqual((canvas_width, canvas_height), canvas_size)
                    # A stock cell is its painted bounds cropped from the canvas.
                    expected = render_atlas_reference(
                        vector, canvas_size, (origin_x, origin_y, origin_x + width, origin_y + vector_height))
                    expected_sample_grid = render_atlas_sample_grid(
                        vector, canvas_size,
                        (origin_x, origin_y, origin_x + width, origin_y + vector_height))
                    expected_bytes = expected.tobytes()
                    actual_bytes = bytearray(width * vector_height * 4)
                    # OpenVG stores the cell's rows upward: its top row last.
                    for row in range(vector_height):
                        source = ((y + vector_height - 1 - row) * PAGE + x) * 4
                        target = row * width * 4
                        actual_bytes[target:target + width * 4] = pixels[
                            source:source + width * 4]
                    self.assertEqual(expected.size, (width, vector_height))
                    self.assertEqual(sample_grid_ink_bounds(
                                         expected_sample_grid, width, vector_height),
                                     alpha_bounds(actual_bytes, width, vector_height),
                                     "vector ink bounds must match exactly")
                    diffs = [abs(actual - reference) for actual, reference in
                             zip(actual_bytes, expected_bytes)]
                    maximum = max(diffs, default=0)
                    self.assertLessEqual(maximum, 32,
                        f"OpenVG/Cairo channel difference {maximum} exceeds the 32-level edge tolerance")
                    disagreements.append(maximum)

        self.assertEqual(guest_call(
            self.board, self.symbols["x70_vectors_probe_overflow"]), 0,
            "a vector that cannot fit must remain absent from find")
        guest_call(self.board, self.symbols["x70_vectors_probe_close"])
        self.run_until(lambda: guest_call(
            self.board, self.symbols["x70_vectors_probe_state"]) == GL_CLOSED)
        closed = struct.unpack("<4I2i4I", self.board.read_memory(result_address, 40))
        self.assertEqual(closed[3], 1, closed)
        self.assertEqual(closed[4], 0, closed)
        textures = struct.unpack(
            f"<{PAGES}I", self.board.read_memory(
                cache_address + 64 * ENTRY_BYTES + 20, PAGES * 4))
        surface = struct.unpack(
            "<I", self.board.read_memory(
                cache_address + 64 * ENTRY_BYTES + 20 + PAGES * 4, 4))[0]
        self.assertEqual(textures, (0,) * PAGES)
        self.assertEqual(surface, 0)

        with (self.build / "mods.elf").open("rb") as stream:
            elf = ELFFile(stream)
            symtab = elf.get_section_by_name(".symtab")
            include = {
                "pack_entry", "save_binding", "restore_binding", "ensure_texture",
                "ensure_surface", "save_vg_state", "restore_vg_state",
                "vector_transform", "x70_vectors_stock_draw",
                "draw_openvg_page", "render_page",
                "x70_vectors_init",
                "x70_vectors_find", "x70_vectors_ensure", "x70_vectors_destroy",
                "x70_vectors_measure",
                "x70_vectors_render_destroy",
            }
            code_bytes = sum(symbol["st_size"] for symbol in symtab.iter_symbols()
                             if symbol.name in include and
                             symbol["st_info"]["type"] == "STT_FUNC")

        print(f"2x tab vector batch: {closed[7]} ms guest elapsed, "
              f"{len(VECTOR_IDS)} resources across {len(used_pages)} pages, "
              f"{code_bytes} bytes of vectors functions; "
              f"maximum RGBA channel deltas {disagreements}")


if __name__ == "__main__":
    unittest.main()
