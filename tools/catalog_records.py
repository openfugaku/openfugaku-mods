"""Join a processor document with the block records beside it.

`soc/<id>/soc.json` holds no blocks. Each block is
`soc/<id>/blocks/<block-id>.json`, a `soc-block.schema.json` record. Readers
that need the complete processor use `processor()`; blocks are ordered by base
address then identity.
"""
from __future__ import annotations

import json
from pathlib import Path

from tools import prepared_inputs

BLOCK_SCHEMA = 'https://fujimod.com/schemas/soc-block.schema.json'


def _object(path: Path):
    value = json.loads(prepared_inputs.read_bytes(path))
    if type(value) is not dict:
        raise ValueError(f'{path}: catalog document is not an object')
    return value


def join_blocks(path: Path, value: dict):
    """Splice one processor's block records into its `blocks` list."""
    path = Path(path)
    directory = path.parent / 'blocks'
    blocks = []
    if directory.is_dir():
        for block_path in sorted(directory.glob('*.json')):
            record = _object(block_path)
            if record.get('$schema') != BLOCK_SCHEMA or record.get('schema') != 1:
                raise ValueError(f'{block_path}: not a block record')
            if record.get('id') != block_path.stem:
                raise ValueError(f'{block_path}: block identity differs from its file')
            blocks.append(record)
    blocks.sort(key=lambda block: (block['base'], block['id']))
    value['blocks'] = blocks
    return value


def processor(path: Path):
    """Read a processor document with the block records beside it joined in."""
    path = Path(path)
    return join_blocks(path, _object(path))


def ip(root: Path, ip_id: str):
    """Read one shared design record from the catalog under `root`."""
    return _object(Path(root) / 'fujimod' / 'catalog' / 'ip' / f'{ip_id}.json')


CATALOG = Path(__file__).resolve().parents[1] / 'fujimod' / 'catalog'


def firmware_records():
    """{firmware id: (record directory, firmware.json document)} for every catalog firmware."""
    records = {}
    for path in sorted((CATALOG / 'firmware').glob('*/*/firmware.json')):
        value = _object(path)
        records[value['id']] = (path.parent, value)
    return records


def body(body_id: str):
    """A body's `body.json` record."""
    return _object(CATALOG / 'bodies' / body_id / 'body.json')


def body_controls(body_id: str):
    """A body's `controls.json` record, or None when the body has none."""
    path = CATALOG / 'bodies' / body_id / 'controls.json'
    return _object(path) if path.is_file() else None


def part(part_id: str):
    """A part's hardware record, or None when the part has no published record."""
    path = CATALOG / 'parts' / part_id / 'part.json'
    return _object(path) if path.is_file() else None


def firmware_directory(firmware_id: str) -> Path:
    """The record directory of one catalog firmware."""
    return firmware_records()[firmware_id][0]


def body_directory(body_id: str) -> Path:
    """The record directory of one catalog body."""
    return CATALOG / 'bodies' / body_id


def catalog_document(name: str) -> Path:
    """A top-level catalog document such as `firmware-versions.generated.json`."""
    return CATALOG / name


def recovery_recipes():
    """Every published recovery recipe (`recovery/recipes.generated.json`), in catalog order."""
    value = json.loads(prepared_inputs.read_bytes(CATALOG / 'recovery' / 'recipes.generated.json'))
    if type(value) is not list:
        raise ValueError('recovery recipes are not a list')
    return value


def firmware_tree() -> Path:
    """The directory holding every catalog firmware's `<model>/<version>` record directory."""
    return CATALOG / 'firmware'


def progress_tree(root=None) -> Path:
    """The directory holding every firmware's `<model>/<version>/progress.generated.json`."""
    return catalog_root(root) / 'progress'


def schema(name: str) -> Path:
    """A catalog JSON Schema file by name."""
    return CATALOG / 'schemas' / name


def processor_directory(soc_id: str) -> Path:
    """The record directory of one processor (`soc.json` and its `blocks/`)."""
    return CATALOG / 'soc' / soc_id


REPOSITORY = CATALOG.parents[1]
_CATALOG_RELATIVE = Path('fujimod') / 'catalog'
_RECORD_FILES = {'soc': ('soc', 'soc'), 'body': ('bodies', 'body'), 'part': ('parts', 'part')}


def catalog_root(root=None) -> Path:
    """The catalog directory of the checkout at `root`, or of this checkout."""
    return CATALOG if root is None else Path(root) / _CATALOG_RELATIVE


def record_relative(kind: str, identity: str) -> str:
    """Repository-relative path of one processor, body or part record."""
    directory, filename = _RECORD_FILES[kind]
    return (_CATALOG_RELATIVE / directory / identity / f'{filename}.json').as_posix()


def annotations_path(root=None) -> Path:
    """The private catalog annotations of the checkout at `root`, or of this checkout."""
    return (REPOSITORY if root is None else Path(root)) / 'catalog' / 'annotations.json'


def processor_emulation_relative(soc_id: str) -> str:
    """Repository-relative path of one processor's emulation document."""
    return f'fujimod/configurations/emulator/processors/{soc_id}.json'
