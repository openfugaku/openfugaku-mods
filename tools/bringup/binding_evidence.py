"""Independent evidence that an X70-named stock function is bound to the right target function.

A located binding's grade says how its body was paired (identical bytes, the
same normalized code, a shared call site, or a weak shape match). Stock words
checked at build time prove bytes, not which function they belong to. This
module tests each `call-site` and `weak` function row of a body's published
`mod_symbols` fact against evidence the pairing did not use, through anchors
whose bodies are byte-identical (or the same normalized code) on both firmwares:

- callees: every anchored callee of the X70 body is called by the target body;
- fingerprint: no other target function in the unit has that anchored callee
  sequence, or, among same-sequence twins, the binding keeps the X70 twins'
  address order (functions keep their source order within a unit);
- pointers: anchored functions that load the X70 address from a literal pool
  load the target address at the same literal ordinal;
- strings: string literals both bodies load;
- callers: anchored callers' twins call the target at the paired call ordinal.

- same bytes: the two bodies are byte-identical (relative branches included)
  and no other function in the target unit has those bytes;
- size: the bodies have the same length (supporting only).

`confirmed` needs two signals, at least one of same bytes, callees, pointers
or strings (the call-site grade already uses callers). `contradicted` means an anchored caller, pointer
user or callee set points elsewhere. Everything else is `insufficient`.

The result is written to `binding-evidence.generated.json` in the
firmware's symbol directory with the SHA-256 of both bodies, so a changed body invalidates its row. The
symbol resolver reads it (`symbol_resolution.Resolver.reviewed`): a confirmed
row raises a `weak` match to `call-site` and records the signals on the
published row; a contradicted row refuses the candidate.

    python -m tools.bringup.binding_evidence generate xe2s-111
    python -m tools.bringup.binding_evidence check xe2s-111
    python -m tools.bringup.binding_evidence show xe2s-111 NAME...
    python -m tools.bringup.binding_evidence publish xe2s-111 [NAME...]

This is static analysis; it never executes firmware.
"""
from __future__ import annotations

import argparse
import collections
import csv
import hashlib
import json
import struct
import sys
from pathlib import Path

from decomp.tools import stock_code
from decomp.tools.binding_grades import EVIDENCE as FILE_NAME, EVIDENCE_SCHEMA as SCHEMA, read_evidence as read
from tools import firmware_registry as registry

STRONG = ('identical', 'same-code')
CHECKED = ('call-site', 'weak')
REFERENCE = 'x70-110'
# Signals the pairing grade did not use. Callers (the call-site grade's own
# evidence) and an equal body size only support a primary signal.
PRIMARY = ('same-bytes', 'callees', 'pointers', 'strings')


def path(entry) -> Path:
    return registry.path(entry, 'ledger') / FILE_NAME


def a32_branch(word: int, site: int):
    """('call' | 'jump', target) for an A32 B, BL or BLX immediate, else (None, None)."""
    if word >> 25 == 0b1111101:  # BLX immediate: Thumb target, H bit selects the halfword
        immediate = word & 0xffffff
        if immediate & 0x800000:
            immediate -= 1 << 24
        return 'call', (site + 8 + immediate * 4 + (((word >> 24) & 1) << 1)) | 1
    if word >> 28 == 0xf:
        return None, None
    operation = (word >> 24) & 0xf
    if operation in (0xa, 0xb):
        immediate = word & 0xffffff
        if immediate & 0x800000:
            immediate -= 1 << 24
        return ('call' if operation == 0xb else 'jump'), site + 8 + immediate * 4
    return None, None


def literal_address(word: int, site: int):
    """The pool address an A32 `LDR Rd, [pc, #imm]` reads, else None."""
    if word & 0x0f7f0000 != 0x051f0000:
        return None
    offset = word & 0xfff
    return site + 8 + (offset if word & 0x00800000 else -offset)


class Graph:
    """Direct calls, tail jumps and literal-pool words of every function in one mapped unit."""

    def __init__(self, functions: dict, read):
        self.functions, self.read = functions, read
        self.callees: dict[int, list[int]] = {}
        self.literals: dict[int, list[int]] = {}
        self.callers: dict[int, set[int]] = collections.defaultdict(set)
        self._pointer_users = None
        for entry, ranges in functions.items():
            calls, literals = [], []
            for low, high in ranges:
                try:
                    data = read(low, high - low)
                except ValueError:
                    continue
                for index, (word,) in enumerate(struct.iter_unpack('<I', data[:len(data) & ~3])):
                    site = low + 4 * index
                    kind, target = a32_branch(word, site)
                    if kind == 'call' or (kind == 'jump' and word >> 28 == 0xe
                                          and not any(a <= target < b for a, b in ranges)):
                        calls.append(target)
                        self.callers[target].add(entry)
                    pool = literal_address(word, site)
                    if pool is not None:
                        try:
                            literals.append(int.from_bytes(read(pool, 4), 'little'))
                        except ValueError:
                            pass
            self.callees[entry], self.literals[entry] = calls, literals

    def pointer_users(self, address: int):
        if self._pointer_users is None:
            users = collections.defaultdict(set)
            for entry, values in self.literals.items():
                for value in values:
                    users[value & ~1].add(entry)
            self._pointer_users = users
        return self._pointer_users.get(address, ())

    def string(self, address: int):
        try:
            data = self.read(address, 64)
        except ValueError:
            return None
        end = data.find(b'\0')
        text = data[:end] if end >= 4 else b''
        if text and all(32 <= c < 127 or c in (9, 10) for c in text):
            return text.decode()
        return None

    def strings(self, entry: int):
        return [s for s in (self.string(v) for v in self.literals.get(entry, ())) if s]

    def body(self, entry: int) -> bytes:
        return b''.join(self.read(low, high - low) for low, high in self.functions.get(entry, ()))

    def same_body_count(self, data: bytes) -> int:
        """How many functions in the unit have exactly these body bytes."""
        if not hasattr(self, '_bodies'):
            counts = collections.Counter()
            for entry in self.functions:
                try:
                    counts[hashlib.sha256(self.body(entry)).digest()] += 1
                except ValueError:
                    pass
            self._bodies = counts
        return self._bodies[hashlib.sha256(data).digest()]

    def size(self, entry: int) -> int:
        return sum(high - low for low, high in self.functions.get(entry, ()))

    def sequence_matches(self, pattern):
        """Functions whose callee sequence has the pattern's length and agrees at every anchored slot."""
        anchored = [target for target in pattern if target is not None]
        if not anchored:
            return []
        pool = set.intersection(*(set(self.callers.get(target, ())) for target in anchored))
        return sorted(entry for entry in pool
                      if len(self.callees.get(entry, ())) == len(pattern)
                      and all(want is None or self.callees[entry][k] == want for k, want in enumerate(pattern)))


def twin_rank(graph: Graph, entry: int, sequence) -> tuple[int, int] | None:
    """(rank, count) of entry among functions with exactly this callee sequence."""
    if not sequence:
        return None
    twins = graph.sequence_matches(list(sequence))
    return (twins.index(entry), len(twins)) if entry in twins else None


def evidence(name, reference, target, unit, source: Graph, targets: dict, anchors: dict) -> dict:
    """Signals for one binding, through anchors other than the binding itself."""
    anchors = {k: v for k, v in anchors.items() if k != reference}
    graph = targets[unit]
    callees, target_callees = source.callees.get(reference, []), graph.callees.get(target, [])
    remaining = collections.Counter(target_callees)
    pattern = []
    for callee in callees:
        mapped = anchors.get(callee)
        pattern.append(mapped[1] if mapped and mapped[0] in (unit, 'main') else None)
    anchored = [p for p in pattern if p is not None]
    matched = 0
    for want in anchored:
        if remaining[want]:
            remaining[want] -= 1
            matched += 1
    fingerprint = None
    if len(anchored) >= 2 and matched == len(anchored) and len(callees) == len(target_callees):
        hits = graph.sequence_matches(pattern)
        if hits == [target]:
            fingerprint = 'unique'
        elif target in hits:
            rank = twin_rank(source, reference, callees)
            if rank is not None and rank == (hits.index(target), len(hits)):
                fingerprint = 'twin-rank'
            else:
                fingerprint = 'twins:' + ','.join(f'{h:#x}' for h in hits[:6])
    callers = collections.Counter()
    for caller in sorted(source.callers.get(reference, ())):
        if caller not in anchors or anchors[caller][0] not in targets:
            continue
        twin_unit, twin = anchors[caller]
        left, right = source.callees.get(caller, []), targets[twin_unit].callees.get(twin, [])
        if len(left) != len(right):
            callers['shape-differs'] += 1
            continue
        for k, callee in enumerate(left):
            if callee == reference:
                callers[right[k]] += 1
    pointers = collections.Counter()
    for user in sorted(source.pointer_users(reference)):
        if user not in anchors or anchors[user][0] not in targets:
            continue
        twin_unit, twin = anchors[user]
        left, right = source.literals.get(user, []), targets[twin_unit].literals.get(twin, [])
        if len(left) != len(right):
            pointers['shape-differs'] += 1
            continue
        for k, value in enumerate(left):
            if value & ~1 == reference:
                pointers[right[k] & ~1] += 1
    shared = collections.Counter(source.strings(reference)) & collections.Counter(graph.strings(target))
    left, right = source.functions.get(reference), graph.functions.get(target)
    # Byte identity identifies the function only when no other body in the unit has those bytes.
    same_bytes = bool(left and right and source.body(reference) == graph.body(target)
                      and graph.same_body_count(graph.body(target)) == 1)
    return dict(name=name, reference=reference, target=target, unit=unit, same_bytes=same_bytes,
                size=source.size(reference), target_size=graph.size(target),
                callees=len(callees), target_callees=len(target_callees),
                anchored_callees=len(anchored), matched_callees=matched, fingerprint=fingerprint,
                callers={k if isinstance(k, str) else f'{k:#x}': v for k, v in sorted(callers.items(), key=str)},
                pointers={k if isinstance(k, str) else f'{k:#x}': v for k, v in sorted(pointers.items(), key=str)},
                strings=sum(shared.values()))


def _votes(counter: dict, target: int):
    votes = {k: v for k, v in counter.items() if k != 'shape-differs'}
    agree = votes.get(f'{target:#x}', 0)
    return agree, sum(votes.values()) - agree, votes


def verdict(item: dict) -> tuple[str, list[str]]:
    """('confirmed' | 'contradicted' | 'insufficient', signals or reasons)."""
    target = item['target']
    agree, against, votes = _votes(item['callers'], target)
    if against > agree:
        return 'contradicted', [f"caller twins call {max(votes, key=votes.get)} at the paired ordinal"]
    p_agree, p_against, p_votes = _votes(item['pointers'], target)
    if p_against > p_agree:
        return 'contradicted', [f"pointer users' twins load {max(p_votes, key=p_votes.get)}"]
    if item['anchored_callees'] and item['matched_callees'] * 2 < item['anchored_callees']:
        return 'contradicted', [f"{item['matched_callees']} of {item['anchored_callees']} anchored callees called"]
    signals = []
    if item['same_bytes']:
        signals.append('same-bytes')
    if item['fingerprint'] in ('unique', 'twin-rank'):
        signals.append(f"callees:{item['matched_callees']}:{item['fingerprint']}")
    if p_agree and not p_against:
        signals.append(f'pointers:{p_agree}')
    if item['strings']:
        signals.append(f"strings:{item['strings']}")
    if agree and not against:
        signals.append(f'callers:{agree}')
    if item['size'] and item['size'] == item['target_size']:
        signals.append('size')
    if len(signals) >= 2 and any(s.split(':')[0] in PRIMARY for s in signals):
        return 'confirmed', signals
    if item['fingerprint'] and item['fingerprint'].startswith('twins:'):
        signals.append(item['fingerprint'])
    return 'insufficient', signals


def anchors(entry, facts: dict) -> dict[int, tuple[str, int]]:
    """X70 entry -> (unit, target entry) for every function bound by identical or same-code bytes.

    A ledger without unit columns maps a firmware's main image only."""
    result = {}
    ledger = registry.path(entry, 'ledger') / 'mod-symbols.tsv'
    if ledger.is_file():
        with ledger.open(newline='') as stream:
            for row in csv.DictReader(stream, delimiter='\t'):
                if row['kind'] == 'function' and row['tier'] in STRONG:
                    result[int(row['x70_address'], 0)] = (
                        row.get('other_unit') or 'main', int(row['other_address'], 0))
    for row in facts.values():
        if row.get('kind') == 'function' and row.get('grade') in STRONG:
            result[row['reference_address']] = (row['unit'], row['address'])
    return result


def published_symbols(entry) -> dict:
    document = json.loads((Path(entry['_dir']) / 'facts.json').read_text())
    return document['facts']['mod_symbols']['value']['symbols']


def _inputs(entry) -> dict:
    from tools import function_bounds

    def digest(p: Path):
        return hashlib.sha256(p.read_bytes()).hexdigest() if p.is_file() else None
    reference = registry.load(REFERENCE)
    return dict(
        generator_sha256=digest(Path(__file__)),
        firmware_sha256=entry['source']['sha256'],
        reference_sha256=reference['source']['sha256'],
        reference_bounds_sha256=digest(function_bounds.slice_path(reference)),
        bounds_sha256=digest(function_bounds.slice_path(entry)),
        ledger_sha256=digest(registry.path(entry, 'ledger') / 'mod-symbols.tsv'),
        bindings_sha256=_bindings_digest(published_symbols(entry)))


def _bindings_digest(symbols: dict) -> str:
    """Hash of what generation reads from the published fact: anchors and checked rows.

    Recorded evidence and grades within one class are left out, so publishing
    this file's verdicts does not make it stale; a new anchor or a moved row does.
    """
    projection = sorted(
        (name, 'anchor' if row['grade'] in STRONG else 'checked', row['unit'],
         row['address'], row['reference_address'])
        for name, row in symbols.items()
        if row.get('kind') == 'function' and row.get('grade') in STRONG + CHECKED)
    return hashlib.sha256(json.dumps(projection).encode()).hexdigest()


def generate(firmware_id: str, names=None) -> dict:
    from decomp.tools import mod_symbols as maps

    entry, reference = registry.load(firmware_id), registry.load(REFERENCE)
    symbols = published_symbols(entry)
    rows = {n: r for n, r in symbols.items() if r.get('kind') == 'function'
            and (r.get('grade') in CHECKED if names is None else n in names)}
    source_read = stock_code.reader(registry.regions(reference))
    source = Graph(maps.corpus_functions(reference), source_read)
    targets, readers = {}, {}
    for unit in sorted({r['unit'] for r in rows.values()} | {'main'}):
        readers[unit] = stock_code.reader(maps.unit_images(entry, unit))
        targets[unit] = Graph(maps.corpus_functions(entry, unit), readers[unit])
    anchor = anchors(entry, symbols)
    result = []
    for name in sorted(rows):
        row = rows[name]
        item = evidence(name, row['reference_address'], row['address'], row['unit'], source, targets, anchor)
        state, signals = verdict(item)
        left = source.functions.get(row['reference_address'])
        right = targets[row['unit']].functions.get(row['address'])
        result.append(dict(
            name=name, grade=row['grade'], x70_address=f"{row['reference_address']:#x}",
            other_unit=row['unit'], other_address=f"{row['address']:#x}",
            x70_sha256=stock_code.range_hash(source_read, left) if left else None,
            other_sha256=stock_code.range_hash(readers[row['unit']], right) if right else None,
            verdict=state, signals=signals,
            detail={k: item[k] for k in ('callees', 'target_callees', 'anchored_callees', 'matched_callees',
                                         'fingerprint', 'callers', 'pointers', 'strings', 'same_bytes',
                                         'size', 'target_size')}))
    return dict(schema=SCHEMA, firmware=firmware_id, reference=REFERENCE, inputs=_inputs(entry), rows=result)


def render(document: dict) -> str:
    """JSON with one evidence row per line, so a regeneration diff names the rows that changed."""
    head = {k: v for k, v in document.items() if k != 'rows'}
    lines = [json.dumps(row, sort_keys=True, separators=(',', ':')) for row in document['rows']]
    text = json.dumps(head, indent=1, sort_keys=True)[:-2]
    return text + ',\n "rows": [\n  ' + ',\n  '.join(lines) + '\n ]\n}\n'


def publish(firmware_id: str, names=(), *, jobs=4) -> dict:
    """Re-resolve the evidence rows' names (and `names`) and publish them to the mod-symbol fact.

    A name whose fresh row moves to another address, or that a lookup no longer
    resolves, keeps its published row and is reported, never moved silently. A
    row its evidence contradicts is withdrawn to `unresolved` with the reason.
    """
    from tools import corpus
    from .mod_target import (_replace_if_unchanged, locate_symbols, publish_named_symbols)

    entry = registry.load(firmware_id)
    rows = read(entry)
    requested = sorted(set(rows) | set(names))
    before = published_symbols(entry)
    index_path = corpus.INDEX
    index = corpus.open_index()
    located, _ = locate_symbols(firmware_id, index, requested, dict(symbols={}, unresolved={}),
                                jobs=jobs, index_path=index_path)
    moved, lost = {}, {}
    for name in requested:
        old, new = before.get(name), located['symbols'].get(name)
        if old is None:
            continue
        if new is None:
            if rows.get(name, {}).get('verdict') != 'contradicted':
                lost[name] = located['unresolved'].get(name, 'unresolved')
        elif (new['address'], new['unit']) != (old['address'], old['unit']):
            moved[name] = (f"{old['unit']}:{old['address']:#x}", f"{new['unit']}:{new['address']:#x}")
    keep = set(moved) | set(lost)
    publishable = [n for n in requested if n not in keep]
    subset = dict(symbols={n: v for n, v in located['symbols'].items() if n in publishable},
                  unresolved={n: v for n, v in located['unresolved'].items() if n in publishable})
    result = publish_named_symbols(entry, publishable, subset, index=index)
    withdrawn = sorted(n for n, r in rows.items() if r['verdict'] == 'contradicted')
    if withdrawn:
        facts = Path(entry['_dir']) / 'facts.json'
        expected = facts.read_bytes()
        document = json.loads(expected)
        value = document['facts']['mod_symbols']['value']
        for name in withdrawn:
            row = value['symbols'].get(name)
            if row is not None and (row['address'], row['unit']) == (
                    int(rows[name]['other_address'], 0), rows[name]['other_unit']):
                del value['symbols'][name]
                value['unresolved'][name] = (f'binding evidence contradicts {row["address"]:#x}: '
                                             + '; '.join(rows[name]['signals']))
        if not _replace_if_unchanged(facts, expected, (json.dumps(document, indent=2) + '\n').encode()):
            raise ValueError('facts.json changed while withdrawing contradicted rows; rerun')
    return dict(published=len(publishable), changed=result.get('changed'), moved=moved, lost=lost,
                withdrawn=withdrawn)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('command', choices=('generate', 'check', 'show', 'publish'))
    parser.add_argument('firmware')
    parser.add_argument('names', nargs='*')
    args = parser.parse_args(argv)
    entry = registry.load(args.firmware)
    if args.command == 'publish':
        print(json.dumps(publish(args.firmware, args.names), indent=1))
        return 0
    if args.command == 'show':
        document = generate(args.firmware, set(args.names) or None)
        print(render(document), end='')
        return 0
    document = generate(args.firmware)
    text = render(document)
    if args.command == 'generate':
        path(entry).write_text(text)
        counts = collections.Counter((r['grade'], r['verdict']) for r in document['rows'])
        print(json.dumps({f'{g} {v}': n for (g, v), n in sorted(counts.items())}))
        return 0
    if not path(entry).is_file() or path(entry).read_text() != text:
        print(f'{path(entry)} is stale: run python -m tools.bringup.binding_evidence generate {args.firmware}',
              file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
