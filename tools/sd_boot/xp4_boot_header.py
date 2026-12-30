"""Check the A32 SRAM-setup prefix preceding the XP4 RAM loader.

The update establishes byte extents and code/data dependencies. It does not
establish how the SD ROM maps or consumes ffsys.bin; packaging stays a candidate.
"""
import struct

from .image import extent, sha
from .locate import words, call_target


def locate(data, bias, loader_at, loader_code):
    slot_size=loader_at-bias
    if slot_size<=0x800 or slot_size>0x40000:
        return None
    header=extent(data,bias,slot_size)
    if words(header,0,4)!=(0xffffffff,0,0xaaaaaaaa,0x55555555):
        return None
    code_size,count=words(header,0x10,2)
    if not 0x100<=code_size<=slot_size-0x800 or code_size&31 or not 0<count<=0xfd:
        return None
    if words(header,0x800,2)!=(0xf1010000,0xf10e01d3):
        return None
    if words(header,0x81c,2)!=(0xe59fd078,0xe28ddb01) or words(header,0x838,2)!=(0xe59fe060,0xe12fff1e):
        raise ValueError('Changed XP4 setup bootstrap/stack/continuation grammar')
    stack_base,continuation=words(header,0x89c,2)
    sram_base=stack_base-code_size
    if sram_base&0xfff or not 0xfff00000<=sram_base<stack_base+0x400<=0xffff0000:
        raise ValueError('XP4 setup code/stack does not fit its SRAM interval')
    needle=struct.pack('<8I',0xe59f0040,0xe3a01000,0xe3a02a12,0xe8b007f8,
                        0xe8a107f8,0xe2522020,0x1afffffb,0xe12fff1e)
    matches=[];pos=header.find(needle)
    while pos>=0:
        tail=pos-0x48
        if tail>=0 and tail+0xa0<=len(header):
            source=words(header,tail+0x90,1)[0]
            aperture=source-slot_size
            if (words(header,tail,1)[0]==0xeaffffff and aperture+tail==continuation
                    and words(header,tail+0x2c,2)==(0xe3a0e000,0xe12fff1e)
                    and call_target(tail+0x18,words(header,tail+0x18,1)[0])==tail+0x48):
                matches.append((tail,source,aperture))
        pos=header.find(needle,pos+4)
    if len(matches)!=1:
        raise ValueError('No unique XP4 continuation copying the stock loader into RAM zero')
    tail,source,aperture=matches[0]
    active_size=tail+0xa0
    if (0x800+code_size>tail or any(byte!=255 for byte in header[active_size:])
            or any(words(header,tail+0x94,3))):
        raise ValueError('XP4 boot-prefix allocation/erased-padding extent disagrees')
    writes=[dict(address=a,value=v) for a,v in struct.iter_unpack('<II',extent(header,0x18,count*8))]
    if 0x18+count*8>0x800 or any(not 0xf0000000<=row['address']<0xfffff000 for row in writes):
        raise ValueError('XP4 initial register table has an invalid count/address')
    if words(loader_code,0,8)!=(0xe59ff018,)*8 or words(loader_code,0x20,1)[0]!=0x100:
        raise ValueError('XP4 RAM loader reset vector differs')
    if (call_target(0x100,words(loader_code,0x100,1)[0])!=0x184
            or call_target(0x104,words(loader_code,0x104,1)[0])!=0x1e8
            or words(loader_code,0x184,2)!=(0xf1010000,0xe10f0000)):
        raise ValueError('XP4 RAM-loader architectural initialization differs')
    flags=words(loader_code,0x3f8,1)[0]
    bss=words(loader_code,0x3d0,1)[0]
    stack_pairs=words(loader_code,0x3d8,8)
    return dict(dat_offset=bias,slot_size=slot_size,active_size=active_size,
        slot_sha256=sha(header),active_sha256=sha(header[:active_size]),
        initial_register_writes=dict(offset=0x18,count=count,rows=writes,
            widths='ROM write widths are unresolved; original table bytes retained'),
        setup_code=dict(offset=0x800,size_field_offset=0x10,size=code_size,sha256=sha(extent(header,0x800,code_size)),
            linked_sram_base=sram_base,stack_base=stack_base,stack_top=stack_base+0x400,
            relocation='SRAM placement inferred from bootstrap stack and code-size relationship; ROM copy not observed'),
        flash_aperture=aperture,
        continuation=dict(offset=tail,address=continuation,size=0xa0,sha256=sha(header[tail:active_size]),
            copy_source=source,copy_destination=0,copy_size=0x12000,entry=0,
            dependency='Stock continuation reads internal flash, even when a candidate RAM image is already present'),
        ram_loader=dict(entry=0,reset=0x100,reset_prefix_sha256=sha(extent(loader_code,0,0x400)),
            loader_mode_flag=dict(address=flags,value=words(loader_code,flags,1)[0]),
            bss_start=bss,per_core_stack_ranges=[dict(base=stack_pairs[n],end=stack_pairs[n+1]) for n in range(0,8,2)],
            incoming_registers='No incoming R0-R3 parameter is consumed by the checked reset prefix; core selection is regenerated from MPIDR. SP and modes are initialized before C calls.',
            architectural_setup='Loader sets little-endian ARM/modes/interrupt masks, VFP and per-core stacks; incoming MMU/data-cache/secure state remains unmeasured.',
            required_prior_setup='DRAM/clocks must already permit physical low-RAM access; preceding setup code and tables are retained in ffsys.bin, not added to ffboot.bin'),
        limits=['SD ROM parser, file-length convention and ffsys mapping/copy behavior are unobserved',
                'Full allocated prefix retained; active end is not asserted to be a ROM file-size field',
                'Initial register table and setup-code interpretations are static, not camera observations',
                'Preserved continuation copies the loader from internal flash; its use or bypass on the SD ROM path is unresolved'])


def packaging(header):
    return dict(status='candidate',header_parts=[dict(dat_offset=header['dat_offset'],size=header['slot_size'])],
        header_sha256=header['slot_sha256'],header_words=[dict(offset=i*4,value=w) for i,w in
            enumerate((0xffffffff,0,0xaaaaaaaa,0x55555555))],
        header_filename='ffsys.bin',image_filename='ffboot.bin',entry=0,load_address=0,
        basis='Owner specifies XP4 filenames and RAM entry; source update prefix supplies all header bytes',
        limits=header['limits'])
