"""Pure bounded A32 mapping and fixed16B merge-object ownership checks."""
import hashlib
import struct


def mapping_kind(name):
    for kind in ('a','d'):
        if name=='$'+kind or name.startswith('$'+kind+'.'):
            return kind
    if name.startswith('$'):
        raise ValueError('unsupported ARM mapping symbol')
    return None


def instruction_ranges(elf,functions,*,final=False):
    """No executable bytes inferred across a missing or malformed mapping."""
    symbols=elf.get_section_by_name('.symtab')
    marks={}
    for symbol in symbols.iter_symbols():
        kind=mapping_kind(symbol.name)
        if kind is None:continue
        index=symbol['st_shndx']
        if (not isinstance(index,int) or symbol['st_info']['bind']!='STB_LOCAL'
                or symbol['st_info']['type']!='STT_NOTYPE' or symbol['st_size']):
            raise ValueError('invalid ARM mapping symbol ownership/type')
        section=elf.get_section(index)
        base=section['sh_addr'] if final else 0
        address=symbol['st_value']
        if not base<=address<base+section['sh_size']:
            raise ValueError('mapping symbol escapes its section')
        marks.setdefault(index,[]).append((address,kind))
    result={name:[] for name in functions}
    for index,section in enumerate(elf.iter_sections()):
        if not section['sh_size']:continue
        base=section['sh_addr'] if final else 0
        values=sorted(marks.get(index,[]))
        if not section['sh_flags']&4:
            if values and values!=[(base,'d')]:
                raise ValueError('nonexecutable section has unsupported mapping')
            continue
        if not values or values[0]!=(base,'a') or len({a for a,k in values})!=len(values):
            raise ValueError('executable section needs complete unique ARM/data mappings')
        if any(a%4 for a,k in values) or any(a[1]==b[1] for a,b in zip(values,values[1:])):
            raise ValueError('unaligned/redundant ARM mapping transition')
        spans=[(a,values[n+1][0] if n+1<len(values) else base+section['sh_size'],k)
               for n,(a,k) in enumerate(values)]
        owned=[(name,f) for name,f in functions.items() if f['section']==index]
        if any(not any(f['address']<=a<f['address']+f['size'] for name,f in owned) for a,k in values):
            raise ValueError('mapping transition is outside owned functions')
        for name,f in owned:
            start,end=f['address'],f['address']+f['size']
            code=[[max(start,a),min(end,z)] for a,z,k in spans if k=='a' and a<end and start<z]
            if not code or code[0][0]!=start:
                raise ValueError('function entry is not mapped ARM code')
            result[name]=code
            for a,z,k in spans:
                if k!='d' or not a<end or not start<z:continue
                if not start<=a<z<=end or (z-a)%4:
                    raise ValueError('data mapping crosses an owned function')
                if final:
                    targets=struct.unpack('<'+'I'*((z-a)//4),section.data()[a-base:z-base])
                    if any(not any(lo<=target and target+4<=hi for lo,hi in code) for target in targets):
                        raise ValueError('mapped switchtable target escapes same-function ARM code')
                else:
                    relocations=[]
                    for rels in elf.iter_sections():
                        if rels['sh_type']=='SHT_REL' and rels['sh_info']==index:
                            table=elf.get_section(rels['sh_link'])
                            relocations += [(r,table.get_symbol(r['r_info_sym'])) for r in rels.iter_relocations() if a<=r['r_offset']<z]
                    if sorted(r['r_offset'] for r,s in relocations)!=list(range(a,z,4)):
                        raise ValueError('mapped switchtable needs one ABS32 per data word')
                    for rel,symbol in relocations:
                        target=symbol['st_value']+struct.unpack_from('<I',section.data(),rel['r_offset'])[0]
                        if (rel['r_info_type']!=2 or symbol['st_shndx']!=index
                                or symbol['st_info']['type']!='STT_SECTION'
                                or symbol['st_info']['bind']!='STB_LOCAL'
                                or not any(lo<=target and target+4<=hi for lo,hi in code)):
                            raise ValueError('switchtable relocation escapes same-function ARM code')
    return result


def merge_objects(elf,index):
    """Only readonly cst16, with every16B entry owned by one local object."""
    section=elf.get_section(index)
    if (section.name!='.rodata.cst16' or section['sh_type']!='SHT_PROGBITS'
            or section['sh_flags']!=0x12 or section['sh_entsize']!=16
            or section['sh_addralign']!=2 or not section['sh_size'] or section['sh_size']%16):
        raise ValueError('unsupported mergeable section shape')
    records=[]
    for symbol in elf.get_section_by_name('.symtab').iter_symbols():
        if symbol['st_shndx']!=index or symbol['st_info']['type']=='STT_SECTION' or mapping_kind(symbol.name):continue
        if (symbol['st_info']['type']!='STT_OBJECT' or symbol['st_info']['bind']!='STB_LOCAL'
                or not symbol.name or symbol['st_size']!=16 or symbol['st_value']%16
                or not 0<=symbol['st_value']<symbol['st_value']+16<=section['sh_size']):
            raise ValueError('merge entry lacks exact local16B object owner')
        offset=symbol['st_value'];body=section.data()[offset:offset+16]
        records.append(dict(name=symbol.name,offset=offset,size=16,sha256=hashlib.sha256(body).hexdigest()))
    if sorted(r['offset'] for r in records)!=list(range(0,section['sh_size'],16)) or len({r['name'] for r in records})!=len(records):
        raise ValueError('merge entries have missing/overlapping/ambiguous owners')
    return records


def verify_merge_remap(original,index,final,output):
    """Resolve actual final local objects; never assume original section offsets."""
    entries=merge_objects(original,index);source=original.get_section(index)
    if (output is None or output['sh_type']!='SHT_PROGBITS' or output['sh_flags']!=0x12
            or output['sh_entsize']!=16 or output['sh_addralign']!=2
            or not output['sh_size'] or output['sh_size']%16 or output['sh_size']>source['sh_size']):
        raise ValueError('merge output has unsupported permissions/shape')
    output_index=final.get_section_index(output.name);mapping={};receipts=[]
    for entry in entries:
        matches=[s for s in final.get_section_by_name('.symtab').iter_symbols()
                 if s.name==entry['name'] and s['st_shndx']==output_index]
        if len(matches)!=1:raise ValueError('merge object lost/ambiguous final symbol')
        symbol=matches[0];offset=symbol['st_value']-output['sh_addr']
        if (symbol['st_info']['bind']!='STB_LOCAL' or symbol['st_info']['type']!='STT_OBJECT'
                or symbol['st_size']!=16 or offset%16 or not 0<=offset<offset+16<=output['sh_size']
                or output.data()[offset:offset+16]!=source.data()[entry['offset']:entry['offset']+16]):
            raise ValueError('merge remap owner/bytes/bounds changed')
        mapping[entry['offset']]=symbol['st_value']
        receipts.append(dict(**entry,address=symbol['st_value']))
    if {a-output['sh_addr'] for a in mapping.values()}!=set(range(0,output['sh_size'],16)):
        raise ValueError('merge output has unowned data entries')
    return mapping,receipts


def owned_state(elf,*,final=False):
    """Bounded local RW objects; this grants no external original-RAM authority."""
    result=[];occupied={}
    for symbol in elf.get_section_by_name('.symtab').iter_symbols():
        index=symbol['st_shndx']
        if not isinstance(index,int) or symbol['st_info']['type']!='STT_OBJECT':continue
        section=elf.get_section(index)
        if not section['sh_flags']&1:continue
        name=section.name
        if (symbol['st_info']['bind']!='STB_LOCAL' or not symbol.name
                or section['sh_flags']!=3 or not (name=='.data' or name.startswith('.data.') or name=='.bss' or name.startswith('.bss.'))
                or section['sh_type']!=('SHT_NOBITS' if name.startswith('.bss') else 'SHT_PROGBITS')):
            raise ValueError('RW address requires a local owned data/BSS object')
        base=section['sh_addr'] if final else 0;offset=symbol['st_value']-base;size=symbol['st_size']
        if size<=0 or offset%4 or section['sh_addralign']<4 or not 0<=offset<offset+size<=section['sh_size']:
            raise ValueError('owned RW object alignment/extent invalid')
        spans=occupied.setdefault(index,[])
        if any(offset<z and a<offset+size for a,z in spans):
            raise ValueError('owned RW objects overlap/alias')
        spans.append((offset,offset+size))
        body=bytes(size) if section['sh_type']=='SHT_NOBITS' else section.data()[offset:offset+size]
        result.append(dict(name=symbol.name,address=symbol['st_value'],size=size,section=index,
                           kind='bss' if section['sh_type']=='SHT_NOBITS' else 'data',
                           initial_sha256=hashlib.sha256(body).hexdigest()))
    return sorted(result,key=lambda item:(item['section'],item['address'],item['name']))


def verify_owned_state(original,records,final,maps,object_index):
    """Each source-owned RW symbol retains exact owner, bytes/zeros and extent."""
    final_records=owned_state(final,final=True);receipts=[]
    for record in records:
        section=final.get_section_by_name(maps[(object_index,record['section'])])
        if section is None:raise ValueError('owned RW section discarded')
        address=section['sh_addr']+record['address']
        matches=[item for item in final_records if item['name']==record['name'] and item['section']==final.get_section_index(section.name)]
        if len(matches)!=1:raise ValueError('owned RW final symbol missing/ambiguous')
        actual=matches[0]
        if any(actual[key]!=value for key,value in dict(address=address,size=record['size'],kind=record['kind'],initial_sha256=record['initial_sha256']).items()):
            raise ValueError('owned RW final bytes/zero/extent changed')
        receipts.append(actual)
    return receipts
