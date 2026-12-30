"""Pack explicit movie processing field policies; no numerical curve fitting.

processing.json is the X70-qualified field set. body_processing.json names
fields a body keeps at its stock value.
"""
import argparse
import hashlib
import json
from pathlib import Path

DIRECTORY = Path(__file__).resolve().parent
INPUTS = ('processing.json', 'body_processing.json')


def kept_stock(firmware_id):
    data = json.loads((DIRECTORY/'body_processing.json').read_text())
    if data.get('schema') != 1:
        raise ValueError('Invalid body processing schema')
    body = data['bodies'].get(firmware_id, {})
    return {int(offset, 0) for offset in body.get('keep_stock', {})}


def fields(firmware_id='x70-110'):
    data = json.loads((DIRECTORY/'processing.json').read_text())
    result = []
    for row in data['fields']:
        offset, mask, value = int(row['offset'], 0), int(row['mask'], 0), row['value']
        if not 0 <= offset < 0x900 or offset % 4 or mask > 0xffffffff or value & ~mask:
            raise ValueError('Invalid processing field')
        if any(previous[0] == offset for previous in result):
            raise ValueError('Duplicate processing register')
        result.append((offset, mask, value))
    keep = kept_stock(firmware_id)
    if keep - {offset for offset, _, _ in result}:
        raise ValueError('Body keeps a field processing.json does not own')
    return [row for row in result if row[0] not in keep]


def generate(out, firmware_id='x70-110'):
    out.mkdir(parents=True, exist_ok=True)
    rows = ['/* Generated from processing.json; do not edit. */',
            'static const struct { unsigned int offset, mask, value; } f_log_processing[] = {']
    rows.extend(f'    {{0x{o:03x}U, 0x{m:08x}U, 0x{v:08x}U}},' for o, m, v in fields(firmware_id))
    (out/'f_log_processing.generated.h').write_text('\n'.join(rows+['};', '']))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args()
    generate(args.out, json.loads(args.target.read_text())['firmware'])
    root = DIRECTORY.parents[5]
    args.inputs.write_text(json.dumps({str((DIRECTORY/name).relative_to(root)):
        hashlib.sha256((DIRECTORY/name).read_bytes()).hexdigest() for name in INPUTS},
        sort_keys=True, indent=2)+'\n')
