#!/usr/bin/env python3
"""Extract stock film-simulation recipes from firmware key tables and cfgdata.

Static model: the film simulation selects a
film index (0x10a6474) and, for monochrome, a filter index (0x10a658c).
Image-pipeline builders look up 16-bit cfgdata keys in immutable firmware tables
indexed by that film index and read the tuning bytes from cfgdata
(read_cfgdata_byte, RAM mirror 0x42068000). Tone-curve shapes come from the
firmware table at 0xb624e0.

The camera starts from factory cfgdata, which its update file holds (factory_cfg).
This reads only the mapped firmware ELF and that data or a saved cfgdata capture.
It runs no ARM code and talks to no camera.
"""

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[1]

from tools import firmware_registry, stock_facts
from tools.firmware_bytes import read_inverted
from tools.workspace import lfs
DEFAULT_ELF = ROOT / "firmware/mapped/x70-110.elf"

# Internal film-simulation enum (ui_name_bkup_film_sim 0x8d354c) and the
# MakerNote FilmMode/Saturation values written by 0x11c9000/0x11c89dc.
FILM_SIMS = [
    (0, "STD", "PROVIA/Standard"),
    (1, "F1B", "ASTIA/Soft"),
    (2, "F1C", "(F1c, not offered)"),
    (3, "F2", "Velvia/Vivid"),
    (4, "BW", "Monochrome (legacy B&W)"),
    (5, "SEPIA", "Sepia"),
    (6, "CHROME", "(F-Chrome, not offered)"),
    (7, "BW_FILTER_NON", "Monochrome"),
    (8, "BW_FILTER_R", "Monochrome + R filter"),
    (9, "BW_FILTER_Y", "Monochrome + Ye filter"),
    (10, "BW_FILTER_G", "Monochrome + G filter"),
    (11, "NEGA_COL_1", "PRO Neg. Std"),
    (12, "NEGA_COL_2", "PRO Neg. Hi"),
    (13, "CLASSIC_CHROME", "Classic Chrome"),
]


def captured_cfg():
    """cfgdata as one X70 held it, which only this repository records. `factory_cfg` gives
    the factory settings of an update file."""
    return firmware_registry.path(firmware_registry.load('x70-110'), 'cfgdata')


def fixture_cfg():
    """cfgdata for the memory of an emulated X70: what one X70 held, or its factory settings in a checkout without that
    record. For a test that needs settings there, whatever they are."""
    return captured_cfg().read_bytes() if stock_facts.selected() is None else factory_cfg('x70-110').data


def film_index(fsim):
    """0x10a6474: film-simulation enum -> processing film index (dev+0x108)."""
    return {1: 5, 3: 4, 4: 2, 7: 2, 8: 2, 9: 2, 10: 2, 5: 3, 6: 1, 11: 6, 12: 7, 13: 8}.get(fsim, 0)


def filter_index(fsim):
    """0x10a658c: film-simulation enum -> monochrome filter index (dev+0x114)."""
    return {9: 1, 10: 3, 8: 2}.get(fsim, 0)


# X70 1.10 film key tables (cfgdata key arrays) and the tone-curve table.
X70_TABLES = dict(
    remap=0x1448854, tone_a=0x14485FC, tone_b=0x1448408, filter_matrix_key=0x144802C,
    film_matrix_key=0x1448B7C, matrix_coefficients=0x1447E94, chroma_select=0x1446378,
    chroma_coefficients=0x1445FB4, chroma_gain_select=0x1445FA0, chroma_gains=0x1446288,
    band_select=0x1446210, band_bounds=0x1445F10, band_values=0x1445E70, gain_a=0x1446DE4,
    gain_b=0x1446DF8, gain_c=0x14474E4, gain_d=0x1448F08, mode_bytes=0x1445DEC, curves=0xB624E0)


def _input_path(path):
    path = Path(path).absolute()
    if path.is_relative_to(ROOT) and lfs.unfetched(path):
        from tools.checked_inputs import request_lfs
        return request_lfs(path.relative_to(ROOT).as_posix(), root=ROOT)
    return path


class Firmware:
    def __init__(self, path, tables=None, *, firmware_id="x70-110"):
        if tables is None:
            from tools.bringup.stock_film_inputs import layout
            mapped = layout(firmware_id)["tables"]
            tables = {name: mapped[hex(address)]["address"] for name, address in X70_TABLES.items()}
        self.tables = dict(tables)
        path = _input_path(path)
        self.bytes = path.read_bytes()
        elf = ELFFile(open(path, "rb"))
        self.segments = [
            (s["p_vaddr"], s["p_filesz"], s.data())
            for s in elf.iter_segments()
            if s["p_type"] == "PT_LOAD" and s["p_filesz"]
        ]

    @classmethod
    def from_regions(cls, regions, tables=X70_TABLES):
        """A firmware view over mapped [(base, bytes)] sections instead of an ELF."""
        fw = cls.__new__(cls)
        fw.tables = dict(tables)
        fw.bytes = b"".join(data for _, data in regions)
        fw.segments = [(base, len(data), data) for base, data in regions]
        return fw

    def read(self, address, size):
        for base, length, data in self.segments:
            if base <= address and address + size <= base + length:
                return data[address - base:address - base + size]
        raise KeyError(hex(address))

    def u16(self, address):
        return struct.unpack("<H", self.read(address, 2))[0]

    def u32(self, address):
        return struct.unpack("<I", self.read(address, 4))[0]


# Bytes of each key table the recipe indexes (film 0..8, colorspace 0..1,
# processing kinds 0..4, selectors at their maximum).
TABLE_BYTES = dict(
    tone_a=486, tone_b=486, filter_matrix_key=16, film_matrix_key=38, matrix_coefficients=360,
    chroma_select=38, chroma_coefficients=120, chroma_gain_select=18, chroma_gains=50,
    band_select=38, band_bounds=64, band_values=160, gain_a=20, gain_b=20, gain_c=20, gain_d=20,
    mode_bytes=10)
# scan_read_bounded_parameter (0x109c814) builds the remap table base with
# MOVW/MOVT at +0x2c; the remap keys themselves differ between bodies.
REMAP_READER = (0x109C814, 0x54, 0x2C)


def _find_unique(target, needle, masks=None):
    hits = []
    for base, _, data in target.segments:
        if masks is None:
            start = data.find(needle)
            while start >= 0:
                hits.append(base + start)
                start = data.find(needle, start + 1)
            continue
        words = struct.unpack(f"<{len(needle)//4}I", needle)
        first = struct.pack("<I", words[0])
        start = data.find(first)
        while start >= 0:
            if start % 4 == 0 and start + len(needle) <= len(data):
                found = struct.unpack(f"<{len(words)}I", data[start:start + len(needle)])
                if all(a & m == b & m for a, b, m in zip(found, words, masks)):
                    hits.append(base + start)
            start = data.find(first, start + 1)
    if len(hits) != 1:
        raise ValueError(f"{len(hits)} matches; a unique match is required")
    return hits[0]


def locate_tables(source, target):
    """The X70 film tables in another firmware image, each checked byte for byte.

    The key tables keep their X70 bytes at one offset, set by the unique tone
    table and verified for every other table. The remap table is read from the
    target's own copy of its reader routine, and the curve table by its unique
    header and first record.
    """
    tables = {}
    try:
        shift = _find_unique(target, source.read(X70_TABLES["tone_a"], TABLE_BYTES["tone_a"])) - X70_TABLES["tone_a"]
    except ValueError as error:
        raise ValueError("tone_a: " + str(error)) from error
    for name, size in TABLE_BYTES.items():
        address = X70_TABLES[name] + shift
        if target.read(address, size) != source.read(X70_TABLES[name], size):
            raise ValueError(f"Film table {name} differs at the common offset")
        tables[name] = address
    entry, size, site = REMAP_READER
    code = source.read(entry, size)
    words = struct.unpack(f"<{size//4}I", code)
    masks = [0xFFF0F000 if w & 0x0FF00000 in (0x03000000, 0x03400000) else 0xFF000000 if w >> 24 == 0xEB else 0xFFFFFFFF
             for w in words]
    reader = _find_unique(target, code, masks)
    low, high = target.u32(reader + site), target.u32(reader + site + 4)
    imm = lambda w: (w >> 4) & 0xF000 | w & 0xFFF
    if low & 0x0FF00000 != 0x03000000 or high & 0x0FF00000 != 0x03400000:
        raise ValueError("Remap reader does not build its table with MOVW/MOVT")
    tables["remap"] = imm(high) << 16 | imm(low)
    count = source.u32(X70_TABLES["curves"])
    tables["curves"] = _find_unique(target, source.read(X70_TABLES["curves"], 8 + 0x48))
    if target.u32(tables["curves"]) != count:
        raise ValueError("Curve table count differs")
    return tables


class Cfg:
    def __init__(self, path):
        data = _input_path(path).read_bytes()
        if str(path).endswith('.zst'):
            from compression import zstd
            data = zstd.decompress(data)
        self.data = data
        self.used = {}

    @classmethod
    def from_bytes(cls, data):
        value = cls.__new__(cls)
        value.data, value.used = data, {}
        return value

    def byte(self, key):
        # 0x94522c remaps only keys 0x19000..0x1cf00 and 0x3e0000..0x3ea5ff.
        if 0x19000 <= key < 0x1cf00 or 0x3E0000 <= key < 0x3EA600:
            raise ValueError(f"cfg key {key:#x} is in a bank-remapped range")
        value = self.data[key]
        self.used[key] = value
        return value

    def u16(self, key):
        return self.byte(key) | self.byte(key + 1) << 8

    def s13(self, key):
        """Stock sign extension (0x109cc9c/0x10984b8): any bit above 11 set -> OR 0xfffff000."""
        value = self.u16(key)
        return (value | 0xFFFFF000) - (1 << 32) if value & 0xFFFFF000 else value


# Where an update file holds the body's factory cfgdata: file offset of key 0. The file stores every byte inverted.
FACTORY_CFG = {'x70-110': 0xE025C, 'xe2s-111': 0xE025C, 'xt10-131': 0xE025C}
FACTORY_CFG_BYTES = 0x7E600
FACTORY_CFG_MARK = 0x202, b'\x55\xaa'


def factory_cfg(firmware_id):
    """The factory cfgdata of a body in FACTORY_CFG, from its update file."""
    entry = firmware_registry.load(firmware_id)
    data = read_inverted(firmware_registry.source_path(entry), sha256=entry['source']['sha256'],
                         size=entry['source']['size'], offset=FACTORY_CFG[firmware_id], length=FACTORY_CFG_BYTES)
    at, mark = FACTORY_CFG_MARK
    if data[at:at + len(mark)] != mark:
        raise ValueError(f'{firmware_id}: no factory cfgdata at {FACTORY_CFG[firmware_id]:#x} of the update file')
    return Cfg.from_bytes(data)


def curve(fw, curve_id):
    """0x93851c: tone-curve id -> 9 segment exponents and 28 points (14-bit)."""
    table = fw.tables['curves']
    count = fw.u32(table)
    for index in range(count):
        base = table + 8 + index * 0x48
        if fw.u32(base) == curve_id:
            break
    else:
        base = table + 8  # stock falls back to the first entry
    exponents = list(fw.read(base + 4, 9))
    points = [fw.u16(base + 0xE + 2 * i) for i in range(28)]
    return {"id": curve_id, "found": fw.u32(base) == curve_id, "segment_log2": exponents, "points": points}


def evaluate_curve(c, samples=256):
    """0x1337694 model: 9 cubic Bezier segments over a 12-bit input, 14-bit output."""
    widths = [1 << (e + 4) for e in c["segment_log2"]]
    p = c["points"]
    out = []
    for i in range(samples):
        x = i * 4096 // samples
        start = 0
        for s, w in enumerate(widths):
            if x < start + w or s == 8:
                t = (x - start) / w
                p0, p1, p2, p3 = p[3 * s], p[3 * s + 1], p[3 * s + 2], p[3 * s + 3]
                u = 1 - t
                out.append(u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3)
                break
            start += w
    return out


def remap_curve(fw, cfg, curve_index, dr_slot):
    """0x109c814: per-DR remap of a curve selector (1..60) through cfgdata."""
    if not 1 <= curve_index <= 0x3C:
        return 0
    return cfg.byte(fw.u16(fw.tables['remap'] + (dr_slot + (curve_index - 1) * 6) * 2))


def recipe(fw, cfg, fsim, colorspace):
    film = film_index(fsim)
    filt = filter_index(fsim)
    out = {"film_index": film, "filter_index": filt}

    # Tone curves: 0x109d070 standard branch, two curves per (type, film, slot2).
    tone = {}
    for kind in range(5):
        index = film * 5 + kind * 0x32 + 2  # dev+0xf8 is fixed at 2 by 0x10a5f8c
        a = cfg.byte(fw.u16(fw.tables['tone_a'] + index * 2))
        b = cfg.byte(fw.u16(fw.tables['tone_b'] + index * 2))
        tone[kind] = {
            "selector_a": a,
            "selector_b": b,
            "curve_a_by_dr_slot": [remap_curve(fw, cfg, a, slot) for slot in range(6)],
            "curve_b_by_dr_slot": [remap_curve(fw, cfg, b, slot) for slot in range(6)],
        }
    out["tone_curve_selectors"] = tone

    # 3x3 color matrix: 0x109ca90 / 0x109cb88, Q10 (0x400 = 1.0).
    if film == 2 and filt != 0:
        key = fw.u16(fw.tables['filter_matrix_key'] + (filt + colorspace * 4) * 2)
    else:
        key = fw.u16(fw.tables['film_matrix_key'] + (film + colorspace * 10) * 2)
    selector = cfg.byte(key)
    if 1 <= selector <= 0x14:
        base = fw.tables['matrix_coefficients'] + (selector - 1) * 0x12
        matrix = [cfg.s13(fw.u16(base + 2 * i)) for i in range(9)]
    else:
        matrix = [0x400, 0, 0, 0, 0x400, 0, 0, 0, 0x400]
    out["color_matrix"] = {"selector": selector, "q10": matrix}

    # 2x2 chroma matrix: 0x10984b8 / 0x10982d4 (film 2/3 force it off).
    if film in (2, 3):
        out["chroma_matrix"] = {"selector": None, "q10": [0, 0, 0, 0], "note": "zeroed for monochrome/sepia"}
    else:
        selector = cfg.byte(fw.u16(fw.tables['chroma_select'] + (film + colorspace * 10) * 2))
        if 1 <= selector <= 0xF:
            base = fw.tables['chroma_coefficients'] + (selector - 1) * 8
            m = [cfg.s13(fw.u16(base + o)) for o in (0, 4, 6, 2)]
        else:
            m = [0x400, 0, 0, 0x400]
        out["chroma_matrix"] = {"selector": selector, "q10": m}
        # Film chroma gain 0x10983d0 (x/128), per dynamic-range slot 0..4.
        gsel = cfg.byte(fw.u16(fw.tables['chroma_gain_select'] + film * 2))
        if 1 <= gsel <= 5:
            gains = [cfg.byte(fw.u16(fw.tables['chroma_gains'] + ((gsel - 1) * 5 + dr) * 2)) for dr in range(5)]
        else:
            gains = [0x80] * 5
        out["chroma_gain_by_dr"] = {"selector": gsel, "x128": gains}

    # Luma-band preset: 0x1098f4c (off for monochrome). Four band bounds and
    # five (shift, gain) pairs; the band is chosen by output luma and scales
    # chroma only.
    if film == 2:
        out["luma_band_preset"] = None
    else:
        selector = cfg.byte(fw.u16(fw.tables['band_select'] + (film + colorspace * 10) * 2))
        if 1 <= selector <= 8:
            bounds = [cfg.byte(fw.u16(fw.tables['band_bounds'] + (selector - 1) * 8 + 2 * i)) for i in range(4)]
            vals = [cfg.u16(fw.u16(fw.tables['band_values'] + (selector - 1) * 0x14 + 2 * i)) for i in range(10)]
        else:
            bounds, vals = [0, 0, 0, 0], [0, 0, 0, 0, 0, 0xFE, 0xFE, 0xFE, 0xFE, 0xFE]
        out["luma_band_preset"] = {"selector": selector, "bytes": bounds, "u16": vals}

    # Per-film scalar gains (x/64): 0x109a1d0, 0x109a790, 0x109df28.
    if film in (0, 4, 5, 6, 7, 8, 9):
        out["gain_0109a1d0"] = [cfg.byte(fw.u16(fw.tables['gain_a'] + film * 2)), cfg.byte(fw.u16(fw.tables['gain_b'] + film * 2))]
    else:
        out["gain_0109a1d0"] = [0x40, 0x40]
    out["gain_0109a790"] = cfg.byte(fw.u16(fw.tables['gain_c'] + film * 2)) if 2 <= film <= 9 else 0x40
    out["gain_0109df28"] = cfg.byte(fw.u16(fw.tables['gain_d'] + film * 2)) if 2 <= film <= 9 else 0x40
    out["mode_byte_01098978"] = fw.read(fw.tables['mode_bytes'] + film, 1)[0]
    out["block_01096fb8_zeroed"] = film == 2 and cfg.byte(0xC043) != 0
    # Sepia: 0x10989f4 replaces bit 3 of cfg 0xaf93 with the film byte, enabling
    # 0x1098a30, whose normal-mode (dev+0xe8 == 0) values are code constants.
    if out["mode_byte_01098978"] and cfg.byte(0xAF93) & 8:
        out["tint_01098a30"] = {"constants": [0, 0, 0x200, 0x88, 0x1F88], "bytes": [0x10, 0x10],
                                "signed13": [0, 0, 0x200, 0x88, 0x1F88 - 0x2000]}
    return out


def stock_source(fw, cfg, value):
    """The generator's stock copy-source transforms, using this body's tables."""
    selected = recipe(fw, cfg, value, 0)
    tone = curve(fw, selected["tone_curve_selectors"][0]["curve_a_by_dr_slot"][1])
    if not tone["found"]:
        raise ValueError(f"No stock curve for film {value}")
    bands = selected["luma_band_preset"] or dict(bytes=[0] * 4, u16=[0] * 5 + [0xfe] * 5)
    return dict(matrix=selected["color_matrix"]["q10"], chroma=selected["chroma_matrix"]["q10"],
                bounds=bands["bytes"],
                corrections=[(v & 0x7ff) - 0x800 if v & 0x400 else v & 0x7ff for v in bands["u16"][:5]],
                gains=bands["u16"][5:], segments=tone["segment_log2"], points=tone["points"],
                curve_id=tone["id"], gain_source=value + 1 if value else 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--elf", help="Main ELF (defaults to the selected firmware's registry path)")
    parser.add_argument("--cfgdata", help="Cfg snapshot (defaults to the update file's factory cfgdata)")
    parser.add_argument("--firmware", default="x70-110", help="Checked stock table layout")
    parser.add_argument("--colorspace", type=int, default=0, help="0 sRGB, 1 Adobe RGB (dev+0x10c)")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    entry = firmware_registry.load(args.firmware)
    if args.elf is None:
        args.elf = firmware_registry.unit_path(entry, "mapped") / f"{args.firmware}.elf"
    if args.cfgdata is None and args.firmware not in FACTORY_CFG:
        parser.error("Selected firmware has no known factory cfgdata; supply --cfgdata")

    fw = Firmware(args.elf, firmware_id=args.firmware)
    cfg = factory_cfg(args.firmware) if args.cfgdata is None else Cfg(args.cfgdata)
    result = {
        "firmware_elf_sha256": hashlib.sha256(Path(args.elf).read_bytes()).hexdigest(),
        "cfgdata": "factory" if args.cfgdata is None else str(args.cfgdata),
        "cfgdata_sha256": hashlib.sha256(cfg.data).hexdigest(),
        "colorspace": args.colorspace,
        "film_sims": [],
    }
    for fsim, internal, label in FILM_SIMS:
        entry = {"fsim": fsim, "internal": internal, "label": label}
        entry.update(recipe(fw, cfg, fsim, args.colorspace))
        result["film_sims"].append(entry)
    ids = sorted({v for e in result["film_sims"] for t in e["tone_curve_selectors"].values()
                  for k in ("curve_a_by_dr_slot", "curve_b_by_dr_slot") for v in t[k]})
    result["curves"] = {i: curve(fw, i) for i in ids}
    result["cfg_keys_read"] = len(cfg.used)

    if args.json:
        json.dump(result, sys.stdout, indent=1)
        print()
        return
    for e in result["film_sims"]:
        print(f"{e['fsim']:2} {e['internal']:15} {e['label']:26} film={e['film_index']} filter={e['filter_index']}")
        for k, v in e["tone_curve_selectors"].items():
            print(f"   tone type {k}: sel {v['selector_a']}/{v['selector_b']} curve A by DR slot {v['curve_a_by_dr_slot']} B {v['curve_b_by_dr_slot']}")
        cm = e["color_matrix"]
        print(f"   3x3 sel {cm['selector']}:", [round(x / 1024, 3) for x in cm["q10"]])
        ch = e["chroma_matrix"]
        print(f"   2x2 sel {ch['selector']}:", [round(x / 1024, 3) for x in ch["q10"]], "gain/128:", e.get("chroma_gain_by_dr"))
        print("   luma-band preset:", e["luma_band_preset"])
        print("   gains/64:", e["gain_0109a1d0"], e["gain_0109a790"], e["gain_0109df28"], "mode byte", e["mode_byte_01098978"])


if __name__ == "__main__":
    main()
