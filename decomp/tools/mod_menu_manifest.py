"""Compile menu declarations and observation contracts into the catalog manifest."""
import json
import hashlib
from pathlib import Path
import struct
from functools import cache, cached_property
from decomp.tools import mod_thumb
from decomp.tools.mod_elf import load_elf

MENU_FIELDS = ('magic', 'version', 'item_size', 'parent', 'parent_item', 'label',
               'key', 'page', 'open_page', 'event', 'input', 'activate', 'fn_action',
               'q_assignable', 'node_size', 'cursor_active', 'binding_id')
QFN_FIELDS = ('magic', 'version', 'binding_size', 'owner', 'choices', 'fn_action',
              'setting', 'setting_size', 'setting_context', 'setting_apply',
              'used', 'bindings', 'staged', 'active', 'session', 'trigger_phase', 'capacity', 'assignments', 'stock_choice')
BINDING_FIELDS = ('magic', 'version', 'binding_size', 'apply', 'capacity')
LINKED_CHOICE_BYTES = 32  # struct x70_menu_linked_choice: item, provider, slot, label[20]
CANVAS_FIELDS = ('magic', 'version', 'host_size', 'screens', 'screen_count', 'screen_size',
                 'id', 'live_host', 'live_screen', 'live_busy')


def number(value):
    return int(value, 0) if isinstance(value, str) else value


def hidden_stock_subtree(stock, hidden_edges, entry_roots=()):
    """Stock nodes whose every menu path crosses a compiled hidden row."""
    blocked = set()
    pending = []
    for parent, key in hidden_edges:
        if parent in stock.nodes:
            child = stock.row(parent, key)['child']
            if child in stock.nodes:
                pending.append(child)
    while pending:
        node = pending.pop()
        if node in blocked:
            continue
        blocked.add(node)
        pending.extend(row['child'] for row in stock.nodes[node]['rows']
                       if row['child'] in stock.nodes)
    # A shared descriptor may also be opened from a visible path. Keep that
    # descriptor and everything below it in the required inventory.
    roots = set(entry_roots) | {node for node in stock.nodes if not stock.incoming[node]}
    changed = True
    while changed:
        changed = False
        for node in tuple(blocked):
            if node in roots or any(parent not in blocked and (parent, key) not in hidden_edges
                                    for parent, key in stock.incoming[node]):
                blocked.remove(node)
                changed = True
    return blocked


class CompiledInventory:
    def __init__(self, build, manifest, elf_bytes):
        from decomp.tools import mod_menu_resources, mod_menu_settings
        self.build = Path(build)
        self.manifest = manifest
        self.elf_bytes = elf_bytes
        self.elf = load_elf(elf_bytes)
        if self.elf.elfclass != 32 or not self.elf.little_endian:
            raise ValueError('Walkthrough compiler contracts require a little-endian ARM32 ELF')
        self.artifact_contents = self.verify_regions()
        self.symbols = {s.name: s['st_value'] for s in self.elf.iter_symbols()
                        if s.name and s['st_shndx'] != 'SHN_UNDEF'}
        self.menu = self.contract('.x70mod.menu_walkthrough_layout', MENU_FIELDS, 0x7857544d)
        self.qfn = self.contract('.x70mod.qfn_walkthrough_layout', QFN_FIELDS, 0x78575451, version=6)
        self.binding = self.contract('.x70mod.walkthrough_binding_layout', BINDING_FIELDS, 0x78575442)
        compiled = mod_menu_resources.inspect(elf_bytes)
        entries = compiled['items']
        if entries != self.manifest.get('menu_text', {}).get('items', []):
            raise ValueError('Manifest menu inventory differs from the linked ELF')
        if self.menu and self.menu['item_size'] != compiled['item_size']:
            raise ValueError('Menu declaration size differs between compiler contracts')
        if entries and self.menu is None:
            raise ValueError('Rebuild mods: walkthrough compiler contract is missing')
        self.items, self.requirements = {}, set()
        ownership = {s['name']: s['mod'] for s in self.manifest['symbols'] if 'mod' in s}
        # A projected row is compiled in the projection's library and belongs
        # to the mod that declared it.
        ownership.update({name: owner for name, owner in _declared_record_owners(self.manifest).items()
                          if name in ownership})
        enrolled = {}
        section = self.elf.get_section_by_name('.x70mod.walkthrough_actions')
        if section:
            raw = section.data()
            if section['sh_flags'] & 2 or len(raw) % 8:
                raise ValueError('Invalid unloaded Q/Fn enrollment metadata')
            records = list(struct.iter_unpack('<2I',raw))
            enrolled = dict(records)
            if any(mask & ~3 for _,mask in records):
                raise ValueError('Invalid Q/Fn assignment surface mask')
            if len(enrolled) != len(records):
                raise ValueError('Duplicate Q/Fn enrollment metadata')
            if enrolled and self.qfn is None:
                raise ValueError('Q/Fn enrollment requires its compiler layout contract')
        declared_actions = self.elf.get_section_by_name('.x70mod.qfn_action_bindings')
        enrollments = len(enrolled) + (declared_actions['sh_size'] // 20 if declared_actions else 0)
        if self.qfn is not None and enrollments > self.qfn['capacity']:
            raise ValueError(f'{enrollments} Q/Fn enrollments exceed the generated capacity '
                             f'{self.qfn["capacity"]} (X70_QFN_MAX)')
        bindings = {}
        if entries:
            layout = self.contract(mod_menu_settings.SECTION, mod_menu_settings.FIELDS, mod_menu_settings.MAGIC, version=2)
            if layout is None or layout['declaration_size'] <= 0:
                raise ValueError('Missing menu settings compiler contract')
            start, end = self.symbols['__x70_menu_settings_start'], self.symbols['__x70_menu_settings_end']
            width = layout['declaration_size']
            if end < start or (end-start) % width:
                raise ValueError('Truncated menu setting declarations')
            for offset in range(start, end, width):
                owner = self.word(offset+layout['item'])
                if owner in bindings:
                    raise ValueError('Duplicate menu setting owner')
                bindings[owner] = self.word(offset+layout['binding'])
        self.never_shown = self.never_shown_items()
        from decomp.tools import mod_menu_control_rows
        self.control_rows = control_rows = mod_menu_control_rows.read(self)
        if control_rows is not None:
            self.never_shown |= {self.symbols[record] for record in control_rows.unused}
        for entry in entries:
            name = entry['name']
            address = self.symbols[name]
            if name not in ownership:
                raise ValueError('Menu declaration lacks mod ownership: ' + name)
            fields = {key: self.word(address + self.menu[key]) for key in MENU_FIELDS[3:14]}
            if address not in bindings:
                raise ValueError('Menu declaration lacks its settings binding: '+name)
            fields.update(name=name, mod=ownership[name], address=address, binding=bindings[address],
                          choice_capacity=entry['choice_entries'])
            fields['label_text'] = self.string(fields['label']) if fields['label'] else name
            if control_rows is not None and name in control_rows.names:
                name, label = control_rows.names[name]
                fields.update(name=name, label_text=label or fields['label_text'])
                self.symbols[name] = address
            fields['identity'] = fields['mod'] + '/' + name
            surfaces = []
            # Standalone pages are reached through aliases. Fn-only declarations
            # without parent, choices or page are not menu rows.
            interactive = (fields['page'] or fields['event'] or fields['activate']
                           or fields['open_page'] or fields['choice_capacity'])
            if interactive and (fields['parent'] or fields['parent_item'] or fields['page'] or fields['event']):
                surfaces.append('menu')
            if address in enrolled:
                mask = enrolled[address]
                if mask & 2:
                    surfaces.append('fn')
                if mask & 1:
                    if not fields['q_assignable'] or not fields['choice_capacity']:
                        raise ValueError('Q assignment requires choice artwork: '+name)
                    surfaces.append('q')
            elif fields['q_assignable'] or fields['fn_action']:
                raise ValueError('Q/Fn declaration lacks linked enrollment metadata: ' + name)
            # A never-shown declaration has no row, picker or choice of its own.
            fields['surfaces'] = [] if address in self.never_shown else surfaces
            self.items[address] = fields
            self.requirements.update((surface, fields['identity']) for surface in fields['surfaces'])
        unknown = enrolled.keys() - self.items.keys()
        if unknown:
            raise ValueError('Q/Fn metadata refers to unknown menu owners')
        if self.never_shown - self.items.keys() or self.never_shown & enrolled.keys():
            raise ValueError('Never-shown metadata names an unknown or Q/Fn-enrolled menu owner')
        section = self.elf.get_section_by_name('.x70mod.walkthrough_settings')
        if section:
            if self.menu is None:
                raise ValueError('Stock-menu settings require the menu compiler contract')
            if section['sh_flags'] & 2 or section['sh_size'] % 20:
                raise ValueError('Invalid stock-menu setting metadata')
            by_address = {number(s['address']): s for s in self.manifest['symbols'] if 'mod' in s}
            for owner, binding, parent, key, capacity in struct.iter_unpack('<5I', section.data()):
                if owner not in by_address or owner in self.items:
                    raise ValueError('Unknown or duplicate stock-menu owner')
                symbol = by_address[owner]
                item = {field: 0 for field in MENU_FIELDS[3:14]}
                item.update(address=owner, binding=binding, name=symbol['name'], mod=symbol['mod'],
                    identity=symbol['mod']+'/'+symbol['name'], label_text=symbol['name'],
                    surfaces=['menu'], stock_node=owner, stock_parent_setting=parent, key=key,
                    choice_capacity=capacity)
                self.items[owner] = item
                self.requirements.add(('menu', item['identity']))
        from decomp.tools.mod_menu_native import inspect as native_settings, item_fields, unreachable_nodes
        self.native_settings = native_settings(self)
        self.native_by_node = {row['node']: row for row in self.native_settings.values()}
        for owner, row in self.native_settings.items():
            if owner in self.items:
                raise ValueError('Native stock owner duplicates a normalized menu declaration')
            self.items[owner] = item_fields(row)
        # A stock page that only rows replaced by never-shown declarations open
        # cannot appear; its native setting has no row, picker or choice.
        hidden = set()
        unreachable = (unreachable_nodes(self) if self.menu is not None and self.never_shown
                       and self.native_settings else set())
        for row in self.native_settings.values():
            if row['node'] in unreachable:
                hidden.add(row['owner'])
                continue
            if self.native_settings[row['canonical']]['node'] in unreachable:
                raise ValueError('A reachable native setting names an unreachable canonical setting')
            canonical = self.items[row['canonical']]
            surface = row['surface_name']
            destination = self.items[row['owner']] if surface == 'menu' else canonical
            if surface not in destination['surfaces']:
                destination['surfaces'].append(surface)
            self.requirements.add((surface, destination['identity']))
        from decomp.tools.mod_qfn_actions import inspect as declared_qfn_actions
        self.qfn_action_bindings = declared_qfn_actions(self)
        for binding in self.qfn_action_bindings:
            for address in binding['menu_owners']:
                item = self.items[address]
                for bit, surface in ((1, 'q'), (2, 'fn')):
                    if binding['assignments'] & bit:
                        if surface not in item['surfaces']:
                            item['surfaces'].append(surface)
                        self.requirements.add((surface, item['identity']))
        from decomp.tools.mod_menu_native import check_replacements
        if self.menu is not None:
            check_replacements(self)
        # The linker has checked equal capacity and identical choice callbacks.
        # Sharing text storage is the declaration's explicit choice-set identity.
        self.choice_sets = {
            self.items[self.symbols[entry['name']]]['identity']:
            self.items[self.symbols[entries[entry['storage_owner']]['name']]]['identity']
            for entry in entries if entry['choice_entries']
        }
        from decomp.tools.mod_menu_binding_choices import inspect as binding_choices
        self.binding_choices = binding_choices(self, set(enrolled))
        from decomp.tools.mod_action_choice_owners import inspect as action_choice_owners
        self.action_choice_owners = action_choice_owners(self)
        from decomp.tools.mod_menu_binding_apply import attach as binding_apply
        binding_apply(self, self.binding_choices)
        # Rows sharing the binding picker's choices list its runtime choices,
        # not the cross-body text capacity.
        counts = {self.items[address]['identity']: row['count'] for address, row in self.binding_choices.items()}
        control_choices = {} if control_rows is None else mod_menu_control_rows.choice_counts(
            self, control_rows, self.binding_choices[self.symbols['bindings_action_row']]['count'],
            self.binding_value_choices)
        from decomp.tools.mod_menu_choice_keys import inspect as choice_keys
        self.choice_keys = choice_keys(self)
        linked = self.linked_choice_counts()
        self.hide_single_linked_choice(linked)
        # A button row adds the other buttons it can act as after them.
        for row, names in getattr(self, 'key_choices', {}).items():
            control_choices[row] += len(names)
        for address,item in self.items.items():
            item['choice_count'] = (control_choices[address] if address in control_choices
                                    else len(self.choice_keys[address]) if address in self.choice_keys
                                    else self.binding_choices[address]['count'] if address in self.binding_choices
                                    else linked[address] if address in linked
                                    else counts.get(self.choice_sets.get(item['identity']), item['choice_capacity']))
        hidden_rows = set()
        section = self.elf.get_section_by_name('.x70mod.walkthrough_hidden_rows')
        if section:
            if section['sh_flags'] & 2 or section['sh_size'] % 4:
                raise ValueError('Invalid unloaded hidden-row metadata')
            for owner, in struct.iter_unpack('<I', section.data()):
                item = self.items.get(owner)
                if (item is None or owner in hidden_rows
                        or not (item['parent'] or item['parent_item']) or item['surfaces']):
                    raise ValueError('Hidden-row metadata requires a unique noninteractive row')
                hidden_rows.add(owner)
        inactive_native = set()
        if hidden_rows and self.native_settings:
            catalog = self.camera_catalog
            image, symbols, _ = catalog.implementation('stock')(catalog)
            stock = catalog.implementation('menus')(image, symbols, catalog)
            edges = {(self.items[owner]['parent'], self.items[owner]['key']) for owner in hidden_rows}
            roots = {stock.roots[code] for code in catalog.root_routes}
            blocked = hidden_stock_subtree(stock, edges, roots)
            for owner, row in self.native_settings.items():
                item = self.items[owner]
                if (row['surface_name'] == 'menu' and row['node'] in blocked
                        and row['canonical'] == owner and item['surfaces'] == ['menu']
                        and not any(other['canonical'] == owner and other['owner'] != owner
                                    for other in self.native_settings.values())):
                    item['surfaces'] = []
                    self.requirements.discard(('menu', item['identity']))
                    inactive_native.add(owner)
        self.choice_rows = {item['identity'] for address, item in self.items.items()
                            if item['choice_capacity'] and address not in inactive_native}
        from decomp.tools.mod_menu_binding_choices import ring_choice_indices
        ring = ring_choice_indices(self)
        offered_choices = {} if ring is None else {self.symbols['bindings_ring_native']: ring}
        self.option_requirements = set()
        self.screen_requirements = set()
        for item in self.items.values():
            if item['address'] in inactive_native:
                continue
            capacity = item['choice_capacity']
            limit = 1024 if 'native' in item else compiled.get('max_choices', 0)
            if not 0 <= capacity <= limit:
                raise ValueError('Invalid walkthrough choice capacity: '+item['identity'])
            if capacity and self.binding is None and 'native' not in item:
                raise ValueError('Rebuild mods: walkthrough binding compiler contract is missing')
            native = item.get('native')
            if item['address'] in self.never_shown or item['address'] in hidden or linked.get(item['address']) == 1:
                continue
            offered = offered_choices.get(item['address'], range(item['choice_count']))
            if native is None or native['canonical'] == item['address']:
                self.option_requirements.update((item['identity'], index) for index in offered)
            if (item['parent'] or item['parent_item']) and (native is None or native['surface_name'] == 'menu'):
                surface = 'hidden-row' if item['address'] in hidden_rows else 'row'
                self.screen_requirements.add((surface, item['identity'], 0))
            # Aliases open the target declaration's screen. An action-only row
            # has no screen of its own; the existing surface gate covers it.
            if (not item['open_page'] and (item['page'] or item['event'] or capacity)
                    and (native is None or native['surface_name'] != 'q')):
                self.screen_requirements.update(('menu', item['identity'], index)
                                                for index in (offered if item['choice_count'] else range(1)))
            if 'q' in item['surfaces']:
                self.screen_requirements.update(('q', item['identity'], index) for index in offered)
        self.canvas = self.contract('.x70mod.walkthrough_canvas_layout', CANVAS_FIELDS, 0x78575443, version=2)
        self.canvas_hosts = {}
        section = self.elf.get_section_by_name('.x70mod.walkthrough_canvas_hosts')
        if section and section['sh_size']:
            if not self.canvas or section['sh_flags'] & 2 or section['sh_size'] % 8:
                raise ValueError('Invalid canvas screen inventory')
            for owner, host in struct.iter_unpack('<2I', section.data()):
                if owner not in self.items:
                    raise ValueError('Canvas host lacks its declaring menu owner')
                count = self.word(host+self.canvas['screen_count'])
                table = self.word(host+self.canvas['screens'])
                if not 1 <= count <= 32:
                    raise ValueError('Invalid canvas screen count')
                ids = [self.word(table+i*self.canvas['screen_size']+self.canvas['id']) for i in range(count)]
                if not all(ids) or len(set(ids)) != count:
                    raise ValueError('Invalid or duplicate canvas screen ids')
                identity = self.items[owner]['identity']
                entry = dict(identity=identity, screens=set(ids))
                if host in self.canvas_hosts and self.canvas_hosts[host] != entry:
                    raise ValueError('Canvas host has conflicting owners')
                self.canvas_hosts[host] = entry
                self.screen_requirements.update(('canvas', identity, id) for id in ids)

        from decomp.tools.mod_menu_inline import inspect as inline_choices
        self.inline_choices = inline_choices(self)
        for owner, row in self.inline_choices.items():
            if owner in self.items:
                raise ValueError('Inline choice owner duplicates another declaration')
            item = {field: 0 for field in MENU_FIELDS[3:14]}
            item.update(address=owner, name=row['name'], mod=row['mod'], identity=row['identity'],
                        choice_capacity=row['count'], choice_count=row['count'], surfaces=[], inline=row)
            self.items[owner] = item
            self.option_requirements.update((row['identity'], index) for index in range(row['count']))
            self.screen_requirements.update(('inline', row['identity'], index) for index in range(row['count']))

    def verify_regions(self):
        """The inventory ELF and the installed bytes must be the same build."""
        # Inventory, hashes and in-place checks must describe the same
        # bytes. Read each artifact once and keep it through this inspection.
        files = {}
        root = self.build.resolve()

        def read_artifact(filename, escape_error):
            path = self.build / filename
            if not path.resolve().is_relative_to(root):
                raise ValueError(escape_error)
            if filename not in files:
                raw = path.read_bytes()
                files[filename] = (raw, hashlib.sha256(raw).hexdigest())
            return files[filename]

        for name, section in self.manifest.get('sections', {}).items():
            if not section.get('changed') or not section.get('file'):
                continue
            _, digest = read_artifact(section['file'], 'Changed section path escapes the build: '+name)
            if digest != section['sha256']:
                raise ValueError('Changed section bytes differ from the manifest: '+name)
        for region in self.manifest['regions']:
            if 'file' not in region:   # uninitialized storage the card does not carry
                continue
            raw, digest = read_artifact(region['file'], 'Mod region path escapes the build')
            if len(raw) != region['size'] or digest != region['sha256']:
                raise ValueError('Mod region bytes differ from the manifest')
            for descriptor in region['sections']:
                section = self.elf.get_section_by_name(descriptor['name'])
                if section is None or section['sh_size'] != descriptor['size']:
                    raise ValueError('ELF region section differs from the manifest')
                offset, size = descriptor['offset'], descriptor['size']
                physical = section['sh_addr'] & 0x3fffffff
                if physical != number(region['address'])+offset or not 0 <= offset <= len(raw)-size:
                    raise ValueError('ELF region section placement differs')
                data = bytes(size) if section['sh_type'] == 'SHT_NOBITS' else section.data()
                if raw[offset:offset+size] != data:
                    raise ValueError('ELF declarations/code differ from installed region bytes')
        return files

    @cached_property
    def camera_catalog(self):
        from emulator.viewer.camera_catalog import CameraCatalog
        return CameraCatalog.for_inventory(self)

    def constant(self, name):
        """Read a named compiler-produced u32 from unloaded owner metadata."""
        cache = getattr(self, '_owner_constants', None)
        if cache is None:
            self._owner_constants = cache = {}
        if name in cache:
            return cache[name]
        matches = self.elf.get_symbol_by_name(name)
        if len(matches) != 1 or matches[0]['st_size'] != 4 or type(matches[0]['st_shndx']) is not int:
            raise ValueError('Missing or ambiguous owner layout constant: '+name)
        symbol = matches[0]
        section = self.elf.get_section(symbol['st_shndx'])
        if section.name != '.x70mod.walkthrough_owner_layout' or section['sh_flags'] & 2:
            raise ValueError('Owner layout constant must be unloaded metadata: '+name)
        value = struct.unpack_from('<I', section.data(), symbol['st_value']-section['sh_addr'])[0]
        cache[name] = value
        return value

    def never_shown_items(self):
        """Items declared X70_MENU_NEVER_SHOWN. Each record names the item and
        its .visible offset; that callback must be lib/menu's constant
        x70_menu_never_visible, so the flag can never hide a row that could appear."""
        section = self.elf.get_section_by_name('.x70mod.walkthrough_never_shown')
        if section is None or not section['sh_size']:
            return set()
        if section['sh_flags'] & 2 or section['sh_size'] % 8:
            raise ValueError('Invalid never-shown menu metadata')
        never = self.symbols.get('x70_menu_never_visible')
        result = set()
        for item, offset in struct.iter_unpack('<2I', section.data()):
            if never is None or self.word(item + offset) != never or item in result:
                raise ValueError('A never-shown menu item must use x70_menu_never_visible as .visible')
            result.add(item)
        return result

    def hide_single_linked_choice(self, linked):
        """A linked-choice item with one linked choice has no row: its .visible
        returns count() > 1, which counts the same providers."""
        for address, count in linked.items():
            if count == 1:
                item = self.items[address]
                self.requirements.difference_update((surface, item['identity']) for surface in item['surfaces'])
                item['surfaces'] = []

    def linked_choice_counts(self):
        """Items declared with X70_MENU_LINKED_CHOICE: one record per choice
        slot names the item and the linked object that makes the slot exist
        (zero for an absent weak symbol) and its caption. The count is the
        non-zero slots; the item records every slot's caption and whether it
        is linked as `linked_choices`."""
        section = self.elf.get_section_by_name('.x70mod.walkthrough_linked_choices')
        if section is None or not section['sh_size']:
            return {}
        if section['sh_flags'] & 2 or section['sh_size'] % LINKED_CHOICE_BYTES:
            raise ValueError('Invalid linked menu choice metadata')
        slots, exclusive = {}, {}
        for item, provider, slot, label in struct.iter_unpack('<3I20s', section.data()):
            text = label.split(b'\0', 1)[0].decode('ascii')
            if not text:
                raise ValueError('A linked menu choice needs its caption')
            records = exclusive if slot & 0x80000000 else slots
            slot &= 0x7fffffff
            if slot in records.setdefault(item, {}):
                raise ValueError('A linked menu choice slot is declared twice')
            records[item][slot] = text, provider
        if exclusive.keys() - slots.keys():
            raise ValueError('An exclusive choice requires an ordinary choice declaration')
        result = {}
        for item, by_slot in slots.items():
            declared = self.items.get(item)
            choices = [by_slot[slot] for slot in sorted(by_slot)]
            if (declared is None or 'native' in declared or item in self.binding_choices
                    or sorted(by_slot) != list(range(len(choices)))
                    or len(choices) != declared['choice_capacity'] or not any(p for _, p in choices)
                    or len({text for text, _ in choices}) != len(choices)):
                raise ValueError('Linked menu choices must name every slot of an ordinary choice item once')
            active = []
            for slot, (text, provider) in exclusive.get(item, {}).items():
                if slot not in by_slot or by_slot[slot][0] != text:
                    raise ValueError('An exclusive choice must match an ordinary choice slot')
                if provider:
                    active.append(slot)
            if len(active) > 1 or active and not choices[active[0]][1]:
                raise ValueError('Only one offered choice can be exclusive')
            if active:
                choices = [(text, provider if slot == active[0] else 0)
                           for slot, (text, provider) in enumerate(choices)]
            declared['linked_choices'] = [dict(label=text, linked=bool(provider)) for text, provider in choices]
            result[item] = sum(1 for _, provider in choices if provider)
        return result

    def contract(self, section_name, fields, magic, *, version=1):
        section = self.elf.get_section_by_name(section_name)
        if section is None or not section['sh_size']:
            return None
        if section['sh_flags'] & 2 or section['sh_size'] != len(fields)*4:
            raise ValueError('Invalid walkthrough layout contract: ' + section_name)
        result = dict(zip(fields, struct.unpack('<' + str(len(fields)) + 'I', section.data())))
        if result['magic'] != magic or result['version'] != version:
            raise ValueError('Unsupported walkthrough layout contract')
        if fields == MENU_FIELDS:
            if (result['item_size'] <= 0 or result['item_size'] % 4
                    or not self.camera_catalog.menu_layout.size <= result['node_size'] <= 256
                    or result['node_size'] % 4):
                raise ValueError('Invalid menu item/node size')
            offsets = fields[3:14]
            if any(result[key] % 4 or not 0 <= result[key] <= result['item_size']-4 for key in offsets):
                raise ValueError('Invalid menu item field offset')
        elif fields == QFN_FIELDS:
            if not result['capacity']:
                raise ValueError('Invalid Q/Fn binding capacity')
            width = result['binding_size']
            if width <= 0 or width % 4 or any(result[key] % 4 or not 0 <= result[key] <= width-4
                                              for key in (*fields[3:7], 'trigger_phase', 'assignments', 'stock_choice')):
                raise ValueError('Invalid Q/Fn binding field offset')
            if result['trigger_phase'] + 8 != width:
                raise ValueError('Invalid Q/Fn trigger lifetime tail')
            width = result['setting_size']
            if width <= 0 or width % 4 or any(result[key] % 4 or not 0 <= result[key] <= width-4
                                             for key in ('setting_context', 'setting_apply')):
                raise ValueError('Invalid Q/Fn setting field offset')
        elif fields == BINDING_FIELDS:
            width = result['binding_size']
            if width <= 0 or width % 4 or any(result[key] % 4 or not 0 <= result[key] <= width-4
                                             for key in ('apply', 'capacity')):
                raise ValueError('Invalid walkthrough binding field offset')
        elif fields == CANVAS_FIELDS:
            if (result['host_size'] <= 0 or result['screen_size'] <= 0
                    or any(result[key] % 4 or not 0 <= result[key] <= result['host_size']-4
                           for key in ('screens', 'screen_count'))
                    or result['id'] % 4 or not 0 <= result['id'] <= result['screen_size']-4
                    or any(not result[key] or result[key] % 4
                           for key in ('live_host', 'live_screen', 'live_busy'))):
                raise ValueError('Invalid canvas walkthrough layout')
        return result

    def read(self, address, size):
        data = self.elf.read(address, size)
        if data is not None:
            return data
        raise ValueError(f'Unmapped linked constant: {address:#x}')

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


SCHEMA_URI = 'https://fujimod.com/schemas/build-menu.generated.schema.json'
SCHEMA_PATH = Path(__file__).resolve().parents[2]/'fujimod/catalog/schemas/build-menu.generated.schema.json'


def validate(document):
    """Validate the producer and every reader against the catalog-owned schema."""
    errors = list(validator().iter_errors(document))
    if errors:
        raise ValueError('Invalid catalog menu manifest at /' + '/'.join(map(str, errors[0].absolute_path))
                         + ': ' + errors[0].message)
    if document['schema'] != 1:
        raise ValueError('Unsupported catalog menu manifest version')
    identities, addresses = set(), set()
    for item in document['items']:
        if (item['identity'] != item['mod']+'/'+item['name'] or not item['name'] or not item['mod']
                or item['identity'] in identities or item['address'] in addresses
                or item['choice_count'] > item['choice_capacity']):
            raise ValueError('Invalid or duplicate catalog menu owner/capacity')
        identities.add(item['identity']); addresses.add(item['address'])
        names = [option['name'] for option in item['options']]
        if len(set(names)) != len(names) or any(not name for name in names):
            raise ValueError('Empty or duplicate stable option identity')
    if (any(identity not in identities for _, identity in document['walkthrough']['requirements'])
            or any(identity not in identities for identity, _ in document['walkthrough']['option_requirements'])
            or any(identity not in identities for _, identity, _ in document['walkthrough']['screen_requirements'])):
        raise ValueError('Coverage refers to an unknown menu identity')
    tree = document.get('menu_tree')
    if tree is not None:
        names, tree_identities, node_ids = set(), set(), set()
        for node in tree['nodes']:
            if (node['identity'] != node['owner']+'/'+node['name']
                    or node['name'] in names or node['identity'] in tree_identities
                    or node['id'] in node_ids):
                raise ValueError('Invalid or duplicate declared menu-tree node')
            names.add(node['name'])
            tree_identities.add(node['identity'])
            node_ids.add(node['id'])
        if any(node['parent'] is not None and node['parent'] not in names for node in tree['nodes']):
            raise ValueError('Declared menu-tree node has an unknown parent')
        if any(row['root'] not in names for row in tree['attachments']):
            raise ValueError('Declared menu-tree attachment has an unknown root')


@cache
def validator():
    import jsonschema
    return jsonschema.Draft202012Validator(json.loads(SCHEMA_PATH.read_bytes()))


def _declared_record_options(manifest):
    """The declared options of each projected row, each with its caption and
    its stable name, as the declaration generator read them: it writes
    fm_projection_captions.json into its own generated output, and the build
    carries that record in the asset metadata of lib/menu-tree/exr2. No
    source is read a second time here."""
    if not any(row.get('name') in ('lib-menu-tree/exr2', 'menu-tree/exr2')
               for row in manifest.get('libs', [])):
        return {}
    for row in [*manifest.get('mods', []), *manifest.get('libs', [])]:
        captions = (row.get('assets') or {}).get('captions')
        if isinstance(captions, dict):
            return captions
    return {}


def _declared_record_owners(manifest):
    """{record symbol: the mod or library that declared the row}, as the
    declaration generator wrote it (fm_projection_owners.json), carried in the
    same asset metadata as the declared options."""
    for row in [*manifest.get('mods', []), *manifest.get('libs', [])]:
        owners = (row.get('assets') or {}).get('owners')
        if isinstance(owners, dict):
            return owners
    return {}


def _declared_menu_tree(manifest):
    """The generated menu tree from the shared action and menu declarations."""
    libraries = {row['name'].removeprefix('lib-'): row for row in manifest.get('libs', [])}
    if 'menu-tree' not in libraries:
        return None
    catalog = (libraries.get('actions', {}).get('assets') or {}).get('menu_tree')
    if catalog is None:
        raise ValueError('Rebuild mods: declared menu-tree catalog is missing')
    return catalog


def inspect(build, manifest, elf_bytes):
    """Extract once, after the final link and installed region verification."""
    compiled = CompiledInventory(build, manifest, elf_bytes)
    symbols = {symbol.name: dict(address=symbol['st_value'], size=symbol['st_size'])
               for symbol in compiled.elf.iter_symbols()
               if symbol.name and symbol['st_shndx'] != 'SHN_UNDEF'}
    # Runtime observation uses these extents as slot counts. Preserve the
    # former ELF reader's ambiguity check before publishing one named extent.
    for name in ('field_offsets', 'assigned', 'fujimod_bindings'):
        matches = compiled.elf.get_symbol_by_name(name)
        if len(matches) > 1:
            raise ValueError('Ambiguous compiled slot array: '+name)
    constants = {}
    for symbol in compiled.elf.iter_symbols():
        if (symbol.name and symbol['st_info']['type'] == 'STT_OBJECT'
                and type(symbol['st_shndx']) is int
                and compiled.elf.get_section(symbol['st_shndx']).name == '.x70mod.walkthrough_owner_layout'):
            constants[symbol.name] = compiled.constant(symbol.name)
    from decomp.tools import mod_menu_control_rows
    mod_menu_control_rows.publish_names(compiled.control_rows, symbols, constants)
    artifacts, memory = [], []
    for artifact in [*(r for r in manifest['regions'] if 'file' in r),
                     *(s for s in manifest.get('sections', {}).values() if s.get('changed') and s.get('file'))]:
        raw, digest = compiled.artifact_contents[artifact['file']]
        artifacts.append(dict(file=artifact['file'], size=len(raw), sha256=digest))
    for region in manifest['regions']:
        if 'file' not in region:
            continue
        for descriptor in region['sections']:
            section = compiled.elf.get_section_by_name(descriptor['name'])
            if section['sh_type'] != 'SHT_NOBITS' and descriptor['size']:
                memory.append(dict(address=section['sh_addr'], size=descriptor['size'],
                                   file=region['file'], offset=descriptor['offset']))
    # In-place code and constants reside in the changed unit file.
    for section in compiled.elf.iter_sections():
        if not section['sh_flags'] & 2 or section['sh_type'] == 'SHT_NOBITS' or not section['sh_size']:
            continue
        if section.name in ('.x70mod.hooks', '.x70mod.strings'):
            continue
        address, size = section['sh_addr'], section['sh_size']
        if any(m['address'] <= address and address+size <= m['address']+m['size'] for m in memory):
            continue
        physical = address & 0x3fffffff
        for unit in manifest.get('sections', {}).values():
            if (unit.get('changed') and unit.get('file')
                    and number(unit['address']) <= physical
                    and physical+size <= number(unit['address'])+unit['size']):
                offset = physical-number(unit['address'])
                raw, _ = compiled.artifact_contents[unit['file']]
                if raw[offset:offset+size] != section.data():
                    raise ValueError('Linked in-place bytes differ from installed unit')
                memory.append(dict(address=address, size=size, file=unit['file'], offset=offset))
                break
        else:
            raise ValueError(f'Linked section has no installed artifact: {section.name}')
    artwork = {row['name']: row for row in manifest.get('menu_artwork', {}).get('items', [])}
    declared = _declared_record_options(manifest)
    items = []
    for item in compiled.items.values():
        item = dict(item)
        for field in MENU_FIELDS[3:14]:
            item.setdefault(field, 0)
        item.setdefault('binding', 0)
        item.setdefault('label_text', item['name'])
        options = []
        native = item.get('native')
        names = artwork.get(item['name'], {}).get('options', [])
        if native:
            # Native declarations carry stable numeric keys; captions are live.
            options = [dict(name=str(key), key=key, value=value)
                       for key, value in zip(native['keys'], native['values'])]
        elif item['address'] in compiled.choice_keys:
            options = [dict(name=str(key), key=key, value=None) for key in compiled.choice_keys[item['address']]]
        elif item.get('inline'):
            options = [dict(name=str(value), key=index, value=value)
                       for index, value in enumerate(item['inline']['accepted_values'])]
        else:
            if not names:
                names = [option.get('name') or option.get('caption') or ''
                         for option in declared.get(item['name'], ())]
            options = [dict(name=name, key=index, value=None) for index, name in enumerate(names)]
        item['options'] = options
        items.append(item)
    result = dict(
        **{'$schema': SCHEMA_URI}, schema=1, firmware_id=manifest['target'],
        firmware_sha256=manifest['firmware_sha256'], elf_sha256=hashlib.sha256(elf_bytes).hexdigest(),
        artifacts=artifacts, items=items, symbols=symbols, memory=memory, owner_constants=constants,
        walkthrough=dict(menu=compiled.menu, qfn=compiled.qfn, binding=compiled.binding, canvas=compiled.canvas,
            choice_sets=compiled.choice_sets, binding_choices=compiled.binding_choices,
            qfn_action_bindings=compiled.qfn_action_bindings,
            action_choice_owners=compiled.action_choice_owners,
            canvas_hosts={str(host): dict(identity=row['identity'], screens=sorted(row['screens']))
                          for host, row in compiled.canvas_hosts.items()},
            requirements=sorted(compiled.requirements), option_requirements=sorted(compiled.option_requirements),
            screen_requirements=sorted(compiled.screen_requirements)))
    tree = _declared_menu_tree(manifest)
    if tree is not None:
        result['menu_tree'] = tree
    # JSON normalizes integer map keys and tuples before schema validation.
    result = json.loads(json.dumps(result))
    validate(result)
    return result
