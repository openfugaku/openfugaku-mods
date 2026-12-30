"""Generate each AArch64 target's api.generated.h from its stock-symbol ledger.

AArch64 mods and libraries keep `#include "api.h"`; the AArch64 compiler finds
decomp/mods/include/aarch64/api.h, which includes the selected firmware's
api.generated.h beside its symbols.tsv. The header declares the ledger rows
whose `signature` column is set, so an undeclared stock name fails at compile
time. A signature must be one C declaration of the row's own name using only C
and <stdint.h>/<stddef.h> types; any other refuses generation.

A function row without a signature is also declared from its readable C
(functions/<address>_<name>.c) when the file's header comment records a VERIFIED
check (and no NOT VERIFIED) and the row has a role name rather than a generated one (fwledger.is_generated_name):
the definition's prototype is the declaration, with the typedefs of that file
and the ledger headers it includes spelled out (fwledger.spell_types: a tagged
struct typedef becomes an opaque `struct TAG`). A prototype that still needs
types beyond C, <stdint.h> and <stddef.h> is left out, and a mod that calls it
fails to compile as for any undeclared name.

    python -m decomp.tools.aarch64_api            write every AArch64 target's header
    python -m decomp.tools.aarch64_api --check    fail when a checked-in header differs
"""
import argparse
import csv
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

if __package__ in (None, ""):
    pass

from decomp.tools import fwledger, mod, mod_aarch64
from tools import firmware_registry as registry

NAME = "api.generated.h"
GUARD = "FM_AARCH64_API_GENERATED_H"
VERIFIED = re.compile(r"\bVERIFIED\b")
UNVERIFIED = re.compile(r"\b(?:not|NOT)\s+VERIFIED\b")
PARAMETERS = r"[^;{}()]*(?:\([^;{}()]*\)[^;{}()]*)*"     # one level of parentheses: function pointer parameters
PRELUDE = "#include <stddef.h>\n#include <stdint.h>\n"


class ApiError(ValueError):
    pass


def targets():
    """Firmware ids of the checked AArch64 mod targets, sorted."""
    found = set()
    for path in sorted((mod.MODS / "targets").glob("*.json")):
        target = json.loads(path.read_text())
        if isinstance(target, dict) and target.get("arch") == "aarch64":
            found.add(target["firmware"])
    return sorted(found)


def ledger_directory(firmware_id):
    return registry.path(registry.load(firmware_id), "ledger")


def declaration(row):
    """The row's declaration text, or None for an unsigned row."""
    signature = row["signature"].strip().removesuffix(";").strip()
    if not signature:
        return None
    if "\n" in signature or ";" in signature or "#" in signature:
        raise ApiError(f"{row['name']}: signature must be one declaration")
    if not re.search(r"(?<![\w$])%s\s*(\(|\[|$)" % re.escape(row["name"]), signature):
        raise ApiError(f"{row['name']}: signature does not declare {row['name']}")
    if row["kind"] == "function" or re.match(r"extern\b", signature):
        return signature
    return "extern " + signature


def definition(path, name, text=None):
    """The prototype of ``name``'s definition in one ledger C file, on one line, or None."""
    source = path.read_text() if text is None else text
    code = re.sub(r"/\*.*?\*/", " ", re.sub(r"//[^\n]*", "", source), flags=re.S)
    found = re.search(rf"^([A-Za-z_][\w \t\*]*?)\b{re.escape(name)}\s*\(({PARAMETERS})\)\s*\{{", code, re.M)
    if found is None or re.search(r"\bstatic\b", found.group(1)):
        return None
    returns = " ".join(re.sub(r"\binline\b", "", found.group(1)).split()).replace("* ", "*")
    parameters = " ".join(found.group(2).split()) or "void"
    return f"{returns}{'' if returns.endswith('*') else ' '}{name}({parameters})"


def _c_sources_cached(text, directory, header_cache):
    """Same as ``fwledger.c_sources(text, directory)``, caching header reads across rows."""
    sources, seen, pending = [text], set(), list(re.findall(r'^\s*#\s*include\s*"([^"]+)"', text, re.M))
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        header = directory / name
        if header not in header_cache:
            header_cache[header] = header.read_text(errors="replace") if header.is_file() else None
        htext = header_cache[header]
        if htext is not None:
            sources.append(htext)
            pending.extend(re.findall(r'^\s*#\s*include\s*"([^"]+)"', htext, re.M))
    return "\n".join(sources)


def readable_declaration(directory, row, header_cache=None):
    """A function row's declaration from its verified readable C, or None (see the module docstring)."""
    if row["kind"] != "function" or row["signature"].strip() or fwledger.is_generated_name(row["name"]):
        return None
    path = directory / "functions" / f"{int(row['address'], 16):08x}_{row['name']}.c"
    if not path.is_file():
        return None
    text = path.read_text()
    header = re.match(r"\s*/\*.*?\*/", text, re.S)
    if header is None or not VERIFIED.search(header.group(0)) or UNVERIFIED.search(header.group(0)):
        return None
    prototype = definition(path, row["name"], text=text)
    if not prototype:
        return None
    sources = (fwledger.c_sources(text, path.parent) if header_cache is None
               else _c_sources_cached(text, path.parent, header_cache))
    return fwledger.spell_types(prototype, sources)


def tags(declarations):
    """Forward declarations of the struct tags signatures name: opaque pointers."""
    found = sorted({tag for text in declarations for tag in re.findall(r"\bstruct\s+([A-Za-z_]\w*)", text)})
    return "".join(f"struct {tag};\n" for tag in found)


def compiles(text, clang):
    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "api.c"
        source.write_text(text)
        run = subprocess.run([clang, "--target=aarch64-none-elf", "-ffreestanding", "-fsyntax-only",
                              "-Werror", "-Wimplicit-int", "-ferror-limit=0", str(source)],
                             capture_output=True, text=True)
    return run.returncode == 0, run.stderr


def compiling(declarations, clang):
    """The declarations (row, text) that compile in the header's prelude; clang names each failing line."""
    kept = list(declarations)
    while kept:
        text = PRELUDE + tags(text for _, text in kept)
        first = text.count("\n") + 1
        ok, detail = compiles(text + "".join(f"{text};\n" for _, text in kept), clang)
        if ok:
            return kept
        failing = {int(line) - first for line in re.findall(r"api\.c:(\d+):\d+: error:", detail)}
        if not failing & set(range(len(kept))):
            raise ApiError("readable C declarations conflict:\n" + detail)
        kept = [item for index, item in enumerate(kept) if index not in failing]
    return kept


def generate(firmware_id, clang=None, left_out=None):
    """The header text for one firmware's ledger; refuses invalid signatures. Readable C prototypes that do not
    compile in the prelude are appended to ``left_out`` as (row, text) instead."""
    clang = clang or mod_aarch64.toolchain(mod)[0]
    directory = ledger_directory(firmware_id)
    path = directory / "symbols.tsv"
    with path.open() as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    if len({row["name"] for row in rows}) != len(rows):
        raise ApiError(f"{firmware_id}: duplicate ledger names")
    declared, readable, errors = [], [], []
    header_cache = {}
    for row in rows:
        try:
            text = declaration(row)
        except ApiError as error:
            errors.append(str(error))
            continue
        if text is not None:
            declared.append((row, text))
        elif (text := readable_declaration(directory, row, header_cache)) is not None:
            readable.append((row, text))
    # Fast path: when there are no declared-row errors, test the combined header in one clang run first;
    # fall back to filtering unreadable declarations only if clang rejects something.
    def _build_header(items):
        ordered = sorted(items, key=lambda item: (int(item[0]["address"], 0), item[0]["name"]))
        opaque = tags(text for _, text in ordered)
        prefix = (f"/* Generated by decomp/tools/aarch64_api.py from {path.relative_to(mod.ROOT)}; do not edit. */\n"
                  f"#ifndef {GUARD}\n#define {GUARD}\n{PRELUDE}\n{opaque}\n")
        return ordered, prefix, (prefix + "".join(f"{text}; /* {row['address']} */\n" for row, text in ordered)
                                 + f"\n#endif /* {GUARD} */\n")

    if not errors and left_out is None:
        ordered, prefix, header = _build_header(declared + readable)
        ok, _detail = compiles(header, clang)
        if ok:
            return header
    kept = compiling(readable, clang)
    if left_out is not None:
        left_out += [item for item in readable if item not in kept]
    declared, prefix, header = _build_header(declared + kept)
    ok, detail = compiles(header, clang)
    if not ok:
        # Name each failing row by its line; a header that fails elsewhere has conflicting rows.
        first, messages = prefix.count("\n") + 1, {}
        for line, message in re.findall(r"api\.c:(\d+):\d+: error: ([^\n]*)", detail):
            messages.setdefault(int(line) - first, message.strip())
        errors += [f"{row['name']}: signature is not valid C: {messages[index]}"
                   for index, (row, _text) in enumerate(declared) if index in messages]
        if not errors:
            errors.append("declarations conflict:\n" + detail)
    if errors:
        raise ApiError(f"{firmware_id} ledger signatures:\n  " + "\n  ".join(errors))
    return header


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="compare instead of writing")
    parser.add_argument("firmware", nargs="*", help="firmware ids (default: every AArch64 target)")
    options = parser.parse_args(argv)
    failed = False
    for firmware_id in options.firmware or targets():
        destination = ledger_directory(firmware_id) / NAME
        left_out = []
        try:
            text = generate(firmware_id, left_out=left_out)
        except ApiError as error:
            print(error, file=sys.stderr)
            failed = True
            continue
        if left_out:
            print(f"{firmware_id}: {len(left_out)} verified readable C prototypes use types beyond C, <stdint.h> "
                  f"and <stddef.h> and are not declared", file=sys.stderr)
        if options.check:
            if not destination.is_file() or destination.read_text() != text:
                print(f"{destination.relative_to(mod.ROOT)} differs from its ledger; "
                      "run python -m decomp.tools.aarch64_api", file=sys.stderr)
                failed = True
        elif not destination.is_file() or destination.read_text() != text:
            destination.write_text(text)
            print(f"wrote {destination.relative_to(mod.ROOT)}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
