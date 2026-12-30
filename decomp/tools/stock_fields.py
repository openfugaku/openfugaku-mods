"""Stock structure offsets a linked ARM32 mod image uses, checked per body.

decomp/app's headers describe X70 1.10. A field offset taken from them is
right on another body only where that body's stock code uses the same field
at the same offset. For each body the evidence file lists the (symbol,
offset) pairs its stock code proves: the same instruction of an identical
or independently confirmed X70 pair addresses the same symbol, and records
both offsets
(`python -m decomp.tools.stock_fields evidence FIRMWARE` regenerates it).

A linked mods.elf keeps its relocations (--emit-relocs). Each movw/movt pair
or literal load of a stock data symbol is followed to the loads, stores and
address arithmetic that use it, giving (symbol, offset). On a body other than
X70 1.10 an access passes when the body's evidence has the same offset for
the same X70 field, when a checked target fact names the symbol and offset
(`"symbol"` in a target-facts document), or when the code is selected for
that body only (a mod whose `targets` is that body, a library its
`target_libs` select, `target_sources` or a firmware-id directory). Other
accesses fail the build unless the shrinking list
decomp/mods/ratchets/stock-field-offsets.txt holds them
(`FIRMWARE OWNER SYMBOL+OFFSET`); remove a line once its access is gone. A line
never excuses an X70 offset whose field the body's stock code keeps elsewhere.

Not seen: offsets into structures reached through a pointer, and stock
addresses formed from more than one symbol. Shared code must not take a
decomp/app structure through a pointer on bodies other than X70 1.10.
"""
from __future__ import annotations

import bisect
import json
import struct
from collections import defaultdict
from pathlib import Path

from decomp.tools.mod_pinned_firmware import firmware_scope
from tools import stock_facts

ROOT = Path(__file__).resolve().parents[2]
REFERENCE = 'x70-110'
RATCHET = ROOT / 'decomp/mods/ratchets/stock-field-offsets.txt'
NAME = 'stock-fields.generated.json'
FOLLOW_WORDS = 12


def evidence_path(firmware):
    return stock_facts.ledger_file(firmware, NAME)


def symbol_map(firmware):
    """The pairs of the X70's names with this body's, which only the checkout that has them can read."""
    return stock_facts.private_ledger(firmware) / 'mod-symbols.tsv'


def _imm16(word):
    return (word >> 4 & 0xf000) | (word & 0xfff)


def _signed(word, value):
    return value if word >> 23 & 1 else -value


def follow(words, index, register, symbol, offset, begin=None, *, formed=False):
    """(index, symbol, offset) of each field the base register addresses, from words[index + 1].

    Offset registers loaded from words[begin] on (the base's first instruction) count.
    `formed` adds the addresses the code computes without using them here (one it passes on)."""
    regs, immediates, found = {register: offset}, {}, []
    for i in range(index - 1 if begin is None else begin, index):
        if words[i] & 0x0ff00000 == 0x03000000 and words[i] >> 12 & 15 != register:
            immediates[words[i] >> 12 & 15] = _imm16(words[i])
    for i in range(index + 1, min(index + 1 + FOLLOW_WORDS, len(words))):
        w = words[i]
        rd, rn = w >> 12 & 15, w >> 16 & 15
        if w & 0x0ff00000 == 0x03000000:  # movw rd, #imm16: an offset register
            immediates[rd] = _imm16(w)
            regs.pop(rd, None)
            continue
        if rn in regs:
            base = regs[rn]
            if w & 0x0e000000 == 0x04000000:  # ldr/str/ldrb/strb [rn, #imm12]
                found.append((i, symbol, base + _signed(w, w & 0xfff)))
            elif w & 0x0e400090 == 0x00400090:  # ldrh/strh/ldrd/strd [rn, #imm8]
                found.append((i, symbol, base + _signed(w, (w >> 4 & 0xf0) | (w & 0xf))))
            elif w & 0x0e000010 == 0x06000000 and (w & 15) in immediates:  # ldr/str [rn, rm]
                found.append((i, symbol, base + immediates[w & 15]))
            elif w & 0x0fe00000 == 0x00800000 and (w & 15) in immediates:  # add rd, rn, rm
                regs[rd] = base + immediates[w & 15]
                if formed:
                    found.append((i, symbol, regs[rd]))
                continue
            elif w & 0x0fe00000 == 0x02800000:  # add rd, rn, #imm
                rotate, value = (w >> 8 & 15) * 2, w & 0xff
                regs[rd] = base + ((value >> rotate | value << (32 - rotate)) & 0xffffffff)
                if formed:
                    found.append((i, symbol, regs[rd]))
                continue
        if w & 0x0e000000 == 0x0a000000 or w & 0x0ffffff0 == 0x012fff10:  # b, bl, bx
            break
        if w & 0xfe108000 == 0xe8108000:  # pop {..., pc}: the words after a return are data
            break
        if rd in regs and not (w & 0x0e000000 == 0x04000000 and not w >> 20 & 1):
            regs.pop(rd)
    return found


def stock_accesses(words, start, bases, read_word):
    """Fields addressed off a stock symbol's exact address, in raw stock code."""
    found, low = [], {}
    for i, w in enumerate(words):
        rd = w >> 12 & 15
        value, begin = None, None
        if w & 0x0ff00000 == 0x03000000:
            low[rd] = (_imm16(w), i)
        elif w & 0x0ff00000 == 0x03400000 and rd in low:
            value, begin = low.pop(rd)
            value |= _imm16(w) << 16
        elif w & 0x0f7f0000 == 0x051f0000:  # ldr rd, [pc, #imm]
            value = read_word(start + 4 * i + 8 + _signed(w, w & 0xfff))
        if value in bases:
            found += follow(words, i, rd, bases[value], 0, begin, formed=True)
    return found


def functions(data):
    """Instruction address -> name of the linked mods.elf function holding it."""
    from io import BytesIO
    from elftools.elf.elffile import ELFFile
    spans = sorted((s['st_value'] & ~1, s['st_value'] + s['st_size'], s.name)
                   for s in ELFFile(BytesIO(data)).get_section_by_name('.symtab').iter_symbols()
                   if s['st_info']['type'] == 'STT_FUNC' and s['st_size'])
    starts = [span[0] for span in spans]

    def name(address):
        i = bisect.bisect_right(starts, address) - 1
        return spans[i][2] if i >= 0 and address < spans[i][1] else f'{address:#010x}'
    return name


def image_accesses(data):
    """{(symbol, offset): [instruction address]} of the stock data symbols in a linked mods.elf."""
    from io import BytesIO
    from elftools.elf.elffile import ELFFile
    elf = ELFFile(BytesIO(data))
    symbols = list(elf.get_section_by_name('.symtab').iter_symbols())
    stock = {i: s for i, s in enumerate(symbols) if s['st_shndx'] == 'SHN_ABS' and s.name
             and s['st_info']['type'] in ('STT_NOTYPE', 'STT_OBJECT')}
    found = defaultdict(list)
    for section in elf.iter_sections():
        if section['sh_type'] != 'SHT_REL' or not section.name.startswith('.rel.text'):
            continue
        text = elf.get_section(section['sh_info'])
        base, raw = text['sh_addr'], text.data()
        words = struct.unpack(f'<{len(raw) // 4}I', raw[:len(raw) // 4 * 4])
        index = lambda address: (address - base) // 4
        loads = defaultdict(list)
        for i, w in enumerate(words):
            if w & 0x0f7f0000 == 0x051f0000:
                loads[index(base + 4 * i + 8 + _signed(w, w & 0xfff))].append(i)
        low = {}
        for rel in section.iter_relocations():
            symbol = stock.get(rel['r_info_sym'])
            kind, at = rel['r_info_type'], index(rel['r_offset'])
            if symbol is None or not 0 <= at < len(words):
                continue
            rd = words[at] >> 12 & 15
            starts = []
            if kind == 43:  # R_ARM_MOVW_ABS_NC
                low[symbol.name, rd] = at
            elif kind == 44 and (symbol.name, rd) in low:  # R_ARM_MOVT_ABS
                first = low.pop((symbol.name, rd))
                starts.append((at, rd, (_imm16(words[first]) | _imm16(words[at]) << 16) - symbol['st_value'], first))
            elif kind == 2:  # R_ARM_ABS32 in a literal pool
                starts += [(i, words[i] >> 12 & 15, words[at] - symbol['st_value'], None) for i in loads[at]]
            for i, register, offset, begin in starts:
                if offset:
                    found[symbol.name, offset & 0xffffffff].append(base + 4 * i)
                for j, name, field in follow(words, i, register, symbol.name, offset, begin):
                    found[name, field & 0xffffffff].append(base + 4 * j)
    return found


def _owners(placements):
    ranges = sorted((p.address, p.address + p.size, p.owner, p.file) for p in placements)
    starts = [r[0] for r in ranges]

    def owner(address):
        i = bisect.bisect_right(starts, address) - 1
        return ranges[i][2:] if i >= 0 and address < ranges[i][1] else (None, None)
    return owner


def data_symbols(firmware):
    """{name: (canonical name, X70 1.10 address, firmware address)} of `firmware`'s paired stock data symbols.

    Aliases at one address pair share the canonical name: the plainest of them.
    """
    rows = {}
    for line in symbol_map(firmware).read_text().splitlines():
        cells = line.split('\t')
        if len(cells) > 4 and cells[3] == 'data' and cells[1] and cells[2]:
            rows[cells[0]] = (int(cells[1], 16), int(cells[2], 16))
    names = defaultdict(list)
    for name, pair in rows.items():
        names[pair].append(name)
    canonical = {pair: min(group, key=plain) for pair, group in names.items()}
    return {name: (canonical[pair], *pair) for name, pair in rows.items()}


def plain(name):
    """Sorts the plainest of a symbol's aliases first."""
    return ':' in name, name.startswith(('g_', 'DAT_')), name


def canonical_names(firmware):
    """{name: canonical name}; published evidence lists the aliases of the symbols it covers."""
    if stock_facts.selected() is not None:
        return json.loads(evidence_path(firmware).read_text())['aliases']
    return {name: canonical for name, (canonical, *_) in data_symbols(firmware).items()}


def publish(document, listed, publishable):
    """The evidence for the symbols with a name in `listed`: their aliases and both offsets of each field.
    A symbol keeps its canonical name, which the ratchet uses, when `publishable` accepts that name."""
    groups = defaultdict(list)
    for name, (canonical, *_) in data_symbols(document['firmware']).items():
        if name in listed:
            groups[canonical].append(name)
    names = {canonical: canonical if publishable(canonical) else min(group, key=plain)
             for canonical, group in groups.items()}
    fields = sorted([names[symbol], offset, reference] for symbol, offset, reference, *_ in document['fields']
                    if symbol in names)
    covered = {row[0] for row in fields}
    aliases = {name: names[canonical] for canonical, group in groups.items() if names[canonical] in covered
               for name in group if name != names[canonical]}
    return dict(firmware=document['firmware'], reference=document['reference'],
                columns=['symbol', 'offset', 'reference_offset'], aliases=dict(sorted(aliases.items())), fields=fields)


def target_fact_fields(firmware):
    """(symbol, offset) of the checked target facts that name a stock symbol."""
    fields = set()
    for path in (ROOT / 'decomp/mods').rglob(f'target-facts/{firmware}.json'):
        for fact in json.loads(path.read_text()).get('facts', {}).values():
            if isinstance(fact, dict) and fact.get('symbol'):
                fields.add((fact['symbol'], fact['value']))
    return fields


def load_evidence(firmware):
    path = evidence_path(firmware)
    if not path.is_file():
        return None
    fields = defaultdict(set)
    for symbol, offset, reference, *_ in json.loads(path.read_text())['fields']:
        fields[symbol, offset].add(reference)
    return fields


def moved_fields(evidence):
    """{(symbol, X70 1.10 offset): this body's offsets} of the fields its stock code keeps elsewhere."""
    kept = defaultdict(set)
    for (symbol, offset), references in evidence.items():
        for reference in references:
            kept[symbol, reference].add(offset)
    return {field: offsets for field, offsets in kept.items() if field[1] not in offsets}


def layout_field_offsets(fields):
    """(symbol, offset) of the target's reviewed layout fields (mod_layout.load's fields).

    A located field names no base; it keeps the X70 1.10 field's base symbol."""
    reference = json.loads(stock_facts.ledger_file(REFERENCE, 'mod-layout.json').read_text())['fields']
    named = reference.items() if isinstance(reference, dict) else ((field['name'], field) for field in reference)
    bases = {name: field.get('base_symbol') for name, field in named}
    found = set()
    for name, field in fields.items():
        base = field.get('base_symbol') or bases.get(name)
        if field.get('status') == 'reviewed' and base and 'OFFSET' in field['constants']:
            found.add((base, field['constants']['OFFSET']))
    return found


def body_owners(target, firmware, items, libraries):
    """Owners of the linked code selected for this one body: a mod whose `targets` is
    [target], a library only `target_libs[target]` selects, or one under a firmware-id directory."""
    selections = defaultdict(set)

    def visit(node):
        if isinstance(node, dict):
            for key, value in node.items():
                if key == 'target_libs' and isinstance(value, dict):
                    for name, libs in value.items():
                        for lib in libs:
                            selections[lib].add(name)
                else:
                    visit(value)
    for path in (ROOT / 'decomp/mods/lib').rglob('lib.json'):
        visit(json.loads(path.read_text()))
    owners = {item['name'] for item in items if firmware_scope(item['meta']) == [target]}
    for library in libraries:
        name = library['library']
        if selections.get(name) == {target} or firmware in Path(name).parts:
            owners.add(library['name'])
    return owners


def check(data, placements, firmware, body_owners, layout_fields=(), aliases=None):
    """Messages for the stock field accesses that fail on `firmware`; [] where they all pass.

    `aliases` maps a library alias to the stock symbol it names."""
    if firmware == REFERENCE:
        return []
    evidence = load_evidence(firmware)
    if evidence is None:
        return []
    names = canonical_names(firmware)
    aliases = aliases or {}

    def canonical(name):
        name = aliases.get(name, name)
        return names.get(name, name)
    facts = {(canonical(symbol), offset) for symbol, offset in (*target_fact_fields(firmware), *layout_fields)}
    accepted = {line.split(' ', 1)[1] for line in RATCHET.read_text().splitlines()
                if line.startswith(firmware + ' ')} if RATCHET.is_file() else set()
    moved = moved_fields(evidence)
    owner_of, errors = _owners(placements), []
    accesses = defaultdict(list)
    for (name, offset), sites in image_accesses(data).items():
        accesses[canonical(name), offset] += sites
    function = functions(data)
    for (symbol, offset), sites in sorted(accesses.items()):
        if offset in evidence.get((symbol, offset), ()) or (symbol, offset) in facts:
            continue
        users = defaultdict(set)
        for site in sites:
            users[owner_of(site)].add(function(site))
        for (owner, file), names in sorted(users.items(), key=str):
            if owner in body_owners:
                continue
            if f'{owner} {symbol}+{offset:#x}' in accepted and (symbol, offset) not in moved:
                continue
            proven = sorted(evidence.get((symbol, offset), ()))
            errors.append(
                f'{owner or "mods.elf"} ({", ".join(sorted(names))}): stock {symbol}+{offset:#x} has no {firmware} '
                f'evidence for that X70 1.10 field' + (f" ({firmware}'s stock code uses +{offset:#x} for X70's "
                                                         + ', '.join(f'+{r:#x}' for r in proven) + ')' if proven else '')
                + f'. Use a checked target fact naming the symbol, a layout field, or code selected for {firmware} '
                f'only. If {firmware}\'s stock code uses this field here, regenerate its evidence: '
                f'python -m decomp.tools.stock_fields evidence {firmware}.')
    return errors


def generate_evidence(firmware):
    """The evidence document text: (symbol, offset) pairs `firmware`'s stock code proves against X70 1.10's."""
    from tools import firmware_registry as registry
    from tools.bringup import binding_evidence
    entry = registry.load(firmware)

    def reader(spans):
        starts = [base for base, _ in spans]

        def words(address, count):
            i = bisect.bisect_right(starts, address) - 1
            if i < 0: return None
            base, data = spans[i]
            if address + 4 * count > base + len(data): return None
            return struct.unpack_from(f'<{count}I', data, address - base)
        return words
    main = registry.mapped_regions(entry)
    read, own_read = reader(registry.mapped_regions(registry.load(REFERENCE))), {'main': reader(main)}
    # A pair whose code differs somewhere counts once independent evidence confirms it (binding_evidence);
    # with bodies of one length its instructions line up, and a field that moved shows both offsets.
    confirmed = {(int(row['x70_address'], 0), row['other_unit'], int(row['other_address'], 0))
                 for row in binding_evidence.read(entry).values()
                 if row['verdict'] == 'confirmed' and row['detail']['size'] == row['detail']['target_size']}
    pairs, data_units = [], {}
    for line in symbol_map(firmware).read_text().splitlines():
        cells = line.split('\t')
        # An overlay shares its addresses with others, so a row names the image it is in.
        unit = cells[12] if len(cells) > 12 and cells[12] else 'main'
        if len(cells) > 3 and cells[3] == 'data':
            data_units[cells[0]] = unit
        if len(cells) > 6 and cells[3] == 'function' and cells[1] and cells[2] and (
                cells[4] in ('identical', 'same-code')
                or (int(cells[1], 16), unit, int(cells[2], 16)) in confirmed):
            reference, address = int(cells[1], 16), int(cells[2], 16)
            spans = json.loads(cells[6] or '[]')
            length = sum(end - start for start, end in spans) // 4 if spans else 128
            pairs.append((reference, address, min(max(length, 1), 2048), unit))
    for unit in {row[3] for row in pairs} - {'main'}:
        spans = [*main, *registry.mapped_regions(entry, unit)]
        own_read[unit] = reader(sorted(spans, key=lambda span: span[0]))
    symbols = {canonical: (a, b) for canonical, a, b in data_symbols(firmware).values()}
    ref_bases = {a: name for name, (a, _) in symbols.items()}
    own_bases = {unit: {b: name for name, (_, b) in symbols.items() if data_units.get(name, 'main') in ('main', unit)}
                 for unit in own_read}

    def word(words):
        return lambda address: (words(address, 1) or (None,))[0]
    fields = {}
    for reference, address, length, unit in pairs:
        ref_words, words = read(reference, length), own_read[unit](address, length)
        if not ref_words or not words:
            continue
        ref = stock_accesses(ref_words, reference, ref_bases, word(read))
        if not ref:
            continue
        own = stock_accesses(words, address, own_bases[unit], word(own_read[unit]))
        if [(i, name) for i, name, _ in own] != [(i, name) for i, name, _ in ref]:
            continue  # the bodies' code differs here; its instructions do not line up
        for (i, name, ref_offset), (_, _, offset) in zip(ref, own):
            key = (name, offset & 0xffffffff, ref_offset & 0xffffffff)
            fields.setdefault(key, (reference + 4 * i, address + 4 * i))
    rows = [[name, offset, ref_offset, f'{a:#010x}', f'{b:#010x}'] for (name, offset, ref_offset), (a, b) in sorted(fields.items())]
    document = dict(firmware=firmware, reference=REFERENCE,
                    generator='python -m decomp.tools.stock_fields evidence ' + firmware,
                    columns=['symbol', 'offset', 'reference_offset', 'reference_instruction', 'instruction'],
                    fields=rows)
    text = '{\n' + ',\n'.join(f' {json.dumps(k)}: {json.dumps(v)}' for k, v in document.items() if k != 'fields')
    return text + ',\n "fields": [\n' + ',\n'.join('  ' + json.dumps(row) for row in rows) + '\n ]\n}\n'


def evidence_firmwares():
    return stock_facts.firmwares_with(NAME)


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('evidence', help='regenerate a body\'s evidence').add_argument('firmware')
    report = commands.add_parser('report', help='check a linked mods.elf as if built for a body')
    report.add_argument('elf', type=Path)
    report.add_argument('firmware')
    args = parser.parse_args(argv)
    if args.command == 'evidence':
        evidence_path(args.firmware).write_text(generate_evidence(args.firmware))
        print(evidence_path(args.firmware).relative_to(ROOT))
        return 0
    from decomp.tools import mod_footprint
    map_file = args.elf.with_name('mods.map')
    placements = mod_footprint.footprint(map_file.read_text(), {}, args.elf.read_bytes()).placements \
        if map_file.is_file() else []
    from decomp.tools import mod_layout
    target = json.loads((ROOT / 'decomp/mods/targets' / f'{args.firmware}.json').read_text())
    _, fields = mod_layout.load(target)
    errors = check(args.elf.read_bytes(), placements, args.firmware, set(), layout_field_offsets(fields))
    print('\n'.join(errors) or 'no failing stock field accesses')
    return 1 if errors else 0


if __name__ == '__main__':
    raise SystemExit(main())
