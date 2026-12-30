"""Size lib/menu text BSS from linked declarations, never source-text guesses.

The target compiler emits offsets/sizes in a nonloaded INFO section. All
static arrays must be linked readable constants; dynamic arrays declare their
maximum. This module has no firmware execution or camera access.
"""
import struct
from decomp.tools.mod_elf import load_elf

SECTION='.x70mod.menu_text_layout'
FIELDS=('magic','version','item_size','entry_size','label','choices','dynamic',
        'capacity','open_page','event','choice_size','choice_name','max_choices','choice_values','page')
MAGIC=0x58504f4c

class DeclarationError(ValueError):
    pass


def plan(contract, start, records, read, names=None):
    if len(contract)!=4*len(FIELDS):
        raise DeclarationError('menu text layout contract size differs')
    layout=dict(zip(FIELDS,struct.unpack(f'<{len(FIELDS)}I',contract)))
    if layout['magic']!=MAGIC or layout['version']!=3:
        raise DeclarationError('unsupported menu text layout contract')
    width=layout['item_size']
    if not width or width%4 or len(records)%width or not layout['entry_size'] or layout['entry_size']%4:
        raise DeclarationError('menu declaration / entry size differs')
    for field in ('label','choices','dynamic','capacity','open_page','event','choice_values','page'):
        if layout[field]%4 or layout[field]+4>width:
            raise DeclarationError('invalid menu field offset: '+field)
    if not layout['choice_size'] or layout['choice_name']+4>layout['choice_size']:
        raise DeclarationError('invalid static choice layout')
    items=[]
    for offset in range(0,len(records),width):
        address=start+offset
        name=(names or {}).get(address,hex(address))
        def word(field):return struct.unpack_from('<I',records,offset+layout[field])[0]
        static,dynamic,maximum=word('choices'),word('dynamic'),word('capacity')
        def fail(message):raise DeclarationError(name+': '+message)
        if static and dynamic:fail('choices and dynamic_choices are mutually exclusive')
        if word('open_page') and (static or dynamic):fail('aliased opener cannot declare its own choices')
        if dynamic:
            if not 0<maximum<=layout['max_choices']:
                fail('dynamic_choices requires choice_capacity in 1..'+str(layout['max_choices']))
            count=maximum
        elif static:
            count=0
            while count<=layout['max_choices']:
                try:raw=read(static+count*layout['choice_size']+layout['choice_name'],4)
                except DeclarationError as error:fail('unreadable static choices: '+str(error))
                if len(raw)!=4:fail('truncated static choices')
                if struct.unpack('<I',raw)[0]==0:break
                count+=1
            if count>layout['max_choices']:fail('static choices lack a terminator within the supported maximum')
            if maximum and maximum!=count:fail('choice_capacity differs from the static choice count')
        else:
            if maximum:fail('choice_capacity without choices')
            count=0
        # A bound icon-only row also uses a label resource. One label slot
        # per item covers that and standalone/alias/page labels uniformly.
        # A page, custom screen or alias opener without choices never takes
        # value records: lib/menu builds no value node for it.
        opens=bool(word('page') or word('event') or word('open_page'))
        items.append(dict(name=name,label_entries=1,choice_entries=count,dynamic=bool(dynamic),
                          values=not (opens and not count),
                          choice_values=word('choice_values'), storage_owner=len(items)))
    for index,item in enumerate(items):
        target=item['choice_values']
        if not target:continue
        if target<start or (target-start)%width or target>=start+len(records):
            raise DeclarationError(item['name']+': choice_values must name a linked declaration')
        owner=(target-start)//width
        if owner==index or items[owner]['choice_values']:
            raise DeclarationError(item['name']+': choice_values cannot alias itself or another alias')
        if not item['choice_entries'] or item['choice_entries']!=items[owner]['choice_entries']:
            raise DeclarationError(item['name']+': shared catalog capacity differs')
        for field in ('choices','dynamic'):
            own=struct.unpack_from('<I',records,index*width+layout[field])[0]
            other=struct.unpack_from('<I',records,owner*width+layout[field])[0]
            if own!=other:raise DeclarationError(item['name']+': shared choice callbacks differ')
        item['storage_owner']=owner
    for item in items:item.pop('choice_values')
    count=sum(i['label_entries']+(i['choice_entries'] if i['storage_owner']==n else 0) for n,i in enumerate(items))
    return dict(entries=count,bytes=count*layout['entry_size'],entry_size=layout['entry_size'],
                item_size=width,max_choices=layout['max_choices'],items=items)


def inspect(data):
    elf=load_elf(data)
    symbols={s.name:s['st_value'] for s in elf.iter_symbols()}
    start=symbols['__x70_menu_items_start'];end=symbols['__x70_menu_items_end']
    section=elf.get_section_by_name(SECTION)
    if section is None or not section['sh_size']:
        if end!=start:raise DeclarationError('menu items linked without their compiler layout contract')
        return dict(entries=0,bytes=0,entry_size=0,item_size=0,items=[])
    if elf.elfclass!=32 or not elf.little_endian:
        raise DeclarationError('menu resource sizing requires the 32-bit little-endian target contract')
    if section['sh_flags']&2:raise DeclarationError('menu text layout metadata must not occupy guest RAM')
    def read(address,size):
        data=elf.read(address,size)
        if data is not None:return data
        raise DeclarationError('no linked constant at '+hex(address))
    names={s['st_value']:s.name for s in elf.iter_symbols()
           if s['st_info']['type']=='STT_OBJECT' and start<=s['st_value']<end}
    return plan(section.data(),start,read(start,end-start),read,names)
