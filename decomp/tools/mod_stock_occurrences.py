"""Build-time stock menu identities and the EXR II provider's row bindings."""
from dataclasses import dataclass
import json
from pathlib import Path
import re

from decomp.tools import strict_json
from tools import stock_facts

MODS = Path(__file__).resolve().parents[1] / 'mods'
CATALOG = MODS / 'lib/menu-tree/stock-occurrences.json'
EXR2 = MODS / 'lib/stock-menu/exr2/occurrences.json'
# The located rows of a body without a hand-written table: a `mod_layouts` field
# of its facts (tools/bringup/locators/stock_occurrences.py), {PAGE__ROW: key}.
LOCATED_FIELD = 'STOCK_OCCURRENCES'
IDENTIFIER = r'[a-z][a-z0-9_]*'
ROW_NAME = re.compile(rf'{IDENTIFIER}\.{IDENTIFIER}\Z')


class OccurrenceError(ValueError):
    """Invalid or ambiguous stock occurrence facts."""


@dataclass(frozen=True)
class StockRow:
    anchor: str
    page: str
    key: int


@dataclass(frozen=True)
class StockOccurrences:
    names: frozenset[str]
    rows: dict[str, StockRow]
    legacy_names: frozenset[str]
    inputs: tuple[Path, ...]


def _document(path):
    try:
        data = strict_json.load(path)
    except strict_json.DuplicateKeyError as error:
        raise OccurrenceError(f'{path.name}: ambiguous stock occurrence facts for {error.key}') from error
    except (OSError, json.JSONDecodeError) as error:
        raise OccurrenceError(f'{path.name}: {error}') from error
    if not isinstance(data, dict) or data.get('schema') != 1:
        raise OccurrenceError(f'{path.name}: expected stock occurrence schema 1')
    return data


def _bindings(firmware, table, names):
    rows = {}
    native_rows = {}
    anchors = {}
    for name, binding in table.items():
        if name not in names:
            raise OccurrenceError(f'{firmware}: unknown stock occurrence {name}')
        if (not isinstance(binding, dict) or set(binding) != {'anchor', 'page', 'key'}
                or any(not isinstance(binding[field], str) or not re.fullmatch(IDENTIFIER, binding[field])
                       for field in ('anchor', 'page'))):
            raise OccurrenceError(f'{firmware}: invalid stock row binding for {name}')
        try:
            raw_key = binding['key']
            key = int(raw_key, 0) if isinstance(raw_key, str) else raw_key
        except ValueError:
            key = None
        if type(key) is not int or not 0 <= key < 0x7ffffffe:
            raise OccurrenceError(f'{firmware}: invalid stock row key for {name}')
        anchor = binding['anchor']
        native = (binding['page'], key)
        other = native_rows.get(native) or anchors.get(anchor)
        if other:
            raise OccurrenceError(f'{firmware}: ambiguous stock occurrences {other} and {name}')
        native_rows[native] = anchors[anchor] = name
        rows[name] = StockRow(anchor, *native)
    return rows


def constant(name):
    """The located layout constant of an occurrence name: page.row -> PAGE__ROW."""
    page, row = name.split('.')
    if '__' in page or '__' in row:
        raise OccurrenceError(f'stock occurrence {name} has no unambiguous constant name')
    return f'{page}__{row}'.upper()


def _located(firmware, firmware_sha256, names, anchors):
    """(rows, facts path) from the body's located STOCK_OCCURRENCES; no rows where it is not published."""
    from tools import firmware_registry as registry
    try:
        entry = registry.load(firmware)
    except registry.RegistryError:
        return {}, None
    path = stock_facts.firmware_file(entry, 'facts.json')
    if not path.is_file():
        return {}, None
    try:
        document = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise OccurrenceError(f'{firmware}: {error}') from error
    if document.get('firmware_sha256') != (firmware_sha256 or entry['source']['sha256']):
        raise OccurrenceError(f'{firmware}: located stock occurrence identity differs from firmware')
    layouts = ((document.get('facts') or {}).get('mod_layouts') or {}).get('value') or {}
    field = (layouts.get('fields') or {}).get(LOCATED_FIELD) or {}
    if field.get('status') != 'reviewed':
        return {}, path
    by_constant = {constant(name): name for name in names}
    table = {}
    for key_name, key in field['constants'].items():
        name = by_constant.get(key_name)
        if name is None or name not in anchors:
            raise OccurrenceError(f'{firmware}: located stock occurrence {key_name} names no reference row')
        table[name] = dict(anchor=anchors[name], page=name.split('.')[0], key=key)
    return _bindings(firmware, table, names), path


def read(firmware=None, firmware_sha256=None):
    """Resolve a target's stock rows. A known name without a binding is absent.

    A body binds its rows in the hand-written EXR II table or, without one,
    through its located STOCK_OCCURRENCES fact, whose anchors are the
    hand-written rows'. Without a target, declaration-only tools may name a
    row any hand-written table binds. The legacy anchor is the existing
    internal ID, shared by bodies.
    """
    catalog = _document(CATALOG).get('rows')
    if (not isinstance(catalog, list) or
            any(not isinstance(name, str) or not ROW_NAME.fullmatch(name) for name in catalog)):
        raise OccurrenceError(f'{CATALOG.name}: expected stock occurrence names of the form page.row')
    names = frozenset(catalog)
    if len(names) != len(catalog):
        raise OccurrenceError(f'{CATALOG.name}: ambiguous stock occurrence names')

    tables = _document(EXR2).get('firmwares')
    if not isinstance(tables, dict):
        raise OccurrenceError(f'{EXR2.name}: expected firmware bindings')
    all_rows = {}
    selected = None
    for body, spec in tables.items():
        if (not isinstance(spec, dict) or not isinstance(spec.get('rows'), dict)
                or not isinstance(spec.get('firmware_sha256'), str)):
            raise OccurrenceError(f'{body}: invalid stock occurrence table')
        rows = _bindings(body, spec['rows'], names)
        for name, row in rows.items():
            previous = all_rows.setdefault(name, row)
            if previous.anchor != row.anchor:
                raise OccurrenceError(f'{body}: ambiguous anchor for stock occurrence {name}')
        if body == firmware:
            if firmware_sha256 is not None and firmware_sha256 != spec['firmware_sha256']:
                raise OccurrenceError(f'{body}: stock occurrence table identity differs from firmware')
            selected = rows
    inputs = (CATALOG, EXR2, Path(__file__).resolve())
    if firmware is not None and selected is None:
        selected, facts = _located(firmware, firmware_sha256, names,
                                   {name: row.anchor for name, row in all_rows.items()})
        inputs += (facts,) if facts else ()
    legacy = frozenset(row.anchor for row in all_rows.values())
    return StockOccurrences(names, all_rows if firmware is None else selected, legacy, inputs)


A7 = MODS / 'lib/menu-provider-stock/a7/occurrences.json'
# The stock lists a row can follow (lib/actions/fm_declarations.py A7_ROW_LISTS, and custom_save).
A7_LISTS = ('image', 'raw_conversion', 'custom_save', 'movie', 'shooting_setting', 'af_mf', 'setup',
            'screen_setup', 'save_data', 'button_dial')


@dataclass(frozen=True)
class A7Row:
    list_name: str
    key: int | None  # None: this body's list has no such stock row; the mod's row ends it
    mode: str
    child: str | None


def read_a7(firmware, firmware_sha256, selected, names):
    """Resolve the stock table binding for the selected A7 presentation."""
    tables = _document(A7).get('firmwares')
    if not isinstance(tables, dict):
        raise OccurrenceError(f'{A7.name}: expected firmware bindings')
    spec = tables.get(firmware)
    if spec is None:
        return None, {}, A7
    if (not isinstance(spec, dict) or not isinstance(spec.get('rows'), dict)
            or firmware_sha256 != spec.get('firmware_sha256')):
        raise OccurrenceError(f'{firmware}: stock occurrence table identity differs from firmware')
    ordered = 'menu-order-xpp' in selected and 'menu_order' in spec
    profile = spec.get('menu_order' if ordered else 'default')
    if not isinstance(profile, str) or not re.fullmatch(IDENTIFIER, profile):
        raise OccurrenceError(f'{firmware}: invalid stock menu profile')
    rows, native = {}, {}
    for name, row in spec['rows'].items():
        if name not in names:
            raise OccurrenceError(f'{firmware}/{profile}: unknown stock occurrence {name}')
        if not isinstance(row, dict):
            raise OccurrenceError(f'{firmware}/{profile}: invalid stock occurrence {name}')
        list_name, key, mode, child = (row.get(field) for field in ('list', 'key', 'mode', 'child'))
        if (list_name not in A7_LISTS
                or not (key is None and mode == 'append' or type(key) is int and 0 <= key < 0x7fff)
                or mode not in ('after', 'append', 'layout')
                or (mode == 'layout' and (not isinstance(child, str) or not re.fullmatch(IDENTIFIER, child)))
                or (mode != 'layout' and child is not None)):
            raise OccurrenceError(f'{firmware}/{profile}: invalid stock occurrence {name}')
        physical = (list_name, key)
        if key is not None and physical in native:
            raise OccurrenceError(
                f'{firmware}/{profile}: ambiguous stock occurrences {native[physical]} and {name}')
        native[physical] = name
        if mode == 'layout' and not ordered:
            mode, child = 'after', None
        rows[name] = A7Row(list_name, key, mode, child)
    return profile, rows, A7
