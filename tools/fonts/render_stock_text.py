"""Render stock X70 text through the original ARM font engine."""
import hashlib
import json
from pathlib import Path
import struct

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]

from tools import firmware_registry
from tools.emulator.prepare.harness import FirmwareHarness
from tools.fonts.profiles import DEFAULT_FONT_CLASS, FONT_PROFILES

FONT_ADDRESS = 0x006E0000
ICON_ADDRESS = 0x00640000
FLASH_ACTION = 0x0094BB8C
INITIALIZE = 0x01B3E344
ENCODE_BYTES = 0x01B3784C
CONFIGURE = 0x01B3DED4
GET_METRICS = 0x01B3DDF0
RASTERIZE = 0x01B3DC44
FONT_FILE, FONT_FLASH_OFFSET, FONT_SIZE, FONT_SHA256 = FONT_PROFILES[DEFAULT_FONT_CLASS]
ICON_SIZE = 0x81D6B
ICON_SHA256 = "a5dce9efdb1f6e2449bd085a29ae3ad28d802a2b23f0a55250f1b730fcfc1ad3"
SIZES = (20, 24, 28, 32, 36)
STRINGS = (
    "IMAGE QUALITY SETTING",
    "Image Quality Setting",
    "Film Simulation",
    "0123456789 ISO 3200 1/125",
)
BUFFER_SIZE = 0x80000


def font_inputs(font_class=DEFAULT_FONT_CLASS):
    try:
        font_file, flash_offset, font_size, expected_sha256 = FONT_PROFILES[
            int(font_class)]
    except (KeyError, TypeError, ValueError) as error:
        raise ValueError(f"Unsupported stock font class: {font_class!r}") from error
    entry = firmware_registry.load("x70-110")
    manifest = json.loads((firmware_registry.path(entry, "mapped") / "manifest.json").read_text())
    update = firmware_registry.source_path(entry)
    if firmware_registry.file_sha256(update) != entry["source"]["sha256"]:
        raise ValueError("X70 update SHA-256 differs from the firmware registry")
    start = manifest["native_flash_DAT_offset"] + flash_offset
    with update.open("rb") as source:
        source.seek(start)
        encoded = source.read(font_size)
    font_data = bytes(byte ^ 0xFF for byte in encoded)
    if (len(font_data) != font_size or
            hashlib.sha256(font_data).hexdigest() != expected_sha256):
        raise ValueError(f"Decoded {font_file} does not match the research note")

    resources3 = firmware_registry.path(entry, "mapped") / "resources3.bin"
    record = next(section for section in manifest["sections"] if section["name"] == "resources3")
    resource_data = resources3.read_bytes()
    if len(resource_data) != record["size"] or hashlib.sha256(resource_data).hexdigest() != record["sha256"]:
        raise ValueError("Mapped resources3.bin differs from the firmware manifest")
    icon = resource_data[:ICON_SIZE]
    if hashlib.sha256(icon).hexdigest() != ICON_SHA256:
        raise ValueError("FONT_ICON.FDL does not match the research note")
    return entry, manifest, font_data, resource_data


class StockRenderer:
    def __init__(self, font_class=DEFAULT_FONT_CLASS, *, payloads=()):
        self.font_class = int(font_class)
        self.font_file, font_flash_offset, font_size, font_sha256 = FONT_PROFILES[
            self.font_class]
        entry, manifest, self.font_data, resources3 = font_inputs(self.font_class)
        self.font_info = {
            "file": self.font_file,
            "native_flash_offset": f"0x{font_flash_offset:08x}",
            "dat_offset": f"0x{manifest['native_flash_DAT_offset'] + font_flash_offset:08x}",
            "ram_address": f"0x{FONT_ADDRESS:08x}",
            "size": font_size,
            "sha256": font_sha256,
        }
        self.icon_info = {
            "file": "FONT_ICON.FDL",
            "ram_address": f"0x{ICON_ADDRESS:08x}",
            "size": ICON_SIZE,
            "mapped_resource_size": len(resources3),
            "sha256": ICON_SHA256,
        }
        self.entry = entry
        self.flash_loads = []
        self.calls = 0
        self.harness = FirmwareHarness(
            firmware="x70-110",
            sections=("kernel0", "section4", "section5", "overlay48"),
            ram_fixture=((ICON_ADDRESS, resources3),
                         (FONT_ADDRESS, self.font_data)),
            fetch_guard=True,
            payloads=payloads,
        )

        def load_font(ctx):
            language = ctx.arg(0)
            if language != self.font_class:
                raise ValueError(
                    f"Expected font class {self.font_class}, got {language}")
            ctx.write(FONT_ADDRESS, self.font_data)
            self.flash_loads.append(language)
            return 0

        self.harness.stub(
            FLASH_ACTION, load_font,
            label=f"Stage decoded {self.font_file} for the unavailable flash read",
        )
        try:
            result = self._call(INITIALIZE, (self.font_class,), 50_000_000)
            if result["return_value"] != 1:
                raise RuntimeError("Stock font library initialization failed")
            self.initialization = {
                "address": f"0x{INITIALIZE:08x}",
                "font_class": self.font_class,
                "return_value": result["return_value"],
                "instructions": result["instructions"],
                "breakpoints": result["breakpoints"],
            }
            self.config = self.harness.alloc(52, data=bytes(52))
            self.text_bytes = self.harness.alloc(128, data=bytes(128))
            self.text_wide = self.harness.alloc(256, data=bytes(256))
            self.metrics = self.harness.alloc(12, data=bytes(12))
            self.request = self.harness.alloc(16, data=bytes(16))
            self.bitmap = self.harness.alloc(BUFFER_SIZE, data=bytes(BUFFER_SIZE))
        except Exception:
            self.harness.board.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.harness.board.close()

    def _call(self, address, args=(), limit=1_000_000):
        result = self.harness.call(address, args, max_instructions=limit)
        self.calls += 1
        if not result["returned"] or result["failure"] is not None:
            raise RuntimeError(f"Stock ARM call {address:#010x} failed: {result['failure']}")
        return result

    def configure(self, size, width=None):
        words = (size if width is None else width, size, 0, 0, 0xFFFFFFFF, 0xFF000000, 0, 0, 0, 0, 0, 0, 2)
        self.harness.write(self.config, struct.pack("<13I", *words))
        result = self._call(CONFIGURE, (self.config,))
        if result["return_value"] != 1:
            raise RuntimeError(f"Stock font configuration failed at size {size}")

    def rasterize_codepoint(self, codepoint, size, width=None):
        """Raster one Unicode scalar into the same alpha mask as the UILIB cache."""
        if not 0 <= codepoint <= 0x10FFFF or 0xD800 <= codepoint <= 0xDFFF:
            raise ValueError(f"Invalid Unicode scalar U+{codepoint:04X}")
        if codepoint <= 0xFFFF:
            units = (codepoint, 0)
        else:
            value = codepoint - 0x10000
            units = (0xD800 + (value >> 10), 0xDC00 + (value & 0x3FF), 0)

        self.configure(size, width)
        self.harness.write(self.text_wide, struct.pack("<" + "H" * len(units), *units))
        self.harness.write(self.metrics, bytes(12))
        measured = self._call(GET_METRICS, (self.text_wide, self.metrics))
        if measured["return_value"] != 1:
            raise RuntimeError(f"Stock metrics failed for U+{codepoint:04X}")
        width, height, auxiliary = struct.unpack("<3I", self.harness.read(self.metrics, 12))
        if not width or not height:
            raise RuntimeError(f"Stock font returned empty metrics for U+{codepoint:04X}")
        byte_count = width * height * 4
        if byte_count > BUFFER_SIZE:
            raise RuntimeError(f"Unexpected stock glyph bitmap size {(width, height)}")
        self.harness.write(self.bitmap, bytes(byte_count))
        self.harness.write(self.request, struct.pack("<4I", byte_count, self.bitmap, 0, 0))
        rasterized = self._call(RASTERIZE, (self.text_wide, self.request, 0), 30_000_000)
        if rasterized["return_value"] != 1:
            raise RuntimeError(f"Stock rasterization failed for U+{codepoint:04X}")
        packed = self.harness.read(self.bitmap, byte_count)
        alpha = bytes(packed[index + 3] for index in range(0, byte_count, 4))
        return alpha, {
            "width": width,
            "height": height,
            "auxiliary": auxiliary,
            "left": 0,
            "top": 0,
            "advance": width,
        }

    def _text_pointer(self, text, private_ascii):
        raw = text.encode("ascii")
        if private_ascii:
            self.harness.write(self.text_bytes, raw + b"\0")
            encoded = self._call(ENCODE_BYTES, (self.text_bytes, self.text_wide))
            if encoded["return_value"] != len(raw):
                raise RuntimeError(f"Stock byte encoder rejected {text!r}")
            units = struct.unpack("<" + "H" * (len(raw) + 1), self.harness.read(self.text_wide, 2 * (len(raw) + 1)))
            if units[:-1] != tuple(0xE100 + byte for byte in raw) or units[-1] != 0:
                raise RuntimeError("Stock byte encoder returned unexpected private glyph IDs")
        else:
            units = tuple(ord(character) for character in text) + (0,)
            self.harness.write(self.text_wide, struct.pack("<" + "H" * len(units), *units))
        return self.text_wide

    def render(self, text, size, private_ascii=False, width=None):
        self.configure(size, width)
        text_pointer = self._text_pointer(text, private_ascii)
        self.harness.write(self.metrics, bytes(12))
        metric_call = self._call(GET_METRICS, (text_pointer, self.metrics))
        if metric_call["return_value"] != 1:
            raise RuntimeError(f"Stock metrics failed for {text!r}")
        width, height, auxiliary = struct.unpack("<3I", self.harness.read(self.metrics, 12))
        byte_count = width * height * 4
        if not width or not height or byte_count > BUFFER_SIZE:
            raise RuntimeError(f"Unexpected stock bitmap size {(width, height)}")
        self.harness.write(self.bitmap, bytes(byte_count))
        self.harness.write(self.request, struct.pack("<4I", byte_count, self.bitmap, 0, 0))
        raster_call = self._call(RASTERIZE, (text_pointer, self.request, 0), 30_000_000)
        if raster_call["return_value"] != 1:
            raise RuntimeError(f"Stock rasterization failed for {text!r}")
        packed = self.harness.read(self.bitmap, byte_count)
        rgb = bytes(channel for index in range(0, byte_count, 4) for channel in (packed[index + 3], packed[index + 2], packed[index + 1]))
        return Image.frombytes("RGB", (width, height), rgb), {
            "width": width,
            "height": height,
            "auxiliary": auxiliary,
        }

    def glyph_advances(self, size):
        self.configure(size)
        advances = []
        for byte in range(32, 127):
            character = chr(byte)
            pointer = self._text_pointer(character, True)
            self.harness.write(self.metrics, bytes(12))
            result = self._call(GET_METRICS, (pointer, self.metrics))
            if result["return_value"] != 1:
                raise RuntimeError(f"Stock metrics failed for ASCII byte {byte}")
            width, height, auxiliary = struct.unpack("<3I", self.harness.read(self.metrics, 12))
            advances.append({
                "character": character,
                "byte": byte,
                "glyph_id": f"U+{0xE100 + byte:04X}",
                "advance": width,
                "height": height,
                "auxiliary": auxiliary,
            })
        return advances


def render_contact_sheet(output=ROOT / "out/fonts"):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    samples = []
    images = {}
    with StockRenderer() as renderer:
        for size in SIZES:
            for text in STRINGS:
                for label, private in (("private_ascii", True), ("unicode", False)):
                    image, metrics = renderer.render(text, size, private)
                    images[(size, text, label)] = image
                    samples.append({
                        "pixel_size": size,
                        "encoding": label,
                        "text": text,
                        "metrics": metrics,
                    })
        glyphs = renderer.glyph_advances(36)
        initialization = renderer.initialization
        call_count = renderer.calls
        font_info, icon_info = renderer.font_info, renderer.icon_info
        flash_loads = renderer.flash_loads

    cell_width, cell_height = 640, 136
    sheet = Image.new("RGB", (cell_width * len(STRINGS), cell_height * len(SIZES)), "black")
    draw = ImageDraw.Draw(sheet)
    label_font = ImageFont.load_default()
    for row, size in enumerate(SIZES):
        for column, text in enumerate(STRINGS):
            left, top = column * cell_width, row * cell_height
            draw.text((left + 8, top + 5), f"{size} px · {text}", fill=(144, 144, 144), font=label_font)
            for line, encoding in enumerate(("private_ascii", "unicode")):
                image = images[(size, text, encoding)]
                y = top + 27 + line * 48 + (36 - image.height) // 2
                draw.text((left + 8, y + 3), "ASCII" if line == 0 else "Unicode", fill=(144, 144, 144), font=label_font)
                if image.width + 82 > cell_width:
                    raise RuntimeError(f"Contact-sheet cell too narrow for {text!r}: {image.width}px")
                sheet.paste(image, (left + 78, y))

    png_path = output / "stock-font-contact-sheet.png"
    json_path = output / "stock-font-metrics.json"
    sheet.save(png_path)
    report = {
        "firmware_id": "x70-110",
        "update_sha256": renderer.entry["source"]["sha256"],
        "font_profile": ("English / Latin class 5" if renderer.font_class == 5
                         else f"{renderer.font_file} class {renderer.font_class}"),
        "font": font_info,
        "base_font": icon_info,
        "harness": {
            "engine": "tools.emulator.prepare.harness.FirmwareHarness / Rust DriverHarness",
            "sections": ["kernel0", "section4", "section5", "overlay48"],
            "initialization": initialization,
            "stock_arm_calls": call_count,
            "substitutions": [{
                "address": f"0x{FLASH_ACTION:08x}",
                "routine": "flashloader_overlay_action",
                "effect": f"copies hash-verified FONT_LATIN.FDL to 0x{FONT_ADDRESS:08x} and returns success",
                "calls": flash_loads,
            }],
        },
        "configuration": {
            "pixel_sizes": list(SIZES),
            "foreground": "#FFFFFF",
            "background": "#000000",
            "format": 2,
        },
        "renders": samples,
        "glyph_advances": {
            "pixel_size": 36,
            "encoding": "stock private ASCII via ov48b_encode_byte_text",
            "glyphs": glyphs,
        },
    }
    json_path.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n")
    print(png_path.resolve())
    print(json_path.resolve())
    return png_path, json_path


if __name__ == "__main__":
    render_contact_sheet()
