#!/usr/bin/env python3
"""Per-firmware decomp ledger: names and readable C for non-X70 firmwares.

usage: fwledger.py list
       fwledger.py validate [ID ...]          # hashes, headers, names (needs unpacked regions)
       fwledger.py add ID START END NAME [--kind function|data] [--x70 ADDR]
                       [--confidence confirmed|likely|guess] [--source NOTE] [--note TEXT] [--c]
       fwledger.py link ID [--grade identical]  # fill empty x70 cells from the combined family index
       fwledger.py seeds ID                   # address<TAB>name lines for Ghidra seeding

A ledger row
pins the exact bytes it describes (SHA-256 of [start, end) in the registry
mapping), so a later firmware version or a remapped region is detected
rather than silently mislabeled. Never touches a camera.
"""
import sys
from pathlib import Path
from tools.arm_corpus import function_text
import argparse
import csv
import hashlib
import json
import re

DECOMP = Path(__file__).resolve().parents[1]
ROOT = DECOMP.parent
LEDGERS = DECOMP / "firmwares"
from tools import firmware_registry, stock_facts  # noqa: E402

COLUMNS = ["address", "end", "name", "kind", "signature", "x70", "confidence", "source", "sha256", "note"]
KINDS = ("function", "data", "bss", "label", "code")
CONFIDENCE = ("confirmed", "likely", "guess")
# Optional trailing columns. `unit` names the registry unit a row lives in on
# firmware with more than one mapped unit; a ledger without it is all `main`.
OPTIONAL = ["unit"]
NAME = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
GENERATED_SHAPE = re.compile(r"^(?:clone_of|call|read_word)_|_[0-9a-f]{8}$")
ADDRESS_NAME = re.compile(r"^(?:fn|FUN|sub|thunk|LAB|DAT)_[0-9a-f]{8}$")
HEADER_FIELDS = ("firmware", "function", "range", "sha256")
_REGION_CACHE = {}


class LedgerError(Exception):
    pass


def is_generated_name(name):
    """A placeholder a generator gave, not a role: a shape name (``clone_of_*``, ``call_*``, ``read_word_*``,
    ``*_<8 hex digits>``) or an address name."""
    return bool(GENERATED_SHAPE.search(name) or ADDRESS_NAME.match(name))


LOCAL_INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"]+)"', re.M)


def c_sources(text, functions):
    """A ledger C file's text followed by the ledger headers it includes, and theirs (functions/ holds them)."""
    seen, pending, sources = set(), [text], []
    while pending:
        current = pending.pop(0)
        sources.append(current)
        for include in LOCAL_INCLUDE.findall(current):
            path = functions / include
            if include not in seen and path.is_file():
                seen.add(include)
                pending.append(path.read_text())
    return "\n".join(sources)


def typedefs(sources):
    """The typedef names C ``sources`` define, each with its spelling in C: the type of a plain typedef, or
    ``struct TAG`` (union, enum) for a typedef of a tagged aggregate. Untagged aggregates and function types have
    no spelling and are left out."""
    spelled = {}
    for found in re.finditer(r"\btypedef\s+([^;{}()]+?)\s+([A-Za-z_]\w*)\s*;", sources):
        spelled.setdefault(found.group(2), " ".join(found.group(1).split()))
    for found in re.finditer(r"\btypedef\s+(struct|union|enum)\s+([A-Za-z_]\w*)\s*\{", sources):
        depth, at = 1, found.end()
        while depth and at < len(sources):
            depth += {"{": 1, "}": -1}.get(sources[at], 0)
            at += 1
        if name := re.match(r"\s*([A-Za-z_]\w*)\s*;", sources[at:]):
            spelled.setdefault(name.group(1), f"{found.group(1)} {found.group(2)}")
    return spelled


def spell_types(text, sources):
    """``text`` (a type or a declaration) with the typedefs ``sources`` define spelled out in C, and ``bool`` as
    ``_Bool``, so a file that includes none of the ledger's headers can use it."""
    spelled = typedefs(sources)
    for _ in range(4):
        changed = re.sub(r"(?<!struct )(?<!union )(?<!enum )\b([A-Za-z_]\w*)\b",
                         lambda word: "_Bool" if word.group(1) == "bool" else spelled.get(word.group(1), word.group(1)),
                         text)
        if changed == text:
            break
        text = changed
    return text


def ledger_dir(firmware_id):
    entry = firmware_registry.load(firmware_id)
    if entry["decomp"]["matching"]:
        # X70 special case: its names live in the matching decomp.
        raise LedgerError(f"{firmware_id} uses the matching decomp, not a ledger")
    return firmware_registry.path(entry, "ledger"), entry


def read_rows(firmware_id):
    path = ledger_dir(firmware_id)[0] / "symbols.tsv"
    if not path.is_file():
        return []
    with path.open() as f:
        reader = csv.DictReader(f, delimiter="\t")
        names = reader.fieldnames or []
        if names[:len(COLUMNS)] != COLUMNS or any(
                c not in OPTIONAL for c in names[len(COLUMNS):]) or len(set(names)) != len(names):
            raise LedgerError(f"{path}: columns must be {COLUMNS}, then any of {OPTIONAL}")
        rows = list(reader)
        for r in rows:
            r["unit"] = r.get("unit") or "main"
        return rows


def write_rows(firmware_id, rows):
    directory = ledger_dir(firmware_id)[0]
    directory.mkdir(parents=True, exist_ok=True)
    rows = sorted(rows, key=lambda r: int(r["address"], 16))
    columns = COLUMNS + [c for c in OPTIONAL
                         if any(r.get(c) not in (None, "", "main") for r in rows)]
    with (directory / "symbols.tsv").open("w") as f:
        f.write("\t".join(columns) + "\n")
        for r in rows:
            f.write("\t".join(r.get(c) or ("main" if c == "unit" else "") for c in columns) + "\n")


def registered_bss(entry):
    """Zero-filled RAM ranges of the resident units and kernel in this update's load map.

    A "bss" row names a variable there: it has no image bytes, so its extent is
    checked against these ranges instead of a hash, as the AArch64 mod build
    does (decomp/tools/mod_aarch64.py registered_bss)."""
    document = json.loads(stock_facts.firmware_file(entry, "update-load-map.json").read_text())
    if (document["format_version"] != 2 or document["firmware_id"] != entry["id"]
            or document["firmware_sha256"] != entry["source"]["sha256"]):
        raise LedgerError(f"{entry['id']}: update load map identifies different firmware")
    units = document["facts"]["load_map"]["value"]["units"]
    return sorted({(unit["bss"], unit["bss"] + unit["bss_size"]) for unit in units
                   if unit["role"] in ("resident", "resident-module", "kernel") and unit.get("bss_size")})


def region_bytes(entry, start, end, unit=None):
    """Bytes of [start, end): from `unit` when given, else from the one mapped unit holding them."""
    matches = []
    unavailable = []
    for unit in ([unit] if unit and unit != "main" else firmware_registry.unit_names(entry)):
        key = (entry["id"], unit)
        try:
            if key not in _REGION_CACHE:
                _REGION_CACHE[key] = firmware_registry.mapped_regions(entry, unit)
        except firmware_registry.RegistryError as error:
            if unit == "main":
                raise
            unavailable.append(f"{unit}: {error}")
            continue
        for base, data in _REGION_CACHE[key]:
            if base <= start and end <= base + len(data):
                matches.append(data[start - base:end - base])
    if not matches:
        detail = "; ".join(unavailable)
        suffix = f"; unavailable units: {detail}" if detail else ""
        raise LedgerError(
            f"{entry['id']}: 0x{start:x}..0x{end:x} is not inside one mapped unit{suffix}"
        )
    if any(candidate != matches[0] for candidate in matches[1:]):
        raise LedgerError(
            f"{entry['id']}: 0x{start:x}..0x{end:x} is ambiguous across mapped units"
        )
    return matches[0]


def c_header(path):
    """Fields of the leading /* ... */ block: `key: value` lines."""
    text = path.read_text()
    match = re.match(r"\s*/\*(.*?)\*/", text, re.S)
    if not match:
        return {}
    fields = {}
    for line in match.group(1).splitlines():
        m = re.match(r"\s*\*?\s*([a-z0-9_]+):\s*(.*)$", line)
        if m:
            fields[m.group(1)] = m.group(2).strip()
    return fields


def validate(firmware_id, files=None, hash_rows=True, hash_addresses=None):
    """(rows, problems) of a firmware's ledger.

    ``files`` limits the source header checks to those C files (default: every one). ``hash_rows`` False skips
    hashing each row's bytes, which needs the unpacked firmware; ``hash_addresses`` (when not None) limits byte
    hashing to that set of start addresses. Every other row check still runs."""
    directory, entry = ledger_dir(firmware_id)
    rows = read_rows(firmware_id)
    problems, names = [], {}
    by_address = {}
    bss = None
    valid_units = None
    for r in rows:
        where = f"{firmware_id} {r['address']} {r['name']}"
        try:
            start = int(r["address"], 16)
            end = int(r["end"], 16) if r["end"] else None
        except ValueError:
            problems.append(f"{where}: bad address")
            continue
        if not NAME.match(r["name"]):
            problems.append(f"{where}: name is not a C identifier")
        if r["name"] in names:
            problems.append(f"{where}: duplicate name (also {names[r['name']]})")
        names[r["name"]] = r["address"]
        if r["kind"] not in KINDS or r["confidence"] not in CONFIDENCE:
            problems.append(f"{where}: kind must be {KINDS}, confidence {CONFIDENCE}")
        if r["unit"] != "main":
            if valid_units is None:
                valid_units = set(firmware_registry.unit_names(entry))
            if r["unit"] not in valid_units:
                problems.append(f"{where}: unit {r['unit']!r} is not a registered unit")
        if not r["source"]:
            problems.append(f"{where}: source is required (a research note, tool or 'hand')")
        if r["kind"] == "label" and (r["end"] or r["sha256"]):
            problems.append(f"{where}: address-only labels must not claim an extent or byte hash")
            continue
        if r["kind"] == "code" and (end is None or end <= start):
            problems.append(f"{where}: code needs a byte-pinned extent")
            continue
        if r["kind"] == "bss":
            if r["sha256"] or end is None or end <= start:
                problems.append(f"{where}: BSS rows need an extent and no byte hash")
                continue
            try:
                if bss is None:
                    bss = registered_bss(entry)
            except (OSError, KeyError, LedgerError) as error:
                problems.append(f"{where}: {error}")
                continue
            if not any(low <= start and end <= high for low, high in bss):
                problems.append(f"{where}: not inside a registered BSS range")
            by_address[start] = r
            continue
        if end is not None:
            if end <= start:
                problems.append(f"{where}: end must be after address")
                continue
            if not hash_rows or (hash_addresses is not None and start not in hash_addresses):
                by_address[start] = r
                continue
            try:
                digest = hashlib.sha256(region_bytes(entry, start, end, r["unit"])).hexdigest()
            except (LedgerError, firmware_registry.RegistryError) as error:
                problems.append(f"{where}: {error}")
                continue
            if digest != r["sha256"]:
                problems.append(f"{where}: bytes SHA-256 {digest} differs from ledger {r['sha256']}")
        elif r["kind"] == "function":
            problems.append(f"{where}: functions need an end address")
        by_address[start] = r
    for path in sorted((directory / "functions").glob("*.c") if files is None else files):
        header = c_header(path)
        missing = [k for k in HEADER_FIELDS if k not in header]
        if missing:
            problems.append(f"{path.relative_to(ROOT)}: header lacks {missing}")
            continue
        if header["firmware"] != firmware_id:
            problems.append(f"{path.relative_to(ROOT)}: firmware {header['firmware']}")
        address = int(header["function"].split()[0], 16)
        row = by_address.get(address)
        if row is None:
            problems.append(f"{path.relative_to(ROOT)}: no symbols.tsv row at 0x{address:x}")
        elif header["sha256"] != row["sha256"] or not path.name.startswith(f"{address:08x}_"):
            problems.append(f"{path.relative_to(ROOT)}: header/file name disagree with symbols.tsv")
    return rows, problems


def c_skeleton(entry, row):
    pseudo = ""
    corpus = firmware_registry.path(entry, "corpus") / "functions"
    if (function_text(int(row['address'], 16), 'c', firmware_registry.path(entry, 'corpus')) is not None):
        pseudo = (f" * pseudocode: {corpus.relative_to(ROOT)}/{int(row['address'], 16):08x}.c (regenerable Ghidra export;"
                  " starting point only)\n")
    return (f"/*\n * firmware: {entry['id']}\n"
            f" * function: {row['address']} {row['name']}\n"
            f" * range: {row['address']}..{row['end']} (end exclusive)\n"
            f" * sha256: {row['sha256']}\n"
            f" * x70: {row['x70'] or 'none known'}\n"
            f" * status: readable (not matching; not compiled)\n"
            f" * evidence: {row['source']}\n{pseudo} */\n\n")


def add(args):
    directory, entry = ledger_dir(args.id)
    rows = read_rows(args.id)
    _, baseline_problems = validate(args.id)
    start, end = int(args.start, 16), int(args.end, 16)
    if any(int(r["address"], 16) == start for r in rows):
        raise LedgerError(f"0x{start:x} already has a row; edit symbols.tsv instead")
    path = directory / "functions" / f"{start:08x}_{args.name}.c"
    if args.c and path.exists():
        raise LedgerError(f"{path} exists")
    row = dict(address=f"0x{start:08x}", end=f"0x{end:08x}", name=args.name, kind=args.kind,
               signature=args.signature or "", x70=args.x70 or "", confidence=args.confidence,
               source=args.source,
               sha256='' if args.kind == 'bss' else hashlib.sha256(region_bytes(entry, start, end)).hexdigest(),
               note=args.note or "")
    write_rows(args.id, rows + [row])
    if args.c:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(c_skeleton(entry, row))
        print(path.relative_to(ROOT))
    _, problems = validate(args.id)
    baseline_set = set(baseline_problems)
    introduced = [problem for problem in problems if problem not in baseline_set]
    if introduced:
        raise LedgerError("\n".join(introduced))


def link(firmware_id, grades):
    rows = read_rows(firmware_id)
    from tools import corpus as family_corpus
    found = {}
    for p in family_corpus.pair_rows(firmware_id):
        if p['grade'] in grades and p['other_unit'] == 'main':
            found[int(p['other_entry'], 16)] = (p['x70_entry'], p['x70_name'], p['grade'])
    changed = 0
    for r in rows:
        hit = found.get(int(r["address"], 16))
        if hit and not r["x70"]:
            r["x70"] = f"0x{hit[0]} {hit[1]} (clones {hit[2]})"
            changed += 1
    write_rows(firmware_id, rows)
    print(f"{firmware_id}: filled {changed} x70 cells from the combined family index")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    v = sub.add_parser("validate")
    v.add_argument("ids", nargs="*")
    a = sub.add_parser("add")
    a.add_argument("id")
    a.add_argument("start")
    a.add_argument("end", help="exclusive")
    a.add_argument("name")
    a.add_argument("--kind", choices=KINDS, default="function")
    a.add_argument("--signature")
    a.add_argument("--x70", help="X70 counterpart address/name")
    a.add_argument("--confidence", choices=CONFIDENCE, default="likely")
    a.add_argument("--source", required=True, help="research note, tool, or 'hand'")
    a.add_argument("--note")
    a.add_argument("--c", action="store_true", help="also create functions/ADDRESS_NAME.c")
    li = sub.add_parser("link")
    li.add_argument("id")
    li.add_argument("--grade", action="append", help="pair grades to accept (default identical, same-code)")
    s = sub.add_parser("seeds")
    s.add_argument("id")
    args = parser.parse_args()
    try:
        if args.cmd == "list":
            for entry in firmware_registry.entries().values():
                if entry["decomp"]["matching"]:
                    print(f"{entry['id']:12} matching decomp ({entry['paths']['ledger']})")
                    continue
                rows = read_rows(entry["id"])
                cfiles = list((firmware_registry.path(entry, "ledger") / "functions").glob("*.c"))
                print(f"{entry['id']:12} {len(rows):5} symbols {len(cfiles):4} C files")
        elif args.cmd == "validate":
            ids = args.ids or [e["id"] for e in firmware_registry.entries().values()
                               if not e["decomp"]["matching"]
                               and e["paths"].get("ledger") is not None]
            failed = False
            for firmware_id in ids:
                rows, problems = validate(firmware_id)
                print(f"{firmware_id}: {len(rows)} rows, {len(problems)} problems")
                for problem in problems:
                    print("  " + problem)
                failed |= bool(problems)
            return 1 if failed else 0
        elif args.cmd == "add":
            add(args)
        elif args.cmd == "link":
            link(args.id, set(args.grade or ("identical", "same-code")))
        elif args.cmd == "seeds":
            for r in read_rows(args.id):
                if r["kind"] == "function":
                    print(f"{int(r['address'], 16):08x}\t{r['name']}")
    except (LedgerError, firmware_registry.RegistryError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
