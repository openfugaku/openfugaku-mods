"""Checked stock choice inputs for one selected firmware; passive ROM reads."""
from functools import cached_property
from decimal import Decimal
from fractions import Fraction
from hashlib import sha256
import json
import re
from pathlib import Path
from types import SimpleNamespace
import sys

ROOT=Path(__file__).resolve().parents[4]
from decomp.tools import mod_port
from decomp.tools import stock_code
from tools import firmware_registry as registry
from tools import stock_facts


class StockInputError(ValueError):
    """A selected target lacks a required, positively located input."""


def display_levels(firmware_id, read=None):
    """Checked 0..10 display sliders. Catalog names alone do not establish support."""
    path = ROOT / 'decomp/mods/lib/stock-settings/exr2/display-levels.json'
    bindings = read(path) if read else json.loads(path.read_bytes())
    return bindings.get(firmware_id, {})


class StockInputs:
    def __init__(self, firmware_id):
        self.entry=registry.load(firmware_id)
        self.firmware_id=firmware_id
        # A body whose own target is another backend keeps its XP4 SD card target beside it
        # (xpro3-200 -> xpro3-200-xp4; tools/sd_boot/xp4_mods.card_target_name).
        from tools.sd_boot.xp4_mods import card_target_name
        self.target_name=card_target_name(firmware_id)
        source=ROOT/'tools/bringup/control_mod.py'
        self.inputs={str(source.relative_to(ROOT)):sha256(source.read_bytes()).hexdigest()}
        self.document=self.json(stock_facts.firmware_file(self.entry, 'facts.json'))
        if (self.document.get('format_version')!=2 or self.document.get('firmware_id')!=firmware_id
                or self.document.get('firmware_sha256')!=self.entry['source']['sha256']):
            raise StockInputError('Stock choice facts identity differs from selected firmware')

    @cached_property
    def _resolved_target(self):
        try:
            return mod_port.load_target(self.target_name)
        except stock_code.SymbolError as error:
            raise StockInputError(f'{self.firmware_id}: target symbols unavailable: {error}') from error

    @cached_property
    def target(self):
        return self._target_document

    @cached_property
    def mapped_symbols(self):
        """Stock symbols a target resolves through its symbol map (empty for a target without one)."""
        target = self._target_document
        return mod_port.stock_symbols(target) if target.get('symbol_map') else {}

    @cached_property
    def _ledger(self):
        """AArch64 bodies resolve stock symbols through their hash-checked ledger,
        as their mod builds do; None on ARM32."""
        if self.entry['cpu']['arch'] != 'aarch64':
            return None
        import csv
        import io
        path = stock_facts.registered_ledger_file(self.entry, 'symbols.tsv')
        try:
            raw = path.read_bytes()
        except FileNotFoundError:
            raise StockInputError(f'{self.firmware_id}: stock symbol ledger unavailable') from None
        self.inputs[str(path.relative_to(ROOT))] = sha256(raw).hexdigest()
        return {row['name']: row for row in csv.DictReader(io.StringIO(raw.decode()), delimiter='	')}

    @cached_property
    def rows(self):
        if self._ledger is not None:
            raise StockInputError(f'{self.firmware_id}: AArch64 ledgers have no reference symbol rows')
        if self._matching_symbols is not None:
            return mod_port.maps.MatchingSymbolRows(self.entry, self._matching_symbols)
        return self._resolved_target[2]

    def committed_symbol(self, name):
        """A target row missing from the checked map, paired by the committed slices."""
        row = self.rows.get(name)
        if row is not None:
            return row
        if name == 'ui_backup_copy_profile_settings':
            return self._profile_copy_peer()
        if self.entry['cpu']['arch'] != 'arm32':
            return None
        from tools import function_bounds, function_peers
        try:
            source = mod_port.maps.build.read_symbols('app')[name]
        except KeyError:
            return None
        try:
            rows = function_peers.read(self.entry)
        except (KeyError, FileNotFoundError, OSError):
            # No committed peer slice: nothing is paired for this body.
            rows = ()
        peer = next((item for item in rows if item.reference_entry == source), None)
        if peer is None:
            return None
        try:
            bounds = function_bounds.read(self.entry, peer.other_unit)
        except FileNotFoundError:
            return None
        function = next((item for item in bounds if item.entry == peer.other_entry), None)
        if function is None:
            return None
        ranges = []
        for span in function.body_ranges.split(','):
            start, inclusive_end = span.split('-')
            ranges.append([int(start, 16), int(inclusive_end, 16) + 1])
        return dict(name=name, x70_address=hex(source), other_address=hex(peer.other_entry),
                    kind='function', tier='committed-peer',
                    review='Committed function peer', x70_unit=peer.reference_unit,
                    other_unit=peer.other_unit, x70_ranges='[]',
                    other_ranges=json.dumps(ranges), x70_sha256='', other_sha256='',
                    evidence='tools.function_peers')

    def _profile_copy_peer(self):
        """The unique stock function calling both profile setting helpers."""
        if self.entry['cpu']['arch'] != 'arm32':
            return None
        try:
            reader = self.symbol('ui_profile_setting_read')
            writer = self.symbol('ui_profile_setting_write')
        except StockInputError:
            return None
        from tools import function_bounds
        candidates = []
        for function in function_bounds.read(self.entry, 'main'):
            calls = set()
            for span in function.body_ranges.split(','):
                start, inclusive_end = (int(value, 16) for value in span.split('-'))
                try:
                    data = self.read(start, inclusive_end + 1 - start)
                except StockInputError:
                    continue
                for offset in range(0, len(data) & ~3, 4):
                    word = int.from_bytes(data[offset:offset + 4], 'little')
                    if word & 0x0f000000 != 0x0b000000:
                        continue
                    immediate = word & 0xffffff
                    if immediate & 0x800000:
                        immediate -= 1 << 24
                    target = start + offset + 8 + immediate * 4
                    if target == reader:
                        calls.add('reader')
                    elif target == writer:
                        calls.add('writer')
            if calls == {'reader', 'writer'}:
                candidates.append(function)
        if len(candidates) != 1:
            return None
        function = candidates[0]
        ranges = []
        for span in function.body_ranges.split(','):
            start, inclusive_end = span.split('-')
            ranges.append([int(start, 16), int(inclusive_end, 16) + 1])
        return dict(name='ui_backup_copy_profile_settings',
                    x70_address=hex(function.entry), other_address=hex(function.entry),
                    kind='function', tier='committed-callees',
                    review='Unique committed caller of both profile setting helpers',
                    x70_unit='main', other_unit='main', x70_ranges='[]',
                    other_ranges=json.dumps(ranges), x70_sha256='', other_sha256='',
                    evidence='stock_choice_inputs._profile_copy_peer')

    def json(self,path):
        path=Path(path)
        if not path.is_absolute():path=ROOT/path
        try:raw=path.read_bytes()
        except FileNotFoundError:
            raise StockInputError(f'{self.firmware_id}: required stock choice file unavailable: {path.name}') from None
        self.inputs[str(path.relative_to(ROOT))]=sha256(raw).hexdigest()
        return json.loads(raw)

    @cached_property
    def mapped_sections(self):
        return registry.mapped_manifest(self.entry)['sections']

    def _section_bytes(self, section):
        name = section['file']
        cache = self.__dict__.setdefault('_span_data', {})
        if name not in cache:
            cache[name] = (registry.ROOT / name).read_bytes()
        return cache[name]

    @cached_property
    def spans(self):
        return [(section['address'], self._section_bytes(section)) for section in self.mapped_sections]

    def fact(self,name):
        item=self.document['facts'].get(name,{})
        if item.get('value') is None or not item.get('locator'):
            raise StockInputError(f'{self.firmware_id}: located stock choice input unavailable: {name}')
        return item['value']

    def optional_fact(self,name):
        """Return the located fact value when present, or None when the facts omit it."""
        if self.document['facts'].get(name,{}).get('value') is None:
            return None
        return self.fact(name)

    @cached_property
    def _target_document(self):
        target = self.json(mod_port.mod.MODS / 'targets' / f'{self.target_name}.json')
        if (target.get('firmware') != self.firmware_id or
                target.get('firmware_sha256') != self.entry['source']['sha256']):
            raise StockInputError('Stock symbol target identity differs from selected firmware')
        return target

    @cached_property
    def _matching_symbols(self):
        target = self._target_document
        if target.get('symbol_map') or not self.entry['decomp']['matching']:
            return None
        return mod_port.mod.build.read_symbols(target['unit'])

    def ledger_row(self, name):
        """An AArch64 ledger row (address, end, kind, ...) by name."""
        row = (self._ledger or {}).get(name)
        if row is None:
            raise StockInputError(f'{self.firmware_id}: ledger row unavailable: {name}')
        return row

    def symbol(self,name):
        ledger = self._ledger
        if ledger is not None:
            row = ledger.get(name)
            if row is None or row['kind'] not in ('function', 'data', 'bss'):
                raise StockInputError(f'{self.firmware_id}: eligible stock choice symbol unavailable: {name}')
            return int(row['address'], 0)
        matching = self._matching_symbols
        if matching is not None:
            if name not in matching or not re.fullmatch(r'[A-Za-z_]\w*', name):
                raise StockInputError(f'{self.firmware_id}: eligible stock choice symbol unavailable: {name}')
            return matching[name]
        row=self.committed_symbol(name)
        if row is None:raise StockInputError(f'{self.firmware_id}: eligible stock choice symbol unavailable: {name}')
        if row.get('other_unit','main')!='main':raise StockInputError('Stock choice input requires an explicit main-unit mapping: '+name)
        return int(row['other_address'],0)

    def read(self, address, size):
        for section in self.mapped_sections:
            offset = address - section['address']
            if offset >= 0 and offset + size <= section['size']:
                data = self._section_bytes(section)
                if offset + size <= len(data):
                    return data[offset:offset + size]
        raise StockInputError(f'Unmapped stock choice input {address:#x}+{size:#x}')

    def word(self,address):return int.from_bytes(self.read(address,4),'little')

    @cached_property
    def setting_names(self):
        values=self.optional_fact('menu_setting_names')
        if values is None and self.firmware_id == 'xe4-201':
            from tools.bringup.locators.corpus import Corpus
            from tools.bringup.locators.ui_setting_names import locate
            try:
                values = locate(Corpus(self.firmware_id)).get('value')
            except ValueError:
                # The existing eligible symbol pair remains a valid source.
                values = None
        if values is not None:
            if not isinstance(values,dict) or any(not re.fullmatch(r'UI_SET(?:P)?_\w+',k) or type(v)is not int for k,v in values.items()):
                raise StockInputError('Invalid located setting name table')
            if len(set(values.values()))!=len(values):raise StockInputError('Ambiguous located setting name IDs')
            return {value:name for name,value in values.items()}
        # An eligible complete function pair is an independent source of names.
        # Never inspect a rejected candidate or borrow reference setting IDs.
        from tools import discover_controls
        return discover_controls.names_from_switch(self,self.symbol('ui_name_ui_setup_id'))

    @cached_property
    def supplementary(self):return self.fact('menu_supplementary_resources')

    @cached_property
    def profile(self):
        value=self.optional_fact('stock_choice_inputs')
        if value is None:
            path=stock_facts.ledger_file(self.firmware_id, 'stock-choice-inputs.json')
            if not path.is_file():raise StockInputError(f'{self.firmware_id}: stock choice current/apply and presentation contract unavailable')
            value=self.json(path)
            if value.get('firmware_id')!=self.firmware_id or value.get('firmware_sha256')!=self.entry['source']['sha256']:
                raise StockInputError('Stock choice presentation/current/apply identity differs from firmware')
        mode=value.get('mode',{})
        if (value.get('schema')!=1 or set(mode)!={'movie_setting','movie_key','stills_key'}
                or not isinstance(mode['movie_setting'],str) or not re.fullmatch(r'UI_SETP_\w+',mode['movie_setting'])
                or any(type(mode[n])is not int or not 0<=mode[n]<2**32 for n in ('movie_key','stills_key'))
                or type(value.get('literal_limit'))is not int or not self.supplementary['last_id']<value['literal_limit']<=2**32):
            raise StockInputError('Incomplete stock choice current/apply contract')
        for field in ('physical_controls','binding_controls'):
            names=value.get(field)
            if not isinstance(names,list) or any(not isinstance(n,str) for n in names) or len(set(names))!=len(names):
                raise StockInputError('Invalid stock choice control contract: '+field)
        for name, proof in value.get('proofs', {}).items():
            address, size = registry.number(proof['address']), proof['size']
            if not isinstance(size, int) or size <= 0 or sha256(self.read(address, size)).hexdigest() != proof['sha256']:
                raise StockInputError('Stock choice instruction proof changed: ' + name)
        hidden=value.get('permanently_hidden_choices',{})
        if not isinstance(hidden,dict):raise StockInputError('Permanent hidden choices require a setting map')
        for setting,rule in hidden.items():
            if (setting not in self.setting_names.values() or not isinstance(rule,dict)
                    or set(rule)!={'keys','proof'} or not isinstance(rule['proof'],str)
                    or rule['proof'] not in value.get('proofs',{})
                    or not isinstance(rule['keys'],list) or not rule['keys']
                    or any(type(key)is not int or not 0<=key<2**32 for key in rule['keys'])
                    or len(set(rule['keys']))!=len(rule['keys'])):
                raise StockInputError('Permanent hidden choice requires native keys and a checked instruction proof')
        return value

    @cached_property
    def menu_roots(self):
        """Selected mod root reservations, pinned to this stock root table."""
        import struct
        path=stock_facts.registered_ledger_file(self.entry, 'menu-root-policy.json')
        if not path.is_file():
            raise StockInputError(f'{self.firmware_id}: menu root allocation policy unavailable')
        value=self.json(path)
        if (value.get('schema') != 2 or value.get('firmware_id') != self.firmware_id
                or value.get('firmware_sha256') != self.entry['source']['sha256']):
            raise StockInputError('Menu root allocation policy identity differs from firmware')
        tree=self.fact('menu_tree')
        if (value.get('root_table_address') != tree['roots_address']
                or value.get('root_count') != tree['root_count']):
            raise StockInputError('Menu root allocation policy selects a different root table')
        raw=self.read(tree['roots_address'],tree['root_count']*4)
        if sha256(raw).hexdigest() != value.get('root_table_sha256'):
            raise StockInputError('Menu root allocation policy root table bytes changed')
        for name in ('fn_view_root','picker_root'):
            if type(value.get(name)) is not int:
                raise StockInputError('Invalid menu root allocation: '+name)
        pages=value.get('menu_page_roots')
        if (not isinstance(pages,list) or not pages or any(type(n) is not int for n in pages)
                or len(set(pages))!=len(pages)):
            raise StockInputError('Invalid menu root allocation page roots')
        roots=struct.unpack('<'+'I'*tree['root_count'],raw)
        fn,picker=value['fn_view_root'],value['picker_root']
        if (len({fn,picker,*pages}) != 2+len(pages) or any(not 0 <= root < len(roots) or roots[root]
                                                         for root in (fn,picker,*pages))):
            raise StockInputError('Menu root allocation does not reserve distinct empty stock slots')
        # The policy may lease any of the firmware's located empty function-view
        # roots, never a root picked by hand: menu_layout.roots proves the set.
        # Facts written before that locator recorded page_roots keep the
        # emptiness check above until they are regenerated.
        qualified=self.fact('menu_roots').get('page_roots')
        if isinstance(qualified,list) and qualified:
            if any(root not in qualified for root in pages):
                raise StockInputError('Menu page root is not a located empty function-view root')
            value['qualified_page_roots']=list(qualified)
        return value

    def physical_positions(self):
        """Join located contacts to explicit stock-action presentation policy.

        Stock setting identities and ordering are independent of browser input
        identities and electrical calibration. No browser runtime table is read.
        """
        source=self.profile.get('position_source')
        if not isinstance(source,dict):
            raise StockInputError('Stock position source is undeclared')
        if source=={'kind':'checked-records'}:
            document=self.json(stock_facts.ledger_file(self.firmware_id,'control-presentation.json'))
            if (document.get('schema')!=1 or document.get('firmware_id')!=self.firmware_id
                    or document.get('firmware_sha256')!=self.entry['source']['sha256']):
                raise StockInputError('Stock position presentation identity differs')
            controls=document.get('controls')
            if not isinstance(controls,list) or len({c['id'] for c in controls})!=len(controls):
                raise StockInputError('Invalid stock position presentation controls')
            for control in controls:
                if set(control)!={'id','label','positions'} or not control['positions']:
                    raise StockInputError('Invalid stock position presentation control')
                for position in control['positions']:
                    if (set(position)!={'id','label','records'} or not position['records']
                            or len(set(position['records']))!=len(position['records'])):
                        raise StockInputError('Invalid stock position presentation records')
                    for address in position['records']:
                        self.read(int(address,0),28)
            return controls
        if source!={'kind':'body-facts'}:
            raise StockInputError('Unknown stock position source')
        from tools.bringup.control_mod import documents
        physical, ids = documents(self.firmware_id, self.json)
        inventory=physical['controls']
        native={row['event']: row['name'] for row in ids['native_key_names']['rows']}
        policies=self.profile.get('physical_presentations')
        # Only presented controls need located inputs: a lens ring the menus
        # never present has no scanner record.
        presented={p.get('body_control') for p in policies} if isinstance(policies,list) else set()
        located={}
        for identifier, control in inventory.items():
            if identifier not in presented:continue
            behavior=control.get('behavior')
            if behavior is None:continue
            positions=behavior.get('motion',behavior).get('positions')
            if positions is None:continue
            rows=[]; inputs={}
            for position in positions:
                if not position['asserted']:continue
                binding=position['key']
                matches=[row for row in ids['inputs'] if row['target']==dict(kind='control',control_id=identifier)
                         and (row['debug_key']==binding['name'] if binding['kind']=='debug_key'
                              else native.get(row['event'])==binding['name'])]
                if len(matches)!=1 or matches[0]['scanner'] is None:
                    raise StockInputError('Physical position lacks one shared scanner input: '+identifier)
                row=matches[0]; key=str(row['event'])
                record=ids['scanner']['base']+ids['scanner']['stride']*row['scanner']['index']
                rows.append(dict(position=position['id'],keys=[key]))
                inputs[key]=[dict(scanner_record=dict(address=record))]
            located[identifier]=dict(positions=rows,input=inputs)
        if (not isinstance(policies,list) or {p.get('control') for p in policies}!=set(self.profile['physical_controls'])
                or len({p.get('control') for p in policies})!=len(policies)):
            raise StockInputError('Complete physical position presentation policy unavailable')
        result=[]
        for policy in policies:
            if (set(policy)!={'control','body_control','id','label','format','order'}
                    or policy['body_control'] not in inventory or policy['body_control'] not in located):
                raise StockInputError('Invalid physical position presentation contract')
            row=located[policy['body_control']]
            positions=list(row['positions'])
            def number(position):return Fraction(position['position'].replace('−','-').lstrip('Ff'))
            if policy['order']=='numeric_ascending':positions.sort(key=number)
            elif policy['order']=='manual_reverse':positions.reverse()
            elif policy['order']=='auto_first_numeric_descending':
                positions.sort(key=lambda p:(0,0) if p['position']=='A' else (1,-number(p)))
            elif policy['order']!='manual':raise StockInputError('Unknown physical position ordering')
            choices=[]
            for position in positions:
                records=set()
                for key in position['keys']:
                    for source in (row.get('input') or {}).get(key,[]):
                        if 'scanner_record' in source:records.add(source['scanner_record']['address'])
                if not records:raise StockInputError('Physical position lacks a located record: '+position['position'])
                text=position['position']
                if policy['format']=='signed_ev':label=f'{float(number(position)):+.2f} EV'
                elif policy['format']=='shutter_seconds':
                    label=text if text in ('A','T','B') else '1s' if text=='1' else '1/'+text
                elif policy['format']=='aperture':
                    label=text if text=='A' else 'f/'+format(Decimal(text.lstrip('Ff')).normalize(),'f')
                elif policy['format']=='identity':label=text
                else:raise StockInputError('Unknown physical position formatter')
                choices.append(dict(id=text,label=label,records=sorted(records)))
            result.append(dict(id=policy['id'],label=policy['label'],positions=choices))
        return result

    @cached_property
    def control_ids(self):
        from tools.bringup.control_mod import documents
        return documents(self.firmware_id, self.json)[1]

    def controls(self):
        from tools.bringup.control_mod import load, binding_controls
        try:value=binding_controls(load(self.firmware_id, self.json))
        except (ValueError, KeyError) as error:raise StockInputError(str(error)) from error
        required=set(self.profile['physical_controls'])
        present={c['id'] for c in value['controls']}
        if required-present:raise StockInputError('Declared physical action controls absent: '+', '.join(sorted(required-present)))
        for control in value['controls']:
            if control['id'] in required and (not control.get('observed') or any(
                    n['name'] not in control['observed'].get('notches',{}) for n in control['notches'])):
                raise StockInputError(f'{self.firmware_id}: {control["id"]}: stock action observations unavailable')
        return value

    def catalog_position(self, identifier, notch):
        """The body catalog index of a control's notch, matched by its firmware key.

        The menus and the catalog may list a control's positions in different orders."""
        from tools.bringup.control_mod import documents
        physical, ids = documents(self.firmware_id, self.json)
        control = next(row for row in self.controls()['controls'] if row['id'] == identifier)
        body_id = control.get('control_id', identifier)
        body = physical['controls'][body_id]
        native = {row['name']: row['event'] for row in ids['native_key_names']['rows']}
        debug = {row['debug_key']: row['event'] for row in ids['inputs']
                 if row['target'] == dict(kind='control', control_id=body_id)}
        event = control['notches'][notch]['key']
        behavior = body['behavior']
        matches = [position['id'] for position in behavior.get('motion', behavior)['positions']
                   if position.get('key') and event == (
                       debug if position['key']['kind'] == 'debug_key' else native).get(position['key']['name'])]
        if len(matches) != 1:
            raise StockInputError(f'{self.firmware_id}: {identifier} notch {notch} has no single catalog position')
        return [position['id'] for position in body['positions']].index(matches[0])

    # The eight node fields native_node returns, in X70 field order.
    NATIVE_NODE_FIELDS=('menu_id','type_code','setting_id','rows_per_page','flags_word',
                        'parent_pointer','item_array','handlers_pointer')

    def native_node(self,pointer):
        """The eight node fields, in X70 field order, at the located
        descriptor's offsets: the C node ABI is generated from the same
        descriptor (stock-menu/exr2/abi). Pointer fields are read at the
        descriptor's pointer width and the others at its field_bytes width,
        four bytes when it names none (the X-T30 2.01 header packs menu_id and
        setting_id as halfwords and type_code as a byte)."""
        d=self.fact('menu_tree')['descriptor']
        width=d.get('pointer_bytes',4)
        widths=d.get('field_bytes',{})
        fields=d['fields']
        if width not in (4,8) or d['child_bytes']!=2*width or d['end_key']!=0x7ffffffe:
            raise StockInputError('Located menu child rows differ from the checked key/node pair ABI')
        if any(field not in fields for field in self.NATIVE_NODE_FIELDS):
            raise StockInputError('Located menu descriptor lacks a native node field')
        return tuple(int.from_bytes(self.read(pointer+fields[field],
                                              width if field in self.POINTER_FIELDS else widths.get(field,4)),'little')
                     for field in self.NATIVE_NODE_FIELDS)

    POINTER_FIELDS=('parent_pointer','item_array','handlers_pointer')

    def menu_node(self,pointer):
        """native_node's fields by name."""
        return dict(zip(self.NATIVE_NODE_FIELDS,self.native_node(pointer)))

    def menu_children(self,children,limit):
        """(key, node) rows of one child table before its end key: a 32-bit key,
        then the node pointer at the located pointer width. Raises when the
        table runs past `limit` rows."""
        d=self.fact('menu_tree')['descriptor']
        width=d.get('pointer_bytes',4)
        if width not in (4,8) or d['child_bytes']!=2*width:
            raise StockInputError('Located menu child rows differ from the checked key/node pair ABI')
        rows=[]
        for index in range(limit+1):
            row=children+index*d['child_bytes']
            key=self.word(row)
            if key==d['end_key']:
                return rows
            rows.append((key,int.from_bytes(self.read(row+width,width),'little')))
        raise StockInputError(f'Menu child table {children:#x} has no end key within {limit} rows')

    @cached_property
    def graph(self):
        from emulator.viewer.stock_menu import StockMenus
        import struct
        tree=self.fact('menu_tree');d=tree['descriptor']
        if d.get('pointer_bytes')==8:
            return self._located_graph(tree)
        roots_fact=self.optional_fact('menu_roots')
        if roots_fact is not None:
            if roots_fact.get('unit')!='main':raise StockInputError('Menu roots require an explicit main-unit input')
        elif tree.get('roots_layout')!='array':
            # An array-layout tree (menu_table_header.tree) publishes its root
            # table and per-node hashes itself; the per-node ROM verification
            # below still binds every node, so the menu_roots unit tag is the
            # only fact deferred. Keyed/other layouts keep refusing here.
            raise StockInputError('Menu roots require an explicit main-unit input')
        layout=dict(size=d['size'],fields=d['fields'],row_size=d['child_bytes'],row_key=0,row_child=4,
                    caption_words=d['record_bytes']//4,sentinel=d['end_key'],max_kind=32,nowrap_flags=0)
        catalog=SimpleNamespace(data={'menus':dict(layout=layout,root_count=tree['root_count'],roots_symbol='roots')})
        roots=struct.unpack('<'+'I'*tree['root_count'],self.read(tree['roots_address'],tree['root_count']*4))
        if set(tree['nodes']) != {str(index) for index,pointer in enumerate(roots) if pointer}:
            raise StockInputError('Located menu roots differ from the bounded stock root table')
        root_types={}
        # Verify the exact root descriptor before allowing its recorded type
        # outside the conservative bound used for unverified child pointers.
        for index,node in tree['nodes'].items():
            pointer=node['address']
            if roots[int(index)] != pointer or not node.get('node_sha256'):
                raise StockInputError('Located menu root lacks its checked descriptor')
            for field,address,size in [('node',node['address'],d['size']),
                    ('children',node['children'],(node['row_count']+1)*d['child_bytes']),
                    ('records',node['records'],node['row_count']*d['record_bytes'])]:
                expected=node.get(field+'_sha256')
                if address and expected and sha256(self.read(address,size)).hexdigest()!=expected:
                    raise StockInputError('Located menu graph bytes changed: '+field)
            kind=node['kind']
            if (type(kind) is not int or not 0 <= kind <= 0xffffffff
                    or self.native_node(pointer)[1] != kind
                    or (pointer in root_types and root_types[pointer][0] != kind)):
                raise StockInputError('Located menu root type differs from checked stock bytes')
            root_types[pointer]=(kind,node['node_sha256'])
        graph=StockMenus(self,{'roots':tree['roots_address']},catalog,verified_root_types=root_types)
        if self.firmware_id == 'xt1-552':
            registered=registry.load('xt1-552')
            if (self.entry['id'] != registered['id']
                    or self.entry['source']['sha256'] != registered['source']['sha256']
                    or self.target.get('firmware') != registered['id']
                    or self.target.get('firmware_sha256') != registered['source']['sha256']):
                raise StockInputError('X-T1 menu decoder requires the registered X-T1 firmware identity')
            located=self.document['facts'].get('menu_tree',{})
            expected_fields=dict(menu_id=0,type_code=4,setting_id=8,rows_per_page=12,
                flags_word=16,parent_pointer=28,item_array=32,handlers_pointer=36)
            if (located.get('locator') != 'menu_layout.tree'
                    or d.get('size') != 44 or d.get('fields') != expected_fields
                    or d.get('children_offset') != 32 or d.get('records_offset') != 36
                    or d.get('child_bytes') != 8 or d.get('record_bytes') != 20
                    or d.get('end_key') != 0x7ffffffe):
                raise StockInputError('X-T1 child decoder requires its located stock menu layout')
            decoder=ROOT/'emulator/viewer/xt1_stock_menu.py'
            self.inputs[str(decoder.relative_to(ROOT))]=sha256(decoder.read_bytes()).hexdigest()
            from emulator.viewer.xt1_stock_menu import complete_stock_graph
            try:
                complete_stock_graph(graph,self.read,graph.layout)
            except ValueError as error:
                raise StockInputError('Invalid nonzero X-T1 stock menu child: '+str(error)) from error
        return graph

    def _located_graph(self,tree):
        """An LP64 tree (X-Processor 5) has no root table and its fact keeps only
        the registry's nodes, so the walk comes from the locator itself; the
        located value must equal the recorded fact and its nodes the image."""
        from emulator.viewer.stock_menu import LocatedMenus
        from tools.bringup.locators import menu_tree64
        from tools.bringup.locators.corpus import Corpus
        source=ROOT/'tools/bringup/locators/menu_tree64.py'
        self.inputs[str(source.relative_to(ROOT))]=sha256(source.read_bytes()).hexdigest()
        try:
            contract=menu_tree64.tree(Corpus(self.firmware_id))
        except ValueError as error:
            raise StockInputError('LP64 menu tree is not located: '+str(error)) from error
        if json.loads(json.dumps(menu_tree64.fact_value(contract)))!=tree:
            raise StockInputError('Located LP64 menu tree differs from the recorded menu_tree fact')
        size=tree['descriptor']['size']
        for node in contract['nodes'].values():
            if sha256(self.read(node['address'],size)).hexdigest()!=node['node_sha256']:
                raise StockInputError('Located LP64 menu node bytes changed')
        try:
            return LocatedMenus(self,contract,SimpleNamespace(root_routes={}))
        except ValueError as error:
            raise StockInputError('Invalid LP64 menu tree: '+str(error)) from error



def generate_target_facts(out, firmware_id, *, facts_dir, facts, output, guard, generator):
    """Write `output` from `facts_dir`/<firmware>.json: one checked macro per
    named fact (macro, minimum, maximum, alignment). Each fact's evidence is
    in `target-evidence` beside `facts_dir`."""
    entry = registry.load(firmware_id)
    path = Path(facts_dir) / f'{firmware_id}.json'
    if not path.is_file():
        raise StockInputError(f'{firmware_id}: no {next(iter(facts))} fact (no facts document)')
    data = path.read_bytes()
    document = json.loads(data)
    if (document.get('schema') != 1
            or document.get('firmware_id') != firmware_id
            or document.get('firmware_sha256') != entry['source']['sha256']):
        raise StockInputError(f'{firmware_id}: {path.parent.name} identity differs')
    found = document.get('facts')
    lines = [f'/* Generated by {Path(generator).name} for {firmware_id}. */',
             f'#ifndef {guard}', f'#define {guard}', '']
    for name, (macro, minimum, maximum, alignment) in facts.items():
        fact = found.get(name) if isinstance(found, dict) else None
        if not isinstance(fact, dict) or fact.get('value') is None:
            raise StockInputError(f'{firmware_id}: no {name} fact')
        value = fact['value']
        if (type(value) is not int or not minimum <= value <= maximum
                or value % alignment):
            raise StockInputError(f'{firmware_id}: invalid {name} fact')
        lines.append(f'#define {macro} {value}u')
    lines += ['', '#endif', '']
    out.mkdir(parents=True, exist_ok=True)
    (out / output).write_text('\n'.join(lines))
    return {
        str(path.relative_to(ROOT)): sha256(data).hexdigest(),
        str(Path(generator).resolve().relative_to(ROOT)): sha256(Path(generator).read_bytes()).hexdigest(),
    }

def run_generator(operation, *, selection=False, path_arguments=(), target_context=False):
    """Target-aware asset protocol: missing evidence is distinct from a crash."""
    import argparse
    parser=argparse.ArgumentParser()
    parser.add_argument('--out',type=Path,required=True)
    parser.add_argument('--target',type=Path,required=True)
    parser.add_argument('--inputs',type=Path,required=True)
    if selection:parser.add_argument('--selection',type=Path,required=True)
    destinations=[]
    for option in path_arguments:
        if not isinstance(option,str) or not option.startswith('--'):
            raise ValueError('Generator path arguments must be long option names')
        destination=option[2:].replace('-','_')
        parser.add_argument(option,dest=destination,type=Path)
        destinations.append(destination)
    args=parser.parse_args()
    target=json.loads(args.target.read_text())
    entry=registry.load(target['firmware'])
    if entry['source']['sha256']!=target['firmware_sha256']:
        raise ValueError('Asset target identity differs from registered firmware')
    try:
        operation_args=[args.out,target if target_context else target['firmware']]
        if selection:
            selected=json.loads(args.selection.read_text())
            if not isinstance(selected,list) or any(not isinstance(name,str) for name in selected):
                raise ValueError('Asset selection must contain component names')
            operation_args.append(selected)
        operation_args.extend(getattr(args,destination) for destination in destinations)
        inputs=operation(*operation_args)
    except (StockInputError, registry.UnknownUnit) as error:
        sys.stderr.write(json.dumps(dict(kind='target-input',message=str(error))))
        raise SystemExit(78)
    args.inputs.write_text(json.dumps(inputs,sort_keys=True,indent=2)+'\n')
