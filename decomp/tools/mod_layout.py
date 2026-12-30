"""Reviewed target constants; hash-checked stock evidence, no target fallback.

Schema 1: firmware hashes, named byte proofs and reviewed semantic fields.
Each field has numeric constants, optional inferred base_symbol, review and
proof references. Only reviewed fields generate macros. Output is ignored.
"""
import hashlib
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
from tools import firmware_registry as registry
from tools import stock_facts

SCHEMA = 1
NAME = re.compile(r'[A-Z][A-Z0-9_]*\Z')


class LayoutError(ValueError):
    pass


def digest(data):
    return hashlib.sha256(data).hexdigest()


def number(value):
    if isinstance(value, bool) or not isinstance(value, (int, str)):
        raise LayoutError('layout constant must be an integer')
    try:
        result = int(value, 0) if isinstance(value, str) else value
    except ValueError as error:
        raise LayoutError('invalid layout integer') from error
    if not 0 <= result <= 0xffffffff:
        raise LayoutError('layout constant outside u32')
    return result


def proof_images(firmware, proof):
    space = proof.get('space', 'mapped')
    unit = proof.get('unit', 'main')
    if space == 'mapped':
        images = registry.regions(firmware, unit=unit)
        return images if unit == 'main' else images + registry.regions(firmware)
    if space != 'dat-xor-ff' or unit != 'source':
        raise LayoutError('unknown layout proof space/unit')
    payload = registry.source_path(firmware).read_bytes()
    if digest(payload) != firmware['source']['sha256']:
        raise LayoutError('layout original DAT bytes/hash mismatch')
    return [(0, payload.translate(bytes.maketrans(bytes(range(256)), bytes(reversed(range(256))))))]


def read_proof(firmware, proof, images=None):
    # Registry readers keep bank identity; never pick an overlapping bank by
    # address. Main's resident ranges are usable in an explicitly chosen bank.
    unit = proof.get('unit', 'main')
    regions = images if images is not None else proof_images(firmware, proof)
    chunks = []
    for lo, hi in proof['ranges']:
        lo, hi = number(lo), number(hi)
        if hi <= lo:
            raise LayoutError('empty/reversed layout proof range')
        candidates = [data[lo-base:hi-base] for base, data in regions
                      if base <= lo and hi <= base+len(data)]
        if len(candidates) != 1:
            raise LayoutError(f'layout proof {lo:#x}..{hi:#x}: no unique mapped bytes in {unit}')
        chunks.append(candidates[0])
    return b''.join(chunks)


def _published(target, path, identity):
    """The reviewed constants another checkout published; their stock proofs stay with it."""
    payload = path.read_bytes()
    data = json.loads(payload)
    if (data.get('schema') != SCHEMA or data.get('firmware_id') != target['firmware']
            or data.get('firmware_sha256') != target['firmware_sha256']):
        raise LayoutError('published layout facts identity mismatch')
    fields = {}
    for name, field in data['fields'].items():
        constants = field.get('constants', {})
        if not NAME.fullmatch(name) or any(not NAME.fullmatch(key) for key in constants):
            raise LayoutError(f'{name}: invalid published layout field')
        if field.get('status') not in ('reviewed', 'rejected', 'incomplete'):
            raise LayoutError(f'{name}: missing review decision')
        fields[name] = dict(field, name=name, constants={key: number(value) for key, value in constants.items()})
    identity['map_sha256'] = digest(payload)
    identity['contract_sha256'] = digest(json.dumps(identity, sort_keys=True, separators=(',', ':')).encode())
    return identity, fields


def load(target, root=ROOT):
    identity = dict(schema=SCHEMA, target=target.get('name', target['firmware']),
                    firmware=target['firmware'], firmware_sha256=target['firmware_sha256'],
                    file=target.get('layout_map'), map_sha256=None)
    if identity['file'] and root == ROOT and stock_facts.selected() is not None:
        return _published(target, stock_facts.target_file(target, 'layout_map'), identity)
    fields = {}
    if identity['file']:
        path = root / identity['file']
        payload = path.read_bytes()
        identity['map_sha256'] = digest(payload)
        data = json.loads(payload)
        if data.get('format_version') == 2:
            if (data['firmware_id'] != target['firmware']
                    or data['firmware_sha256'] != target['firmware_sha256']):
                raise LayoutError('mod layout facts identity mismatch')
            from decomp.tools import mod_facts
            identity['inputs']=mod_facts.inputs(data)
            identity['map_sha256']=identity['inputs']['mod_layouts']
            located = data['facts']['mod_layouts']['value']['fields']
            for name, field in located.items():
                if not NAME.fullmatch(name) or name != field['name']:
                    raise LayoutError('invalid located layout field')
                if field['status'] not in ('reviewed','incomplete'):
                    raise LayoutError('invalid located layout status')
                constants = field['constants']
                if field['status'] == 'reviewed' and not constants:
                    raise LayoutError('reviewed located layout has no constants')
                if any(not NAME.fullmatch(k) for k in constants):
                    raise LayoutError('invalid located layout constant')
                fields[name] = dict(field,constants={k:number(v) for k,v in constants.items()})
            identity['contract_sha256'] = digest(json.dumps(identity,sort_keys=True,separators=(',', ':')).encode())
            return identity, fields
        if data.get('schema') != SCHEMA or data.get('firmware') != identity['firmware']:
            raise LayoutError('layout schema/firmware mismatch')
        if target.get('mod_facts'):
            from decomp.tools import mod_facts
            located = json.loads((root / target['mod_facts']).read_text())
            if (located.get('format_version') != 2 or located.get('firmware_id') != target['firmware']
                    or located.get('firmware_sha256') != target['firmware_sha256']):
                raise LayoutError('mod target facts identity mismatch')
            identity['inputs'] = mod_facts.inputs(located)
        pins = data.get('firmware_hashes', {})
        if pins.get(identity['firmware']) != identity['firmware_sha256']:
            raise LayoutError('layout target DAT hash mismatch')
        entries = {}
        for fid, sha in pins.items():
            entry = registry.load(fid)
            if entry['source']['sha256'] != sha:
                raise LayoutError(f'{fid}: layout DAT pin mismatch')
            entries[fid] = entry
        proofs = data.get('proofs', {})
        contexts = {}
        for name, proof in proofs.items():
            if proof.get('firmware') not in entries or not proof.get('ranges'):
                raise LayoutError(f'{name}: missing pinned firmware/ranges')
            key = (proof['firmware'], proof.get('unit', 'main'), proof.get('space', 'mapped'))
            if key not in contexts:
                contexts[key] = proof_images(entries[key[0]], proof)
            if digest(read_proof(entries[proof['firmware']], proof, contexts[key])) != proof.get('sha256'):
                raise LayoutError(f'{name}: layout stock bytes changed')
        macros = set()
        for field in data['fields']:
            name = field['name']
            if not NAME.fullmatch(name) or name in fields:
                raise LayoutError(f'{name}: invalid/duplicate layout field')
            if field.get('status') not in ('reviewed', 'rejected', 'incomplete'):
                raise LayoutError(f'{name}: missing review decision')
            constants = field.get('constants', {})
            if not constants or any(not NAME.fullmatch(k) for k in constants):
                raise LayoutError(f'{name}: invalid/empty constants')
            values = {k: number(v) for k, v in constants.items()}
            emitted = {name+'_'+key for key in values}
            if macros & emitted:
                raise LayoutError(f'{name}: overlapping generated macro names')
            macros.update(emitted)
            for prefix in ('PRIMARY', 'CUSTOM', ''):
                stem = prefix+'_' if prefix else ''
                if stem+'WIDTH' in values:
                    width, shift = values[stem+'WIDTH'], values.get(stem+'SHIFT', 0)
                    if not 1 <= width <= 32 or shift+width > 32:
                        raise LayoutError(f'{name}: invalid bit extent')
                    if values.get(stem+'MASK') != (1 << width)-1:
                        raise LayoutError(f'{name}: mask does not match width')
            refs = field.get('proofs', [])
            if field['status'] == 'reviewed' and (not field.get('review', '').strip()
                    or not field.get('evidence') or not refs or any(r not in proofs for r in refs)
                    or not any(proofs[r]['firmware'] == identity['firmware'] for r in refs)):
                raise LayoutError(f'{name}: reviewed field needs target proof, rationale and evidence')
            fields[name] = dict(field, constants=values)
        # Reviewed families may use arithmetic only when every participating
        # field ID still satisfies the recorded relation on this target.
        for relation in data.get('relations', []):
            try:
                def value(key):
                    field, constant = key.split('.')
                    if fields[field]['status'] != 'reviewed':
                        raise KeyError(field)
                    return fields[field]['constants'][constant]
                difference = value(relation['left'])-value(relation['right'])
                delta = value(relation['delta'])
            except (KeyError, ValueError) as error:
                raise LayoutError('layout relation requires reviewed field constants') from error
            if difference != delta:
                raise LayoutError('reviewed layout family relation changed')
    identity['contract_sha256'] = digest(json.dumps(identity, sort_keys=True, separators=(',', ':')).encode())
    return identity, fields


def requirements(mods, fields):
    errors = []
    required = set()
    for mod in mods:
        names = mod.get('meta', {}).get('layout_fields', [])
        if not isinstance(names, list) or any(not isinstance(n, str) or not NAME.fullmatch(n) for n in names):
            raise LayoutError(f"{mod['name']}: layout_fields must list semantic field names")
        required.update(names)
        for name in names:
            if name not in fields:
                errors.append(f"{mod['name']}: {name}: layout evidence absent for target")
            elif fields[name]['status'] != 'reviewed':
                errors.append(f"{mod['name']}: {name}: layout {fields[name]['status']}"
                    +((': '+fields[name]['reason']) if fields[name].get('reason') else ''))
    return sorted(required), errors


def header(identity, fields):
    lines = ['/* Generated from reviewed evidence; do not edit. */',
             '#ifndef X70MOD_TARGET_H', '#define X70MOD_TARGET_H',
             f'#define X70MOD_TARGET_NAME {json.dumps(identity["target"])}',
             f'#define X70MOD_TARGET_FIRMWARE {json.dumps(identity["firmware"])}',
             f'#define X70MOD_TARGET_FIRMWARE_SHA256 {json.dumps(identity["firmware_sha256"])}',
             f'#define X70MOD_LAYOUT_SCHEMA {SCHEMA}',
             f'#define X70MOD_LAYOUT_MAP_SHA256 {json.dumps(identity["map_sha256"] or "unavailable")}',
             f'#define X70MOD_LAYOUT_CONTRACT_SHA256 {json.dumps(identity["contract_sha256"])}']
    for name, field in sorted(fields.items()):
        if field['status'] != 'reviewed':
            continue
        for key, value in sorted(field['constants'].items()):
            lines.append(f'#define X70MOD_{name}_{key} 0x{value:x}')
    lines += ['#endif', '']
    return '\n'.join(lines)


def target_defines(target):
    """The defines in front of the layout header: settings processor, and the body's own
    ui_input_settings header when its layout differs from X70's (tools/bringup/ui_input_layout.py)."""
    lines = []
    if processor := target.get("settings_processor"):
        lines.append(f"#define X70_SETTINGS_PROCESSOR {json.dumps(processor)}\n")
    if path := target.get("ui_input_settings_header"):
        lines.append(f"#define X70MOD_UI_INPUT_SETTINGS_HEADER {json.dumps('../../../../' + path)}\n")
    return "".join(lines)


def prepare(target, mods, work, strict=True):
    identity, fields = load(target)
    required, errors = requirements(mods, fields)
    report = dict(identity, required_fields=required, errors=errors)
    if errors and strict:
        raise LayoutError('\n'.join(errors))
    directory = work / 'target-include'
    directory.mkdir(parents=True, exist_ok=True)
    text = target_defines(target) + header(identity, fields)
    (directory / 'x70mod_target.h').write_text(text)
    report['header_sha256'] = digest(text.encode())
    (work / 'target-layout.json').write_text(json.dumps(report, indent=2)+'\n')
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=['generate'])
    parser.add_argument('--target', required=True)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--require', action='append', default=[])
    args = parser.parse_args()
    target = json.loads((ROOT/'decomp/mods/targets'/f'{args.target}.json').read_text())
    try:
        report = prepare(target, [dict(name='requested', meta={'layout_fields':args.require})], args.out)
        print(json.dumps(report, indent=2))
    except (LayoutError, registry.RegistryError, OSError) as error:
        parser.exit(1, f'mod_layout.py: {error}\n')


if __name__ == '__main__':
    main()
