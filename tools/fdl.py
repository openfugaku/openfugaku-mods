#!/usr/bin/env python3
"""X70 FDL Font directory/program tools; isolated native checks, no camera I/O.

Instruction execution through FirmwareHarness is the oracle.
"""
from dataclasses import dataclass
import hashlib
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
FONT_BASE = 0x00640000
FONT_LENGTH = 0x81D6B
FONT_SHA256 = 'a5dce9efdb1f6e2449bd085a29ae3ad28d802a2b23f0a55250f1b730fcfc1ad3'
REGISTRY = 0x01B4A57C


def stock_firmware():
    """Resolve the hash-pinned X70 font's firmware by registry id."""
    try:
        from .film_sim_recipes import Firmware
        from .firmware_registry import load, path
    except ImportError:
        from tools.film_sim_recipes import Firmware
        from tools.firmware_registry import load, path
    return Firmware(path(load('x70-110'),'mapped')/'x70-110.elf')


def u16(data, at):
    return struct.unpack_from('<H', data, at)[0]


def u32(data, at):
    return struct.unpack_from('<I', data, at)[0]


@dataclass
class Glyph:
    code: int
    flags: int
    record_offset: int
    program_offset: int
    program: bytes
    metrics: tuple
    record: bytes

    @property
    def advance(self):
        return (self.metrics[1] * 2048 + 999)//1000 if self.metrics[1] else 2048

    def serialize(self):
        prefix=bytearray()
        if self.flags&1:prefix+=struct.pack('<2H',*self.metrics[:2])
        if self.flags&2:prefix+=struct.pack('<2H',*self.metrics[2:])
        if self.flags:prefix+=struct.pack('<H',len(self.program))
        return bytes(prefix)+self.program+self.record[len(prefix)+len(self.program):]


class FDL:
    def __init__(self, data, spill=b''):
        self.data = bytes(data)
        if self.data[:8] != b'FDL Font':
            raise ValueError('not FDL Font')
        self.dimensions = struct.unpack_from('<8H', self.data, 8)
        self.format, self.version, self.count = struct.unpack_from('<3H', self.data, 24)
        self.subroutine_index, self.subroutine_data, self.compound_index, self.compound_data, self.directory, self.commands = struct.unpack_from('<6I', self.data, 30)
        self.value30, self.directory_format = struct.unpack_from('<2H', self.data, 54)
        self.properties = u32(self.data, 58)
        if self.directory_format != 0x100 or not self.count:
            raise ValueError('currently supported: dense 0x100 directory')
        self.index = list(struct.unpack_from('<'+'I'*(self.count+1), self.data, self.directory))
        self.prefix = self.data[:self.directory]
        end = self.directory + 4*(self.count+1)
        self.directory_tail = self.data[end:self.commands]
        self.command_data = self.data[self.commands:]
        self.spill = bytes(spill)
        self.program_data = self.command_data + self.spill
        self.loaded_data = self.data + self.spill
        for code in range(self.count):
            start, end = self.index[code]&0xFFFFFF, self.index[code+1]&0xFFFFFF
            if not 0 <= start <= end:
                raise ValueError(f'invalid directory at {code:04x}')
        self.out_of_file = [code for code in range(self.count)
                            if self.index[code+1]&0xFFFFFF > len(self.command_data)]
        self.glyphs = {code:self.glyph(code) for code in range(self.count)
                       if self.index[code]&0xFFFFFF != self.index[code+1]&0xFFFFFF
                       and self.index[code+1]&0xFFFFFF <= len(self.program_data)}

    @classmethod
    def from_firmware(cls, firmware=None, *, registry_address=REGISTRY,
                      expected_address=FONT_BASE, expected_length=FONT_LENGTH,
                      expected_sha256=FONT_SHA256):
        firmware = firmware or stock_firmware()
        if type(registry_address) is not int or registry_address <= 0:
            raise ValueError('FONT_ICON registry requires a checked address')
        _, _, address, length, _, _ = struct.unpack('<6I',firmware.read(registry_address+7*24,24))
        if (address, length) != (expected_address, expected_length):
            raise ValueError('stock FONT_ICON registry/hash mismatch')
        data = firmware.read(address,length)
        if hashlib.sha256(data).hexdigest() != expected_sha256:
            raise ValueError('stock FONT_ICON registry/hash mismatch')
        count = u16(data, 28)
        directory, commands = u32(data,46), u32(data,50)
        needed = commands + (u32(data,directory+count*4)&0xFFFFFF)
        properties = u32(data,58)
        if properties:
            cursor = properties+2
            for _ in range(firmware.u16(address+properties)):
                cursor += firmware.u16(address+cursor+2)
            needed = max(needed,cursor)
        # Registry length is shorter than the final ten directory records.
        # Keep its exact bytes separate from explicitly read mapped spill.
        spill = firmware.read(address+length,needed-length) if needed>length else b''
        return cls(data, spill)

    def glyph(self, code):
        if not 0 <= code < self.count:
            return None
        start, end = self.index[code]&0xFFFFFF, self.index[code+1]&0xFFFFFF
        if start == end:
            return None
        flags = self.index[code]>>24
        if end>len(self.program_data):
            return None
        raw = self.program_data[start:end]
        at = 0
        metrics = [0,0,0,0]
        if flags&1:
            metrics[:2] = struct.unpack_from('<2H',raw,at);at+=4
        if flags&2:
            metrics[2:] = struct.unpack_from('<2H',raw,at);at+=4
        count = len(raw)-at
        if flags:
            count = u16(raw,at);at+=2
        program = raw[at:at+count]
        if len(program)!=count:
            raise ValueError('truncated glyph program')
        return Glyph(code,flags,self.commands+start,self.commands+start+at,program,tuple(metrics),raw)

    def serialize(self):
        commands=bytearray(self.program_data)
        for glyph in self.glyphs.values():
            record=glyph.serialize()
            if len(record)!=len(glyph.record):
                raise ValueError('file serializer requires unchanged directory extents')
            at=glyph.record_offset-self.commands
            commands[at:at+len(record)]=record
        return (self.prefix+struct.pack('<'+'I'*len(self.index),*self.index)+
                self.directory_tail+bytes(commands[:len(self.command_data)]))

    def size_units(self, code):
        if not self.properties:
            return None
        cursor=self.properties+2
        for _ in range(u16(self.loaded_data,self.properties)):
            key,length=struct.unpack_from('<2H',self.loaded_data,cursor)
            if key==10:
                first,last=struct.unpack_from('<2H',self.loaded_data,cursor+6)
                return u16(self.loaded_data,cursor+14+2*(code-first)) if first<=code<=last else None
            cursor+=length
        return None


def native_harness(build=None, extra_sections=()):
    from tools.emulator.prepare.harness import FirmwareHarness
    patches, payloads = [], []
    if build:
        import json
        build = Path(build)
        manifest = json.loads((build/'manifest.json').read_text())
        firmware = stock_firmware()
        for word in manifest['words']:
            address = int(word['address'],16)
            if firmware.u32(address) != int(word['old'],16):
                raise ValueError('manifest stock word mismatch')
            patches.append((address,struct.pack('<I',int(word['new'],16))))
        for region in manifest['regions']:
            data = (build/region['file']).read_bytes()
            if len(data)!=region['size'] or hashlib.sha256(data).hexdigest()!=region['sha256']:
                raise ValueError('manifest region hash mismatch')
            payloads.append((int(region['address'],16),data))
    return FirmwareHarness(firmware='x70-110', sections=('kernel0','section4','section5','overlay48','resources2','resources3')+tuple(extra_sections),
                         ram_fixture=(),patches=patches,payloads=payloads,fetch_guard=True)


def checked_call(harness, address, args, calls):
    result = harness.call(address,args,max_instructions=2000000,record_stores=True)
    calls.append(result)
    if not result['returned'] or result['failure']:
        raise RuntimeError(f'native FDL call {address:#x}: {result["failure"]}')
    return result['return_value']


def native_outline(code, build=None, *, font_copy=None, extra_sections=()):
    h = native_harness(build,extra_sections);calls=[]
    font_address=FONT_BASE
    if font_copy is not None:
        font_address=h.alloc(len(font_copy));h.write(font_address,font_copy)
    context = h.alloc(65536);request=h.alloc(20);buffer=h.alloc(65536)
    checked_call(h,0x19b49dc,(font_address,65536,context),calls)
    h.write(request,struct.pack('<5I',code,0,buffer,32768,0))
    result = checked_call(h,0x19b5eac,(context,request),calls)
    used = u32(h.read(request,20),16)
    return h.read(buffer,used*2) if used else b'',result,calls


def native_raster(code, size=(36,36), storage=0, *, build=None, font_copy=None, units=None, extra_sections=()):
    h = native_harness(build,extra_sections);calls=[]
    font_address=FONT_BASE
    if font_copy is not None:
        font_address=h.alloc(len(font_copy));h.write(font_address,font_copy)
    width,height=size
    units=units or FDL.from_firmware().size_units(code)
    actual=(height*1000-1+units)//units if units else max(size)
    canvas_width,canvas_height=max(width,actual),max(height,actual)
    context=h.alloc(0x40000);request=h.alloc(0x4c);bitmap=h.alloc(36)
    stride=(canvas_width+7)//8 if storage==0 else canvas_width
    pixels=h.alloc(stride*canvas_height+4096)
    raw=bytearray(0x4c)
    struct.pack_into('<10I',raw,0,0,width,height,0,0,0,0,0,0,storage)
    struct.pack_into('<I',raw,0x3c,font_address)
    if storage==1:raw[0x28:0x39]=bytes([16,*range(16)])
    struct.pack_into('<3I',raw,0x40,context,0x40000,font_address)
    h.write(request,raw)
    h.write(bitmap,struct.pack('<9I',code,0,0,0,0,stride,pixels,0,0))
    configured=checked_call(h,0x19bc700,(request,),calls)
    result=checked_call(h,0x19bd9e8,(request,bitmap),calls) if configured==0 else -999
    calls[-1]['fdl_canvas']={'width':canvas_width,'height':canvas_height,'stride':stride,
                            'request_size':size,'storage':storage,'bitmap_request':h.read(bitmap,36).hex()}
    return h.read(pixels,stride*canvas_height),configured,result,calls


def trunc_div(a,b):
    return abs(a)//abs(b) * (-1 if (a<0)!=(b<0) else 1)


def encode_groups(groups):
    """Encode explicit paired FDL edges in normalized 1/256-em coordinates.

    Use short-coordinate opcodes, no compound/subroutine dependencies. Each
    side has an independent start register; stock opcode 70 flushes a pair.
    """
    commands=bytearray()
    if not groups:raise ValueError('at least one paired outline is required')
    def point(p):
        return struct.pack('<2h',*p)
    for group in groups:
        for side,edges in enumerate(group):
            if not edges:raise ValueError('both FDL edge sides are required')
            register=2+side
            commands += bytes([0x35,register<<4])+point(edges[0][0])
            current=edges[0][0]
            for start,control,end in edges:
                if start!=current:raise ValueError('discontinuous edge chain')
                destination=register ^ 6  # 2<->4 and 3<->5; no source alias.
                operand=(register<<4)|destination
                if control is None:
                    commands += bytes([0x16 if side==0 else 0x12,operand])+point(end)
                else:
                    commands += bytes([0x1e if side==0 else 0x1a,operand])+struct.pack('<h',2)+point(control)+point(end)
                current=end
                register=destination
        commands += b'\x70\x00'
    commands[-2]=0x71
    return b'\xfa\x00'+struct.pack('<H',len(commands))+commands


def scratch_font(font, code, program, units=800):
    """Declared scratch copy for single-glyph pre-integration previews only.

    The next directory boundary is also changed to terminate this glyph. This
    copy is never installed or treated as a complete replacement font.
    """
    if font.glyph(code) is not None:raise ValueError('preview code is assigned')
    copied=bytearray(font.loaded_data)
    start=len(copied)-font.commands
    copied += program
    struct.pack_into('<2I',copied,font.directory+code*4,start,start+len(program))
    cursor=font.properties+2
    for _ in range(u16(copied,font.properties)):
        key,length=struct.unpack_from('<2H',copied,cursor)
        if key==10:
            first,last=struct.unpack_from('<2H',copied,cursor+6)
            if not first<=code<=last:raise ValueError('code outside sizing range')
            struct.pack_into('<H',copied,cursor+14+2*(code-first),units)
            return bytes(copied)
        cursor+=length
    raise ValueError('font lacks sizing property')


@dataclass
class Instruction:
    offset: int
    opcode: int
    operand: int
    coordinates: tuple
    raw: bytes


@dataclass
class Program:
    raw: bytes
    instructions: list
    # FDL pairs are (vertical, horizontal), despite inferred decomp X/Y names.
    groups: list

    def serialize(self):
        return self.raw

    @classmethod
    def decode(cls, raw, extent=2047):
        """Decode self-contained unweighted FA outlines; fail on other forms.

        File parsing/serialization preserves unsupported programs verbatim.
        The metering glyphs and generated candidates use this supported set.
        """
        raw=bytes(raw)
        at=0; instructions=[];groups=[]
        while at<len(raw):
            if raw[at]!=0xFA:
                raise ValueError(f'unsupported outer opcode {raw[at]:02x} at {at:#x}')
            weights=raw[at+1]
            if weights:raise ValueError('weighted FDL blocks are not supported by the host decoder')
            weight_count=weights+(weights&1)
            count=u16(raw,at+2+weight_count)
            at+=4+weight_count
            finish=at+count
            if finish>len(raw):
                raise ValueError('truncated FDL outline block')
            regs=[(0,0),(extent,extent)]+[(0,0)]*14
            origin=(0,0);spans=(extent,extent);edges=[[],[]]

            def coordinate(byte=True):
                nonlocal at
                if byte:
                    value=raw[at];at+=1
                    return 256 if value==255 else value
                value=struct.unpack_from('<h',raw,at)[0];at+=2
                return value

            def point(byte=True):
                a,b=coordinate(byte),coordinate(byte)
                return (origin[0]+trunc_div(spans[0]*a,256),
                        origin[1]+trunc_div(spans[1]*b,256))

            def emit(side,start,control,end):
                edges[side].append((start,control,end))

            def flush():
                nonlocal edges
                if edges[0] and edges[1]:groups.append(edges)
                edges=[[],[]]

            while at<finish:
                start_at=at
                opcode,operand=raw[at:at+2];at+=2
                source,destination=operand>>4,operand&15
                parsed=[]
                if opcode in (0xB5,0x35):
                    regs[source]=point(opcode==0xB5);parsed=[regs[source]]
                elif opcode in (0,1):
                    # Bounds capture / crossed bounds; binary table verified below.
                    a,b=regs[source],regs[destination]
                    origin=(a[0],b[1] if opcode==1 else a[1])
                    end=(b[0],a[1] if opcode==1 else b[1])
                    spans=(end[0]-origin[0],end[1]-origin[1])
                elif opcode in (0x03,0x07):
                    emit(1 if opcode==3 else 0,regs[source],None,regs[destination])
                elif opcode in (0x92,0x96,0x12,0x16):
                    end=point(opcode>=0x80);parsed=[end]
                    emit(1 if opcode in (0x92,0x12) else 0,regs[source],None,end)
                    regs[destination]=end
                elif opcode in (0x90,0x94,0x10,0x14):
                    first=point(opcode>=0x80);last=point(opcode>=0x80);parsed=[first,last]
                    regs[source],regs[destination]=first,last
                    emit(1 if opcode in (0x90,0x10) else 0,first,None,last)
                elif opcode in (0x9A,0x9E,0x9B,0x9F,0x98,0x9C,0x1A,0x1E,0x1B,0x1F,0x18,0x1C):
                    byte=opcode>=0x80
                    n=coordinate(byte)
                    side=1 if opcode in (0x9A,0x9B,0x98,0x1A,0x1B,0x18) else 0
                    is_start=opcode in (0x98,0x9C,0x18,0x1C)
                    close=opcode in (0x9B,0x9F,0x1B,0x1F)
                    if is_start:
                        regs[source]=point(byte);parsed.append(regs[source]);n-=1
                    current=regs[source]
                    while True:
                        n-=2
                        control=point(byte);parsed.append(control)
                        end=regs[destination] if close and n<1 else point(byte)
                        if not(close and n<1):parsed.append(end)
                        emit(side,current,control,end);current=end
                        if n<=0:break
                    regs[destination]=current
                elif opcode in (0x70,0x71):
                    flush()
                else:
                    raise ValueError(f'unsupported outline opcode {opcode:02x} at {start_at:#x}')
                instructions.append(Instruction(start_at,opcode,operand,tuple(parsed),raw[start_at:at]))
                if at>finish:raise ValueError('opcode exceeds outline block')
            flush()
        return cls(raw,instructions,groups)

    def outline(self):
        """Native 019b5eac short stream, with its original axis ordering."""
        words=[]
        for primary,secondary in self.groups:
            commands=[];points=0
            start=primary[0][0]
            commands.extend([1,start[1],start[0]]);points+=1;records=1
            edges=primary+[(end,control,start) for start,control,end in reversed(secondary)]
            for start,control,end in edges:
                if control is None:
                    commands.extend([2,end[1],end[0]]);points+=1
                else:
                    commands.extend([3,control[1],control[0],end[1],end[0]]);points+=2
                records+=1
            commands.append(4);records+=1
            words.extend([records,points]+commands)
        return struct.pack('<'+'h'*len(words),*words)


def _scan_edges(group, shift=8, width=400):
    """Stock output-mode-2 endpoint/line/quad quantization (019c0aec).

    FDL bitmap rendering uses execution mode 2 even for 1-bit storage. The
    curve tolerance is 32 fixed-point units at these sizes; line samples are
    pixel centers, with explicit endpoint inclusion and stock signed division.
    """
    left={};right={};ends=[[],[]]
    step=1<<shift;mask=step-1;bias=1<<(shift-1)
    tolerance=1<<5

    def endpoint(side,p):
        y,x=p[0]>>shift,p[1]>>shift
        ends[side].append(y)
        if side==0:right[y]=max(right.get(y,0),x)
        else:left[y]=min(left.get(y,width),x)

    def line(side,start,end):
        y0,x0=start;y1,x1=end
        if y0>y1:y0,x0,y1,x1=y1,x1,y0,x0
        dy,dx=y1-y0,x1-x0
        if not dy:return
        fraction=y0&mask
        first=y0+bias-fraction
        if bias<fraction:first+=step
        fraction=y1&mask
        last=y1-fraction-bias if fraction<bias else y1+bias-fraction
        if last==y1:last-=step
        iq=trunc_div(dx*(first-y0),dy) if dx else 0
        ir=dx*(first-y0)-dy*iq
        sq=trunc_div(dx<<shift,dy) if dx else 0
        sr=(dx<<shift)-dy*sq
        row,last_row=first>>shift,last>>shift
        if sr*(last_row-row)+ir<1:
            for y in range(row,last_row+1):
                endpoint(side,(y<<shift,x0));x0+=sq
        else:
            for y in range(row,last_row+1):
                ir+=sr
                endpoint(side,(y<<shift,iq+x0));iq+=sq
                if dy<=ir:iq+=1;ir-=dy

    def curve(side,start,control,end):
        endpoint(side,start);endpoint(side,end)
        if control is None:
            line(side,start,end);return
        stack=[(start,control,end)]
        while stack:
            a,c,b=stack.pop()
            l=tuple(trunc_div(x+y,2) for x,y in zip(a,c))
            r=tuple(trunc_div(x+y,2) for x,y in zip(b,c))
            m=tuple(trunc_div(x+y,2) for x,y in zip(l,r))
            if all(abs(x-y)<tolerance for x,y in zip(c,m)):
                line(side,a,b)
            else:
                stack.extend([(m,r,b),(a,l,m)])
    for side,edges in enumerate(group):
        for start,control,end in edges:curve(side,start,control,end)
    first=min(y for side in ends for y in side)
    last=min(max(ends[0]),max(ends[1]))
    l=[left.get(y,width) for y in range(first,last+1)]
    r=[right.get(y,0) for y in range(first,last+1)]
    for i in range(1,len(l)):
        if r[i-1]<l[i]:l[i]=r[i-1]
        elif r[i]<l[i-1]:r[i]=l[i-1]
    return first,list(zip(l,r))


def render(font, code, size=(36,36), output=None):
    """Independent host 1-bit raster, matched against native stock mode 0.

    FONT_ICON property 10 selects the actual em from requested text height.
    No ARM execution occurs here. Unsupported opcodes fail explicitly.
    """
    from PIL import Image
    glyph=font.glyph(code)
    if glyph is None:raise KeyError(f'{code:04x}')
    units=font.size_units(code)
    actual=(size[1]*1000-1+units)//units if units else max(size)
    if actual>=128:raise ValueError('host raster port currently supports em sizes below 128')
    width,height=max(size[0],actual),max(size[1],actual)
    program=Program.decode(glyph.program,extent=(actual<<8)-1)
    pixels=bytearray(width*height)
    for group in program.groups:
        first,spans=_scan_edges(group,width=width)
        for row,(left,right) in enumerate(spans,first):
            if 0<=row<height:
                for x in range(max(0,left),min(width-1,right)+1):pixels[row*width+x]=255
    image=Image.frombytes('L',(width,height),bytes(pixels))
    if output:
        output=Path(output);output.parent.mkdir(parents=True,exist_ok=True);image.save(output)
    return image


def packed_bitmap(image):
    import numpy as np
    array=np.asarray(image)>0
    pad=(-image.width)%8
    array=np.pad(array,((0,0),(0,pad)))
    return np.packbits(array,axis=1).tobytes()


def find_fonts(dat):
    """FDL fonts stored raw in an update image: (offset, bytes) per font.

    Fujifilm DATs are whole-file XOR 0xff; fonts are not LZ streams, so the
    unpacker's stream list does not include them. Each font runs to the
    next font header or 1 MiB, whichever is first (spill is ignored).
    """
    import re
    inverted = bytes(b ^ 0xff for b in dat)
    starts = [m.start() for m in re.finditer(b'FDL Font', inverted)]
    ends = starts[1:] + [len(inverted)]
    return [(start, inverted[start:min(end, start + 0x100000)]) for start, end in zip(starts, ends)]


def sheet_items(font, size):
    from tools.contact_sheet import ink_box
    from PIL import ImageOps
    items = []
    for code in sorted(font.glyphs):
        row = dict(code=f'U+{code:04X}', ink='')
        image = None
        try:
            image = ImageOps.invert(render(font, code, size=(size, size)))
            box = ink_box(image)
            row['ink'] = ','.join(str(v) for v in box) if box else ''
        except Exception as error:  # report unsupported programs explicitly
            row['ink'] = 'error: ' + type(error).__name__
        items.append((f'{code:04X}', image, row))
    return items


def main():
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    many = commands.add_parser('sheet', help='labeled glyph sheets and index.tsv')
    source = many.add_mutually_exclusive_group(required=True)
    source.add_argument('--x70', action='store_true', help='the X70 1.10 FONT_ICON')
    source.add_argument('--firmware', help='registry id: every raw FDL font in its DAT')
    many.add_argument('--out', type=Path, required=True)
    many.add_argument('--size', type=int, default=64, help='raster em in pixels (<128)')
    args = parser.parse_args()
    from tools.contact_sheet import write
    if args.x70:
        fonts = [('x70-font-icon', FDL.from_firmware())]
    else:
        try:
            from .firmware_registry import load, source_path
        except ImportError:
            from tools.firmware_registry import load, source_path
        fonts = []
        for offset, data in find_fonts(source_path(load(args.firmware)).read_bytes()):
            try:
                fonts.append((f'font-{offset:08x}', FDL(data)))
            except ValueError as error:
                print(f'font-{offset:08x}: skipped, {error}')
    for name, font in fonts:
        items = sheet_items(font, args.size)
        pages = write(items, args.out / name, columns=16, cell=72,
                      title=f'{name}; key = Unicode code point')
        print(f'{name}: {len(items)} glyphs, {len(pages)} pages, {args.out / name / "index.tsv"}')


if __name__ == '__main__':
    main()
