"""Release bodies hook only stock symbols bound by bytes or by recorded evidence.

The build checks each patched stock word against the SHA-pinned firmware,
which proves the bytes but not that an X70 name was paired with the right
target function. A hook on a wrongly paired function patches the wrong code.

For a release body (`tools/release/bodies.json`) that binds X70 names through a
`symbol_map`, every hooked stock symbol (the function or data a hook patches,
and the callee a call-site hook replaces) must be bound by one of:

- an `identical` or `same-code` function row, or any data row (data grades
  carry their own literal, table or semantic proofs);
- a function row with recorded evidence: independent binding evidence
  (`tools/bringup/binding_evidence.py`) or a reviewed address;
- a function row whose address a confirmed row of the firmware's
  `binding-evidence.generated.json` names (rows the locators keep but can no
  longer reproduce carry no recorded evidence of their own);
- a firmware-local raw name (`FUN_`/`DAT_`), which only firmware-specific
  sources can use.

A word named by one of the target's checked fields (the Thumb-2 kernel status
writes and abort resume sites, decomp/tools/mod_thumb.py) takes its address
from that field, not from a name binding, so it is not a hooked name: the
symbol the build prints beside it is only the nearest X70 function.

Everything else (a `call-site` or `weak` row without evidence, or a name bound
only through the committed function peers) is below the floor. Hooks below it
are listed in `decomp/mods/ratchets/binding-grades/<firmware>.txt`. The list
only shrinks: a new hook below the floor is refused, and a listed name that
now meets the floor is a finding until its line is removed.
"""
from __future__ import annotations

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RATCHETS = ROOT / 'decomp/mods/ratchets/binding-grades'
RELEASE_BODIES = ROOT / 'tools/release/bodies.json'
EVIDENCE = 'binding-evidence.generated.json'
EVIDENCE_SCHEMA = 1
BYTE_GRADES = ('identical', 'same-code')
RAW = re.compile(r'(FUN|DAT)_[0-9a-fA-F]+')


def release_firmwares() -> set[str]:
    document = json.loads(RELEASE_BODIES.read_text())
    return {body['firmware'] for body in document['bodies']}


def ratchet_path(firmware_id: str) -> Path:
    return RATCHETS / f'{firmware_id}.txt'


def read_ratchet(firmware_id: str) -> set[str]:
    path = ratchet_path(firmware_id)
    if not path.is_file():
        return set()
    names = set()
    for line in path.read_text().splitlines():
        line = line.split('#', 1)[0].strip()
        if line:
            names.add(line)
    return names


def hooked_names(words, fields=frozenset()) -> set[str]:
    """Stock symbols the planned words patch, and callees that call-site hooks replace.
    `fields`: the target's field names; a word named by one is addressed by that field."""
    names = set()
    for word in words:
        if word.get('name') in fields:
            continue
        symbol = word.get('symbol')
        if symbol:
            names.add(symbol.split('+', 1)[0])
        callee = (word.get('semantic_site') or {}).get('callee')
        if callee:
            names.add(callee)
    return names


def confirmed(row: dict, evidence_row: dict | None) -> bool:
    """An evidence row confirms this binding: same verdict target, unit and address."""
    if not evidence_row or evidence_row.get('verdict') != 'confirmed':
        return False
    return evidence_row.get('other_unit') == row.get('unit') \
        and int(evidence_row.get('other_address', '-1'), 0) == row.get('address')


def binding(name: str, symbols: dict, peers: set[str],
            evidence: dict | None = None) -> tuple[bool, str]:
    """(meets the floor, how the name is bound)."""
    row = symbols.get(name)
    if row is not None:
        grade = row.get('grade', '?')
        if row.get('kind') == 'data' or grade in BYTE_GRADES:
            return True, grade
        recorded = row.get('evidence') or {}
        if recorded.get('binding') or recorded.get('method'):
            return True, grade + '+evidence'
        if confirmed(row, (evidence or {}).get(name)):
            return True, grade + '+evidence-file'
        return False, grade
    if RAW.fullmatch(name):
        return True, 'raw'
    if name in peers:
        return False, 'peer'
    return False, 'unbound'


def findings(firmware_id: str, hooked: set[str], symbols: dict, peers: set[str],
             listed: set[str], evidence: dict | None = None) -> list[str]:
    """Refusals for new hooks below the floor and for listed names that now meet it."""
    result = []
    for name in sorted(hooked):
        ok, how = binding(name, symbols, peers, evidence)
        if not ok and name not in listed:
            result.append(f'{firmware_id}: new hook on {name} ({how}) is below the binding floor: '
                          'confirm it with tools/bringup/binding_evidence.py and republish its row, '
                          'or bind it by identical bytes')
    for name in sorted(listed):
        ok, how = binding(name, symbols, peers, evidence)
        if ok:
            result.append(f'{firmware_id}: {name} is now bound ({how}); remove its line from '
                          f'{ratchet_path(firmware_id).relative_to(ROOT)}')
    return result


def _peer_names(entry) -> set[str]:
    from decomp.tools import build
    from tools import function_peers
    try:
        references = {peer.reference_entry for peer in function_peers.read(entry)}
    except (FileNotFoundError, OSError):
        return set()
    return {name for name, address in build.read_symbols('app').items() if address in references}


def covers(target: dict) -> bool:
    """Whether the floor applies: a release body that binds X70 names through a symbol map."""
    return bool(target.get('symbol_map')) and target.get('firmware') in release_firmwares()


def evidence_path(entry) -> Path:
    from tools import stock_facts
    return stock_facts.registered_ledger_file(entry, EVIDENCE)


def read_evidence(entry) -> dict[str, dict]:
    """The firmware's binding evidence by name; empty when it has none."""
    path = evidence_path(entry)
    if not path.is_file():
        return {}
    document = json.loads(path.read_text())
    if document.get('schema') != EVIDENCE_SCHEMA or document.get('firmware') != entry['id']:
        raise ValueError(f'{path.name}: schema or firmware identity mismatch')
    return {row['name']: row for row in document['rows']}


def read_symbols(target: dict) -> dict:
    from tools import stock_facts
    document = json.loads(stock_facts.target_file(target, 'symbol_map').read_text())
    return (document.get('facts', {}).get('mod_symbols', {}).get('value') or {}).get('symbols') or {}


def inputs(target: dict) -> list[Path]:
    """Files the check reads besides the target and its symbol map, as build-edge inputs."""
    if not covers(target):
        return [Path(__file__), RELEASE_BODIES]
    from tools import firmware_registry as registry
    from tools import function_peers, stock_facts
    firmware_id = target['firmware']
    entry = registry.load(firmware_id)
    paths = [Path(__file__), RELEASE_BODIES, ratchet_path(firmware_id), stock_facts.target_file(target, 'symbol_map'),
             function_peers.slice_path(entry), evidence_path(entry)]
    return [path for path in paths if path.is_file()]


def check(target: dict, words) -> list[str]:
    """Findings for one final link; empty for bodies the floor does not cover."""
    if not covers(target):
        return []
    firmware_id = target['firmware']
    from tools import firmware_registry as registry
    entry = registry.load(firmware_id)
    return findings(firmware_id, hooked_names(words, set(target)), read_symbols(target), _peer_names(entry),
                    read_ratchet(firmware_id), read_evidence(entry))


def main(argv=None) -> int:
    """List a built image's hooks below the floor: `binding_grades.py MANIFEST`."""
    import argparse
    parser = argparse.ArgumentParser(description=main.__doc__)
    parser.add_argument('manifest', type=Path)
    args = parser.parse_args(argv)
    manifest = json.loads(args.manifest.read_text())
    from tools import firmware_registry as registry
    entry = registry.load(manifest['target'])
    target = json.loads((ROOT / 'decomp/mods/targets' / f"{entry['id']}.json").read_text())
    symbols = read_symbols(target)
    peers = _peer_names(entry)
    evidence = read_evidence(entry)
    for name in sorted(hooked_names(manifest['words'], set(target))):
        ok, how = binding(name, symbols, peers, evidence)
        if not ok:
            print(f'{name}\t{how}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
