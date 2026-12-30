#!/usr/bin/env python3
"""Static stack-alignment gate for a Cortex-A7 SD card mod build (mods.elf + manifest.json).

Some X-Processor Pro firmwares run every software-timer callback on a dispatcher stack whose
top leaves sp 4 mod 8 at the callback's entry, against the AAPCS's 8 (on the X100F 2.12:
`ldr r3, =0x01119000; mov sp, r3; stmfd sp!, {r0}`). GCC places locals on the AAPCS assumption
and may access them with NEON loads and stores that carry an alignment qualifier
(`vst1.8 {d16-d17}, [r3 :64]`). On the camera such an access takes an Alignment fault whatever
SCTLR.A says, and the timer thread stops: keys, dials and the card lamp die while live view
runs. 
A target that knows its dispatcher word names the literal as the symbol
`software_timer_dispatch_stack_top` and its stock value as `XPP_TIMER_DISPATCH_STACK_TOP` in its
header; lib/lifetime then moves the literal 4 bytes down.

FAIL: the build links lib/lifetime's timers (x70_timer_start), the target names its dispatcher
word, and the build's words do not move it from the stock top to top - 4.
REVIEW: every qualified NEON access in mod code, by function (safe only on an 8-aligned stack),
and a build that links timers for a target whose dispatcher stack is not established.

    python3 tools/sd_boot/xpp_stack_gate.py TARGET MODS_ELF MANIFEST_JSON [--objdump PATH]

Exit status 1 on any FAIL.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
LITERAL_SYMBOL = 'software_timer_dispatch_stack_top'
TOP_MACRO = re.compile(r'^#define XPP_TIMER_DISPATCH_STACK_TOP (0x[0-9a-fA-F]+)u?\b', re.M)
QUALIFIED = re.compile(r'\bv(?:ld|st)[1-4]\.\d+\s.*\[\w+\s*:(?:64|128|256)\]')
FUNCTION = re.compile(r'^([0-9a-f]+) <(.*)>:$')
# objdump -d follows ELF mapping symbols, including the data between code
# spans. Its encoding column prints an A32 word or one/two Thumb halfwords.
INSTRUCTION = re.compile(r'^\s+([0-9a-f]+):\s+(?:[0-9a-f]{8}|[0-9a-f]{4}(?:\s+[0-9a-f]{4})?)\s+(.*)$')


def dispatcher_word(target, header_text):
    """(literal address, stock top) the target declares, or None when it declares neither."""
    from decomp.tools import mod_stock_package

    literal = mod_stock_package.address_declarations(ROOT, target).get(LITERAL_SYMBOL)
    top = TOP_MACRO.search(header_text or '')
    if literal is None and top is None:
        return None
    if literal is None or top is None:
        raise ValueError(f'{target["name"]}: {LITERAL_SYMBOL} and XPP_TIMER_DISPATCH_STACK_TOP '
                         'must be declared together')
    return int(literal, 0), int(top.group(1), 16)


def qualified_sites(disassembly):
    """[(address, function, instruction)] of every NEON access with an alignment qualifier."""
    sites, function = [], None
    for line in disassembly.splitlines():
        match = FUNCTION.match(line)
        if match:
            function = match.group(2)
            continue
        match = INSTRUCTION.match(line)
        if match and QUALIFIED.search(match.group(2)):
            sites.append((int(match.group(1), 16), function, match.group(2).strip()))
    return sites


def links_timers(disassembly):
    return re.search(r'^[0-9a-f]+ <x70_timer_start>:$', disassembly, re.M) is not None


def word_moved(words, literal, top):
    return any(int(w['address'], 16) == literal and int(w['old'], 16) == top and
               int(w['new'], 16) == top - 4 for w in words)


def check(target, header_text, disassembly, words):
    """(failures, report lines) for one build."""
    lines = [f'REVIEW {a:#x} {f}: {i}' for a, f, i in qualified_sites(disassembly)]
    timers = links_timers(disassembly)
    word = dispatcher_word(target, header_text)
    failures = 0
    if timers and word is None:
        lines.append(f'REVIEW {target["name"]}: timer callbacks linked, dispatcher stack alignment not '
                     'established')
    elif timers and not word_moved(words, *word):
        failures += 1
        literal, top = word
        lines.append(f'FAIL timer callbacks start at sp = {top - 4:#x} (4 mod 8): no word moves the '
                     f'dispatcher stack literal {literal:#x} {top:#x} -> {top - 4:#x}')
    present = 'n/a' if word is None else ('present' if word_moved(words, *word) else 'absent')
    lines.append(f'stack gate: {failures} FAIL, {len(lines) - failures} REVIEW; timers linked '
                 f'{"yes" if timers else "no"}, dispatcher stack word {present}')
    return failures, lines


def build_report(target_id, directory, *, objdump=None, device_selector=None):
    """Inspect one linked build without changing its immutable Ninja output."""
    from decomp.tools.mod_sd_card_a7 import target_path
    from toolchains import arm_gnu
    directory = Path(directory)
    target = json.loads(target_path(target_id, device_selector).read_text())
    header = target.get('header')
    header_text = (ROOT / header).read_text() if header else ''
    if objdump is None:
        binary = arm_gnu.bin_directory(ROOT)
        if binary is None:
            raise ValueError('stack gate needs the pinned Arm GNU toolchain')
        objdump = binary / 'arm-none-eabi-objdump'
    elf = directory / 'mods.elf'
    disassembly = subprocess.run([str(objdump), '-d', str(elf)], check=True,
                                capture_output=True, text=True).stdout
    manifest = json.loads((directory / 'manifest.json').read_text())
    failures, lines = check(target, header_text, disassembly, manifest.get('words', []))
    return dict(failures=failures, reviews=len(qualified_sites(disassembly)), lines=lines,
                elf_sha256=hashlib.sha256(elf.read_bytes()).hexdigest())


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('target')
    parser.add_argument('elf')
    parser.add_argument('manifest')
    parser.add_argument('--objdump')
    args = parser.parse_args()
    from decomp.tools.mod_sd_card_a7 import target_path
    manifest = json.loads(Path(args.manifest).read_text())
    target = json.loads(target_path(args.target, manifest.get('device_selector')).read_text())
    header = target.get('header')
    header_text = (ROOT / header).read_text() if header else ''
    objdump = args.objdump or shutil.which('arm-none-eabi-objdump')
    if not objdump:
        sys.exit('arm-none-eabi-objdump not found; pass --objdump')
    disassembly = subprocess.run([objdump, '-d', args.elf], check=True, capture_output=True,
                                 text=True).stdout
    words = manifest.get('words', [])
    failures, lines = check(target, header_text, disassembly, words)
    print('\n'.join(lines))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
