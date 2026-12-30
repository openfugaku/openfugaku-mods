"""Read the catalog's stock symbol lists: every known name in a firmware, with
its address, extent and grade.

The lists hold names and addresses only. What a build needs beyond them, such
as a body's hash, it computes from the firmware it is given.

FUJIMOD_STOCK_FACTS selects published facts as the mod builder's only source of
stock names, function extents and declarations. It names a directory with, for
each firmware id:

    <id>/stock-symbols.generated.json
    <id>/declarations/api.h, <id>/declarations/api/*.h

Without it the builder derives all three from the decompilation.
"""
from functools import lru_cache
import json
from pathlib import Path

from tools import stock_facts

NAME = 'stock-symbols.generated.json'
REFERENCE = 'x70-110'
# How a firmware's own ledger grades a name. Only a checked map's names link.
LEDGER_GRADES = frozenset({'confirmed', 'likely', 'guess'})


class SymbolListError(ValueError):
    """A stock symbol list that is missing or describes another firmware."""


def read(directory, *, firmware_id, firmware_sha256):
    """{unit: {name: entry}} from a firmware's catalog directory. An entry has
    `address`, `kind`, `grade` and `ranges`, empty for data."""
    path = Path(directory) / NAME
    try:
        document = json.loads(path.read_text())
    except FileNotFoundError as error:
        raise SymbolListError(f'{firmware_id}: the catalog has no stock symbol list') from error
    if document['schema'] != 1 or document['firmware_id'] != firmware_id \
            or document['firmware_sha256'] != firmware_sha256:
        raise SymbolListError(f'{path}: stock symbol list describes another firmware')
    return {unit: {name: dict(address=value['address'], kind=value['kind'], grade=value['grade'],
                              ranges=value.get('ranges') or
                              ([[value['address'], value['end']]] if 'end' in value else []))
                   for name, value in names.items()}
            for unit, names in document['units'].items()}


def facts():
    """The selected facts directory, or None when the builder derives them."""
    return stock_facts.selected()


def input_files(entry):
    """The files that name a firmware's functions and data, for a build step to declare."""
    if facts() is not None:
        return [path(entry['id'])]
    from tools import corpus, firmware_registry as registry
    ledger = registry.path(entry, 'ledger')
    paths = [ledger / 'symbols.tsv', *(ledger / 'symbols').rglob('*.txt'), *corpus.research_function_lists(entry)]
    if entry['id'] == REFERENCE:
        paths += [*(ledger / 'app/symbols').glob('*.txt'), *(ledger / 'kernel').glob('*.symbols.txt')]
    return sorted({path for path in paths if path.is_file()})


def path(firmware_id):
    """The selected list of one firmware."""
    return facts() / firmware_id / NAME


@lru_cache(maxsize=16)
def _loaded(file, identity, firmware_id, firmware_sha256):
    return read(Path(file).parent, firmware_id=firmware_id, firmware_sha256=firmware_sha256)


def units(entry):
    """The selected list of a registry entry's firmware, parsed once while the file is unchanged."""
    file = path(entry['id'])
    try:
        state = file.stat()
    except FileNotFoundError as error:
        raise SymbolListError(f'{file}: no stock symbol list') from error
    return _loaded(str(file), (state.st_ino, state.st_size, state.st_mtime_ns),
                   entry['id'], entry['source']['sha256'])


def names(entry, unit='main'):
    """{name: address} of one unit."""
    return {name: value['address'] for name, value in units(entry).get(unit, {}).items()}


def reference_names():
    """{name: address} of the X70's main image, also in a checkout that has only the decompilation's lists."""
    from tools import firmware_registry as registry
    entry = registry.load(REFERENCE)
    if facts() is not None:
        return names(entry)
    found = {}
    for file in sorted((registry.path(entry, 'ledger') / 'app/symbols').glob('*.txt')):
        for fields in map(str.split, file.read_text().splitlines()):
            if len(fields) == 2 and not fields[0].startswith('#'):
                found[fields[1]] = int(fields[0], 16)
    return found


def bodies(entry, unit='main'):
    """{address: ranges} of the unit's named functions."""
    return {value['address']: value['ranges'] for value in units(entry).get(unit, {}).values()
            if value['kind'] == 'function' and value['ranges']}


def rows(entry, reference, selected=None):
    """(names a mod may link in the selected units, every listed name), as port rows."""
    listed = port_rows(units(entry), units(reference)['main'])
    return ({name: row for name, row in listed.items() if row['tier'] not in LEDGER_GRADES
             and (selected is None or row['other_unit'] in selected)}, listed)


def declarations(firmware_id):
    """The directory holding the selected stock declarations and its headers."""
    directory = facts() / firmware_id / 'declarations'
    if not (directory / 'api.h').is_file():
        raise SymbolListError(f'{directory}: no stock declarations (api.h)')
    return directory, [directory / 'api.h', *sorted((directory / 'api').glob('*.h'))]


def port_rows(units, reference, selected=None):
    """Pair a firmware's names with the reference firmware's by name, in the
    row shape the mod port checks use. `reference` is the reference firmware's
    main unit; `selected` keeps only those units. A name the reference lacks,
    or one established from a sibling body instead, has no reference address."""
    rows = {}
    for unit, names in units.items():
        if selected is not None and unit not in selected:
            continue
        for name, entry in names.items():
            source = None if entry['grade'].startswith('sibling-') else reference.get(name)
            rows[name] = dict(
                name=name, kind=entry['kind'], tier=entry['grade'], review='',
                x70_address=hex(source['address']) if source else '', other_address=hex(entry['address']),
                x70_unit='main' if source else '', other_unit=unit,
                x70_ranges=json.dumps(source['ranges'] if source else []), other_ranges=json.dumps(entry['ranges']))
    return rows
