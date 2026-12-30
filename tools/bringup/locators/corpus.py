"""Locator input and verified candidates from committed facts or a selected index."""
import json
from collections import defaultdict
from copy import deepcopy
from pathlib import Path
from weakref import WeakValueDictionary
from decomp.tools import stock_symbols
from tools import firmware_registry as registry
from tools import stock_facts
from .firmware_image import FirmwareImage


def _committed_symbols(entry, unit):
    """Committed address/name pairs for one firmware unit."""
    import csv
    result = []
    if stock_facts.selected() is not None:
        # The X70's application names cover the resident image and its overlays.
        units = stock_symbols.units(entry)
        selected = units.values() if entry['id'] == 'x70-110' else [units.get(unit, {})]
        return [(value['address'], name) for names in selected for name, value in names.items()]
    if entry['id'] == 'x70-110':
        paths = sorted((registry.path(entry, 'ledger') / 'app/symbols').glob('*.txt'))
        paths += sorted((registry.path(entry, 'ledger') / 'kernel').glob('*.symbols.txt'))
    else:
        base = registry.path(entry, 'ledger')
        table = base / 'symbols.tsv'
        if table.is_file():
            with table.open(newline='') as stream:
                for row in csv.DictReader(stream, delimiter='\t'):
                    if row.get('kind') in ('function', 'label') and row.get('unit', 'main') == unit:
                        try:
                            result.append((int(row['address'], 16), row['name']))
                        except (KeyError, ValueError):
                            pass
        symbol_root = base / 'symbols'
        overlays = set(registry.overlay_unit_names(entry))
        paths = (sorted((symbol_root / 'app').glob('*.txt')) if unit == 'main' or unit in overlays
                 else [symbol_root / f'{unit}.txt'])
    for path in paths:
        if not path.is_file():
            continue
        for line in path.read_text().splitlines():
            words = line.split('#', 1)[0].split()
            if len(words) >= 2:
                try:
                    result.append((int(words[0], 16), words[1]))
                except ValueError:
                    pass
    if unit == 'main':
        from tools.corpus import research_function_labels
        result.extend((address, name) for address, name, _ in research_function_labels(entry))
    return result


class CommittedFamilies:
    """Name and peer lookups from committed slices, symbols and peer rows."""

    def __init__(self):
        self._rows = {}
        self._pairs = {}
        self._pair_index = {}

    def _unit_rows(self, firmware, unit):
        key = firmware, unit
        if key in self._rows:
            return self._rows[key]
        from tools import function_bounds

        entry = registry.load(firmware)
        rows = {}
        try:
            for row in function_bounds.read(entry, unit):
                rows[row.entry] = {'key': dict(firmware=firmware, unit=unit, address=row.entry),
                                   'family': row.entry, 'names': [row.name] if row.name else [],
                                   'name_donors': []}
        except FileNotFoundError:
            pass
        for address, name in _committed_symbols(entry, unit):
            row = rows.get(address)
            if row is None:
                continue
            if name not in row['names']:
                row['names'].append(name)
        self._rows[key] = rows
        return rows

    def _peers(self, firmware):
        if firmware in self._pairs:
            return self._pairs[firmware]
        from tools import function_peers

        by_reference, by_address = {}, {}
        try:
            rows = function_peers.read(registry.load(firmware))
        except FileNotFoundError:
            rows = ()
        for row in rows:
            by_reference.setdefault(row.reference_entry, set()).add(
                (row.other_unit, row.other_entry))
            by_address[(row.other_unit, row.other_entry)] = row.reference_entry
        self._pairs[firmware] = by_reference
        self._pair_index[firmware] = by_address
        return by_reference

    def _units(self, firmware):
        return registry.unit_names(registry.load(firmware))

    def has_firmware(self, firmware):
        """Whether committed function-bound slices contain this firmware."""
        from tools import function_bounds

        entry = registry.load(firmware)
        for unit in registry.unit_names(entry):
            try:
                if function_bounds.read(entry, unit):
                    return True
            except FileNotFoundError:
                continue
        return False

    def _with_family(self, row):
        firmware = row['key']['firmware']
        if firmware == 'x70-110':
            row['family'] = row['key']['address']
        else:
            self._peers(firmware)
            row['family'] = self._pair_index[firmware].get(
                (row['key']['unit'], row['key']['address']), row['key']['address'])
        return row

    def _target_rows(self, firmware, reference):
        rows = []
        for unit, address in sorted(self._peers(firmware).get(reference, ())):
            row = self._unit_rows(firmware, unit).get(address)
            if row is None:
                row = {'key': dict(firmware=firmware, unit=unit, address=address),
                       'family': reference, 'names': [], 'name_donors': []}
                self._unit_rows(firmware, unit)[address] = row
            rows.append(row)
        return rows

    def find(self, name=None, *, address=None, firmware=None, unit=None):
        firmware = firmware or 'x70-110'
        units = [unit] if unit else self._units(firmware)
        found = []
        if address is not None:
            for selected in units:
                row = self._unit_rows(firmware, selected).get(address)
                if row is not None:
                    found.append(row)
        else:
            for selected in units:
                for row in self._unit_rows(firmware, selected).values():
                    if name in row['names']:
                        found.append(row)
        if name is not None and firmware != 'x70-110':
            seen = {(row['key']['unit'], row['key']['address']) for row in found}
            for row in self.find(name, firmware='x70-110'):
                for target in self._target_rows(firmware, row['key']['address']):
                    key = target['key']['unit'], target['key']['address']
                    if key in seen or (unit is not None and target['key']['unit'] != unit):
                        continue
                    seen.add(key)
                    found.append(target)
        return [self._with_family(row) for row in found]

    def members(self, family, firmware=None):
        firmware = firmware or 'x70-110'
        if firmware == 'x70-110':
            for unit in self._units('x70-110'):
                row = self._unit_rows('x70-110', unit).get(family)
                if row is not None:
                    return [self._with_family(row)]
            return []
        return [self._with_family(row) for row in self._target_rows(firmware, family)]

    def names(self, function, normalized_only=False):
        raise ValueError('committed function peers have no function ids')

    def references_to(self, firmware, address, *, unit=None):
        """Checked callers from the committed key-table reference slices."""
        from tools import key_table_references

        entry = registry.load(firmware)
        key = firmware, unit
        if not hasattr(self, '_references'):
            self._references = {}
        if key not in self._references:
            self._references[key] = key_table_references.read(entry)
        rows = [row for row in self._references[key]
                if row['target'] == address and (unit is None or row['unit'] == unit)]
        return [(
            dict(key=dict(firmware=firmware, unit=row['unit'], address=row['from_function']),
                 instructions=row['instructions']),
            dict(kind=row['kind'], site=row['site'], target=address, text=row['text']),
        ) for row in rows]


class CachedQueries:
    """Read-only queries over one immutable index, preserving native results."""
    def __init__(self,index):
        self.index=index
        self._addresses={}
        self._named={}

    def __getattr__(self,name):
        return getattr(self.index,name)

    def find(self,name=None,*,address=None,firmware=None,unit=None):
        if name is not None:
            key=name,address,firmware,unit
            if key not in self._named:
                self._named[key]=self.index.find(name,address=address,firmware=firmware,unit=unit)
            return deepcopy(self._named[key])
        if firmware is not None and address is not None:
            if firmware not in self._addresses:
                rows=defaultdict(list)
                for row in self.index.find(firmware=firmware):rows[row['key']['address']].append(row)
                self._addresses[firmware]=rows
            return deepcopy([row for row in self._addresses[firmware].get(address,())
                             if unit is None or row['key']['unit']==unit])
        return self.index.find(name,address=address,firmware=firmware,unit=unit)


class Corpus(FirmwareImage):
    def __init__(self, firmware_id, *, families=None, index_path=None, unit='main'):
        from tools import corpus as family_tools
        super().__init__(firmware_id, unit=unit)
        self._families = families
        self._explicit_index = index_path is not None
        self.index_path = Path(index_path or family_tools.INDEX).resolve()
        self.diagnostics = []
        self._cache = {}
        self._views = WeakValueDictionary({unit:self})

    @property
    def families(self):
        from tools import corpus as family_tools
        if self._families is None:
            self._families = next((view._families for view in self._views.values()
                                   if view._families is not None), None)
            if self._families is None:
                # A local research index can contain only a subset of the
                # bodies covered by the committed locator facts.
                if self._explicit_index or not self._has_committed_bounds():
                    try:
                        self._families = family_tools.open_index(self.index_path)
                    except FileNotFoundError:
                        pass
                if self._families is None:
                    self._families = CommittedFamilies()
            for view in self._views.values():
                view._families = self._families
        return self._families

    @property
    def has_families(self):
        """Availability of the family source, without opening it."""
        return (self._families is not None or self._has_committed_bounds()
                or self.index_path.is_file())

    def _has_committed_bounds(self):
        from tools import function_bounds

        return (function_bounds.slice_path(self.entry)).is_file()

    def bounds_members(self, name=None, address=None, unit=None):
        """Function-bound rows matching a name or address, without a family index."""
        from tools import function_bounds

        units = (unit,) if unit is not None else registry.unit_names(self.entry)
        found = []
        for selected in units:
            try:
                rows = function_bounds.read(self.entry, selected)
            except FileNotFoundError:
                continue
            for row in rows:
                if name is not None and row.name != name:
                    continue
                if address is not None and row.entry != address:
                    continue
                found.append(dict(key=dict(address=row.entry, unit=selected), family=0,
                                  name_donors=[]))
        return found

    def in_unit(self, unit):
        if unit == self.unit:
            return self
        if unit in self._views:return self._views[unit]
        index_path = self.index_path if self._explicit_index else None
        result = Corpus(self.entry['id'], families=self._families, index_path=index_path, unit=unit)
        result.diagnostics = self.diagnostics
        result._cache=self._cache;result._views=self._views;self._views[unit]=result
        return result

    def cached(self,name,operation):
        key=self.unit,name
        if key not in self._cache:
            try:self._cache[key]=operation()
            except ValueError as error:self._cache[key]=ValueError(str(error))
        if isinstance(self._cache[key],ValueError):raise ValueError(str(self._cache[key]))
        return self._cache[key]

    def verified(self, name, probe):
        """Try every graded name candidate; require one verified semantic result."""
        hits = (self.families.find(name, firmware=self.entry['id'], unit=self.unit)
                if self.has_families else self.bounds_members(name, unit=self.unit))
        return self.verify_candidates(name, hits, lambda view, entry: probe(entry))

    def verified_any_unit(self, name, probe):
        hits = (self.families.find(name, firmware=self.entry['id'])
                if self.has_families else self.bounds_members(name))
        return self.verify_candidates(name, hits, probe)

    def verified_family(self, reference, name, probe):
        """Resolve a nameless donor family by its curated function key."""
        if not self.has_families:
            raise ValueError(f'{name}: no family index; function bounds cannot cross-reference families')
        donor = self.families.find(firmware=reference['firmware'], unit=reference['unit'], address=reference['address'])
        if len(donor) != 1:
            raise ValueError(f'{name}: reference function missing from index')
        hits = self.families.members(donor[0]['family'], firmware=self.entry['id'])
        return self.verify_candidates(name, hits, probe)

    def verify_candidates(self, name, hits, probe):
        accepted, attempts = {}, []
        for member in hits:
            entry = member['key']['address']
            unit = member['key'].get('unit', 'main')
            basis = dict(entry=entry, unit=unit, family=member['family'], name_donors=member.get('name_donors', []))
            try:
                value, details = probe(self.in_unit(unit), entry)
            except (ValueError, KeyError, IndexError) as error:
                attempts.append(dict(**basis, rejected=str(error)))
                continue
            attempts.append(dict(**basis, value=value, details=details))
            key = json.dumps(value, sort_keys=True)
            accepted.setdefault(key, (value, basis | details))
        self.diagnostics.append(dict(symbol=name, candidates=attempts))
        if len(accepted) != 1:
            reasons = '; '.join(f'{a["entry"]:#x}: {a["rejected"]}' for a in attempts if 'rejected' in a)
            raise ValueError(f'{name}: {len(hits)} candidates, {len(accepted)} verified results'
                             + (f' ({reasons})' if reasons else ''))
        return next(iter(accepted.values()))
