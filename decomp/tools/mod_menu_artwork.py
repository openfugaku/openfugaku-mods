"""Join semantic icon assets to linked C option identities and Q capabilities."""
import struct
from decomp.tools.mod_elf import load_elf

FIELDS = ('magic', 'version', 'item_size', 'asset_size', 'q_assignable', 'option_names',
          'qtile_value', 'choices', 'choice_size', 'choice_name', 'asset_item',
          'asset_option', 'asset_role', 'asset_resource', 'icon_resource',
          'icon_resource_fn', 'icon')


class DeclarationError(ValueError):
    pass


def validate(items, assets):
    owners = {item['name']: item for item in items}
    seen = set()
    for asset in assets:
        owner, option, role = asset['item'], asset['option'], asset['role']
        identity = owner, option, role
        if identity in seen:
            raise DeclarationError(f'duplicate artwork: {owner}.{option or ""}.{role}.icon')
        seen.add(identity)
        if owner not in owners:
            raise DeclarationError(f'orphan artwork setting: {owner}')
        if role not in ('menu', 'qtile'):
            raise DeclarationError(f'{owner}: unknown artwork role {role}')
        if role=='qtile' and not owners[owner]['q_assignable']:
            raise DeclarationError(owner+': Q artwork requires q_assignable')
        if option is not None and option not in owners[owner]['options']:
            raise DeclarationError(f'{owner}: orphan artwork option {option!r}')
        if role == 'qtile' and option is not None and not asset['resource']:
            raise DeclarationError(f'{owner}.{option}.qtile.icon: empty Q value artwork')
    for item in items:
        if not item['q_assignable']:
            continue
        if not item['capacity']:
            raise DeclarationError(item['name']+': Q assignment requires choices')
        if item['renderer']:
            continue
        if len(item['options']) != item['capacity']:
            raise DeclarationError(item['name']+': Q requires fixed option identities or a total qtile_value renderer')
        for option in item['options']:
            if (item['name'], option, 'qtile') not in seen:
                raise DeclarationError(f"missing artwork: {item['name']}.{option}.qtile.icon")


def action_assets(entries, icons=None):
    """Normalize an assets.json actions map without losing explicit empty icons."""
    from decomp.tools.modicons import identity
    if not isinstance(entries, dict):
        raise DeclarationError('actions must map semantic names to artwork sources')

    namespaces = {'actions': entries, 'icons': icons or {}}

    def present(name, active=(), namespace='actions'):
        if name not in namespaces[namespace]:
            namespace = 'icons' if namespace == 'actions' else 'actions'
        identity = namespace, name
        if identity in active:
            raise DeclarationError('cyclic action artwork reuse: ' + name)
        if name not in namespaces[namespace]:
            raise DeclarationError('missing reused action artwork: ' + name)
        source = namespaces[namespace][name]
        if source is None:
            return False
        if isinstance(source, dict) and 'reuse' in source:
            return present(source['reuse'], (*active, identity), namespace)
        return True

    result = []
    for name in entries:
        action, option, role = identity(name)
        result.append(dict(action=action, option=option, role=role, resource=present(name)))
    return result


def validate_actions(actions, assets):
    """Check action ownership and fixed Q coverage from fm_declarations actions.

    An empty catalog is an X-Processor Pro image: its native menu draws a Q tile
    from the row's own record, so no action there carries a picture."""
    if not assets:
        return
    owners = {action.name: action for action in actions}
    seen = {}
    for asset in assets:
        owner, option, role = asset['action'], asset['option'], asset['role']
        identity = owner, option, role
        if identity in seen:
            raise DeclarationError(f'duplicate action artwork: {owner}.{option or ""}.{role}.icon')
        seen[identity] = asset['resource']
        if owner not in owners:
            raise DeclarationError('orphan action artwork: ' + owner)
        action = owners[owner]
        if role not in ('menu', 'qtile', 'qbadge'):
            raise DeclarationError(f'{owner}: unknown action artwork role {role}')
        if role in ('qtile', 'qbadge') and not action.assign & 1: # FM_ASSIGN_Q
            raise DeclarationError(f'{owner}: Q artwork requires FM_ASSIGN_Q')
        if option is not None and not action.options:
            names = tuple(name or caption for caption, name in zip(action.captions, action.names))
            if option not in names:
                raise DeclarationError(f'{owner}: orphan action artwork option {option!r}')
        if role == 'qtile' and option is not None and not asset['resource']:
            raise DeclarationError(f'{owner}.{option}.qtile.icon: empty Q value artwork')
    for action in actions:
        if not action.assign & 1 or action.options:
            continue
        if not action.choices or len(action.captions) != action.choices or len(action.names) != action.choices:
            raise DeclarationError(f'{action.name}: Q requires readable fixed choices')
        if not (seen.get((action.name, None, 'menu')) or seen.get((action.name, None, 'qtile'))):
            raise DeclarationError(f'{action.name}: missing Q or menu icon')
        for caption, name in zip(action.captions, action.names):
            option = name or caption
            if not seen.get((action.name, option, 'qtile')):
                raise DeclarationError(f'missing artwork: {action.name}.{option}.qtile.icon')


def inspect(data, menu_text):
    elf = load_elf(data)
    section = elf.get_section_by_name('.x70mod.menu_artwork_layout')
    if section is None or not section['sh_size']:
        return dict(items=[], assets=[])
    if elf.elfclass != 32 or not elf.little_endian or section['sh_flags'] & 2:
        raise DeclarationError('artwork requires an unloaded 32-bit little-endian compiler contract')
    if section['sh_size'] != len(FIELDS)*4:
        raise DeclarationError('artwork contract size differs')
    layout = dict(zip(FIELDS, struct.unpack('<'+str(len(FIELDS))+'I', section.data())))
    if layout['magic'] != 0x58415254 or layout['version'] != 3 or layout['item_size'] != menu_text['item_size']:
        raise DeclarationError('unsupported artwork compiler contract')
    for field in ('q_assignable','option_names','qtile_value','choices','icon_resource','icon_resource_fn','icon'):
        if layout[field]%4 or layout[field]+4>layout['item_size']:
            raise DeclarationError('invalid artwork item offset: '+field)
    if not layout['asset_size'] or layout['asset_size']%4:
        raise DeclarationError('invalid artwork record size')
    for field in ('asset_item','asset_option','asset_role','asset_resource'):
        if layout[field]%4 or layout[field]+4>layout['asset_size']:
            raise DeclarationError('invalid artwork record offset: '+field)
    symbol_rows = tuple(elf.iter_symbols())
    symbols = {s.name: s['st_value'] for s in symbol_rows}
    function_names = {s['st_value']:s.name for s in symbol_rows if s['st_info']['type']=='STT_FUNC'}
    object_sizes = {s['st_value']:s['st_size'] for s in symbol_rows if s['st_info']['type']=='STT_OBJECT'}
    def read(address, size):
        data = elf.read(address, size)
        if data is not None:
            return data
        raise DeclarationError(f'unreadable artwork constant at {address:#x}')
    def word(address): return struct.unpack('<I', read(address, 4))[0]
    def string(address):
        if not address: return None
        result = bytearray()
        for i in range(1024):
            byte = read(address+i, 1)[0]
            if not byte: return result.decode('utf-8')
            result.append(byte)
        raise DeclarationError('unterminated artwork identity')
    start = symbols['__x70_menu_items_start']
    items, names = [], {}
    for i, row in enumerate(menu_text['items']):
        address = start+i*layout['item_size']; names[address] = row['name']
        static, fixed = word(address+layout['choices']), word(address+layout['option_names'])
        if static and fixed:
            raise DeclarationError(row['name']+': static choices already own option names')
        options = []
        if fixed and object_sizes.get(fixed) != row['choice_entries']*4:
            raise DeclarationError(row['name']+': option_names array must match choice_capacity exactly')
        if static or fixed:
            for j in range(row['choice_entries']):
                pointer = word(static+j*layout['choice_size']+layout['choice_name']) if static else word(fixed+j*4)
                name = string(pointer)
                if not name or name in options: raise DeclarationError(row['name']+': empty/duplicate option identity')
                options.append(name)
        q = word(address+layout['q_assignable'])
        if q not in (0, 1): raise DeclarationError(row['name']+': q_assignable must be 0 or 1')
        items.append(dict(name=row['name'], options=options, capacity=row['choice_entries'],
                          icon_resource=word(address+layout['icon_resource']),
                          icon_resource_fn=bool(word(address+layout['icon_resource_fn'])),
                          icon_callback=bool(word(address+layout['icon'])),
                          q_assignable=bool(q), renderer=function_names.get(word(address+layout['qtile_value'])) or (hex(word(address+layout['qtile_value'])) if word(address+layout['qtile_value']) else None)))
    for item in items:item['asset_offsets']=[]
    assets = []
    a, end = symbols['__x70_menu_artwork_start'], symbols['__x70_menu_artwork_end']
    if (end-a) % layout['asset_size']: raise DeclarationError('artwork record size differs')
    for address in range(a, end, layout['asset_size']):
        owner = word(address+layout['asset_item'])
        if not owner:
            continue    # artwork of a row this build compiles out (modicons weak item)
        if owner not in names: raise DeclarationError(f'unknown artwork item at {owner:#x}')
        next(item for item in items if item['name']==names[owner])['asset_offsets'].append(address-a)
        role = word(address+layout['asset_role'])
        assets.append(dict(item=names[owner], option=string(word(address+layout['asset_option'])),
                           role={1:'menu',2:'qtile'}.get(role, str(role)),
                           resource=word(address+layout['asset_resource'])))
    validate(items, assets)
    order={item['name']:i for i,item in enumerate(items)}
    options={item['name']:item['options'] for item in items}
    assets.sort(key=lambda a:(order[a['item']], -1 if a['option'] is None else options[a['item']].index(a['option']), a['role']))
    return dict(items=items, assets=assets)
