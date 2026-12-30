"""Lay out a root component through the UI toolkit. The default target
rasterizes its layer batches to PNG; the web target compiles the same root and
toolkit into an interactive Emscripten page.

Run `mise run focal-preview -- SOURCE [--function NAME] [--target png|web]
[--out PATH] [--width 720] [--height 480] [--scale 2] [--title TITLE]
[--timings] [--include DIR]`. SOURCE is a C file, `-` for stdin, or literal C
source. The root is `void NAME(const void *props)` and runs with null props
until its motion settles. Width and height are logical pixels; scale multiplies
the PNG dimensions. PNG output defaults to a content hash in out/focal-preview;
web output must name an .html file and writes its loader, Wasm module, runtime,
and page module beside it. Focal components use the X100VI theme by default;
stock glyphs and requested vectors are collected and seeded automatically for
PNG. Toolkit objects, linked libraries, and rasterized assets are cached.
"""
from __future__ import annotations

import time
_ENTRY_NS = time.perf_counter_ns()

import argparse
import atexit
import ctypes
import importlib
from functools import lru_cache
import fcntl
import hashlib
import json
import os
import re
from pathlib import Path
import struct
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]

from decomp.tools.mod_package_layout import portable_sources
from tools.ctest.ninja import HostBuilder, HostGeneratedSource, HostLink, HostObject
from tools.focalized_ui.host_recipes import common_include_dirs, preview_library

CLAY = ROOT / "decomp/mods/lib/clay"
LIBS = ROOT / "decomp/mods/lib"
GLYPHS = ROOT / "decomp/mods/lib/glyphs"
FOCALIZED_MOD = ROOT / "decomp/mods/focalized-ui"
BUILD_DIR = Path(os.environ.get(
    "FOCALIZED_PREVIEW_BUILD_DIR", ROOT / "out/focalized-ui-preview")).resolve()
_STOCK_CODEPOINTS = {}
_STOCK_RASTERIZER = None
_STOCK_GLYPH_MAGIC = b"X70GLYPH"
_STOCK_GLYPH_FORMAT_VERSION = 3
_STOCK_GLYPH_HEADER = struct.Struct("<8sIIIIIiiII")
@lru_cache(maxsize=1)
def _shared_layout_sources():
    sources = importlib.import_module(
        "decomp.mods.focalized-ui.tests.host_sources").focalized_ui_host_sources
    return frozenset(path.resolve() for path in (
        *sources(layout_only=True, with_assets=False),
        FOCALIZED_MOD / "tests/host_action_resources_stub.c",
        ROOT / "decomp/mods/lib/icons/tab_icons.generated.c", CLAY / "clay.c",
    ))


PREVIEW_FLAGS = ("-std=c99", "-O2", "-w", "-ffunction-sections",
                 "-fdata-sections", "-fPIC")


_TIMELINE = None


def _mark_timing(name):
    if _TIMELINE is not None:
        now = time.perf_counter_ns()
        _TIMELINE["phases"].append((name, now - _TIMELINE["last"]))
        _TIMELINE["last"] = now


def _process_info(pid):
    """Return the macOS process start on the monotonic clock and its name."""
    if sys.platform != "darwin":
        return None
    class BSDInfo(ctypes.Structure):
        _fields_ = [("prefix", ctypes.c_uint32 * 12), ("comm", ctypes.c_char * 16),
                    ("name", ctypes.c_char * 32), ("suffix", ctypes.c_uint32 * 6),
                    ("seconds", ctypes.c_uint64), ("microseconds", ctypes.c_uint64)]
    info = BSDInfo()
    proc = ctypes.CDLL("/usr/lib/libproc.dylib").proc_pidinfo
    proc.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_uint64,
                     ctypes.c_void_p, ctypes.c_int]
    if proc(pid, 3, 0, ctypes.byref(info), ctypes.sizeof(info)) != ctypes.sizeof(info):
        return None
    epoch_start = info.seconds * 1_000_000_000 + info.microseconds * 1000
    start = time.perf_counter_ns() - (time.time_ns() - epoch_start)
    return start, bytes(info.comm).decode(errors="replace")


def _report_timings():
    _mark_timing("shutdown")
    phases = _TIMELINE["phases"]
    for name, duration in phases:
        print(f"  {name}: {duration / 1_000_000:.1f} ms")
    print(f"  total: {sum(duration for _, duration in phases) / 1_000_000:.1f} ms")


def _write_generated(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_file() and path.read_text() == content:
        return
    with tempfile.NamedTemporaryFile(
            mode="w", dir=path.parent, prefix=f"{path.name}.",
            delete=False) as stream:
        temporary = Path(stream.name)
        stream.write(content)
    os.replace(temporary, path)


class _StockRasterizer:
    """Restore a pristine ARM font handle before each independent glyph."""

    def __init__(self, font_class):
        from tools.fonts.render_stock_text import StockRenderer

        self.font_class = font_class
        self.renderer = StockRenderer(font_class)
        self.checkpoint = self.renderer.harness.board.native.checkpoint()

    def rasterize(self, code, size):
        self.renderer.harness.board.native.restore_checkpoint(self.checkpoint)
        height = size & 0xff
        width = size >> 8 or height
        return self.renderer.rasterize_codepoint(code, height, width)

    def close(self):
        self.renderer.harness.board.close()


def _close_stock_rasterizer():
    global _STOCK_RASTERIZER
    if _STOCK_RASTERIZER is not None:
        _STOCK_RASTERIZER.close()
        _STOCK_RASTERIZER = None


atexit.register(_close_stock_rasterizer)


def _rasterize_stock_codepoint(code, size, font_class):
    global _STOCK_RASTERIZER
    if (_STOCK_RASTERIZER is None or
            _STOCK_RASTERIZER.font_class != font_class):
        _close_stock_rasterizer()
        _STOCK_RASTERIZER = _StockRasterizer(font_class)
    return _STOCK_RASTERIZER.rasterize(code, size)


LIBRARY_SOURCES = tuple(LIBS / path for path in (
    "focal/ui/gestures/gesture.c",
    "focal/layer-layout/layer_layout.c", "focal/layer-layout/measure.c",
    "focal/effects/layout/layout.c", "focal/effects/payloads.c", "focal/effects/filters.c",
    "focal/layer/layer_tree.c", "rect/rect.c", "focal/display-list/display_list.c", "focal/geometry/rim_mask.generated.c",
    "focal/geometry/corner_raster.c", "focal/geometry/corner_analytic.c",
    "focal/gl-renderer/batch.c", "focal/gl-renderer/capacity.c", "focal/gl-renderer/custom.c",
    "focal/software-renderer/software.c", "focal/effects/preview/software_effects.c",
    "glyphs/glyphs.c", "glyphs/wants.c", "vectors/lookup.c", "vectors/vectors.c", "vectors/shadow_ids.c",
    "vectors/artwork.c", "icons/outline_ids.c", "focal/row-window/row_window.c",
)) + tuple(LIBS / "focal/ui" / name for name in json.loads(
    (LIBS / "focal/ui/lib.json").read_text(encoding="utf-8"))["sources"]) + tuple(
    LIBS / "focal/components" / name for name in json.loads(
        (LIBS / "focal/components/lib.json").read_text(encoding="utf-8"))["sources"]
    # The preview draws through OpenGL ES, as the 32-bit bodies do; an
    # arch/aarch64 source is X-Processor 5's variant of the same functions.
    if not name.startswith("arch/aarch64/")) + tuple(
    portable_sources(LIBS / "focal/motion")) + tuple(
    portable_sources(LIBS / "focal/fluid-kit"))


def _request(sources, function, *, snippet=False, toolkit_only=False, exclude=(), with_settings=None):
    """Declare the requested preview's native library.

    `with_settings=False` leaves out the mod settings bundle, for a mod preview
    that includes none of its headers: building the bundle can take minutes."""
    source_paths = tuple(source if isinstance(source, HostGeneratedSource)
                         else Path(source).resolve() for source in sources)
    if not source_paths and not toolkit_only:
        raise ValueError("At least one C source is required")
    # Classifying existing inputs must not generate the camera's host asset
    # catalog. Toolkit previews do not consume camera settings or mod assets.
    if with_settings is None:
        with_settings = any(isinstance(source, Path) and source.is_relative_to(FOCALIZED_MOD)
                            for source in source_paths)
    generators = tuple(dict.fromkeys(
        source.generator for source in source_paths if isinstance(source, HostGeneratedSource)))
    request = preview_library(
        source_paths, function, shim=Path(__file__).with_name("preview_shim.c"),
        clay_source=CLAY / "clay.c", layout_sources=_shared_layout_sources(),
        library_sources=tuple(source for source in LIBRARY_SOURCES
                              if source.name not in exclude),
        includes=(*common_include_dirs(ROOT, with_settings=with_settings), *generators),
        dynamic_root=snippet, private_library_sources=not snippet and not toolkit_only,
    )
    if snippet:
        request = HostLink(request.name, request.objects, (*request.flags,
            "-Wl,-undefined,dynamic_lookup" if sys.platform == "darwin"
            else "-Wl,--unresolved-symbols=ignore-all"))
    return request


def toolkit_request():
    """The library every component preview loads first, without a component."""
    return _request([], None, snippet=True, toolkit_only=True)


def _compile(sources, function, *, snippet=False, toolkit_only=False, **options):
    """Build and load the requested preview's native library."""
    request = _request(sources, function, snippet=snippet, toolkit_only=toolkit_only, **options)
    library_path = HostBuilder(ROOT, jobs=min(8, os.cpu_count() or 1)).build_library(request)
    return _load_library(library_path, function, snippet=snippet, toolkit_only=toolkit_only)


def _load_library(library_path, function, *, snippet, toolkit_only):
    library = ctypes.CDLL(str(library_path),
                          mode=ctypes.RTLD_GLOBAL if toolkit_only else ctypes.RTLD_LOCAL)
    library.preview_layout.argtypes = [ctypes.c_int, ctypes.c_int]
    library.preview_layout.restype = ctypes.c_int
    library.preview_rasterize.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    library.preview_rasterize.restype = ctypes.c_int
    library.preview_scale_rgba.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                          ctypes.c_int, ctypes.c_int, ctypes.c_int]
    library.preview_scale_rgba.restype = None
    library.preview_glyphs_init.argtypes = []
    library.preview_glyphs_insert.argtypes = [
        ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint,
        ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_void_p,
    ]
    library.preview_glyphs_insert.restype = ctypes.c_int
    library.preview_vectors_init.argtypes = []
    library.preview_vectors_insert.argtypes = [
        ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_void_p,
    ]
    library.preview_vectors_insert.restype = ctypes.c_int
    library.preview_has_vector.argtypes = [ctypes.c_uint, ctypes.c_uint, ctypes.c_uint]
    library.preview_has_vector.restype = ctypes.c_int
    library.preview_has_glyph.argtypes = [ctypes.c_uint, ctypes.c_uint]
    library.preview_has_glyph.restype = ctypes.c_int
    library.preview_vector_prepare.argtypes = [
        ctypes.c_uint, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_uint, ctypes.POINTER(ctypes.c_void_p),
    ]
    library.preview_vector_prepare.restype = ctypes.c_int
    for name in ("preview_glyph_request_count", "preview_vector_request_count"):
        getattr(library, name).restype = ctypes.c_uint
    for name in ("preview_glyph_request_code", "preview_glyph_request_size",
                 "preview_vector_request_id", "preview_vector_request_size",
                 "preview_vector_request_paint_set"):
        getattr(library, name).argtypes = [ctypes.c_uint]
        getattr(library, name).restype = ctypes.c_uint
    if snippet and not toolkit_only:
        try:
            root = getattr(library, function)
        except AttributeError as error:
            raise ValueError(f"Component {function!r} is not an exported function") from error
        library.preview_set_root.argtypes = [ctypes.c_void_p]
        library.preview_set_root(ctypes.cast(root, ctypes.c_void_p))
    return library


def _compile_snippet(source, function, source_text, extra_includes=()):
    """Compile one component against the globally loaded Ninja toolkit."""
    toolkit = _compile([], function, snippet=True, toolkit_only=True)
    includes = (*common_include_dirs(ROOT, with_settings=False), *extra_includes)
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="snippet-", dir=BUILD_DIR) as directory:
        wrapper = Path(directory) / "component.c"
        wrapper.write_text(f'#include {json.dumps(str(Path(source).resolve()))}\n'
                           f'void focal_preview_entry(const void *props) {{ {function}(props); }}\n')
        flags = ("-std=c99", "-O0", "-fPIC", "-DCLAY_DISABLE_SIMD")
        link_flags = ("-Wl,-undefined,dynamic_lookup" if sys.platform == "darwin"
                      else "-Wl,--unresolved-symbols=ignore-all")
        library_path = HostBuilder(ROOT, jobs=min(8, os.cpu_count() or 1)).build_library(
            HostLink("focalized-snippet",
                     (HostObject(wrapper, flags, includes, optional_warnings=False),),
                     (link_flags,)))
        _mark_timing("snippet build")
        component = ctypes.CDLL(str(library_path))
    try:
        root = component.focal_preview_entry
    except AttributeError as error:
        raise RuntimeError("Compiled component has no preview entry point") from error
    toolkit.preview_set_root.argtypes = [ctypes.c_void_p]
    toolkit.preview_set_root(ctypes.cast(root, ctypes.c_void_p))
    _mark_timing("snippet load")
    return toolkit, component


class _GlyphBitmap:
    def __init__(self, width, height, pixels):
        self.width, self.height, self._pixels = width, height, pixels

    def tobytes(self):
        return self._pixels


def _stock_codepoint(renderer, code, size, font_class=5):
    """Raster one Unicode scalar through StockRenderer's original ARM engine."""
    key = int(font_class), int(code), int(size)
    cached = _STOCK_CODEPOINTS.get(key)
    if cached is not None:
        return cached
    from tools.fonts.profiles import FONT_PROFILES

    cache_dir = BUILD_DIR / "stock-glyph-cache"
    cache_dir.mkdir(parents=True, exist_ok=True)
    profile = FONT_PROFILES[key[0]]
    cache_path = cache_dir / f"{profile[3]}-{key[1]:06x}-{key[2]}.bin"
    with cache_path.with_suffix(".lock").open("a+b") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            raw = cache_path.read_bytes()
        except OSError:
            raw = b""
        result = _decode_stock_glyph(raw, key[1:])
        if result is None:
            if renderer is None:
                # FDL raster output can depend on earlier calls, so a glyph
                # cache entry must start from a fresh stock font handle.
                alpha, metrics = _rasterize_stock_codepoint(key[1], key[2], key[0])
            else:
                alpha, metrics = renderer.rasterize_codepoint(key[1], key[2])
            mask = _GlyphBitmap(metrics["width"], metrics["height"], alpha)
            result = mask, metrics
            payload = _STOCK_GLYPH_HEADER.pack(
                _STOCK_GLYPH_MAGIC, _STOCK_GLYPH_FORMAT_VERSION,
                key[1], key[2], mask.width, mask.height,
                metrics["left"], metrics["top"], metrics["advance"], len(alpha)) + alpha
            with tempfile.NamedTemporaryFile(dir=cache_dir, delete=False) as stream:
                temporary = Path(stream.name)
                stream.write(payload)
                stream.flush()
                os.fsync(stream.fileno())
            temporary.replace(cache_path)
        _STOCK_CODEPOINTS[key] = result
        return result


def _decode_stock_glyph(raw, key):
    if len(raw) < _STOCK_GLYPH_HEADER.size:
        return None
    (magic, version, code, size, width, height, left, top, advance,
     alpha_size) = _STOCK_GLYPH_HEADER.unpack_from(raw)
    if (magic != _STOCK_GLYPH_MAGIC or
            version != _STOCK_GLYPH_FORMAT_VERSION or (code, size) != key or
            width == 0 or height == 0 or alpha_size != width * height or
            len(raw) != _STOCK_GLYPH_HEADER.size + alpha_size):
        return None
    mask = _GlyphBitmap(width, height, raw[_STOCK_GLYPH_HEADER.size:])
    return mask, {"width": width, "height": height, "left": left,
                  "top": top, "advance": advance}


def _seed_glyphs(library, glyph_runs, font_class=5, *, initialize=True):
    if initialize:
        library.preview_glyphs_init()
    runs = tuple(glyph_runs)
    if not runs:
        return
    seeded = set()
    for text, size in runs:
        for character in text:
            key = (ord(character), int(size))
            if key in seeded:
                continue
            if key[0] == 0x20:
                n_metrics = _stock_codepoint(
                    None, ord("n"), key[1], font_class)
                if n_metrics is None:
                    raise RuntimeError("Stock font returned no advance for a space")
                status = library.preview_glyphs_insert(
                    key[0], key[1], 0, 0, 0, 0, n_metrics[1]["advance"] // 2, None)
                if status:
                    raise RuntimeError("Stock glyph cache is full at U+0020")
                seeded.add(key)
                continue
            mask, metrics = _stock_codepoint(
                None, key[0], key[1], font_class)
            raw = mask.tobytes()
            buffer = ctypes.create_string_buffer(raw)
            status = library.preview_glyphs_insert(
                key[0], key[1], mask.width, mask.height,
                metrics["left"], metrics["top"], metrics["advance"],
                ctypes.cast(buffer, ctypes.c_void_p))
            if status:
                raise RuntimeError(f"Stock glyph cache is full at U+{key[0]:04X}")
            seeded.add(key)


def _prepared_stock_artwork(library, blob, paint_set=0, resource_id=0):
    """Stock GVFF bytes through the camera's own artwork preparation.

    ``preview_vector_prepare`` (preview_shim.c) runs the same C the camera's
    ``Focal_Artwork`` installs: a request's paint set wins, otherwise the
    artwork's stock place supplies the template's three colors. Python only
    rasterizes the prepared bytes; artwork the preparation refuses is drawn
    as authored.
    """
    from tools import gvff
    vector = gvff.GVFF.parse(blob)
    # copy_artwork's extent: header, paints, and each path's record, padded
    # segments and coordinates. It drops the dash tail.
    length = 56 + len(vector.paints) * 36
    for path in vector.paths:
        length += 52 + (len(path.segments) & ~3) + 4 + len(path.coordinate_data)
    source = ctypes.create_string_buffer(blob, len(blob))
    scratch = ctypes.create_string_buffer(len(blob))
    prepared = ctypes.c_void_p()
    if (library.preview_vector_prepare(resource_id, paint_set, source, scratch, len(scratch),
                                      ctypes.byref(prepared)) or not prepared.value):
        if paint_set:
            raise RuntimeError(f"Preview has no registered colors for paint set {paint_set}")
        return blob
    return ctypes.string_at(prepared, length)


@lru_cache(maxsize=1)
def _stock_menu_mask():
    from tools.focalized_ui.host_recipes import artwork_library

    library = ctypes.CDLL(str(HostBuilder(ROOT).build_library(artwork_library(ROOT))))
    mask = library.x70_vectors_prepare_mask
    mask.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint,
                     ctypes.POINTER(ctypes.c_void_p)]
    mask.restype = ctypes.c_int
    return mask


def _seed_vectors(library, vector_runs, *, initialize=True, mod_vectors=None, artwork_elf=None,
                  mask_vectors=()):
    if initialize:
        library.preview_vectors_init()
    runs = tuple((int(run[0]), int(run[1]), int(run[2]) if len(run) > 2 else 0)
                 for run in vector_runs)
    if not runs:
        return
    by_id = None
    for name in ("preview_shadow_source", "preview_shadow_padding",
                 "preview_outline_source", "preview_outline_width"):
        getattr(library, name).argtypes = [ctypes.c_uint]
        getattr(library, name).restype = ctypes.c_uint
    library.preview_shadow_radius.argtypes = [ctypes.c_uint]
    library.preview_shadow_radius.restype = ctypes.c_float
    firmware = catalog = None
    mod_vectors = mod_vectors or {}
    for resource_id, height, paint_set in runs:
        if not 0 < height <= 510:
            raise ValueError(f"Invalid vector height {height}")
        source = int(library.preview_shadow_source(resource_id))
        pad = int(library.preview_shadow_padding(resource_id))
        source_height = height - 2 * pad
        source_id = source or resource_id
        outline = int(library.preview_outline_width(source_id))
        outline_source = int(library.preview_outline_source(source_id))
        source_id = outline_source or source_id
        if source_height <= 0:
            raise ValueError(f"Invalid padded silhouette height {height}")
        cache_path = None
        if source_id in mod_vectors:
            from tools import gvff
            from tools.focalized_ui import mod_artwork
            if artwork_elf is None:
                raise ValueError("Mod artwork requires a linked build's ELF (--artwork-elf)")
            vector = mod_artwork.vector(artwork_elf, mod_vectors[source_id])
            # Monochrome black ink is a stock palette key: the camera's C
            # preparation translates it. Colored artwork keeps its paints.
            if all(paint.kind == 0x1b00 and paint.parameters[:3] == (0.0, 0.0, 0.0)
                   for paint in vector.paints):
                authored = vector.serialize()
                prepared = _prepared_stock_artwork(library, authored, paint_set, source_id)
                if prepared is not authored:
                    vector = gvff.GVFF.parse(prepared)
                else:
                    # A mod's own id has no stock place, so nothing translated
                    # the palette key: draw menu ink white and let the layer's
                    # tint supply the final color.
                    for paint in vector.paints:
                        paint.words[2:5] = [0x3f800000] * 3
            width, vector_height = vector.size
            image = gvff.render(vector, size=(round(width * source_height / vector_height), source_height))
        elif source_id >> 24 == 0xfe:
            from tools.focalized_ui import icons

            # Hash the atlas inputs without reparsing paths on a warm preview.
            digest = hashlib.sha256(str(library._name).encode())
            for path in (Path(icons.__file__), *icons.svg_paths(), *icons.preview_svg_paths()):
                digest.update(path.name.encode())
                digest.update(path.read_bytes())
            digest.update(struct.pack("<III", resource_id, height, paint_set))
            cache_path = BUILD_DIR / "vector-cache" / f"{digest.hexdigest()}.bin"
            try:
                raw = cache_path.read_bytes()
                width, saved_height = struct.unpack_from("<II", raw)
                if 0 < width <= 510 and saved_height == height and len(raw) == 8 + width * height * 4:
                    pixels = ctypes.create_string_buffer(raw[8:])
                    if library.preview_vectors_insert(resource_id, height, 0, width,
                                                      ctypes.cast(pixels, ctypes.c_void_p)):
                        raise RuntimeError(f"Vector page is full at {resource_id:#x}, height {height}")
                    continue
            except (OSError, struct.error):
                pass
            if by_id is None:
                by_id = {0xfe000000 | icon.icon_id: icon for icon in icons.compile_preview_icons()}
            icon = by_id.get(source_id)
            if icon is None:
                raise ValueError(f"Unknown owned icon {source_id:#x}")
            if outline:
                from dataclasses import replace
                icon = replace(icon, paths=tuple(replace(path,
                    stroke_width=path.stroke_width + 2 * outline, paint_modes=path.paint_modes | 1)
                    for path in icon.paths))
            image = icons.render_icon(icon, source_height)
        else:
            from tools import fdl, gvff
            if firmware is None:
                firmware = fdl.stock_firmware()
                catalog = gvff.catalog(firmware)
            entry = catalog.get(source_id)
            if entry is None or entry.kind not in (1, 2):
                raise ValueError(f"Unknown GVFF resource {source_id:#x}")
            width = (entry.width * source_height + entry.height // 2) // entry.height
            if not 0 < width <= 510:
                raise ValueError(f"Invalid raster width {width} for GVFF {source_id:#x}")
            resource = entry.read(firmware)
            if source_id in mask_vectors:
                copy = ctypes.create_string_buffer(len(resource))
                prepared = ctypes.c_void_p()
                if _stock_menu_mask()(resource, copy, len(resource), ctypes.byref(prepared)):
                    raise ValueError(f"GVFF resource {source_id:#x} has no stock menu palette")
                resource = copy.raw
            else:
                resource = _prepared_stock_artwork(library, resource, paint_set, source_id)
            image = gvff.render(gvff.GVFF.parse(resource), size=(width, source_height))
        if source:
            from PIL import Image, ImageFilter

            alpha = Image.new("L", (image.width + 2 * pad, height))
            alpha.paste(image.getchannel("A"), (pad, pad))
            alpha = alpha.filter(ImageFilter.GaussianBlur(float(library.preview_shadow_radius(resource_id))))
            image = Image.new("RGBA", alpha.size, (255, 255, 255, 0))
            image.putalpha(alpha)
        raw = image.tobytes()
        if cache_path is not None:
            cache_path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=cache_path.parent, delete=False) as stream:
                temporary = Path(stream.name)
                stream.write(struct.pack("<II", image.width, image.height) + raw)
            os.replace(temporary, cache_path)
        pixels = ctypes.create_string_buffer(raw)
        if library.preview_vectors_insert(resource_id, height, paint_set, image.width,
                                          ctypes.cast(pixels, ctypes.c_void_p)):
            raise RuntimeError(f"Vector page is full at {resource_id:#x}, height {height}")


def _prepare_layout(library, width, height, glyph_runs=(), vector_runs=(), stock_font_class=5,
                    mod_vectors=None, artwork_elf=None, mask_vectors=()):
    """Seed requested assets and repeat layout until no new assets appear."""
    glyph_runs = tuple(glyph_runs)
    vector_runs = tuple((int(run[0]), int(run[1]), int(run[2]) if len(run) > 2 else 0)
                        for run in vector_runs)
    _seed_glyphs(library, glyph_runs, stock_font_class)
    _seed_vectors(library, vector_runs, mod_vectors=mod_vectors, artwork_elf=artwork_elf,
                  mask_vectors=mask_vectors)
    for _ in range(32):
        status = library.preview_layout(width, height)
        if status:
            raise RuntimeError(f"Preview layout failed: {status}")
        glyphs = {(library.preview_glyph_request_code(i), library.preview_glyph_request_size(i))
                  for i in range(library.preview_glyph_request_count())}
        vectors = {(library.preview_vector_request_id(i), library.preview_vector_request_size(i),
                    library.preview_vector_request_paint_set(i))
                   for i in range(library.preview_vector_request_count())}
        wanted_glyphs = {(code, size) for code, size in glyphs if not library.preview_has_glyph(code, size)}
        wanted_vectors = {(resource_id, size, paint_set) for resource_id, size, paint_set in vectors
                          if not library.preview_has_vector(resource_id, size, paint_set)}
        if not wanted_glyphs and not wanted_vectors:
            return
        _seed_glyphs(library, [(chr(code), size) for code, size in sorted(wanted_glyphs)],
                     stock_font_class, initialize=False)
        _seed_vectors(library, sorted(wanted_vectors), initialize=False,
                      mod_vectors=mod_vectors, artwork_elf=artwork_elf, mask_vectors=mask_vectors)
    raise RuntimeError("Preview layout did not settle after seeding assets")


def render(sources, function, width=720, height=480, glyph_runs=(), vector_runs=(), *,
           stock_font_class=5, mod_vectors=None, artwork_elf=None):
    return render_compiled(_compile(sources, function), width, height,
                           glyph_runs, vector_runs, stock_font_class=stock_font_class,
                           mod_vectors=mod_vectors, artwork_elf=artwork_elf)


def render_compiled(library, width=720, height=480, glyph_runs=(), vector_runs=(), *,
                    stock_font_class=5, mod_vectors=None, artwork_elf=None):
    """Render the compiled library whose component state the caller configured."""
    from PIL import Image

    _prepare_layout(library, width, height, glyph_runs, vector_runs, stock_font_class,
                    mod_vectors=mod_vectors, artwork_elf=artwork_elf)
    return Image.frombytes("RGBA", (width, height), _render_pixels(library, width, height).raw)


def _render_pixels(library, width, height, *, scale=1):
    pixels = ctypes.create_string_buffer(width * height * 4)
    status = library.preview_rasterize(pixels, width, height)
    if status:
        raise RuntimeError(f"Preview rasterization failed: {status}")
    if scale == 1:
        return pixels
    scaled = ctypes.create_string_buffer(width * height * scale ** 2 * 4)
    library.preview_scale_rgba(pixels, scaled, width, height, scale)
    return scaled


def _write_png(path, pixels, width, height):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data)))

    rows = []
    for y in range(height):
        row = pixels[y * width * 4:(y + 1) * width * 4]
        rows.append(b"\0" + row)
    content = (b"\x89PNG\r\n\x1a\n" +
               chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)) +
               chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
    path.write_bytes(content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", help="C file, - for stdin, or literal C source")
    parser.add_argument("--function", help="root component function")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--target", choices=("png", "web"), default="png",
                        help="render a PNG or build an interactive browser page")
    parser.add_argument("--xpp-glyphs", type=Path, metavar="FILE",
                        help="use a local stock XPP glyph fixture for a browser preview")
    parser.add_argument("--glyph-fallback", action="store_true",
                        help="allow browser font fallback alongside captured XPP glyphs")
    parser.add_argument("--title", default="FocalUI",
                        help="browser page title")
    parser.add_argument("--width", type=int, default=720)
    parser.add_argument("--height", type=int, default=480)
    parser.add_argument("--output-size", type=int, nargs=2, metavar=("WIDTH", "HEIGHT"),
                        help="raster size of a browser preview with a scaled layout")
    parser.add_argument("--scale", type=int, default=2)
    parser.add_argument("--timings", action="store_true", help="print the process timing breakdown")
    parser.add_argument("--vector", action="append", nargs=2, default=[], metavar=("ID", "HEIGHT"))
    parser.add_argument("--mask-vector", action="append", type=lambda value: int(value, 0),
                        default=[], metavar="ID", help="use the stock menu ink palette for this vector")
    parser.add_argument("--include", action="append", type=Path, default=[], metavar="DIR",
                        help="another include directory for the component")
    args = parser.parse_args()
    if args.timings:
        global _TIMELINE
        process = _process_info(os.getpid())
        parent = _process_info(os.getppid())
        _TIMELINE = {"last": _IMPORTS_END_NS, "phases": []}
        if process is not None and process[0] <= _ENTRY_NS:
            if parent is not None and parent[1] == "mise" and parent[0] <= process[0]:
                _TIMELINE["phases"].append(("mise startup", process[0] - parent[0]))
            _TIMELINE["phases"].append(("interpreter startup", _ENTRY_NS - process[0]))
        _TIMELINE["phases"].append(("imports and module setup", _IMPORTS_END_NS - _ENTRY_NS))
        _mark_timing("arguments")
        atexit.unregister(_close_stock_rasterizer)
        atexit.register(_report_timings)
        atexit.register(_close_stock_rasterizer)
    if min(args.width, args.height) <= 0:
        parser.error("width and height must be positive")
    output_size = tuple(args.output_size) if args.output_size is not None else None
    if output_size is not None and (args.target != "web" or min(output_size) <= 0):
        parser.error("--output-size requires positive dimensions and --target web")
    if args.glyph_fallback and (args.target != "web" or args.xpp_glyphs is None):
        parser.error("--glyph-fallback requires --target web and --xpp-glyphs")
    if args.target == "web":
        if args.scale != 2:
            parser.error("--scale applies to PNG output only")
        if args.vector or args.mask_vector:
            parser.error("--vector and --mask-vector apply to PNG output only")
        if args.out is not None and args.out.suffix != ".html":
            parser.error("web output --out must end in .html")
    elif args.scale <= 0:
        parser.error("scale must be positive")
    try:
        path = Path(args.source)
        is_file = args.source != "-" and path.is_file()
    except OSError:
        is_file = False
    source = path.read_text(encoding="utf-8") if is_file else (
        sys.stdin.read() if args.source == "-" else args.source)
    if not args.function:
        # Match definitions, not prototypes. Ignore comments and literals to avoid
        # mistaking examples in comments for component declarations.
        code = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                      lambda m: " " * len(m.group()), source, flags=re.S)
        names = re.findall(r'\bvoid\s+([A-Za-z_]\w*)\s*\(\s*const\s+void\s*\*\s*(?:[A-Za-z_]\w*)?\s*\)\s*\{', code)
        if len(names) != 1:
            parser.error("expected one component definition; use --function NAME (found: " +
                         (", ".join(names) or "none") + ")")
        args.function = names[0]
    if not re.fullmatch(r'[A-Za-z_]\w*', args.function):
        parser.error("--function must be a C identifier")
    options = [args.function, args.width, args.height, args.vector, args.mask_vector, args.target]
    if output_size is not None:
        options.append(output_size)
    if args.target == "png":
        options.append(args.scale)
    elif args.xpp_glyphs is not None:
        if not args.xpp_glyphs.is_file():
            parser.error(f"XPP glyph fixture does not exist: {args.xpp_glyphs}")
        options.append(hashlib.sha256(args.xpp_glyphs.read_bytes()).hexdigest())
        if args.glyph_fallback:
            options.append("glyph-fallback")
    digest = hashlib.sha256(json.dumps([source, options], ensure_ascii=False).encode()).hexdigest()
    output = args.out.resolve() if args.out is not None else (
        ROOT / "out/focal-preview" / f"{digest}.png" if args.target == "png" else
        ROOT / "out/focal-preview" / f"{digest}.html")
    if not is_file:
        path = BUILD_DIR / "sources" / f"{hashlib.sha256(source.encode()).hexdigest()}.c"
        _write_generated(path, '#line 1 "<source>"\n' + source)
    _mark_timing("source preparation")
    started = time.perf_counter()
    if args.target == "web":
        from tools.focalized_ui.web_target import build as build_web

        result = build_web(path, output, title=args.title, width=args.width,
                           height=args.height, output_size=output_size, function=args.function,
                           include_dirs=tuple(args.include), xpp_glyphs=args.xpp_glyphs,
                           glyph_fallback=args.glyph_fallback)
        _mark_timing("web build")
        print("\n".join(str(asset) for asset in result.assets))
        if args.timings:
            print(f"web build: {(time.perf_counter() - started) * 1000:.1f} ms")
        return
    library, component = _compile_snippet(path, args.function, source, args.include)
    compiled = time.perf_counter()
    _prepare_layout(library, args.width, args.height,
                    vector_runs=[(int(resource_id, 0), int(height))
                                 for resource_id, height in args.vector],
                    mask_vectors=frozenset(args.mask_vector))
    pixels = _render_pixels(library, args.width, args.height, scale=args.scale)
    _mark_timing("render")
    output.parent.mkdir(parents=True, exist_ok=True)
    _write_png(output, pixels.raw, args.width * args.scale, args.height * args.scale)
    _mark_timing("PNG write")
    finished = time.perf_counter()
    print(f"{output}\ncompile: {(compiled - started) * 1000:.1f} ms; render: {(finished - compiled) * 1000:.1f} ms")


_IMPORTS_END_NS = time.perf_counter_ns()
if __name__ == "__main__":
    main()
