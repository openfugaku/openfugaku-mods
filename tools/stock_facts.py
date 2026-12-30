"""Where a build finds the facts it needs about a stock firmware.

Facts are names, addresses, extents, layouts and declarations of stock code. In
a checkout with the decompilation they come from its ledgers. FUJIMOD_STOCK_FACTS
selects published facts instead, and a checkout without the decompilation uses
`catalog/stock-facts`. It names a directory with, for each firmware id:

    <id>/stock-symbols.generated.json     names, addresses, extents, grades
    <id>/declarations/                    api.h and api/; include/ and app/ are include roots
    <id>/<name>.generated.json            one file per ledger document below
    <id>/function-bounds.generated.tsv    every function's ranges
    <id>/symbols.generated.tsv            the ledger's symbol table; api.generated.h on AArch64
    <id>/emulator-inputs.generated.json   inputs of an emulated board
    <id>/paired-symbols.generated.json    more X70 names on this body, for walkthroughs

Nothing falls back from published facts to a ledger: a missing file stops the
build that needs it.
"""
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENV = 'FUJIMOD_STOCK_FACTS'
DIRECTORY = ROOT / 'catalog/stock-facts'
SUFFIX = '.generated.json'
# What an emulated board of the firmware is given: its image manifest and storage fixtures.
EMULATOR_INPUTS = 'emulator-inputs.generated.json'
# Where the X70's stock names are on a body, for walkthroughs, as far as its symbol list does not say so.
PAIRED_SYMBOLS = 'paired-symbols.generated.json'
# The firmware whose stock declarations every ARM32 body's mods include.
REFERENCE = 'x70-110'


def selected():
    """The published facts directory in use, or None when facts come from the ledgers."""
    if value := os.environ.get(ENV):
        return Path(value).resolve()
    return None if (ROOT / 'decomp/app').is_dir() else DIRECTORY


def published_name(name):
    """The published name of a ledger document: one flat file, with JSON and TSV always marked generated."""
    name = name.replace('/', '-')
    stem, dot, kind = name.rpartition('.')
    return name if '.generated.' in name or kind not in ('json', 'tsv') else f'{stem}.generated.{kind}'


def _document(firmware_id, private, name=None):
    directory = selected()
    return private if directory is None else directory / firmware_id / published_name(name or private.name)


def firmware_file(entry, name):
    """A registry entry's facts document, such as facts.json or update-load-map.json."""
    private = Path(entry['_dir']) / name
    return private if selected() is None else _document(entry['id'], private)


def facts_input(firmware_id, name='facts.json'):
    """The path from the root under which a build records a facts document it read."""
    from tools import firmware_registry
    return firmware_file(firmware_registry.load(firmware_id), name).relative_to(ROOT).as_posix()


def private_ledger(firmware_id):
    """The firmware's decompilation ledger, for code that writes facts or checks how they were found."""
    return ROOT / 'decomp/firmwares' / firmware_id


def ledger_file(firmware_id, name):
    """A document of the firmware's decompilation ledger, such as mod-layout.json."""
    return _document(firmware_id, private_ledger(firmware_id) / name, name)


def registered_ledger_file(entry, name):
    """A document in the ledger directory the registry gives, which for the X70 is `decomp` itself."""
    if selected() is not None:
        return ledger_file(entry['id'], name)
    from tools import firmware_registry
    return firmware_registry.path(entry, 'ledger') / name


def target_file(target, key):
    """The layout, symbol or facts document a mod target names. Published layouts are a file of their
    own, also for a body whose ledger keeps them in its facts document."""
    return _document(target['firmware'], ROOT / target[key], 'mod-layout.json' if key == 'layout_map' else None)


def firmwares_with(name):
    """Every firmware id whose ledger has one document."""
    directory = selected()
    if directory is None:
        return sorted(path.parent.name for path in (ROOT / 'decomp/firmwares').glob('*/' + name))
    return sorted(path.parent.name for path in directory.glob('*/' + published_name(name)))


def include_roots(firmware_id=REFERENCE):
    """The two directories stock headers are included from: shared ones, then the application's."""
    directory = selected()
    base = ROOT / 'decomp' if directory is None else directory / firmware_id / 'declarations'
    return base / 'include', base / 'app'


def include_flags(firmware_id=REFERENCE):
    """Compiler flags that find stock headers after every other include directory."""
    return [f'-idirafter{root}' for root in include_roots(firmware_id)]


def header(name, firmware_id=REFERENCE):
    """One stock header by its include name, such as ui/record/frame_policy.h."""
    roots = include_roots(firmware_id)
    return next((path for root in roots if (path := root / name).is_file()), roots[-1] / name)
