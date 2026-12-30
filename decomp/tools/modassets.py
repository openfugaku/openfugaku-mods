#!/usr/bin/env python3
"""Turn a mod's input assets into generated C (decomp/mods/README.md "Assets").

A mod directory may hold assets.json:

    {
      "prefix": "snap",                       symbols snap_assets, SNAP_*, snap_glyphs
      "images": [
        {"name": "row_cyan", "solid": "#70c4f5", "width": 160},
        {"name": "row_dark", "solid": "#0a1016", "alpha": 175, "width": 160},
        {"name": "icon_cyan", "file": "assets/icon.png", "tint": "#70c4f5"},
        {"name": "tri_hollow", "file": "assets/tri_hollow.png"},
        {"name": "font_cyan", "file": "assets/glyphs.png", "tint": "#70c4f5",
         "glyphs": "assets/glyphs.json"}
      ],
      "glyph_table": {"from": "font_cyan", "capacity": 16},
      "blobs": [{"name": "template", "file": "data/template.txt"}],
      "generate": [{"script": "gen_distance_table.py"}]
    }

Kinds of image:
  file    a PNG, converted to the stock OSD pixel format (bytes A,B,G,R,
          straight alpha, 16-byte aligned); "tint" replaces the color with
          one of your own and keeps the PNG's alpha as coverage, so one white
          shape yields every color variant.
  solid   one row of `width` pixels of one color (and "alpha", default 255)
          with stride 0: a rectangle of any height drawn from one row.
  coverage (optional, with "tint") stores only the PNG's alpha, one byte per
            pixel, lz4 HC, once for every image of that file:
            <prefix>_cov_<name of the first such image>_lz4. The asset's pixels
            are null; the mod unpacks and tints the coverage into its own
            storage (x70_osd_tint) while it draws.
  external (optional) emits a global pixel array instead of a file-local array,
            so linked ELF audits can name the exact asset range.
  glyphs  a file image that is a glyph sheet; the JSON lists each glyph's
          column, width and advance:
          {"height": 15, "glyphs": [{"ch": "0", "x": 0, "width": 9, "advance": 11}, ...]}
  coverage (optional) emits a file image's alpha plane as a mask for runtime tinting.
  backends (optional) limits an image or mask's C output to the listed backends.

Kinds of blob: any file, emitted byte for byte as
`const unsigned char <prefix>_<name>[]` (16-byte aligned, .rodata) with
`<prefix>_<name>_size`; for templates, tables from other tools, raw data.

Output (written to OUT, normally the build's src/<mod>/gen/, and compiled
with the mod's sources):
  <prefix>_assets.h   enum {PREFIX_NAME, ..., PREFIX_ASSET_COUNT}, the
                      externs, PREFIX_GLYPH_COUNT
  <prefix>_assets.c   const struct x70mod_image <prefix>_assets[], the pixel
                      arrays, const struct x70mod_glyph <prefix>_glyphs[]
                      (glyph_table: the glyphs of that sheet, zero padded to
                      capacity, ch 0 = unused)
  anything a "generate" script writes: it runs as
  `python3 SCRIPT --out OUT` with the mod directory as cwd. A job with
  `"target": true` also receives `--target TARGET_JSON --inputs RECEIPT_JSON`.
  The receipt maps repository-relative input files to SHA-256 values; the
  generator verifies them and records the target JSON hash. Exit 78 with a
  final non-empty stderr line containing JSON {"kind":"target-input","message":...}
  reports missing target evidence separately from a generator crash;
  preceding stderr lines may contain generator diagnostics. The builder
  attributes that refusal to the component's dependent mods.

The C structs are in decomp/mods/include/x70mod_assets.h. Everything is
deterministic from the inputs; inputs and outputs are hashed into the
manifest. Pillow decodes the PNGs.

    decomp/tools/modassets.py MODDIR [--out DIR]     # generate, for inspection
"""
import argparse
import hashlib
import json
from collections.abc import Mapping
import lz4.block
from pathlib import Path
import re
import subprocess
import sys

from decomp.tools import strict_json
from decomp.tools.ninja_graph import relocated_text


ROOT = Path(__file__).resolve().parents[2]


class AssetError(Exception):
    pass


class TargetAssetError(AssetError):
    """The selected target lacks a generator's checked input contract."""


def read_spec(path):
    try:
        result = strict_json.load(path)
    except strict_json.DuplicateKeyError as error:
        raise AssetError('duplicate assets.json key: '+error.key) from error
    if not isinstance(result, dict): raise AssetError('assets.json must contain an object')
    return result


def for_target(spec, target, path):
    """Whether an asset manifest applies to the selected build backend."""
    backend = (target or {}).get("backend") or (target or {}).get("arch") or "arm32"
    backends = spec.get("backends")
    if backends is None:
        return True
    if (not isinstance(backends, list)
            or any(not isinstance(value, str) or not value.strip() for value in backends)
            or len(backends) != len(set(backends))):
        raise AssetError(f"{path}: backends must be a unique list of nonempty names")
    return backend in backends


def generated_input_declarations(entries, *, backend=None):
    """Return declared generated asset dependencies as (owner, file, flag).

    A generator can name an output of another selected asset producer. The
    Ninja graph resolves that owner/output pair to a path before generation;
    the script only receives the declared flag and path.
    """
    declarations = []
    seen_flags = set()
    for entry in entries:
        if not isinstance(entry, dict):
            raise AssetError("generate must list script objects")
        generated = entry.get("generated_inputs", {})
        if not isinstance(generated, dict):
            raise AssetError("generate.generated_inputs must be an object")
        for flag, descriptor in generated.items():
            if not isinstance(flag, str) or not re.fullmatch(r"--[A-Za-z][A-Za-z0-9-]*", flag):
                raise AssetError(f"invalid generated input flag: {flag!r}")
            if flag in seen_flags:
                raise AssetError(f"duplicate generated input flag: {flag}")
            seen_flags.add(flag)
            if (not isinstance(descriptor, dict)
                    or set(descriptor) - {"owner", "file", "backends"}
                    or not {"owner", "file"}.issubset(descriptor)):
                raise AssetError(f"{flag}: generated input must name an owner, file, and optional backend list")
            owner, filename = descriptor["owner"], descriptor["file"]
            if not isinstance(owner, str) or not owner.strip():
                raise AssetError(f"{flag}: generated input owner must be nonempty")
            if (not isinstance(filename, str) or not filename or filename in (".", "..")
                    or Path(filename).name != filename or "/" in filename or "\\" in filename
                    or any(character in filename for character in "\0\r\n|\t")):
                raise AssetError(f"{flag}: generated input file must be a basename")
            backends = descriptor.get("backends")
            if backends is not None and (
                    not isinstance(backends, list)
                    or not backends
                    or any(not isinstance(value, str) or not value.strip() for value in backends)
                    or len(backends) != len(set(backends))):
                raise AssetError(f"{flag}: generated input backends must be a unique list of nonempty names")
            if backends is not None and backend is not None and backend not in backends:
                continue
            declarations.append((owner, filename, flag))
    return tuple(declarations)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def color(text):
    """'#rrggbb' or '#rrggbbaa' -> (r, g, b, a or None)."""
    m = re.fullmatch(r"#([0-9a-fA-F]{6})([0-9a-fA-F]{2})?", text or "")
    if not m:
        raise AssetError(f"color {text!r} is not #rrggbb or #rrggbbaa")
    rgb = int(m.group(1), 16)
    return (rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF, int(m.group(2), 16) if m.group(2) else None)


def pack_rgba(raw):
    """RGBA bytes -> stock order A,B,G,R."""
    out = bytearray(len(raw))
    out[0::4], out[1::4], out[2::4], out[3::4] = raw[3::4], raw[2::4], raw[1::4], raw[0::4]
    return bytes(out)


def load_png(path, tint=None):
    """(width, height, A,B,G,R bytes) of a PNG; tint: (r, g, b, _) replaces
    the color and keeps the alpha as coverage."""
    from PIL import Image
    with Image.open(path) as image:
        rgba = bytearray(image.convert("RGBA").tobytes())
        width, height = image.size
    if tint is not None:
        r, g, b, _ = tint
        rgba[0::4] = bytes([r]) * (len(rgba) // 4)
        rgba[1::4] = bytes([g]) * (len(rgba) // 4)
        rgba[2::4] = bytes([b]) * (len(rgba) // 4)
    return width, height, pack_rgba(bytes(rgba))


def solid_row(spec):
    r, g, b, a = color(spec["solid"])
    alpha = spec.get("alpha", a if a is not None else 255)
    width = int(spec["width"])
    if not 0 <= alpha <= 255 or width <= 0:
        raise AssetError(f"solid {spec.get('name')}: alpha 0..255 and width > 0 required")
    return width, 1, 0, bytes((alpha, b, g, r)) * width


def load_glyphs(path):
    meta = json.loads(Path(path).read_text())
    glyphs = []
    for g in meta["glyphs"]:
        ch = g["ch"]
        if len(ch) != 1 or not 0 < ord(ch) < 256:
            raise AssetError(f"glyph {ch!r}: one byte character required")
        glyphs.append((ord(ch), int(g["width"]), int(g["advance"]), int(g["x"])))
    return int(meta["height"]), glyphs


def build(mod_dir, *, bitmaps_only=False, backend="arm32"):
    """Read assets.json; return dict(prefix, images=[{name, width, height,
    stride, pixels, glyphs}], glyph_table=(name, capacity, glyphs), inputs={path: sha})."""
    if type(bitmaps_only) is not bool:
        raise AssetError('bitmaps_only must be boolean')
    mod_dir = Path(mod_dir)
    spec = read_spec(mod_dir / "assets.json")
    prefix = spec.get("prefix") or mod_dir.name.replace("-", "_")
    if not re.fullmatch(r"[A-Za-z_]\w*", prefix):
        raise AssetError(f"prefix {prefix!r} is not a C identifier")
    inputs = {"assets.json": sha256((mod_dir / "assets.json").read_bytes())}
    images, names = [], set()
    for entry in spec.get("images", []):
        name = entry.get("name")
        if not name or not re.fullmatch(r"[a-z_][a-z0-9_]*", name) or name in names:
            raise AssetError(f"image name {name!r}: unique lower-case identifier required")
        external = entry.get("external", False)
        if type(external) is not bool:
            raise AssetError(f"image {name}: external must be boolean")
        coverage = entry.get("coverage", False)
        if type(coverage) is not bool:
            raise AssetError(f"image {name}: coverage must be boolean")
        if coverage and ("file" not in entry or "solid" in entry):
            raise AssetError(f"image {name}: coverage needs a file")
        backends = entry.get("backends")
        if backends is not None and (not isinstance(backends, list) or not backends
                                     or any(not isinstance(value, str) or not value.strip() for value in backends)
                                     or len(set(backends)) != len(backends)):
            raise AssetError(f"image {name}: backends must be a list of unique backend names")
        names.add(name)
        glyphs = None
        if "solid" in entry:
            width, height, stride, pixels = solid_row(entry)
        elif "file" in entry:
            path = mod_dir / entry["file"]
            if not path.is_file():
                raise AssetError(f"image {name}: {entry['file']} is missing")
            inputs[entry["file"]] = sha256(path.read_bytes())
            width, height, pixels = load_png(path, color(entry["tint"]) if entry.get("tint") else None)
            stride = width
            if "glyphs" in entry:
                gpath = mod_dir / entry["glyphs"]
                inputs[entry["glyphs"]] = sha256(gpath.read_bytes())
                gheight, glyphs = load_glyphs(gpath)
                if gheight != height:
                    raise AssetError(f"image {name}: glyph sheet height {height} differs from {gheight} in {entry['glyphs']}")
                for ch, gwidth, _, x in glyphs:
                    if x + gwidth > width:
                        raise AssetError(f"image {name}: glyph {chr(ch)!r} at {x}+{gwidth} exceeds the sheet width {width}")
        else:
            raise AssetError(f"image {name}: needs \"file\" or \"solid\"")
        if width > 0xFFFF or height > 0xFFFF:
            raise AssetError(f"image {name}: too large")
        cover = None
        mask = coverage and "tint" not in entry
        enabled = backends is None or backend in backends
        if coverage and not mask:
            first = next((i for i in images if i["enabled"] and i["coverage"] and i["file"] == entry["file"]), None)
            cover = dict(name=first["coverage"]["name"] if first else name, alpha=pixels[0::4],
                         rgb=int(entry["tint"][1:7], 16))
        images.append(dict(name=name, width=width, height=height, stride=stride, pixels=pixels[::4] if mask else pixels,
                           glyphs=glyphs, external=external, coverage=cover, mask=mask,
                           file=entry.get("file"), enabled=enabled))
    blobs = []
    for entry in (() if bitmaps_only else spec.get("blobs", [])):
        name = entry.get("name")
        if not name or not re.fullmatch(r"[a-z_][a-z0-9_]*", name) or name in names:
            raise AssetError(f"blob name {name!r}: unique lower-case identifier required (shared with images)")
        names.add(name)
        if "file" not in entry:
            raise AssetError(f"blob {name}: needs \"file\"")
        path = mod_dir / entry["file"]
        if not path.is_file():
            raise AssetError(f"blob {name}: {entry['file']} is missing")
        data = path.read_bytes()
        if not data:
            raise AssetError(f"blob {name}: {entry['file']} is empty")
        inputs[entry["file"]] = sha256(data)
        blobs.append(dict(name=name, data=data, file=entry["file"]))
    glyph_table = None
    if spec.get("glyph_table"):
        source = spec["glyph_table"]["from"]
        image = next((i for i in images if i["name"] == source), None)
        if image is None or image["glyphs"] is None:
            raise AssetError(f"glyph_table: {source!r} is not a glyph sheet image")
        capacity = int(spec["glyph_table"].get("capacity", len(image["glyphs"])))
        if len(image["glyphs"]) > capacity:
            raise AssetError(f"glyph_table: {len(image['glyphs'])} glyphs exceed the capacity {capacity}")
        glyph_table = (spec["glyph_table"].get("name", "glyphs"), capacity, image["glyphs"])
    generated = [] if bitmaps_only else spec.get("generate", [])
    if not isinstance(generated, list):
        raise AssetError('assets.json "generate" must be a list')
    for index, entry in enumerate(generated):
        if not isinstance(entry, dict):
            raise AssetError(f"generate[{index}] must be an object")
        if "cache" in entry:
            raise AssetError(f"generate[{index}] must declare build inputs instead of cache policy")
    return dict(prefix=prefix, has_images=bool(images), images=[image for image in images if image["enabled"]],
                blobs=blobs, glyph_table=glyph_table, inputs=inputs,
                generate=[dict(g) for g in generated])


def byte_lines(data, per_line=16):
    return ["    " + " ".join(f"0x{b:02x}," for b in data[i:i + per_line]) for i in range(0, len(data), per_line)]


def c_sources(built):
    """{filename: text} of the generated header and C file."""
    prefix, up = built["prefix"], built["prefix"].upper()
    masks = [image for image in built["images"] if image["mask"]]
    images = [image for image in built["images"] if not image["mask"]]
    header = [f"/* Generated by decomp/tools/modassets.py from assets.json; do not edit. */",
              f"#ifndef {up}_ASSETS_H", f"#define {up}_ASSETS_H", '#include "x70mod_assets.h"', "",
              "enum {"] + [f"    {up}_{i['name'].upper()}," for i in images] + \
             [f"    {up}_ASSET_COUNT", "};",
              f"extern const struct x70mod_image {prefix}_assets[{up}_ASSET_COUNT];"]
    body = ['/* Generated by decomp/tools/modassets.py from assets.json; do not edit. Pixels',
            ' * are bytes A,B,G,R (straight alpha), 16-byte aligned (x70mod_assets.h). */',
            f'#include "{prefix}_assets.h"', ""]
    for image in images:
        pixels = image["pixels"]
        if image["coverage"]:
            cover, constant = image["coverage"], f"{up}_{image['name'].upper()}"
            header.append(f"#define {constant}_RGB 0x{cover['rgb']:06x}u")
            if cover["name"] == image["name"]:
                alpha = cover["alpha"]
                packed = lz4.block.compress(bytes(alpha), mode="high_compression", compression=12, store_size=False)
                header += [f"#define {up}_COV_{cover['name'].upper()}_SIZE {len(alpha)}",
                           f"#define {up}_COV_{cover['name'].upper()}_LZ4 {len(packed)}",
                           f"extern const unsigned char {prefix}_cov_{cover['name']}_lz4[{len(packed)}];"]
                body.append(f"/* coverage of {image['file']}: {image['width']}x{image['height']}, "
                            f"{len(alpha)} bytes, sha256 {sha256(alpha)[:16]}, lz4 HC */")
                body.append(f"const unsigned char {prefix}_cov_{cover['name']}_lz4[{len(packed)}] = {{")
                body += byte_lines(packed)
                body += ["};", ""]
            continue
        body.append(f"/* {image['name']}: {image['width']}x{image['height']}, stride {image['stride']}, "
                    f"{len(pixels)} bytes, sha256 {sha256(pixels)[:16]} */")
        storage = "" if image["external"] else "static "
        if image["external"]:
            header.append(f"extern const unsigned char {prefix}_px_{image['name']}[{len(pixels)}];")
        body.append(f"{storage}const unsigned char {prefix}_px_{image['name']}[{len(pixels)}] "
                    f"__attribute__((aligned(16))) = {{")
        body += byte_lines(pixels)
        body += ["};", ""]
    body.append(f"const struct x70mod_image {prefix}_assets[{up}_ASSET_COUNT] = {{")
    for image in images:
        pixels = "0" if image["coverage"] else f"{prefix}_px_{image['name']}"
        body.append(f"    [{up}_{image['name'].upper()}] = {{{pixels}, "
                    f"{image['width']}, {image['height']}, {image['stride']}, 0}},")
    body += ["};", ""]
    for image in masks:
        name, pixels = image["name"], image["pixels"]
        symbol = f"{prefix}_{name}"
        header += [f"#define {up}_{name.upper()}_WIDTH {image['width']}",
                   f"#define {up}_{name.upper()}_HEIGHT {image['height']}",
                   f"extern const unsigned char {symbol}[{len(pixels)}];"]
        body += [f"const unsigned char {symbol}[{len(pixels)}] __attribute__((aligned(16))) = {{",
                 *byte_lines(pixels), "};", ""]
    for blob in built["blobs"]:
        data = blob["data"]
        header += [f"extern const unsigned char {prefix}_{blob['name']}[{len(data)}];",
                   f"#define {up}_{blob['name'].upper()}_SIZE {len(data)}"]
        body.append(f"/* {blob['name']}: {blob['file']}, {len(data)} bytes, sha256 {sha256(data)[:16]} */")
        body.append(f"const unsigned char {prefix}_{blob['name']}[{len(data)}] __attribute__((aligned(16))) = {{")
        body += byte_lines(data)
        body += ["};", f"const unsigned int {prefix}_{blob['name']}_size = {len(data)};", ""]
        header.append(f"extern const unsigned int {prefix}_{blob['name']}_size;")
    if built["glyph_table"]:
        name, capacity, glyphs = built["glyph_table"]
        header += [f"#define {up}_GLYPH_COUNT {capacity}",
                   f"extern const struct x70mod_glyph {prefix}_{name}[{up}_GLYPH_COUNT];"]
        body.append(f"/* glyph table: {len(glyphs)} glyphs, ch 0 = unused */")
        body.append(f"const struct x70mod_glyph {prefix}_{name}[{up}_GLYPH_COUNT] = {{")
        for ch, width, advance, x in glyphs:
            body.append(f"    {{{ch}, {width}, {advance}, 0, {x}, 0}},")
        body += ["};", ""]
    header += ["", "#endif", ""]
    return {f"{prefix}_assets.h": "\n".join(header), f"{prefix}_assets.c": "\n".join(body)}


def bundle_bitmap_sources(out_dir):
    """Compile generated bitmap declarations together, retaining separate assets.

    Only the generator's complete data-only bitmap grammar is accepted. Other
    generated C stays in its own translation unit, including functions and
    declarations with unrelated macros or file-local state.
    """
    bitmap = re.compile(
        r'\A#include "x70_bitmaps.h"\s+'
        r'static const unsigned char ([A-Za-z_]\w*)_gvff\[\] '
        r'__attribute__\(\(aligned\(4\)\)\) = \{[0-9,\s]+\};\s+'
        r'X70_BITMAP_RESOURCE\(\1\) = \{ X70_BITMAP_RESOURCE_MAGIC, '
        r'[0-9]+,[0-9]+,\1_gvff,sizeof \1_gvff \};\s*\Z')
    sources = [path for path in sorted(out_dir.iterdir()) if path.suffix in ('.c', '.S')]
    selected = [path for path in sources if path.suffix == '.c' and bitmap.fullmatch(path.read_text())]
    if len(selected) < 2:
        return sources
    bundle = out_dir / 'bitmap_resources.generated.c'
    if bundle.exists():
        raise AssetError('Generated bitmap bundle name is already in use')
    bundle.write_text(''.join('#include ' + json.dumps(path.name) + '\n' for path in selected))
    result = []
    for source in sources:
        if source == selected[0]:
            result.append(bundle)
        if source not in selected:
            result.append(source)
    return result


SELECTION_MODES = ('mods', 'declarations')


def selection_mode_of(entry):
    """What a generator reads of the build's selection: False (nothing), True
    (every component name), "mods" (the requested mods and their availability),
    "declarations" (the directories of the components that declare actions,
    menus or artwork), or a tuple of the names it looks for. The recipe holds only that part, so two
    selections that differ elsewhere share one generation."""
    mode = entry.get('selection', False)
    if isinstance(mode, bool) or (isinstance(mode, str) and mode in SELECTION_MODES):
        return mode
    if (isinstance(mode, list) and mode and len(set(mode)) == len(mode)
            and all(isinstance(name, str) and name for name in mode)):
        return tuple(sorted(mode))
    raise AssetError('generate.selection must be false, true, "mods", "declarations" '
                     'or a list of component names')


def generate(mod_dir, out_dir, python=sys.executable, *, target=None, selection=(), mod_selection=(),
             run_script=None, bitmaps_only=False, compile_context=None, generated_inputs=None,
             backend=None):
    """Generate into out_dir; return dict(inputs={path: sha}, outputs={file: sha},
    sources=[generated .c paths]) or None when the mod has no assets.json.

    bitmaps_only selects images/glyphs from that same declaration, skipping
    blobs, generator scripts and semantic menu artwork."""
    mod_dir, out_dir = Path(mod_dir), Path(out_dir)
    if not (mod_dir / "assets.json").is_file():
        return None
    if type(bitmaps_only) is not bool:
        raise AssetError('bitmaps_only must be boolean')
    backend = backend or (target or {}).get("backend") or (target or {}).get("arch") or "arm32"
    built = build(mod_dir, bitmaps_only=bitmaps_only, backend=backend)
    declarations = generated_input_declarations(built["generate"], backend=backend)
    declared_flags = {flag for _, _, flag in declarations}
    if generated_inputs is None:
        generated_inputs = {}
    if not isinstance(generated_inputs, Mapping):
        raise AssetError("generated_inputs must map declared flags to paths")
    if any(not isinstance(flag, str) for flag in generated_inputs):
        raise AssetError("generated_inputs flags must be strings")
    supplied_flags = set(generated_inputs)
    if missing := declared_flags - supplied_flags:
        raise AssetError("Missing generated input paths: " + ", ".join(sorted(missing)))
    if extra := supplied_flags - declared_flags:
        raise AssetError("Undeclared generated input paths: " + ", ".join(sorted(extra)))
    generated_paths = {flag: Path(path) for flag, path in generated_inputs.items()}
    for flag, path in generated_paths.items():
        if not path.is_file():
            raise AssetError(f"{flag}: generated input is missing: {path}")
    out_dir.mkdir(parents=True, exist_ok=True)
    for stale in out_dir.glob("*"):
        if stale.is_file():
            stale.unlink()
    if built["has_images"] or built["blobs"] or built["glyph_table"]:
        for name, text in c_sources(built).items():
            (out_dir / name).write_text(text)
    for entry in built["generate"]:
        script = mod_dir / entry["script"]
        if not script.is_file():
            raise AssetError(f"generate: {entry['script']} is missing")
        built["inputs"][entry["script"]] = sha256(script.read_bytes())
        if type(entry.get('target',False))is not bool:raise AssetError('generate.target must be boolean')
        if entry.get('compile_context',False) not in (False,True,'declarations'):raise AssetError('generate.compile_context must be boolean or "declarations"')
        arguments=[python,str(script),'--out',str(out_dir),*entry.get('args',[])]
        arguments += [argument for _, _, flag in generated_input_declarations([entry], backend=backend)
                      for argument in (flag, str(generated_paths[flag]))]
        if entry.get('compile_context'):
            if not isinstance(compile_context,dict) or not isinstance(compile_context.get('sources'),dict):
                # A builder that gives none (the X-Processor Pro one) cannot
                # make this library for its target: the mods that need it
                # are left out there.
                raise TargetAssetError(f"generate {entry['script']} reads declarations and needs the build's compile context")
            context_file=out_dir.parent/(Path(entry['script']).stem+'-compile-context.json')
            context_file.write_text(json.dumps(compile_context,sort_keys=True)+'\n')
            # The context names the checkout's own sources and includes. Hash
            # the checkout-relative spelling, as a graph identity does, so two
            # checkouts record the same input hash.
            built['inputs']['@compile-context']=sha256(
                relocated_text(context_file.read_text(), root=ROOT).encode())
            arguments+=['--compile-context',str(context_file)]
        receipt=None
        selection_mode=selection_mode_of(entry)
        if selection_mode:
            context=out_dir/'asset-selection.json'
            payload=(sorted((dict(row) for row in mod_selection),key=lambda row:row['name'])
                     if selection_mode=='mods' else sorted(selection))
            context.write_text(json.dumps(payload)+'\n')
            built['inputs']['@selection']=sha256(context.read_bytes())
            arguments+=['--selection',str(context)]
        if entry.get('target'):
            if target is None:raise TargetAssetError('Target-aware asset generation requires an explicit target')
            context=out_dir/'asset-target.json'
            context.write_text(json.dumps(target,sort_keys=True,indent=2)+'\n')
            built['inputs']['@target']=sha256(context.read_bytes())
            receipt=out_dir/'target-inputs.json'
            receipt.unlink(missing_ok=True)
            arguments+=['--target',str(context),'--inputs',str(receipt)]
        done = (run_script or subprocess.run)(arguments,cwd=mod_dir,capture_output=True,text=True)
        if done.returncode==78 and entry.get('target'):
            try:
                lines=[line for line in done.stderr.splitlines() if line.strip()]
                if not lines:raise ValueError('Missing target asset error')
                response=lines[-1]
                error=json.loads(response)
                if (not isinstance(error,dict) or set(error)!= {'kind','message'} or
                        error['kind']!='target-input' or not isinstance(error['message'],str)):
                    raise ValueError('Invalid target asset error')
            except (ValueError,TypeError):
                raise AssetError(f"generate {entry['script']} returned a malformed target input error; raw stderr:\n{done.stderr}")
            raise TargetAssetError(error['message'])
        if done.returncode != 0:
            raise AssetError(f"generate {entry['script']} failed:\n{done.stdout}{done.stderr}")
        if receipt is not None:
            dependencies=json.loads(receipt.read_text())
            if not isinstance(dependencies,dict) or any(not isinstance(n,str) or not isinstance(h,str) or not re.fullmatch('[0-9a-f]{64}',h)
                    for n,h in dependencies.items()):raise AssetError('Invalid target asset input receipt')
            root=Path(__file__).resolve().parents[2]
            for name,expected in dependencies.items():
                relative=Path(name)
                if relative.is_absolute() or '..' in relative.parts or name.startswith('@'):
                    raise AssetError('Target asset receipt needs repository-relative file inputs')
                if sha256_file(root/relative)!=expected:
                    raise AssetError('Target asset input changed during generation: '+name)
            built['inputs'].update(dependencies)
    icons = []
    if not bitmaps_only:
        from decomp.tools import modicons
        try:
            icons = modicons.generate(read_spec(mod_dir / "assets.json"), mod_dir, out_dir, built["inputs"])
        except (modicons.IconError, ValueError, OSError) as error:
            raise AssetError(str(error)) from error
    sources = bundle_bitmap_sources(out_dir)
    outputs = {p.name: sha256(p.read_bytes()) for p in sorted(out_dir.iterdir()) if p.is_file()}
    return dict(inputs=built["inputs"], outputs=outputs, sources=sources,
                icons=icons,
                images=[dict(name=i["name"], width=i["width"], height=i["height"], stride=i["stride"],
                             bytes=len(i["pixels"])) for i in built["images"]],
                blobs=[dict(name=b["name"], file=b["file"], bytes=len(b["data"])) for b in built["blobs"]])


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("mod", type=Path, help="mod directory holding assets.json")
    parser.add_argument("--out", type=Path, help="output directory (default: <mod>/out/gen)")
    parser.add_argument('--target',type=Path,help='explicit mod target JSON for target-aware generators')
    args = parser.parse_args()
    out = args.out or args.mod / "out" / "gen"
    try:
        result = generate(args.mod, out,target=json.loads(args.target.read_text()) if args.target else None)
    except AssetError as error:
        sys.exit(f"modassets: {error}")
    if result is None:
        sys.exit(f"modassets: {args.mod} has no assets.json")
    for image in result["images"]:
        print(f"{image['name']:<16} {image['width']}x{image['height']} stride {image['stride']} {image['bytes']} bytes")
    for blob in result["blobs"]:
        print(f"{blob['name']:<16} blob {blob['file']} {blob['bytes']} bytes")
    print(f"wrote {', '.join(result['outputs'])} to {out}")


if __name__ == "__main__":
    main()
