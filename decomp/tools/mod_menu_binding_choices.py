"""Exact binding picker choices from the native prefix and action registry.

A text arena can cover the vocabulary shared by multiple bodies and mods.
It cannot turn unselected names into required or displayed picker choices.
Every native-prefix action, declared control action, and enrolled SNAP FOCUS
legacy exception remains required.
"""
import struct
from pathlib import Path
import re
from decomp.tools.mod_action_layout import inspect as action_layout

CONTRACT='.x70mod.walkthrough_binding_choices'
KEY_CHOICES='.x70mod.walkthrough_key_choices'
ACTIONS='.x70mod.walkthrough_action_values'
CHOICES='fujimod_binding_choices'
CHOICE_BYTES=12  # struct x70_setting_choice: name, value, description
FM_ASSIGN_CONTROL=4
LEGACY_CONTROL_ACTIONS=('snap_focus','snap_focus_distance')


def _mod_action_id_first():
    header=Path(__file__).resolve().parents[1]/'mods/lib/actions/include/fm_id.h'
    match=re.search(r'^#define\s+FM_ID_MOD_FIRST\s+(0x[0-9a-fA-F]+|[0-9]+)u?\b',header.read_text(),re.M)
    if match is None:raise ValueError('FM_ID_MOD_FIRST is missing from fm_id.h')
    return int(match[1],0)


def _cstring(elf,address):
    if not address:return ''
    value=bytearray()
    for offset in range(128):
        byte=elf.read(address+offset,1)
        if byte is None:raise ValueError('Binding action name escapes the linked ELF')
        if byte==b'\0':return value.decode('utf-8')
        value.extend(byte)
    raise ValueError('Binding action name is not terminated')


def _names(inventory,symbol,limit,sentinel):
    address=inventory.symbols.get(symbol)
    if address is None:raise ValueError(symbol+' vocabulary is missing')
    names={}
    for index in range(limit):
        raw=inventory.elf.read(address+4*index,4)
        if raw is None:raise ValueError('Binding action vocabulary is truncated')
        (text,)=struct.unpack('<I',raw)
        name=_cstring(inventory.elf,text) if text else None
        if name=='':raise ValueError('Binding action vocabulary contains an empty name')
        if name is not None and name in names.values():raise ValueError('Duplicate binding action name')
        names[index]=name
    if not names or names.get(0)!=sentinel:raise ValueError(symbol+' vocabulary has an invalid sentinel')
    return names


def _native_choices(inventory,stock_count):
    """Binding values of the stock functions in the camera's own list order.

    controls/menu.c reads this table for every row up to the stock action count.
    """
    address=inventory.symbols.get(CHOICES)
    if address is None:raise ValueError(CHOICES+' table is missing')
    values=[]
    for index in range(stock_count+2):
        raw=inventory.elf.read(address+CHOICE_BYTES*index,8)
        if raw is None:raise ValueError(CHOICES+' table is truncated')
        name,value=struct.unpack('<2I',raw)
        if bool(name)!=(index<=stock_count):
            raise ValueError(f'{CHOICES} does not hold DEFAULT and {stock_count} stock functions')
        values.append(value)
    if values[0]:raise ValueError(CHOICES+' does not start with DEFAULT')
    return values[1:-1]


def _declared_control_actions(inventory,binding_ids):
    actions=inventory.symbols.get('FM_modActions')
    names=inventory.symbols.get('FM_modActionNames')
    count_address=inventory.symbols.get('FM_modActionCount')
    if actions is None or names is None or count_address is None:
        raise ValueError('Declared action registry is missing from the controls build')
    raw_count=inventory.elf.read(count_address,2)
    if raw_count is None:raise ValueError('Declared action count is unreadable')
    count=struct.unpack('<H',raw_count)[0]
    if count>1024:raise ValueError('Declared action count exceeds the controls contract')
    offsets=action_layout(inventory.elf)
    if not {'name','assign'}<=offsets.keys():
        raise ValueError('FM_ActionDecl DWARF lacks the name or assign member')
    result=[]
    seen=set()
    for index in range(count):
        raw=inventory.elf.read(actions+4*index,4)
        declared_name=inventory.elf.read(names+4*index,4)
        if raw is None or declared_name is None:raise ValueError('Declared action registry is truncated')
        (declaration,)=struct.unpack('<I',raw)
        (declared_name,)=struct.unpack('<I',declared_name)
        if not declaration:raise ValueError('Declared action registry contains a null entry')
        saved_name_raw=inventory.elf.read(declaration+offsets['name'],4)
        assign_raw=inventory.elf.read(declaration+offsets['assign'],4)
        if saved_name_raw is None or assign_raw is None:
            raise ValueError('Declared action record is unreadable')
        (saved_name,)=struct.unpack('<I',saved_name_raw)
        (assign,)=struct.unpack('<I',assign_raw)
        if not assign&FM_ASSIGN_CONTROL:continue
        name=_cstring(inventory.elf,saved_name or declared_name)
        if name not in binding_ids:raise ValueError(f'Control action {name!r} has no saved binding name')
        if name in seen:raise ValueError(f'Duplicate declared control action {name!r}')
        seen.add(name);result.append(dict(kind='declared',action_id=_mod_action_id_first()+index,name=name))
    return result


def _key_choices(inventory,binding_names):
    """Each button row's key binding choices (a button acting as another
    button), which follow the row's other choices: {row address: [names]}.
    The build names a row by its control's place in the binding store."""
    section=inventory.elf.get_section_by_name(KEY_CHOICES)
    if section is None:return {}
    if section['sh_flags']&2 or section['sh_size']<8 or section['sh_size']%8:
        raise ValueError('Invalid key binding choice metadata')
    magic,version=struct.unpack('<2I',section.data()[:8])
    if magic!=0x78574b43 or version!=2:raise ValueError('Invalid key binding choice metadata')
    rows={control.stored:inventory.symbols[control.row] for control in inventory.control_rows.controls}
    result={}
    for control,binding in struct.iter_unpack('<2I',section.data()[8:]):
        row,name=rows.get(control),binding_names.get(binding)
        if row not in inventory.items or name is None or not name.startswith('as_'):
            raise ValueError('A key binding choice names no button row or key binding')
        if name in result.setdefault(row,[]):raise ValueError('Duplicate key binding choice '+name)
        result[row].append(name)
    return result


def inspect(inventory,enrolled):
    contract=inventory.elf.get_section_by_name(CONTRACT)
    actions=inventory.elf.get_section_by_name(ACTIONS)
    if 'bindings_action_row' not in inventory.symbols:return {}
    owner=inventory.symbols['bindings_action_row']
    if contract is None or contract['sh_flags']&2 or contract['sh_size']<28 or contract['sh_size']%4:
        raise ValueError('Rebuild controls: native binding picker cardinality contract is missing')
    magic,version,values,stock_count,mod_first,limit,action_limit=struct.unpack('<7I',contract.data()[:28])
    curated=struct.unpack('<'+str((contract['sh_size']-28)//4)+'I',contract.data()[28:])
    if (magic!=0x78574243 or version!=4 or not values or owner not in inventory.items
            or not 0<stock_count<mod_first<limit<=1024 or not mod_first<action_limit<=1024):
        raise ValueError('Invalid native binding picker cardinality contract')
    # The two enums are separate codecs joined by saved name, so neither bounds
    # the other: XPP menu options add binding names without adding actions.
    # This table remains the compatibility vocabulary for ring rows and legacy
    # Q/Fn adapters. It no longer decides which declared actions the controls
    # page offers.
    if len(set(curated))!=len(curated) or any(not mod_first<=value<action_limit for value in curated):
        raise ValueError('Invalid curated binding mod choices')
    if actions is None or actions['sh_flags']&2 or not actions['sh_size'] or actions['sh_size']%8:
        raise ValueError('Native binding picker lacks compiler action enrollments')
    records=list(struct.iter_unpack('<2I',actions.data()));owners=[o for o,_ in records];ids=[v for _,v in records]
    if (set(owners)!=enrolled or len(set(owners))!=len(owners) or len(set(ids))!=len(ids)
            or any(o not in inventory.items or not 0<v<action_limit for o,v in records)):
        raise ValueError('Binding action cardinality differs from complete compiled enrollment')
    binding_ids={name:value for value,name in _names(
        inventory,'fujimod_binding_names',limit,'stock').items() if name is not None}
    action_names=_names(inventory,'x70_action_names',action_limit,'unset')
    # Enrollment metadata stores x70_action_t, while this picker and ring
    # use fujimod_binding_t. Their saved names join the distinct codecs.
    bound=[]
    for enrolled_owner,value in records:
        action_name=action_names[value]
        if action_name is None:
            raise ValueError(f'Enrolled action ID {value} has no saved action name')
        binding_id=binding_ids.get(action_name)
        if binding_id is None and action_name in LEGACY_CONTROL_ACTIONS:
            raise ValueError(f'Enrolled action {action_name!r} has no saved binding ID')
        bound.append((enrolled_owner,binding_id))
    native=[(owner,value) for owner,value in bound if value is not None and value<mod_first]
    mods=[(owner,value) for owner,value in bound if value in curated]
    if len(native)!=stock_count:raise ValueError('Native binding prefix does not enroll every declared body action')
    # The compiler may write the enrollment records in any order, so the rows
    # follow the camera's table and the records only say which owner is which.
    choices=_native_choices(inventory,stock_count)
    by_value={value:owner for owner,value in native}
    if len(set(choices))!=len(choices) or set(choices)!=set(by_value):
        names={value:name for name,value in binding_ids.items()}
        listed,recorded=([names.get(value,value) for value in values] for values in (choices,sorted(by_value)))
        raise ValueError(f'Stock functions differ: {CHOICES} lists {listed}, enrollment records hold {recorded}')
    declared=_declared_control_actions(inventory,binding_ids)
    enrolled_mod_values={value for _,value in mods}
    for action in declared:
        value=binding_ids[action['name']]
        if value in curated:
            enrolled_mod_values.add(value)
    legacy=[]
    for name in LEGACY_CONTROL_ACTIONS:
        value=binding_ids.get(name)
        if value is not None and any(owner in enrolled and action==value for owner,action in bound):
            legacy.append(dict(kind='legacy',binding_id=value,name=name))
    mod_actions=declared+legacy
    names=[action['name'] for action in mod_actions]
    if len(set(names))!=len(names):raise ValueError('Declared and legacy control actions overlap')
    count=1+stock_count+len(mod_actions)
    if count>inventory.items[owner]['choice_capacity']:
        raise ValueError('Native binding choices exceed their compiled text arena')
    # Each button row's key binding choices follow its other choices.
    inventory.key_choices=_key_choices(inventory,{value:name for name,value in binding_ids.items()})
    for row,names in inventory.key_choices.items():
        if count+len(names)>inventory.items[row]['choice_capacity']:
            raise ValueError('A button row\'s choices exceed their compiled text arena')
    # The ring keeps its checked curated catalog; controls choices use the
    # declarations above and the two enrolled SNAP FOCUS legacy rows.
    inventory.curated_enrollment=(list(curated),enrolled_mod_values)
    inventory.binding_value_choices=values
    return {owner:dict(count=count,native_owners=[by_value[value] for value in choices],
                       mod_owners=[o for o,_ in sorted(mods,key=lambda row:row[1])],
                       mod_actions=mod_actions)}


def ring_choice_indices(inventory):
    """CONTROL RING SETTING options the build offers.

    lib/bindings appends one ring row per curated mod action, in the curated
    order, after the stock rows and EXPOSURE COMP.; ring_status hides the row of
    an action no compiled mod enrolls. Those rows are never offered, so only
    the stock rows, EXPOSURE COMP. and enrolled actions are required."""
    owner=inventory.symbols.get('bindings_ring_native')
    enrollment=getattr(inventory,'curated_enrollment',None)
    if owner not in inventory.native_settings or enrollment is None:return None
    curated,enrolled=enrollment
    keys=inventory.native_settings[owner]['keys'];first=len(keys)-len(curated)
    if first<2:raise ValueError('Native ring table lacks its stock rows and appended curated block')
    return [index for index in range(len(keys))
            if index<first or curated[index-first] in enrolled]
