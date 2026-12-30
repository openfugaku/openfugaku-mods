"""Walkthrough inventory loaded from the build's catalog menu manifest."""
from tools.walkthroughs.card_json import card_json
from pathlib import Path

from decomp.tools import mod_thumb
from decomp.tools.mod_menu_manifest import validate

# Wire values from enum FM_MenuKind, shared by legacy declarations and the tree.
MENU_ITEM_KINDS = dict(enumerate(('page', 'group', 'value', 'command', 'info', 'link')))

def number(value):
    return int(value, 0) if isinstance(value, str) else value


class Inventory:
    def __init__(self, build):
        self.build = Path(build)
        self.manifest = card_json((self.build/'manifest.json').read_bytes())
        reference = self.manifest.get('menu_manifest')
        if reference is None:
            raise ValueError('Rebuild mods: catalog menu manifest is missing')
        menu_bytes = self.path(reference['file']).read_bytes()
        self.menu_manifest = document = card_json(menu_bytes)
        validate(document)
        if (document['firmware_id'] != self.manifest['target']
                or document['firmware_sha256'] != self.manifest['firmware_sha256']):
            raise ValueError('Menu manifest firmware differs from the build')
        from emulator.viewer.camera_catalog import CameraCatalog
        self.camera_catalog = CameraCatalog.for_inventory(self)
        self.verify_regions()
        self.symbols = {name: row['address'] for name, row in document['symbols'].items()}
        self.symbol_sizes = {name: row['size'] for name, row in document['symbols'].items()}
        observation = document['walkthrough']
        for name in ('menu', 'qfn', 'binding', 'canvas', 'choice_sets'):
            setattr(self, name, observation[name])
        if self.menu is None and self.camera_catalog is not None and 'menus' in self.camera_catalog.data:
            # No lib/menu in this build: the stock menu state, as stock walkthroughs read it.
            from tools.bringup.reference_inputs import firmware_document
            remote = firmware_document(self.camera_catalog.entry)['facts']['remote_menu']['value']
            if remote is not None:
                stock = self.camera_catalog.stock_symbols()
                self.symbols.update({name: address for name, address in stock.items() if name not in self.symbols})
                self.menu = dict(cursor_active=remote['menu_active_address']
                                 - self.camera_catalog.cursor_address(self.symbols))
        self.action_choice_owners = {int(action): owner for action, owner in observation['action_choice_owners'].items()}
        self.qfn_action_bindings = {row['owner']: row for row in observation['qfn_action_bindings']}
        # Keep the linked manifest intact for native evidence checks. The
        # decoded row metadata is part of the in-memory inventory.
        self.items = {item['address']: dict(item) for item in document['items']}
        constants = document['owner_constants']
        for item in self.items.values():
            if 'stock_node' in item or 'inline' in item:
                # These contracts declare a native value or inline value picker.
                item['kind'] = 'value'
            else:
                kind = constants.get('FM_menu_kind_' + item['name'])
                item['kind'] = MENU_ITEM_KINDS.get(kind)
            if constants.get('FM_menu_computed_rows_' + item['name']):
                item['computed_rows'] = True
        if len(self.items) != len(document['items']):
            raise ValueError('Duplicate menu manifest owner')
        tree = document.get('menu_tree') or {'nodes': [], 'attachments': []}
        self.tree_nodes = tree['nodes']
        self.tree_attachments = tree['attachments']
        self.tree_nodes_by_name = {node['name']: node for node in self.tree_nodes}
        self.tree_nodes_by_id = {node['id']: node for node in self.tree_nodes}
        self.tree_records = next((row['assets']['menu_records']
                                 for row in self.manifest.get('libs', ())
                                 if 'menu_records' in (row.get('assets') or {})), {})
        self.native_settings = {owner: item['native'] for owner, item in self.items.items() if item.get('native') is not None}
        self.native_by_node = {row['node']: row for row in self.native_settings.values()}
        self.inline_choices = {owner: item['inline'] for owner, item in self.items.items() if item.get('inline') is not None}
        self.binding_choices = {int(owner): row for owner, row in observation['binding_choices'].items()}
        self.canvas_hosts = {int(host): dict(row, screens=set(row['screens']))
                             for host, row in observation['canvas_hosts'].items()}
        self.requirements = set(map(tuple, observation['requirements']))
        self.option_requirements = set(map(tuple, observation['option_requirements']))
        self.screen_requirements = set(map(tuple, observation['screen_requirements']))
        # An X-Processor 4 image records no native settings: the ones it adds options to join from their sources.
        from .stock_choices import added_choices
        self.stock_rows = {}  # menu id -> item
        for item in added_choices(self):
            self.items[item['address']] = item
            self.stock_rows[item['menu_id']] = item
            self.native_settings[item['address']] = self.native_by_node[item['stock_node']] = item['native']
            self.option_requirements.update((item['identity'], index) for index in range(item['choice_count']))
        self.choice_rows = {item['identity'] for item in self.items.values() if item['choice_capacity']}

    def qfn_items(self, owner):
        """The actual menu rows represented by a native assignment receiver."""
        if owner in self.qfn_action_bindings:
            return [self.items[address] for address in self.qfn_action_bindings[owner]['menu_owners']]
        return [self.items[owner]] if owner in self.items else []

    def qfn_owner(self, item):
        address = item['address'] if isinstance(item, dict) else item
        matches = [row['owner'] for row in self.qfn_action_bindings.values() if address in row['menu_owners']]
        if len(matches) > 1:
            raise ValueError('A menu action has multiple native assignment receivers')
        return matches[0] if matches else address

    def qfn_named_owner(self, name):
        matches = [row['owner'] for row in self.qfn_action_bindings.values() if row['name'] == name]
        if len(matches) == 1:
            return matches[0]
        if not matches and self.symbols.get(name) in self.items:
            return self.qfn_owner(self.symbols[name])
        raise ValueError('No unique declared native assignment named ' + name)

    def path(self, file):
        path = self.build/file
        if not path.resolve().is_relative_to(self.build.resolve()):
            raise ValueError('Build artifact path escapes the build')
        return path

    def member_offset(self, struct, member):
        """A linked C struct member's byte offset from the build's DWARF."""
        offsets = self.__dict__.setdefault('_member_offsets', {})
        if struct not in offsets:
            offsets[struct] = self._read_struct_members(struct)
        try:
            return offsets[struct][member]
        except KeyError:
            raise ValueError(
                f'Build {self.build} has no DWARF member {struct}.{member}') from None

    def _read_struct_members(self, struct):
        from elftools.dwarf.dwarf_expr import DWARFExprParser
        from elftools.elf.elffile import ELFFile

        path = self.path('mods.elf')
        if not path.is_file():
            raise ValueError(f'Build {self.build} has no linked mod ELF: {path}')
        with path.open('rb') as stream:
            dwarf = ELFFile(stream).get_dwarf_info(relocate_dwarf_sections=False)
            for unit in dwarf.iter_CUs():
                for die in unit.iter_DIEs():
                    if die.tag != 'DW_TAG_structure_type' or 'DW_AT_declaration' in die.attributes:
                        continue
                    name = die.attributes.get('DW_AT_name')
                    if name is None or _dwarf_name(name.value) != struct:
                        continue
                    members = {}
                    for child in die.iter_children():
                        if child.tag != 'DW_TAG_member':
                            continue
                        name = child.attributes.get('DW_AT_name')
                        if name is None:
                            continue
                        location = child.attributes.get('DW_AT_data_member_location')
                        if location is None:
                            bits = child.attributes.get('DW_AT_data_bit_offset')
                            if bits is not None:
                                members[_dwarf_name(name.value)] = bits.value // 8
                            continue
                        if isinstance(location.value, int):
                            members[_dwarf_name(name.value)] = location.value
                            continue
                        offset = 0
                        for op in DWARFExprParser(unit.structs).parse_expr(location.value):
                            if op.op_name in ('DW_OP_plus_uconst', 'DW_OP_constu'):
                                offset += op.args[0]
                            elif op.op_name.startswith('DW_OP_lit'):
                                offset += int(op.op_name.removeprefix('DW_OP_lit'))
                            else:
                                offset = None
                                break
                        if offset is not None:
                            members[_dwarf_name(name.value)] = offset
                    return members
        raise ValueError(f'Build {self.build} has no DWARF struct {struct}')

    def unloaded_section(self, name):
        """Bytes of an unloaded (INFO) section of the build's linked mods.elf:
        compiler-owned oracle data that the camera image never holds."""
        sections = self.__dict__.setdefault('_unloaded_sections', {})
        if name not in sections:
            from elftools.elf.elffile import ELFFile
            with self.path('mods.elf').open('rb') as stream:
                section = ELFFile(stream).get_section_by_name(name)
                if section is None or section['sh_flags'] & 2:
                    raise ValueError('Build has no unloaded section '+name)
                sections[name] = section.data()
        return sections[name]

    def verify_regions(self):
        """Bind declarations to the installed bytes before accepting evidence."""
        document = self.menu_manifest
        # An uninitialized region (bulk BSS) has no installed bytes and no file.
        expected = {row['file']: row for row in self.manifest['regions']
                    if row.get('initialization') != 'uninitialized'}
        expected.update({row['file']: row for row in self.manifest.get('sections', {}).values()
                         if row.get('changed') and row.get('file')})
        artifacts = {row['file']: row for row in document['artifacts']}
        if len(artifacts) != len(document['artifacts']) or artifacts.keys() != expected.keys():
            raise ValueError('Menu manifest installed artifacts differ from the build')
        self._artifacts = {}
        for file, row in artifacts.items():
            build = expected[file]
            raw = self.path(file).read_bytes()
            if len(raw) != row['size'] or row['size'] != build['size']:
                raise ValueError('Menu manifest differs from installed region/section bytes: '+file)
            self._artifacts[file] = raw
        for span in document['memory']:
            if (span['file'] not in artifacts or span['offset']+span['size'] > artifacts[span['file']]['size']
                    or span['address']+span['size'] > 2**64):
                raise ValueError('Menu manifest memory span exceeds installed artifact')

    def constant(self, name):
        try:
            return self.menu_manifest['owner_constants'][name]
        except KeyError:
            raise ValueError('Missing owner layout constant in menu manifest: '+name) from None

    def read(self, address, size):
        for span in self.menu_manifest['memory']:
            if span['address'] <= address and address+size <= span['address']+span['size']:
                offset = span['offset']+address-span['address']
                return self._artifacts[span['file']][offset:offset+size]
        raise ValueError(f'Unmapped build constant: {address:#x}')

    def word(self, address):
        """A linked word; a stored Thumb code pointer reads as its function,
        not the ARM entry stock is handed (decomp/tools/mod_thumb.py)."""
        value = int.from_bytes(self.read(address, 4), 'little')
        target = mod_thumb.entry_target(self.read, value)
        return value if target is None else target

    def string(self, address):
        result = bytearray()
        for index in range(256):
            char = self.read(address+index, 1)
            if char == b'\0':
                return result.decode('utf8')
            result.extend(char)
        raise ValueError('Unterminated menu label')


def _dwarf_name(value):
    return value.decode() if isinstance(value, bytes) else value
