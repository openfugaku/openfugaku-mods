#!/usr/bin/env python3
"""The C in gen/ -> arch/arm32/*.generated.S and dsp_kernel.generated.csv.

  .venv/bin/python decomp/mods/lib/fast-clarity/xp4/gen/generate.py            # write
  .venv/bin/python decomp/mods/lib/fast-clarity/xp4/gen/generate.py --check    # fail if a file differs from a fresh one
  .venv/bin/python decomp/mods/lib/fast-clarity/xp4/gen/generate.py --stamps   # the same question without the compiler

The assembly is what clang makes of the C, because that code ran on the camera: the mod compiler (GCC 7.3.1) makes other
code of the same C. The compiler is clang 21.1.8, the same on every host:

  mise install conda:clang@21.1.8      # beside the repository's own clang; FAST_CLARITY_CLANG names another copy

What happens between the C and the files:

1. The C sees plain numbers for what lies in other files (OTHERS). Three compilations with three sets of numbers show
   which MOVW/MOVT pairs hold such an address, and each pair gets the symbol. Any other difference stops the generator.
2. Unwind data and build attributes go, every section gets a name of ours, and names that other files use get the prefix
   FM_FastClarity.
3. One block of one function moves (MOVED), so that the bytes stay those that ran on the camera.

The DSP words are in gen/*.bin; the C gets them as numbers and the assembly holds them as .long, so a build needs neither
those files nor the compiler.

--stamps needs no compiler: every file names the digest of all inputs and of its own text, so a changed input that nobody
generated from, or a file changed by hand, is found on every host.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

SOURCE = Path(__file__).resolve().parent         # the builder compiles nothing in a directory named `gen`
OUT = SOURCE.parent / 'arch/arm32'
CLANG = '21.1.8'
PREFIX = 'FM_FastClarity'
WORK_BYTES = 0x62980                             # work.generated.S

# What the C gets as a number: macro -> (group, symbol, offset). Things of one group keep their distances in every set,
# because the compiler may reach one from the address of another.
OTHERS = {
    'FC_WORK': ('work', 'Work', 0),
    'FC_GUARD': ('guard', 'Guard', 0),
    'FC_ENGINE_JOB': ('words', 'PictureEngineJob', 0),
    'M3_REC': ('merge', 'Merge', 0), 'M3_READY': ('merge', 'Merge', 0x3C), 'M3_FILL': ('merge', 'Merge', 0x40),
    'G10_GATE': ('code', 'Gate', 0), 'G10_BAND': ('code', 'Band', 0x3EC),
    'G10_LEAVE': ('code', 'Leave', 0x624), 'G12_MAP': ('code', 'Map', 0x8A0),
}
# The three sets: where each group stands in for its place in the camera, which only the linker knows.
SETS = (
    dict(work=0x0093D4C0, merge=0x00A41110, code=0x00B39A14, guard=0x00C55624, words=0x00D60C98),
    dict(work=0x0949DA40, merge=0x07F0EEA8, code=0x06E097A0, guard=0x01D0FB64, words=0x04C0E0D8),
    dict(work=0x01D820C0, merge=0x0191FDB8, code=0x02A2A6C0, guard=0x00E40E90, words=0x04C4F510),
)
SIZES = dict(work=WORK_BYTES + 1, merge=0x48, guard=584, words=2925)      # `code`: only the four addresses themselves

EXPORTS = {
    'halo': dict(h14_recc='Records', h14_start='HaloStart', h12_mixed='Mixed', h14_dev='Development',
                 h14_first='FirstResize', h7_second='SecondResize', h7_s84='Stage84', h7_pass='Pass', h7_zero='Zero',
                 h7_mask='Mask', h12_clty='Curve', h7_blend='Blend', h17_s88='Stage88'),
    'guard': dict(g10_gate='Gate', g10_band='Band', g10_leave='Leave', g12_map='Map', cg_start='JobBegin', cg_clst='Job',
                  cg_wait='JobWait', cg='Guard', mm_new='PictureEngineJob'),
    'merge': dict(m3_at_wait='MergeAtWait', m3_at_lens='MergeAtLens', m3_at_window='MergeAtWindow',
                  m3_border='MergeBorder', m3='Merge'),
}
SECTION = dict(halo='halo', guard='guard', merge='merge3')
TITLE = {
    'halo': 'The halo of Clarity on the three free cores and the picture engine, and the stages around it: gen/halo.c',
    'guard': 'The guard of the DSP job, which program version runs, its start, its wait, its way back to stock: '
             'gen/guard.c',
    'merge': 'The hand-over between the lens stage and the job: gen/merge.c',
}
DSP_WORDS = ('g5_lz', 'g8_lz', 'gk_lz', 'mm_new')

# The code that ran on the camera came from Apple clang 21.0.0. The flags of flags.json, two places in halo.c and one in
# guard.c make clang 21.1.8 write the same instructions, but for the block that tests cg_no: Apple's compiler has it where
# it is reached, 21.1.8 behind its function with one branch more. It moves back.
MOVED = {'guard': PREFIX + 'Job'}

# The halo reaches two zeroed words of merge.c from the address of its record (M3_READY, M3_FILL), so they lie right
# behind the record and not in .bss.  file: bytes between the end of .data and the first of them
BEHIND_DATA = {'merge': 4}

DROP = re.compile(r'\t\.(fnstart|fnend|cantunwind|save|pad|setfp|movsp|personality|handlerdata|eabi_attribute|file|ident'
                  r'|addrsig\w*|globl|syntax|cpu|fpu)\b')
MOV = re.compile(r'\t(mov[wt])\t(\w+), #(\d+)$')


def find_clang():
    """The clang this generator needs, or None."""
    data = Path(os.environ.get('MISE_DATA_DIR') or Path.home() / '.local/share/mise')
    path = os.environ.get('FAST_CLARITY_CLANG') or data / 'installs/conda-clang' / CLANG / 'bin/clang'
    if not Path(path).is_file():
        return None
    version = subprocess.run([path, '--version'], capture_output=True, text=True, check=True).stdout.splitlines()[0]
    if not re.match(rf'clang version {re.escape(CLANG)}\b', version):
        raise SystemExit(f'{path} is "{version}", not clang {CLANG}: it makes other code')
    return str(path)


def inputs_digest():
    digest = hashlib.sha256()
    for path in (Path(__file__).resolve(), *sorted(p for p in SOURCE.iterdir() if p.suffix in ('.c', '.h', '.bin', '.json'))):
        digest.update(f'{path.name}\0{path.stat().st_size}\0'.encode() + path.read_bytes())
    return digest.hexdigest()


def compile_c(clang, name, where):
    """The listing of gen/NAME.c with every group of OTHERS at its place in `where`."""
    flags = json.loads((SOURCE / 'flags.json').read_text())[name + '.c']
    first = {group: offset for group, _, offset in reversed(OTHERS.values())}
    others = [f'-D{macro}={where[group] + offset - first[group]:#x}u' for macro, (group, _, offset) in OTHERS.items()]
    with tempfile.TemporaryDirectory() as directory:
        for words in DSP_WORDS:
            data = (SOURCE / f'{words}.bin').read_bytes()
            Path(directory, f'{words}.words').write_text(
                '\n'.join(f'{word:#010x}u,' for word, in struct.iter_unpack('<I', data)) + '\n')
        return subprocess.run([clang, '--no-default-config', *flags, *others, '-I', directory, '-S', SOURCE / f'{name}.c',
                               '-o', '-'], check=True, stdout=subprocess.PIPE, text=True).stdout.splitlines()


def symbol_of(values):
    """(symbol, offset) of an address that is values[k] in the listing of SETS[k], or None."""
    for group in SETS[0]:
        offsets = {value - where[group] for value, where in zip(values, SETS)}
        if len(offsets) != 1:
            continue
        offset, = offsets
        if group == 'code':
            names = [symbol for g, symbol, at in OTHERS.values() if g == group and at == offset]
            if names:
                return names[0], 0
        elif 0 <= offset < SIZES[group]:
            return next(symbol for g, symbol, _ in OTHERS.values() if g == group), offset
    return None


def relocate(listings, places):
    """The listings of the three sets -> one with symbols. `places` collects the parts of the work space it names."""
    if len({len(listing) for listing in listings}) != 1:
        raise SystemExit('the code depends on where its neighbours lie: the listings differ in length')
    first = listings[0]
    differ = [i for i in range(len(first)) if len({listing[i] for listing in listings}) > 1]
    for i in differ:
        if not all(MOV.match(listing[i]) for listing in listings):
            raise SystemExit(f'the code depends on where its neighbours lie: {[listing[i] for listing in listings]}')
    known, out = set(differ), list(first)

    def values(low, high):
        return [int(MOV.match(listing[low])[3]) | int(MOV.match(listing[high])[3]) << 16 for listing in listings]

    for i in differ:
        op, register, _ = MOV.match(first[i]).groups()
        partner, found = 'movt' if op == 'movw' else 'movw', None
        # The other half: the MOVT behind a MOVW, the MOVW before a MOVT, the nearest that makes sense in all listings.
        for j in (i + side * d for side in ((1, -1) if op == 'movw' else (-1, 1)) for d in range(1, 60)):
            other = MOV.match(first[j]) if j in known else None
            if other and other[1] == partner and other[2] == register:
                found = symbol_of(values(i, j) if op == 'movw' else values(j, i))
                if found:
                    break
        if not found:
            raise SystemExit(f'line {i + 1}: {first[i].strip()}: no symbol for this address')
        symbol, offset = found
        if symbol == 'Work' and offset:           # GNU as takes 15 bits behind a name, so each place has its own
            symbol, offset = f'Work{offset:05x}', 0
            places.add(symbol)
        name = f'{PREFIX}{symbol}+{offset:#x}' if offset else PREFIX + symbol
        out[i] = f"\t{op}\t{register}, #:{'lower' if op == 'movw' else 'upper'}16:({name})"
    return out


def zeroed(name, variables):
    """The zeroed variables as one piece in a section of our name."""
    if name in BEHIND_DATA:
        head = f'\t.pushsection .data.fast_clarity_{SECTION[name]}, "aw", %progbits\n\t.space {BEHIND_DATA[name]}\n'
    else:
        head = f'\t.pushsection .bss.fast_clarity_{SECTION[name]}, "aw", %nobits\n'
    return head + ''.join(f'\t.balign {align}\n{symbol}:\n\t.space {size}\n' for symbol, size, align in variables
                          ) + '\t.popsection\n'


def tidy(name, lines):
    """clang's listing -> what GNU as takes: one section of each kind, no unwind data, our names."""
    out = []
    for line in lines:
        if DROP.match(line) or '.note.GNU-stack' in line:
            continue
        line = re.sub(r'\s+@ (--|=>|@|%|in Loop|Parent|Child|This).*$|\s+@ @\S+$', '', line)
        if re.match(r'@ %bb', line) or re.match(r'\s*@ (=>|Child|Parent|This)', line) or not line.strip():
            continue
        section = re.match(r'\t\.(?:section\t)?(\.?text|\.?data|\.?rodata[\w.]*)\b(.*)$', line)
        if section and (line.startswith('\t.section') or section[2] == ''):
            kind = section[1].lstrip('.')
            flags = {'text': '"ax"', 'data': '"aw"'}.get(kind, '"a"')
            line = f'\t.section .{kind[:6]}.fast_clarity_{SECTION[name]}{kind[6:]}, {flags}, %progbits'
        out.append(line)
    text = '\n'.join(out) + '\n'
    common = re.compile(r'\t\.comm\t([\w.]+),(\d+),(\d+)\n')
    variables = common.findall(text)
    text = re.sub(r'\t\.local\t\S+\n', '', text)
    if variables:                                 # all where the first one stood: the sections keep clang's order
        text = common.sub('', common.sub(lambda _: zeroed(name, variables), text, count=1))
    for old, new in EXPORTS[name].items():
        text, count = re.subn(rf'(?<![\w.]){old}(?![\w.])', PREFIX + new, text)
        if not count:
            raise SystemExit(f'{name}: no {old}')
    return text


def move(text, function):
    """MOVED: `beq X; Y: ... X: BLOCK; b Y` -> `bne Y; BLOCK; Y: ...`."""
    begin, end = text.index(f'\n{function}:\n'), text.index(f'\t.size\t{function},')
    body, count = re.subn(r'\tbeq\t(\.LBB\w+)\n(\.LBB\w+):\n((?:.*\n)*?)\1:\n((?:\t(?!b\t).*\n){1,4})\tb\t\2\n',
                          r'\tbne\t\2\n\4\2:\n\3', text[begin:end])
    if count != 1:
        raise SystemExit(f'{function}: {count} blocks to move, not 1')
    return text[:begin] + body + text[end:]


def stamped(comment, title, body):
    """The file's text: title, digests, body."""
    lines = [title, 'Generated by generate.py: do not edit by hand.', f'Inputs: sha256 {inputs_digest()}',
             f'Text below: sha256 {hashlib.sha256(body.encode()).hexdigest()}']
    return ''.join(f'{comment} {line}\n' for line in lines) + '\n' + body


def assembly(clang):
    head = '\t.syntax unified\n\t.cpu cortex-a7\n'
    places, files = set(), {}
    for name in EXPORTS:
        body = tidy(name, relocate([compile_c(clang, name, where) for where in SETS], places))
        if name in MOVED:
            body = move(body, MOVED[name])
        names = ''.join(f'\t.globl\t{PREFIX}{new}\n' for new in EXPORTS[name].values())
        files[f'{name}.generated.S'] = stamped('@', TITLE[name], f'{head}\t.arm\n{names}{body}')
    at, body = 0, [f'\t.globl\t{PREFIX}Work', f'{PREFIX}Work:']
    for place in sorted(places):
        offset = int(place[4:], 16)
        body += [*([f'\t.space\t{offset - at:#x}'] if offset > at else []), f'\t.globl\t{PREFIX}{place}', f'{PREFIX}{place}:']
        at = offset
    files['work.generated.S'] = stamped(
        '@', f'The work space, {WORK_BYTES:#x} bytes in the bulk zero region: lanes, job, stacks of the three workers, '
        'tables, kept from photo to photo. It begins on a page; its first 0x5C0 bytes are not used.',
        f'{head}\t.section .x70mod.data_region_late.fast_clarity, "aw", %nobits\n\t.balign 4096\n' + '\n'.join(body)
        + f'\n\t.space\t{WORK_BYTES - at:#x}\n')
    return files


def kernel_words():
    """gen/program7_kernel.bin: per word its address, the stock word and ours, each 32 bits little endian."""
    return list(struct.iter_unpack('<III', (SOURCE / 'program7_kernel.bin').read_bytes()))


def kernel():
    """Only the replacement words travel with the source."""
    words = kernel_words()
    rows = ''.join(f'{at:#010x},{new:#010x}\n' for at, _, new in words)
    return {'dsp_kernel.generated.csv': stamped('#', 'DSP program 7: address,replacement', rows)}


def stale_stamps():
    """Names of files whose inputs or text changed since they were generated. Needs no compiler."""
    stale, digest = [], inputs_digest()
    for name in (*(f'{name}.generated.S' for name in (*EXPORTS, 'work')), 'dsp_kernel.generated.csv'):
        head, _, body = (OUT / name).read_text().partition('\n\n')
        if (f'Inputs: sha256 {digest}' not in head
                or f'Text below: sha256 {hashlib.sha256(body.encode()).hexdigest()}' not in head):
            stale.append(name)
    return stale + [name for name, text in kernel().items() if (OUT / name).read_text() != text and name not in stale]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--check', action='store_true', help='compare the checked-in files with fresh ones')
    parser.add_argument('--stamps', action='store_true', help='compare the digests only; needs no compiler')
    args = parser.parse_args(argv)
    if args.stamps:
        stale = stale_stamps()
    else:
        clang = find_clang()
        if clang is None:
            raise SystemExit(f'clang {CLANG} is missing: mise install conda:clang@{CLANG}')
        files = {**assembly(clang), **kernel()}
        if not args.check:
            for name, text in files.items():
                (OUT / name).write_text(text)
            return
        kept = {name: (OUT / name).read_text() if (OUT / name).is_file() else '' for name in files}
        stale = [name for name, text in files.items() if kept[name] != text]
        code = [name for name in stale if kept[name].partition('\n\n')[2] != files[name].partition('\n\n')[2]]
        if stale:
            print(f'other code: {", ".join(code) or "none, only the digests differ"}')
    if stale:
        raise SystemExit(f'{", ".join(stale)} not up to date: run generate.py')


if __name__ == '__main__':
    main()
