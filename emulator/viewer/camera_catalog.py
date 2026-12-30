"""Checked walkthrough capability definitions from the firmware catalog.

No body defaults: a definition binds a body, exact firmware and explicit Python
implementations. Resolving definitions does not construct or run a camera.
A body whose menu tables are not decoded yet omits `menus` (with its `stock`,
`menus` and `resources` implementations, `q_grid` and `symbols`); it runs the
stock features that need no menu, and menu navigation refuses.
"""
from functools import cached_property
from collections.abc import Mapping
from importlib import import_module
from pathlib import Path
import re
import json

from emulator.boards.profile import checked_bytes, document, freeze, number
from tools import firmware_registry as registry
from tools import stock_facts


# Ledger tiers whose pairs guides may use by name.
PAIRED_TIERS = frozenset(('identical', 'same-code', 'call-site', 'literal-identical'))

class CameraCatalog:
    def __init__(self, entry, data, *, root=registry.ROOT, facts=None):
        self.entry, self.root = entry, Path(root)
        self.facts = None if facts is None else freeze(facts)
        if (data.get('firmware_id') != entry['id']
                or data.get('firmware_sha256') != entry['source']['sha256']):
            raise ValueError('Walkthrough catalog identity differs from firmware/body')
        if not isinstance(data.get('body_id'), str) or not data['body_id']:
            raise ValueError('Walkthrough catalog requires a body identity')
        if type(data.get('schema')) is not int or data['schema'] != 1:
            raise ValueError('Unsupported walkthrough catalog schema')
        required = {'camera','stock','menus','resources'} if 'menus' in data else {'camera'}
        if not required <= data['implementations'].keys():
            raise ValueError('Walkthrough requires camera, stock, menus and resources implementations'
                             if 'menus' in data else 'Walkthrough requires a camera implementation')
        for role in data['implementations']:
            if not re.fullmatch(r'[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*:[A-Za-z_]\w*',
                                data['implementations'][role]):
                raise ValueError('Invalid walkthrough implementation reference')
        values = data['inputs']['bindings']
        if (not isinstance(values, dict) or not values
                or any(not isinstance(k, str) or not k or not isinstance(v, str) or not v
                       for k, v in values.items())):
            raise ValueError('Walkthrough inputs require explicit body bindings')
        budget = data['execution']['max_render_instructions']
        if type(budget) is not int or budget <= 0:
            raise ValueError('Walkthrough render budget must be a positive instruction count')
        for role, address in data.get('addresses', {}).items():
            number(address, positive=True)
        if 'menus' in data:
            self._check_menus(data)
        elif 'q_grid' in data or 'symbols' in data:
            raise ValueError('A Q grid and stock symbols require decoded menus')
        profile = data['profile']
        if profile.get('kind') not in ('registered', 'boot', 'configuration', 'builder', 'stock_sd'):
            raise ValueError('Walkthrough requires an explicit board graph selection')
        if profile['kind'] == 'stock_sd' and (set(profile) != {'kind', 'donor_firmware_id'}
                or not isinstance(profile['donor_firmware_id'], str)
                or not re.fullmatch(r'[a-z0-9]+(?:-[a-z0-9]+)*', profile['donor_firmware_id'])):
            raise ValueError('Stock SD walkthrough requires a declared donor firmware profile')
        if profile['kind'] == 'configuration' and (set(profile) != {'kind','configuration_id','overlays'}
                or not isinstance(profile['configuration_id'], str) or not profile['configuration_id']
                or not isinstance(profile['overlays'], list)
                or any(not isinstance(value, str) or not value for value in profile['overlays'])):
            raise ValueError('Walkthrough run configuration requires its ID and overlays')
        if profile['kind'] == 'registered' and set(profile) != {'kind'}:
            raise ValueError('Registered walkthrough graph has unexpected inputs')
        if profile['kind'] == 'boot' and (set(profile) != {'kind','configuration_id','overlays'}
                or not isinstance(profile['configuration_id'], str) or not profile['configuration_id']
                or not isinstance(profile['overlays'], list)
                or any(not isinstance(value, str) or not value for value in profile['overlays'])):
            raise ValueError('Walkthrough boot graph requires processor and body inputs')
        if profile['kind'] == 'builder' and (set(profile) != {'kind','configuration_id','overlays'}
                or not isinstance(profile['configuration_id'], str) or not profile['configuration_id']
                or not isinstance(profile['overlays'], list)
                or any(not isinstance(value, str) or not value for value in profile['overlays'])):
            raise ValueError('Walkthrough builder graph requires its configuration and overlays')
        self.data = freeze(data)

    @staticmethod
    def _check_menus(data):
        menus = data['menus']
        from .stock_menu import MenuLayout, CursorLayout
        MenuLayout.checked(menus['layout'])
        CursorLayout.checked(menus['cursor']['layout'])
        if not isinstance(menus['cursor']['symbol'],str) or not menus['cursor']['symbol']:
            raise ValueError('Menu cursor requires an explicit firmware symbol')
        if menus['cursor']['symbol'] not in data['addresses']:
            raise ValueError('Menu cursor requires a located stock address')
        if not menus['roles'] or any(not isinstance(s, str) or not s for s in menus['roles'].values()):
            raise ValueError('Menu roles require explicit symbol names')
        for role, symbol in menus['roles'].items():
            if symbol not in data['addresses']:
                raise ValueError('Menu role lacks a catalog address: '+role)
        for role in ('rows', 'columns'):
            number(data['q_grid'][role], positive=True)
        for route in menus['root_routes'].values():
            if (not re.fullmatch(r'[A-Za-z]\w*', route['entry'])
                    or route['entry'] == 'enter_menu_root'):
                raise ValueError('Invalid catalog menu entry method')
            if 'tab' in route:
                number(route['tab'])

    @classmethod
    def load(cls, firmware_id, *, root=registry.ROOT, entry=None):
        entry = registry.load(firmware_id) if entry is None else entry
        ref = entry.get('walkthrough')
        if ref is None:
            from tools.bringup.reference_inputs import firmware_document
            # Research facts with the catalog-owned control facts joined in.
            try:
                facts = firmware_document(entry, root=root)
            except FileNotFoundError:
                raise ValueError(f'No walkthrough capability catalog for {firmware_id}') from None
            if (facts.get('format_version') != 2 or facts.get('firmware_id') != firmware_id
                    or facts.get('firmware_sha256') != entry['source']['sha256']):
                raise ValueError('Walkthrough facts identity differs from firmware')
            located = facts['facts'].get('walkthrough')
            if (not isinstance(located, dict) or located.get('value') is None
                    or not isinstance(located.get('locator'),str) or not located['locator']):
                raise ValueError(f'No walkthrough capability catalog for {firmware_id}: walkthrough facts unresolved')
            return cls(entry, located['value'], root=root, facts=facts)
        return cls(entry, document(checked_bytes(root, ref), 'walkthrough catalog'), root=root)

    @classmethod
    def for_inventory(cls, inventory):
        from tools.firmware_registry import by_sha256
        entry = by_sha256(inventory.manifest['firmware_sha256'])
        if entry['id'] != inventory.manifest['target']:
            raise ValueError('Walkthrough build target differs from firmware catalog')
        return cls.load(entry['id'], entry=entry)

    @property
    def firmware_id(self):
        return self.data['firmware_id']

    @cached_property
    def modes(self):
        from tools.bringup.reference_inputs import firmware_document
        facts = self.facts if self.facts is not None else firmware_document(self.entry, root=self.root)
        ui_modes = facts['facts']['ui_modes']['value']
        if not isinstance(ui_modes, Mapping) or type(ui_modes.get('play')) is not int:
            raise ValueError('Walkthrough firmware facts require a located playback mode')
        modes = dict(self.data['modes'])
        if 'play' in modes and modes['play'] != ui_modes['play']:
            raise ValueError('Walkthrough playback mode differs from firmware facts')
        modes['play'] = ui_modes['play']
        return freeze(modes)

    @cached_property
    def configuration_location(self):
        facts = self.facts
        if facts is None:
            facts = json.loads((stock_facts.firmware_file(self.entry, 'facts.json')).read_bytes())
        if (facts.get('format_version') != 2 or facts.get('firmware_id') != self.firmware_id
                or facts.get('firmware_sha256') != self.entry['source']['sha256']):
            raise ValueError('Configuration facts identity differs from firmware')
        row = facts['facts'].get('cfgdata_location', {})
        value = row.get('value')
        if not row.get('locator') or not isinstance(value, Mapping):
            raise ValueError('Configuration location requires a positive located fact')
        if value.get('kind') not in ('direct', 'pointer'):
            raise ValueError('Unsupported configuration location kind')
        number(value['address'], positive=True)
        return freeze(value)

    @property
    def navigation(self):
        return self.data['menus']['navigation']

    @property
    def grid(self):
        return self.data['q_grid']

    @cached_property
    def menu_layout(self):
        from emulator.boards.profile import thaw
        from .stock_menu import MenuLayout
        return MenuLayout.checked(thaw(self.data['menus']['layout']))

    @cached_property
    def cursor_layout(self):
        from emulator.boards.profile import thaw
        from .stock_menu import CursorLayout
        return CursorLayout.checked(thaw(self.data['menus']['cursor']['layout']))

    @cached_property
    def root_titles(self):
        return {int(k): v for k, v in self.data['menus']['root_titles'].items()}

    @cached_property
    def root_routes(self):
        return {int(k): v for k, v in self.data['menus']['root_routes'].items()}

    @cached_property
    def page_tabs(self):
        return {int(k): v for k, v in self.data['menus']['page_tabs'].items()}

    @cached_property
    def profile(self):
        selected = self.data['profile']
        if selected['kind'] == 'registered':
            from tools.emulator.prepare.firmware_profile import resolve
            profile = resolve(self.firmware_id, entry=self.entry, root=self.root)
        elif selected['kind'] == 'builder':
            from tools.emulator.prepare.catalog_board import Preparation
            profile = Preparation.resolve(configuration_id=selected['configuration_id'],
                                          overlays=selected['overlays'], root=self.root)
        elif selected['kind'] == 'configuration':
            profile = RunConfigurationProfile.resolve(self.firmware_id, selected['configuration_id'],
                                                      tuple(selected['overlays']))
        elif selected['kind'] == 'stock_sd':
            from tools.bringup.reference_inputs import _verified_selection
            from emulator.boards.boot_profile import resolve_boot
            reference = _verified_selection(self.entry)
            donor = resolve_boot(selected['donor_firmware_id'], root=self.root)
            profile = StockSdProfile(reference['body'], donor)
        else:
            from emulator.boards.boot_profile import resolve_boot
            profile = resolve_boot(self.firmware_id, configuration_id=selected['configuration_id'],
                                   overlays=selected['overlays'], root=self.root)
        if profile.board['id'] != self.data['body_id']:
            raise ValueError('Walkthrough body differs from checked emulator graph')
        if selected['kind'] == 'builder' and profile.firmware_id != self.firmware_id:
            raise ValueError('Walkthrough builder graph selects another firmware')
        return profile

    @cached_property
    def stock_routine_profile(self):
        """Bind the builder's selected run to the local files for isolated stock calls."""
        profile = self.profile
        if self.data['profile']['kind'] == 'builder':
            return registry.emulator_profile(self.entry, configuration_id=profile.configuration_id,
                                             overlays=profile.overlays)
        return profile

    def implementation(self, role):
        module, name = self.data['implementations'][role].split(':')
        return getattr(import_module(module), name)

    def body_keys(self, board):
        if self.facts is None:
            raise ValueError('Physical body keys require located firmware facts')
        from emulator.boards.profile import thaw
        from emulator.testbed.body_keys import BodyKeys
        from tools.bringup.physical_keys import adc_input
        return BodyKeys(board, thaw(self.facts), thaw(self.data['inputs']['bindings']), resolve_adc=adc_input)

    def address(self, role, symbols):
        name = self.data['menus']['roles'][role]
        expected = self.data['addresses'][name]
        if name in symbols and symbols[name] != expected:
            raise ValueError('Linked menu symbol differs from catalog: '+name)
        return expected

    def cursor_address(self, symbols):
        name = self.data['menus']['cursor']['symbol']
        expected = self.data['addresses'][name]
        if name in symbols and symbols[name] != expected:
            raise ValueError('Linked menu cursor differs from located stock address')
        return expected

    @cached_property
    def paired_symbols(self):
        """Stock names the body's X70 pair ledger (`mod-symbols.tsv`) matches to this
        firmware by identical code, the same code or the same call sites, and the
        data that the mod build links (paired literal loads or a review): the stock
        functions and state the X70 guides use by name. Weak pairs are left out.
        Located addresses and linked symbols take precedence; a body with no ledger
        has none. Published facts give the names in the body's symbol list, then the rest."""
        from tools import firmware_registry
        if published := stock_facts.selected():
            path = published / self.entry['id'] / stock_facts.PAIRED_SYMBOLS
            if not path.is_file():
                return {}
            from decomp.tools import stock_symbols
            listed = {name: row['address'] for names in stock_symbols.units(self.entry).values()
                      for name, row in names.items() if row['grade'] in PAIRED_TIERS}
            return listed | json.loads(path.read_text())['symbols']
        try:
            ledger = firmware_registry.path(self.entry, 'ledger') / 'mod-symbols.tsv'
        except firmware_registry.RegistryError:
            return {}
        if not ledger.is_file():
            return {}
        rows = ledger.read_text().splitlines()
        header = rows[0].split('\t')
        name, other, tier, review = (header.index(column) for column in ('name', 'other_address', 'tier', 'review'))
        symbols = {}
        for row in rows[1:]:
            fields = row.split('\t')
            paired = (fields[tier] in PAIRED_TIERS
                      or fields[tier] in ('reviewed-data', 'reviewed-native-data') and fields[review].strip())
            if paired and fields[other]:
                symbols[fields[name]] = int(fields[other], 16)
        return symbols

    def stock_symbols(self):
        # This legacy symbol reader supports explicit registry targets. Never
        # inherit its process default when looking up a different firmware.
        if 'symbols' not in self.data:
            return dict(self.data.get('addresses', {}))
        source = self.data['symbols']
        if 'fact' in source:
            if self.facts is None:
                raise ValueError('Stock symbols require located firmware facts')
            rows = self.facts['facts'][source['fact']]['value']['symbols']
            symbols = {name:row['address'] for name,row in rows.items() if row['unit']==source['unit']}
        else:
            from decomp.tools.mod import build
            build.configure_target(self.firmware_id)
            symbols = build.read_symbols(source['unit'])
        for name, address in self.data['addresses'].items():
            if name in symbols and symbols[name] != address:
                raise ValueError('Stock symbol differs from walkthrough catalog: '+name)
        return {**symbols, **self.data['addresses']}

    @cached_property
    def bitmap_catalog(self):
        from tools.bringup.reference_inputs import firmware_document
        source = self.data['resources']['bitmap_catalog']['fact']
        facts = self.facts if self.facts is not None else firmware_document(self.entry, root=self.root)
        if (facts['firmware_id'] != self.firmware_id
                or facts['firmware_sha256'] != self.entry['source']['sha256']):
            raise ValueError('Bitmap catalog facts identify another firmware')
        value = facts['facts'][source]['value']
        if value is None:
            raise ValueError('Bitmap catalog layout is unresolved')
        return {**{key: value[key] for key in (
            'table', 'final_table', 'final_first_index', 'last_index')},
            'kind_bytes': value['layout']['kind_bytes']}


class StockSdProfile:
    """An identified XPP body using a declared sibling's peripheral fixture."""

    def __init__(self, body, donor):
        if body['soc_id'] != 'xpp' or donor.soc['id'] != body['soc_id']:
            raise ValueError('Stock SD walkthrough requires a shared X-Processor Pro graph')
        self.board = freeze(body)
        self.donor = donor


class RunConfigurationProfile:
    """A catalog run configuration selected as a walkthrough board graph.

    Bodies whose boards open from a run configuration and the update file (the
    X-Processor 5 catalog session) have no resolved armv7 board profile; the
    selection names the body, the firmware and the overlays it applies.
    """

    def __init__(self, selection, overlays):
        self.selection = selection
        self.board = freeze(dict(id=selection.configuration['body_id']))
        self.boot_inputs = freeze(dict(configuration_id=selection.id, overlays=list(overlays)))

    @classmethod
    def resolve(cls, firmware_id, configuration_id, overlays):
        from tools.emulator.prepare import run_configuration
        selection = run_configuration.resolve(configuration_id, overlays=overlays)
        if selection.firmware_id != firmware_id:
            raise ValueError('Walkthrough run configuration selects another firmware')
        return cls(selection, overlays)

    @property
    def digest(self):
        return self.selection.digest
