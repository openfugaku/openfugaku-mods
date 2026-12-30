"""Checked ARM32/AArch64 mapped-byte inspection; never executes firmware."""
import struct
from functools import cached_property

from capstone import Cs, CS_ARCH_ARM, CS_ARCH_ARM64, CS_MODE_ARM
from tools import firmware_registry as registry


def _function_bound_spans(rows):
    """Half-open body spans from one unit's committed function-bound rows."""
    spans = []
    for row in rows:
        for item in row.body_ranges.split(","):
            lo, hi = (int(value, 16) for value in item.split("-"))
            spans.append((lo, hi + 1, row.entry))
    spans.sort()
    return tuple(spans), tuple(span[0] for span in spans)


def _function_spans(entry, unit):
    """Half-open spans from the firmware's committed slice."""
    from tools import function_bounds

    return _function_bound_spans(function_bounds.read(entry, unit))


class FirmwareImage:
    def __init__(self, firmware_id, *, unit='main'):
        self.entry = registry.load(firmware_id)
        self.arch = self.entry['cpu']['arch']
        if self.arch not in ('arm32','aarch64'):
            raise ValueError('Unsupported static instruction architecture: '+self.arch)
        self.pointer_size = 8 if self.arch == 'aarch64' else 4
        self.aliases = registry.aliases(self.entry)
        self.unit = unit
        self.regions = registry.mapped_regions(self.entry, unit)
        unpack = self.entry['unpack']
        if (unit != 'main' and not unpack.get('independent_streams')
                and unit not in {s['name'] for s in unpack.get('raw_units', [])}):
            self.regions += registry.mapped_regions(self.entry)
        self.decoder = Cs(CS_ARCH_ARM64 if self.arch == 'aarch64' else CS_ARCH_ARM, CS_MODE_ARM)
        self.decoder.detail = True

    def read(self, address, size):
        for alias in self.aliases:
            for base, data in self.regions:
                physical=address-alias
                if base <= physical and physical + size <= base + len(data):
                    return data[physical-base:physical-base+size]
        raise ValueError(f'Unmapped static range {address:#x}+{size:#x}')

    def patterns(self, pattern):
        """Aligned occurrences in the mapped image; no function index required."""
        for base, data in self.regions:
            offset = 0
            while (offset := data.find(pattern, offset)) >= 0:
                address = base + offset
                offset += 1
                if address % 4 == 0:
                    yield address

    def strings(self, text):
        """Exact NUL-terminated string occurrences, including unaligned pools."""
        needle = text.encode() + b'\0'
        result = []
        for base, data in self.regions:
            offset = 0
            while (offset := data.find(needle, offset)) >= 0:
                result.append(base + offset)
                offset += 1
        return result

    def words(self, address, count):
        return struct.unpack('<' + 'I' * count, self.read(address, count * 4))

    def pointers(self, address, count=1):
        return struct.unpack('<'+('Q' if self.pointer_size==8 else 'I')*count,
                             self.read(address,count*self.pointer_size))

    def instructions(self, address, size):
        return list(self.decoder.disasm(self.read(address, size), address))

    @cached_property
    def _text_decoder(self):
        return Cs(self.decoder.arch, self.decoder.mode)

    def instruction_text(self, address, size):
        """Yield mnemonics and printed operands without decoding operand detail."""
        for _, _, mnemonic, operands in self._text_decoder.disasm_lite(self.read(address, size), address):
            yield mnemonic, operands

    def load_references(self,address,size):
        for ins,before,after in self.dataflow(address,size):
            ops=ins.operands
            if not ins.mnemonic.startswith(('ldr','ldur')) or not ops or ops[-1].type!=3:continue
            mem=ops[-1].mem;base=before.get(self.register(ins,mem.base))
            index=before.get(self.register(ins,mem.index)) if mem.index else (0,[])
            if base is None or index is None:continue
            yield ins,base[0]+mem.disp+(index[0]<<ops[-1].shift.value)*getattr(mem,'scale',1)

    def function_at(self,address):
        """Frozen function bounds locate callers; instructions remain the proof."""
        import bisect
        if not hasattr(self, '_function_ranges'):
            spans, starts = _function_spans(self.entry, self.unit)
            from decomp.tools import mod_symbols
            corrected = mod_symbols.corrected_bodies(self.entry, self.unit)
            if corrected:
                spans = tuple(sorted([span for span in spans if span[2] not in corrected]
                                     + [(lo, hi, entry) for entry, ranges in corrected.items()
                                        for lo, hi in ranges]))
                starts = tuple(span[0] for span in spans)
            self._function_ranges, self._function_starts = spans, starts
        n=bisect.bisect_right(self._function_starts,address)-1
        if n>=0:
            lo,hi,entry=self._function_ranges[n]
            if lo<=address<hi:return entry,hi
        raise ValueError(f'No function bounds contain {address:#x}')

    def function_ranges(self,entry):
        """All frozen body ranges for one exact entry, including split blocks."""
        self.function_at(entry)
        ranges=tuple((lo,hi)for lo,hi,address in self._function_ranges if address==entry)
        if not ranges or ranges[0][0]!=entry:
            raise ValueError(f'No complete frozen function body starts at {entry:#x}')
        return ranges

    def direct_call_sites_for(self, targets):
        """Unconditional BL references to any target, grouped by target address."""
        found = {target: [] for target in targets}
        for base, data in self.regions:
            for index, (word,) in enumerate(struct.iter_unpack('<I', data[:len(data)//4*4])):
                if self.arch=='aarch64' and word & 0xfc000000 == 0x94000000:
                    displacement=((word & 0x3ffffff)^0x2000000)-0x2000000
                    address=base+index*4
                    target=address+displacement*4
                elif self.arch=='arm32' and word >> 24 == 0xeb:
                    displacement = ((word & 0xffffff) ^ 0x800000) - 0x800000
                    address = base + index * 4
                    target = address + 8 + displacement * 4
                else:
                    continue
                if target in found:
                    found[target].append(address)
        return found

    def direct_call_sites(self, target):
        """Unconditional BL references, checked against mapped bytes."""
        yield from self.direct_call_sites_for({target})[target]

    def constants(self, address, size):
        """Literal loads and constant construction, retaining every checked byte."""
        if self.arch=='aarch64':
            yield_values=[]
            for ins,before,after in self.dataflow(address,size):
                if ins.mnemonic in ('adr','adrp','add','mov','movz','movk') and ins.operands:
                    reg=self.register(ins,ins.operands[0].reg)
                    if reg in after:
                        value,proof=after[reg]
                        yield_values.append(dict(value=value,register=reg,
                            instructions=[i.address for i in proof],bytes=[i.bytes.hex() for i in proof]))
            return yield_values
        pending = {}
        result = []
        for ins in self.instructions(address, size):
            if ins.mnemonic == 'movw':
                pending[ins.operands[0].reg] = (ins.operands[1].imm, ins)
            elif ins.mnemonic == 'movt' and ins.operands[0].reg in pending:
                low, first = pending.pop(ins.operands[0].reg)
                result.append(dict(value=low | ins.operands[1].imm << 16, register=ins.reg_name(ins.operands[0].reg),
                                   instructions=[first.address, ins.address],
                                   bytes=[first.bytes.hex(), ins.bytes.hex()]))
            else:
                for reg in ins.regs_access()[1]:
                    pending.pop(reg, None)
                if (ins.mnemonic=='ldr' and len(ins.operands)==2
                        and ins.operands[1].type==3 and ins.reg_name(ins.operands[1].mem.base)=='pc'):
                    literal=ins.address+8+ins.operands[1].mem.disp
                    try:value=self.words(literal,1)[0]
                    except ValueError:continue
                    result.append(dict(value=value,register=ins.reg_name(ins.operands[0].reg),
                        instructions=[ins.address],bytes=[ins.bytes.hex()]))
        return result

    def register(self,ins,reg):
        name=ins.reg_name(reg)
        return 'x'+name[1:] if self.arch=='aarch64' and name.startswith('w') else name

    def dataflow(self,address,size,*,allow_data=False):
        """Straight-line constants with ABI call clobbers and W/X aliasing."""
        known={}
        if allow_data:
            decoder=Cs(CS_ARCH_ARM64 if self.arch=='aarch64' else CS_ARCH_ARM,CS_MODE_ARM)
            decoder.detail=True
            decoder.skipdata=True
            instructions=decoder.disasm(self.read(address,size),address)
        else:
            instructions=self.instructions(address,size)
        for ins in instructions:
            if ins.id==0:
                known={}
                yield ins,{},{}
                continue
            before=dict(known);ops=ins.operands;value=None;proof=[]
            if ins.mnemonic in ('adr','adrp'):
                value=ops[1].imm
            elif ins.mnemonic in ('mov','movw','movz','mvn') and len(ops)==2:
                if ops[1].type==2:
                    value=ops[1].imm << ops[1].shift.value
                    if ins.mnemonic=='mvn':value=~value & 0xffffffff
                elif ops[1].type==1:
                    source=known.get(self.register(ins,ops[1].reg))
                    if source and not ops[1].shift.value:value,proof=source
            elif ins.mnemonic in ('movt','movk') and self.register(ins,ops[0].reg) in known:
                old,proof=known[self.register(ins,ops[0].reg)]
                shift=16 if ins.mnemonic=='movt' else ops[1].shift.value
                value=(old & ~(0xffff<<shift)) | (ops[1].imm<<shift)
            elif ins.mnemonic in ('add','sub') and len(ops)==3:
                left=known.get(self.register(ins,ops[1].reg))
                right=(ops[2].imm<<ops[2].shift.value) if ops[2].type==2 else None
                if left and right is not None:
                    value=left[0]+(right if ins.mnemonic=='add' else -right);proof=left[1]
            elif ins.mnemonic=='ldr' and len(ops)==2:
                literal=None
                if self.arch=='aarch64' and ops[1].type==2:literal=ops[1].imm
                elif self.arch=='arm32' and ops[1].type==3 and ins.reg_name(ops[1].mem.base)=='pc':
                    literal=ins.address+8+ops[1].mem.disp
                if literal is not None:
                    width=8 if self.arch=='aarch64' and ins.reg_name(ops[0].reg).startswith('x') else 4
                    try:value=int.from_bytes(self.read(literal,width),'little')
                    except ValueError:pass
            for reg in ins.regs_access()[1]:known.pop(self.register(ins,reg),None)
            if ins.mnemonic in ('bl','blx','blr'):
                clobbered=({'r0','r1','r2','r3','ip','lr'} if self.arch=='arm32'
                           else {*(f'x{i}' for i in range(19)),'x30'})
                known={r:v for r,v in known.items() if r not in clobbered}
            if value is not None:
                dest=self.register(ins,ops[0].reg)
                if ins.reg_name(ops[0].reg).startswith('w'):value &= 0xffffffff
                known[dest]=(value,[*proof,ins])
            yield ins,before,dict(known)
            if allow_data and ins.mnemonic in ('ret','b','br','eret'):
                # A whole-region scan may cross functions or literal pools.
                # Never carry a constant across an unconditional transfer.
                known={}

    def call_arguments(self, address, size, *, allow_data=False):
        """Immediate/register constants at direct calls in a straight-line scan.

        Unknown writes invalidate a register. Calls invalidate the ARM ABI's
        caller-saved registers. This recognizes local argument setup; it does
        not evaluate branch paths or execute firmware.
        """
        for ins,before,after in self.dataflow(address,size,allow_data=allow_data):
            if ins.mnemonic=='bl' and ins.operands[0].type==2:
                yield ins.address,ins.operands[0].imm,{r:v[0] for r,v in before.items()}
