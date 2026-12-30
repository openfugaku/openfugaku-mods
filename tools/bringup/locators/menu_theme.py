"""Menu-theme contracts from checked local code paths and complete ROM tables.

The addresses below identify reviewed X70 source slices. Target locations are
searched inside corpus-paired routines, never computed from a firmware delta.
Only named source pointers and explicitly identified text IDs may relocate;
registers, scalar arithmetic, field offsets and local control flow must agree.
These are layout witnesses, not approval of changed-code function exports.
"""
import hashlib
import json

from .service_session import inspect

FIELDS = frozenset(('MENU_TREE_PRIMARY_ICONS','MENU_TREE_SECONDARY_ICONS',
    'MENU_TREE_FOOTER_ICON_ROWS','MENU_TREE_STATE','MENU_OBJECT_POOL',
    'MENU_TEXT_ROLES','MENU_INTEGER_DIVISION','MENU_CURSOR_NODE'))


def source_symbols():
    from ..mod_target import decomp_tools
    return decomp_tools()[0].build.read_symbols('app')


def source(corpus):
    from .corpus import Corpus
    return corpus.cached('theme reference',lambda:Corpus('x70-110',families=corpus.families))


def pin(view,address,size):
    return dict(firmware=view.entry['id'],unit=view.unit,address=address,size=size,
                sha256=hashlib.sha256(view.read(address,size)).hexdigest())


def match_slice(reference,lo,hi,target,code,pointers,variables=()):
    """Match one reviewed path with explicit pointer/scalar relocation sites."""
    from .menu_layout import materialized
    if lo>=hi or lo%4 or hi%4 or any(pc%4 or not lo<=pc<hi for pc in variables):
        raise ValueError('Local contract needs nonempty aligned code and capture sites')
    original=reference.instructions(lo,hi-lo)
    if len(original)*4!=hi-lo:raise ValueError('Source path contains undecoded words')
    special={};roles={}
    for item in materialized(original):
        if item['value'] in pointers:
            role=pointers[item['value']]
            for pc in item['sites']:special[pc-lo]=('pointer',role)
            roles[item['sites'][0]-lo]=(role,item['sites'][1]-lo)
    for pc in variables:
        ins=original[(pc-lo)//4]
        if ins.mnemonic not in ('mov','movw') or ins.operands[1].type!=2:
            raise ValueError('Text ID is not a checked immediate assignment')
        special[pc-lo]=('scalar',pc)
    def token(ins,start):
        offset=ins.address-start
        if offset in special:return ins.mnemonic,ins.op_str.split(',')[0],special[offset]
        if ins.mnemonic.startswith('b') and ins.operands and ins.operands[0].type==2:
            destination=ins.operands[0].imm
            return ins.mnemonic,('local',destination-start) if start<=destination<start+hi-lo else ('external',)
        return ins.mnemonic,ins.op_str
    expected=[token(i,lo) for i in original]
    # Use an exact nonrelocating instruction as the inexpensive search anchor.
    anchor=next(n for n,i in enumerate(original) if i.address-lo not in special and not i.mnemonic.startswith('b'))
    by_pc={i.address:i for i in code};hits=[]
    for ins in code:
        if (ins.mnemonic,ins.op_str)!=(original[anchor].mnemonic,original[anchor].op_str):continue
        start=ins.address-anchor*4
        candidate=[by_pc.get(start+n*4) for n in range(len(original))]
        if any(i is None for i in candidate):continue
        if [token(i,start) for i in candidate]!=expected:continue
        bindings={};valid=True
        for offset,(role,top) in roles.items():
            low,high=by_pc[start+offset],by_pc[start+top]
            value=low.operands[1].imm | high.operands[1].imm<<16
            if role in bindings and bindings[role]!=value:valid=False;break
            bindings[role]=value
        if not valid:continue
        # Calls remain tied to the same corpus family. A matching BL opcode
        # alone cannot identify a heading renderer or a memory-copy routine.
        for left,right in zip(original,candidate):
            if left.mnemonic not in ('bl','blx') or left.operands[0].type!=2:continue
            donors=reference.families.find(firmware=reference.entry['id'],unit=reference.unit,address=left.operands[0].imm)
            if len(donors)!=1:valid=False;break
            members=reference.families.members(donors[0]['family'],firmware=target.entry['id'])
            if not any(m['key']['address']==right.operands[0].imm and m['key']['unit'] in (target.unit,'main') for m in members):
                valid=False;break
        if not valid:continue
        captures={str(pc):by_pc[start+pc-lo].operands[1].imm for pc in variables}
        hits.append(dict(bindings=bindings,captures=captures,start=start))
    identities={json.dumps({k:v for k,v in h.items() if k!='start'},sort_keys=True) for h in hits}
    if len(identities)!=1:raise ValueError(f'Local code path has {len(identities)} verified results')
    hit=hits[0]
    target.diagnostics.append(dict(locator='menu_theme.match_slice',
        reference=pin(reference,lo,hi-lo),targets=[pin(target,h['start'],hi-lo) for h in hits],
        bindings=hit['bindings'],captures=hit['captures']))
    return hit


def path(corpus,name,lo,hi,pointer_names=(),variables=()):
    def operation():
        ref=source(corpus);symbols=source_symbols()
        donors=ref.families.find(name,firmware=ref.entry['id'],unit=ref.unit)
        if len(donors)!=1:raise ValueError('Source path lacks a unique named routine')
        entry=donors[0]['key']['address']
        if not entry<=lo<hi<=entry+inspect(ref).size(entry):
            raise ValueError('Source path leaves its named routine')
        pointers={symbols[n]:n for n in pointer_names}
        def probe(view,entry):
            value=match_slice(ref,lo,hi,view,inspect(view).code(entry),pointers,variables)
            return dict(unit=view.unit,**value),dict(entry=entry)
        return corpus.verified_any_unit(name,probe)[0]
    return corpus.cached('theme path '+repr((lo,hi,pointer_names,variables)),operation)


def icons(corpus):
    def operation():
        names=('ov48u_tree_primary_icons','ov48u_tree_secondary_icons','ov48u_tree_footer_icon_rows',
               'ov48u_tree_items','ov48u_palette_selection')
        found=path(corpus,'overlay_draw_selection_tree',0x19fe244,0x19fe490,names)
        view=corpus.in_unit(found['unit']);ref=source(corpus);symbols=source_symbols();rows={}
        # The checked path includes the 0/1/2 appearance selector, 15/9-word
        # group arithmetic, three-word records and selected/normal/blocked use.
        for suffix,symbol,group in [('PRIMARY_ICONS',names[0],15),('SECONDARY_ICONS',names[1],9),('FOOTER_ICON_ROWS',names[2],15)]:
            base=found['bindings'][symbol];words=3*group;size=words*4
            if view.read(base,size)!=ref.read(symbols[symbol],size):
                raise ValueError(symbol+': complete icon table differs')
            rows['MENU_TREE_'+suffix]=dict(SOURCE_BASE=symbols[symbol],BASE=base,WORDS=words,
                GROUP_WORDS=group,RECORD_BYTES=12,SELECTED_OFFSET=0,NORMAL_OFFSET=4,BLOCKED_OFFSET=8)
            corpus.diagnostics.append(dict(locator='menu_theme.icons',symbol=symbol,
                reference=pin(ref,symbols[symbol],size),target=pin(view,base,size)))
        return rows
    return corpus.cached('theme icons',operation)


def state(corpus):
    names=('ov48u_tree_render_state','ov48u_tree_items')
    # The updater initializes both objects, stores the root, and writes the
    # page byte. Check these short paths independently of frame appearance.
    initialize=path(corpus,'overlay_update_selection_tree',0x19fcb2c,0x19fcb60,names)
    page=path(corpus,'overlay_update_selection_tree',0x19fcd00,0x19fcd2c,names)
    counts=path(corpus,'overlay_draw_selection_tree',0x19fe504,0x19fe528,(*names,'ov48u_palette_selection'))
    base=initialize['bindings'][names[0]];items=initialize['bindings'][names[1]]
    if (items-base!=0x18 or page['bindings']!=initialize['bindings'] or
            base!=counts['bindings'][names[0]]):
        raise ValueError('Tree state views disagree')
    return dict(SOURCE_BASE=source_symbols()[names[0]],BASE=base,PAGES_OFFSET=4,
                ROOT_OFFSET=items-base+4,PAGE_OFFSET=items-base+31,PAGE_BYTES=1)


TEXT_ROLE_PATHS = [('TITLE_PLAYBACK',0x19fe0cc,0x19fe10c,0x19fe100),
    ('TITLE_SHOOTING',0x19fe10c,0x19fe150,0x19fe144),
    ('TITLE_SETUP',0x19fe184,0x19fe1b4,0x19fe1a8),
    ('FOOTER',0x19fe9b4,0x19fe9d0,0x19fe9bc)]
# Each reviewed role is one immediate text ID handed to a paired draw helper:
# (helper, register holding the ID, the other two argument registers).
TEXT_ROLE_CALLS = {'TITLE_PLAYBACK':('overlay_draw_grid_resource','r2',{'r0':9,'r1':1}),
    'TITLE_SHOOTING':('overlay_draw_grid_resource','r2',{'r0':9,'r1':1}),
    'TITLE_SETUP':('overlay_draw_grid_resource','r2',{'r0':9,'r1':1}),
    'FOOTER':('overlay_draw_resource_at_grid','r0',{'r1':1,'r2':0x13})}


def reviewed_text_role(corpus,role,site):
    """Check one reviewed text-ID site inside the paired selection-tree routine.

    A body whose menu titles take a different local path than the X70's
    names the site in its ledger's menu-text-roles.json. The site must load
    an immediate into the role's ID register, the same block must set the
    helper's other arguments, and the next call must reach the helper's
    corpus family.
    """
    helper,register,fixed=TEXT_ROLE_CALLS[role]
    ref=source(corpus);symbols=source_symbols()
    donors=ref.families.find(firmware=ref.entry['id'],unit=ref.unit,address=symbols[helper])
    if len(donors)!=1:raise ValueError(helper+': helper lacks a unique corpus family')
    def probe(view,entry):
        if not entry<=site<entry+inspect(view).size(entry):raise ValueError('Reviewed site leaves its routine')
        code=view.instructions(site,0x20)
        first=code[0];ops=first.op_str.split(', ')
        if first.mnemonic not in ('mov','movw') or ops[0]!=register or not ops[1].startswith('#'):
            raise ValueError('Reviewed site is not an immediate text ID')
        seen={}
        for ins in view.instructions(site-0x10,0x10)+code[1:]:
            if ins.mnemonic in ('bl','blx'):
                if ins.address<site:seen.clear();continue
                members=ref.families.members(donors[0]['family'],firmware=view.entry['id'])
                if not any(m['key']['address']==ins.operands[0].imm for m in members):
                    raise ValueError('Reviewed site calls another routine')
                break
            parts=ins.op_str.split(', ')
            if ins.mnemonic=='mov' and len(parts)==2 and parts[1].startswith('#'):seen[parts[0]]=int(parts[1][1:],0)
        else:raise ValueError('Reviewed site has no helper call')
        if any(seen.get(r)!=v for r,v in fixed.items()):raise ValueError('Reviewed helper arguments differ')
        value=int(ops[1][1:],0)
        return dict(unit=view.unit,value=value),dict(site=site)
    found=corpus.verified_any_unit('overlay_draw_selection_tree',probe)[0]
    corpus.diagnostics.append(dict(locator='menu_theme.reviewed_text_role',role=role,site=site,value=found['value']))
    return found['value']


def text_roles(corpus):
    from tools import firmware_registry as registry
    reviewed={}
    ledger=registry.path(corpus.entry,'ledger')/'menu-text-roles.json'
    if ledger.is_file():
        document=json.loads(ledger.read_text())
        if document.get('schema')!=1 or document.get('firmware')!=corpus.entry['id']:
            raise ValueError('menu-text-roles.json identity mismatch')
        reviewed={role:int(item['site'],0) for role,item in document['roles'].items()}
        if set(reviewed)-set(TEXT_ROLE_CALLS):raise ValueError('menu-text-roles.json names an unknown role')
    result={}
    for field,lo,hi,site in TEXT_ROLE_PATHS:
        if field in reviewed:
            result[field]=reviewed_text_role(corpus,field,reviewed[field])
            continue
        value=path(corpus,'overlay_draw_selection_tree',lo,hi,variables=(site,))
        result[field]=value['captures'][str(site)]
    return result


def cursor_node(corpus):
    # This reviewed path loads the node pointer from menu_cursor and then
    # reads its index. Both field accesses must match in the target routine.
    path(corpus,'menu_cursor_dispatch_and_refresh',0xf5abf0,0xf5ac00,('menu_cursor',))
    return dict(OFFSET=0,WIDTH=32,SHIFT=0,MASK=0xffffffff)


def pool(corpus):
    from .menu_layout import require
    find=path(corpus,'ov48b_find_object',0x1b38174,0x1b38230)
    reset=path(corpus,'ov48b_reset_object_banks',0x1b38324,0x1b383a8,
        ('ov48b_object_lists','ov48b_text_cache','ov48b_updates'))
    saved=path(corpus,'ov48b_save_palette',0x1b36c14,0x1b36c38,
        ('ov48b_saved_palette','ov48b_palette'),(0x1b36c2c,))
    restored=path(corpus,'ov48b_restore_palette',0x1b36c38,0x1b36c5c,
        ('ov48b_saved_palette','ov48b_palette'),(0x1b36c50,))
    def instructions(found,size):
        view=corpus.in_unit(found['unit'])
        return view,view.instructions(found['start'],size)
    view,code=instructions(find,0xbc)
    require(code,r'^mov r4, #0x6a00\nmla r4, r4, r0, r3\nadd r6, r4, #0x6a00$',
        r'^add r4, r4, #0xd4\nadd r5, r5, #1\ncmp r4, r6\nbne ')
    def literal(v,code,register):
        hits=[i for i in code if i.mnemonic=='ldr' and i.op_str.startswith(register+', [pc, #')]
        if len(hits)!=1:raise ValueError('Pool literal is ambiguous: '+register)
        i=hits[0];return v.words(i.address+8+i.operands[1].mem.disp,1)[0]
    objects=literal(view,code,'r3')
    bank_bytes=next(i.operands[1].imm for i in code if i.mnemonic=='mov' and i.op_str.startswith('r4, #'))
    stride=next(i.operands[2].imm for i in code if i.mnemonic=='add' and i.op_str.startswith('r4, r4, #'))
    view,code=instructions(reset,0x84)
    require(code,r'^mov r0, #1$',r'^add ip, ip, #0x6a00$',
        r'^str r1, \[r3, #0x10\]\nadd r3, r3, #0xd4\ncmp r3, r2\nbne ',
        r'^cmp ip, r6\nbne ')
    begin,end=literal(view,code,'ip'),literal(view,code,'r6')
    base=saved['bindings']['ov48b_saved_palette'];offset=objects-base
    saved_size=saved['captures'][str(0x1b36c2c)]
    restored_size=restored['captures'][str(0x1b36c50)]
    if (begin!=objects+bank_bytes or (end-objects)%bank_bytes or bank_bytes%stride
            or saved['bindings']!=restored['bindings'] or saved_size!=restored_size
            or saved_size%4 or not 0<saved_size<=offset<=256
            or not 2<=(end-objects)//bank_bytes<=64):
        raise ValueError('Object-pool bounds disagree')
    return dict(OBJECTS_OFFSET=offset,BANKS=(end-objects)//bank_bytes,
                OBJECTS_PER_BANK=bank_bytes//stride,BANK_BYTES=bank_bytes)


def mapped_view(corpus,address,size):
    from tools import firmware_registry as registry
    hits=[]
    for unit in registry.unit_names(corpus.entry):
        if any(base<=address and address+size<=base+len(data)
               for base,data in registry.regions(corpus.entry,unit)):
            hits.append(corpus.in_unit(unit))
    if len(hits)!=1:raise ValueError('No unique mapped bytes for division handler')
    return hits[0]


def integer_division(corpus):
    from .menu_layout import require
    ref=source(corpus)
    source_entry=source_symbols()['__aeabi_idivmod']
    expected=ref.read(source_entry,32)
    source_core=ref.instructions(source_entry+12,4)[0].operands[0].imm
    source_handler=ref.instructions(source_entry-4,4)[0].operands[0].imm
    def signed(view,entry):
        code=view.instructions(entry,32)
        require(code,r'^cmp r1, #0\nbeq ',r'^push \{r0, r1, lr\}\nbl ',
            r'^pop \{r1, r2, lr\}\nmul r3, r2, r0\nsub r1, r1, r3\nbx lr$')
        if view.read(entry,32)!=expected:raise ValueError('Complete signed divmod wrapper differs')
        if code[1].operands[0].imm!=entry-16:raise ValueError('Signed zero path leaves its checked prefix')
        core=code[3].operands[0].imm
        if view.read(core,0x110)!=ref.read(source_core,0x110):raise ValueError('Signed division core differs')
        if view.read(entry-16,12)!=ref.read(source_entry-16,12):raise ValueError('Signed zero saturation differs')
        branch=view.instructions(entry-4,4)[0]
        if branch.mnemonic!='b':raise ValueError('Signed zero handler lacks its shared tail branch')
        handler=branch.operands[0].imm;other=mapped_view(corpus,handler,32)
        if other.read(handler,32)!=ref.read(source_handler,32):raise ValueError('Shared division handler differs')
        return dict(entry=entry,core=core,handler=handler),dict(witnesses=[
            pin(view,entry-16,48),pin(view,core,0x110),pin(other,handler,32)])
    value,proof=corpus.verified_any_unit('__aeabi_idivmod',signed)
    source_unsigned=source_symbols()['__aeabi_uidiv']
    def unsigned(view,entry):
        if view.read(entry,0xf4)!=ref.read(source_unsigned,0xf4):
            raise ValueError('Complete unsigned quotient implementation differs')
        return dict(entry=entry),dict(witness=pin(view,entry,0xf4))
    quotient,other=corpus.verified_any_unit('__aeabi_uidiv',unsigned)
    corpus.diagnostics.append(dict(locator='menu_theme.integer_division',signed=value,
        unsigned=quotient,witnesses=[proof,other],
        reference=[pin(ref,source_entry-16,48),pin(ref,source_core,0x110),
                   pin(ref,source_handler,32),pin(ref,source_unsigned,0xf4)]))
    return dict(ABI_VERSION=1)


def locate(corpus,names):
    output={}
    for name in sorted(set(names)&FIELDS):
        try:
            if name.startswith('MENU_TREE_') and name not in ('MENU_TREE_STATE',):value=icons(corpus)[name]
            elif name=='MENU_TREE_STATE':value=state(corpus)
            elif name=='MENU_TEXT_ROLES':value=text_roles(corpus)
            elif name=='MENU_CURSOR_NODE':value=cursor_node(corpus)
            elif name=='MENU_OBJECT_POOL':value=pool(corpus)
            else:value=integer_division(corpus)
            output[name]=value
            corpus.diagnostics.append(dict(locator='menu_theme.locate',field=name,constants=value))
        except (ValueError,KeyError,OSError) as error:
            corpus.diagnostics.append(dict(locator='menu_theme.locate',field=name,rejected=str(error)))
    return output


DATA_FIELDS = {
    'ov48u_tree_primary_icons':'MENU_TREE_PRIMARY_ICONS',
    'ov48u_tree_secondary_icons':'MENU_TREE_SECONDARY_ICONS',
    'ov48u_tree_footer_icon_rows':'MENU_TREE_FOOTER_ICON_ROWS',
    'ov48u_tree_render_state':'MENU_TREE_STATE',
}


def resolve_data(corpus,names):
    """Semantic data rows bound to already checked layout BASE/SOURCE_BASE."""
    requested=set(names)&DATA_FIELDS.keys()
    fields=locate(corpus,{DATA_FIELDS[n] for n in requested})
    symbols={};unresolved={};original=source_symbols()
    for name in sorted(requested):
        field=DATA_FIELDS[name];value=fields.get(field)
        if value is None:
            unresolved[name]='Menu-theme layout lacks a unique verified semantic result'
            continue
        if value['SOURCE_BASE']!=original[name]:raise ValueError('Canonical theme source symbol disagrees')
        if name=='ov48u_tree_render_state':unit='main'
        else:unit=mapped_view(corpus,value['BASE'],value['WORDS']*4).unit
        row=dict(address=value['BASE'],unit=unit,reference_address=original[name],kind='data',
                 grade='semantic-data',fact='mod_layouts',field=field)
        symbols[name]=row
        corpus.diagnostics.append(dict(locator='menu_theme.resolve_data',symbol=name,value=row))
    return dict(symbols=symbols,unresolved=unresolved)
