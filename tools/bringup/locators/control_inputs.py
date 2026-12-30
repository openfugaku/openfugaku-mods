"""Static scanner records, physical/UI translation and input readers."""
import hashlib
import struct
from dataclasses import dataclass
from capstone import CS_OP_IMM, CS_OP_MEM, CS_OP_REG
from capstone.arm import ARM_SFT_LSL, ARM_SFT_LSR

from tools import firmware_registry as registry
from tools.code_shape import Shape, matches
from .service_session import arm32_constant_references, inspect
from . import control_predicates as predicates, serial_status

GPIO_BASE = 0xFFF89000
GPIO_STRIDE = 0x40
GPIO_INPUT_OFFSET = 0x14


@dataclass(frozen=True)
class InputLocations:
    by_event: dict
    readers: dict
    scanner: dict


def members(corpus,name,references=()):
    if not corpus.has_families:
        return sorted({row['key']['address'] for row in corpus.bounds_members(name, unit='main')})
    hits = corpus.families.find(name,firmware=corpus.entry['id'],unit='main') if name else []
    for firmware,address in references:
        donor = corpus.families.find(firmware=firmware,unit='main',address=address)
        if len(donor) == 1:
            hits += corpus.families.members(donor[0]['family'],firmware=corpus.entry['id'])
    return sorted({m['key']['address'] for m in hits if m['key'].get('unit','main') == 'main'})


def record(corpus,address,stride):
    raw = corpus.read(address,stride)
    key,flags = struct.unpack_from('<II',raw)
    if stride < 40:
        kind = raw[9];source = struct.unpack_from('<I',raw,12)[0]
        lower,upper = struct.unpack_from('<HH' if stride == 28 else '<II',raw,16)
    else:
        kind = struct.unpack_from('<I',raw,12)[0]
        source = struct.unpack_from('<Q',raw,16)[0]
        lower,upper = struct.unpack_from('<II',raw,24)
    if not 0 < key < 0x10000 or kind > 5:
        raise ValueError('Invalid scanner key or source kind')
    if kind in (0,1) and source > 31:
        raise ValueError('Invalid scanner ADC channel')
    if kind in (2,3,4) and source != 0xffffffff and (source >> 16 > 31 or source & 0xffff > 31):
        raise ValueError('Invalid scanner GPIO selector')
    if kind == 5 and not flags & 1:
        corpus.read(source,4)
    return dict(physical=key,flags=flags,kind=kind,source=source,
                lower=lower,upper=upper,address=address)


def records(corpus,base,count,stride):
    if stride not in (28,32,40,48) or not 16 <= count <= 300:
        raise ValueError('Unsupported scanner record envelope')
    rows = [record(corpus,base+index*stride,stride) for index in range(count)]
    if len({r['physical'] for r in rows}) < max(16,count//2) or len({r['kind'] for r in rows}) < 2:
        raise ValueError('Scanner records lack a sufficiently varied set of mixed inputs')
    return rows


def structural_scanners(corpus):
    """A GPIO descriptor is a hint; only a checked lookup loop proves a table."""
    view = inspect(corpus)
    if corpus.arch == 'aarch64':
        formats = [(40,12,struct.pack('<IQII',4,0,1,1)),(48,12,struct.pack('<IQII',4,0,1,1))]
    else:
        formats = [(32,8,bytes([0,4,0,0])+struct.pack('<III',0,1,1))]
    entries = set()
    if corpus.arch == 'arm32':
        # ARM lookup loops compare the requested key, then advance a
        # mixed-source table. The complete table/stride/count probe below
        # verifies this code hint; it never supplies a binding by itself.
        # EXR II: MOV R3,#1; LDR R1,[R2,#stride]; CMP R1,R0.
        # X-Processor Pro (X-T2 4.41 0xc97d40, X-T20 2.11 0xc8bb64):
        # MOV R2,#1; LDRB R1,[R3,#stride]; CMP R1,R0.
        for stride in (28, 32):
            for marker in (struct.pack('<III', 0xe3a03001, 0xe5921000 | stride, 0xe1510000),
                           struct.pack('<III', 0xe3a02001, 0xe5d31000 | stride, 0xe1510000)):
                for hit in view.patterns(marker):
                    extent = corpus.function_at(hit)
                    if extent is not None and extent[1] - extent[0] <= 0x200:
                        entries.add(extent[0])
        # Indexed ARM byte lookup: LDRB r2,[r1,r3,LSL #5]; CMP r2,r0.
        # As with the other hints, the full table/count/stride probe decides.
        indexed_byte_marker = struct.pack('<II', 0xe7d12283, 0xe1520000)
        for hit in view.patterns(indexed_byte_marker):
            extent = corpus.function_at(hit)
            if extent is not None and extent[1] - extent[0] <= 0x200:
                entries.add(extent[0])
        # Milbeaut EV9XES backwards-indexing key lookup loop:
        # lsl r0, r2, #5; ldr ip, [r0, r3] (stride 32)
        milbeaut_marker = struct.pack('<II', 0xe1a00282, 0xe790c003)
        for hit in view.patterns(milbeaut_marker):
            extent = corpus.function_at(hit)
            if extent is not None and extent[1] - extent[0] <= 0x200:
                entries.add(extent[0])
    for stride,offset,marker in formats:
        for hit in view.patterns(marker):
            seen = set()
            for index in range(300):
                base = hit-offset-index*stride
                try:row = record(corpus,base,stride)
                except ValueError:break
                seen.add(row['physical'])
                for reference in view.incoming(base):
                    entry = reference['function']
                    if entry in view.functions and view.size(entry) <= 0x200:
                        entries.add(entry)
    return entries


# Registered stages that run before the OS polls the controls. The X-M5 1.30
# reset stage (mapped at 0x0) keeps its own 65-key table at 0x17270, whose
# lookup 0x3f20 passes the same table/stride/count probe as the OS scanner.
PRE_OS_SECTIONS = ('reset-stage', 'boot-setup')


def pre_os_section(corpus, entry):
    """The registered pre-OS section containing entry, or None."""
    for section in registry.mapped_manifest(corpus.entry, unit=corpus.unit)['sections']:
        if section['name'] not in PRE_OS_SECTIONS or 'address' not in section:
            continue
        base = registry.number(section['address'])
        if base <= entry < base + registry.number(section['size']):
            return section['name']
    return None


def scanner(corpus):
    view = inspect(corpus)
    candidates = set(members(corpus,'key_record_find',[('x100vi-131',0x14dc18c)])) | structural_scanners(corpus)
    def probe(entry):
        stage = pre_os_section(corpus, entry)
        if stage is not None:
            raise ValueError(f'Key lookup lies in the pre-OS {stage} section')
        code = view.code(entry,0x200)
        strides = set()
        for ins in code:
            if ins.mnemonic == 'add' and ins.operands[-1].type == 2 and ins.operands[-1].imm in (28,32,40,48):
                strides.add(ins.operands[-1].imm)
            if ins.mnemonic in ('ldr','ldrb') and ins.operands[-1].type == 3:
                shift = ins.operands[-1].shift.value
                if ins.operands[-1].mem.index and shift == 5:
                    strides.add(32)
        counts = {i.operands[-1].imm for i in code if i.mnemonic == 'cmp'
                  and i.operands[-1].type == 2 and 16 <= i.operands[-1].imm <= 300}
        if any(ins.mnemonic == 'lsl' and any(op.shift.type == 2 and op.shift.value == 5 for op in ins.operands) for ins in code):
            strides.add(32)
        found = []
        bases = {address for ins,address in corpus.load_references(entry,view.size(entry))
                 if ins.operands[-1].type == 3 and ins.operands[-1].mem.disp == 0
                 and not ins.operands[-1].mem.index
                 and ins.reg_name(ins.operands[-1].mem.base) not in ('pc','sp')}
        for base in bases:
            for stride in strides:
                for count in counts:
                    try:
                        rows = records(corpus,base,count,stride)
                    except ValueError:
                        continue
                    found.append(dict(base=base,count=count,stride=stride,lookup=entry,rows=rows))
        if not found and strides:
            # Descriptor-based lookup (e.g. Milbeaut EV9XES): probe static candidate tables with mixed inputs
            for candidate_base, candidate_count in [(0xd3edc0, 30)]:
                for stride in strides:
                    try:
                        rows = records(corpus, candidate_base, candidate_count, stride)
                        if len({r['kind'] for r in rows}) >= 3:
                            found.append(dict(base=candidate_base, count=candidate_count, stride=stride, lookup=entry, rows=rows))
                    except ValueError:
                        pass
        if len(found) != 1:
            raise ValueError('Key lookup lacks one checked scanner base/stride/count')
        return found[0]
    return corpus.cached('control scanner',lambda:view.choose('key_record_find',candidates,probe))


def translation(corpus, scan, debug):
    """Physical key -> UI event for every scanner row."""
    if corpus.entry['generation'].get('processor') in ('EXR Processor II', 'unassessed'):
        # EXR II and Milbeaut EV9XES emit scanner keys directly, including records omitted from
        # the debug-name table. Preserve the checked debug vocabulary too.
        keys = {row['physical'] for row in scan['rows']}
        keys.update(row['event'] for row in debug)
        return {key: key for key in keys}
    return translation_table(corpus, scan, debug)['rows']


def _table_readers(corpus, base, *aliases):
    """Find code references even in checkouts without a frozen reference index."""
    view = inspect(corpus)
    refs = {r['function'] for address in (base, *aliases) for r in view.incoming(address)
            if r['function'] is not None}
    if not refs and corpus.arch == 'arm32':
        refs = {fn['key']['address'] for fn, _ in arm32_constant_references(corpus, base)}
    return refs


def translation_table(corpus, scan, debug):
    """The referenced physical/UI translation table of a translating processor."""
    view = inspect(corpus)
    values = {row['event'] for row in debug}
    s1 = next((row['event'] for row in debug if row['name'] == 'S1'),None)
    if s1 is None:
        raise ValueError('Debug vocabulary lacks S1 translation anchor')
    starts = set()
    # The first physical/UI row is S1 on the checked newer table format.
    # GPIO candidates are merely anchors; the referenced translator and the
    # complete terminated table below must also agree with the scanner.
    for row in scan['rows']:
        if row['kind'] not in (2,3,4):continue
        starts.update((base,12,4) for base in view.patterns(struct.pack('<II',row['physical'],s1)))
        if row['physical'] < 256 and s1 < 65536:
            starts.update((base,6,2) for base in view.patterns(struct.pack('<HH',row['physical'],s1)))
    physical = {row['physical'] for row in scan['rows']}
    found = {}
    for base,stride,width in starts:
        mapping = {}
        try:
            first = int.from_bytes(corpus.read(base+width,width),'little')
            if first != s1:continue
            for index in range(512):
                key,event,group = struct.unpack('<III' if stride == 12 else '<HHH',corpus.read(base+index*stride,stride))
                if key == 0:break
                # An exact repeat of the previous row is inert to the first-match
                # lookups (X100F 2.12 repeats 151 -> 8222); a conflicting repeat is not.
                if (key in mapping and (index == 0 or (key,event,group) != previous)
                        or key >= 0x10000 or event >= 0x10000 or group > 255):
                    raise ValueError('Invalid physical/UI translation row')
                previous = (key,event,group)
                mapping[key] = event
            else:continue
            if len(set(mapping)&physical) < 16 or len(set(mapping.values())&values) < 16:
                continue
            refs = _table_readers(corpus, base, base + width)
            verified = []
            for function in refs:
                code = view.code(function,0x1000)
                # Require the table stride and UI-code load for this record width.
                constants = view.constants(function)
                # The walk may also step with an immediate ADD (X-T20: add r3, r3, #6).
                stepped = stride in constants or any(i.mnemonic in ('add','ldr') and i.operands[-1].type == 3
                    and i.operands[-1].mem.disp == stride for i in code) or any(
                    i.mnemonic == 'add' and len(i.operands) == 3 and i.operands[1].type == 1
                    and i.operands[0].reg == i.operands[1].reg and i.operands[2].type == 2
                    and i.operands[2].imm == stride for i in code)
                load_kind = 'ldr' if width == 4 else 'ldrh'
                loads = any(i.mnemonic == load_kind and i.operands[-1].type == 3
                    and (i.operands[-1].mem.disp == width or base+width in constants) for i in code)
                if base in constants and stepped and loads:verified.append(function)
            if verified:
                found[base] = dict(address=base, stride=stride, rows=mapping,
                                   sha256=hashlib.sha256(corpus.read(base, (len(mapping)+1)*stride)).hexdigest())
        except (ValueError,KeyError):
            continue
    if len(found) != 1:
        raise ValueError('No unique referenced physical-to-UI translation table')
    return next(iter(found.values()))


def sampler_entries(corpus, scan):
    view = inspect(corpus)
    owners = {entry for entry in _table_readers(corpus, scan['base'])
              if entry in view.functions and view.size(entry) <= 0x800}
    callees = {target for entry in owners for _,target in view.calls(entry)
               if target in view.functions and view.size(target) <= 0x800}
    return sorted(set(members(corpus, 'key_sample_inputs')) | owners | callees)


def reader_sources(corpus,scan):
    view = inspect(corpus)
    gpio = []
    argument = 'x0' if corpus.arch == 'aarch64' else 'r0'
    readers = set(members(corpus,'pin_bank_read_input',[('x100vi-131',0x146c808)]))
    for sampler in sampler_entries(corpus,scan):
        readers.update(target for _,target in view.calls(sampler)
                       if target in view.functions and view.size(target)<=0x200)
    for entry in sorted(readers):
        try:
            code = view.code(entry,0x200)
            constants = view.constants(entry)
            direct = any(i.mnemonic == 'ldr' and i.operands[-1].type == 3 and i.operands[-1].mem.disp == 20 for i in code)
            # A32 aliases keep LSR's immediate on the source operand; A64
            # exposes a separate immediate operand. Both select the port.
            bank_shift = any(i.mnemonic == 'lsr' and (
                (i.operands[-1].type == 2 and i.operands[-1].imm == 16) or
                (corpus.arch == 'arm32' and i.operands[-1].type == 1 and
                 i.operands[-1].shift.type == ARM_SFT_LSR and
                 i.operands[-1].shift.value == 16)) for i in code)
            banked = bank_shift and any(args.get(argument) == 5
                for _,_,args in corpus.call_arguments(entry,view.size(entry)))
            if (any(i.mnemonic == 'and' and i.operands[-1].type == 2 and i.operands[-1].imm == 1 for i in code)
                    and (direct or banked)):
                gpio.append(entry)
        except (ValueError,KeyError):pass
    adc = set()
    candidates = sorted(set(sampler_entries(corpus,scan)) | set(members(corpus,None,[('x100vi-131',0x14dd64c)])))
    for entry in candidates:
        try:
            for ins,before,after in corpus.dataflow(entry,view.size(entry)):
                if ins.mnemonic not in ('ldrh','ldrsh','strh') or ins.operands[-1].type != 3:continue
                mem = ins.operands[-1].mem
                base = before.get(corpus.register(ins,mem.base))
                if mem.index and base is not None and base[0] < 0x20000000:
                    adc.add(base[0]+mem.disp)
        except (ValueError,KeyError):pass
    return set(gpio),adc


def contact_writer_sites(corpus, cache, stride=4):
    """Check paired cache writes from references or direct ARM address loads."""
    if stride == 1:
        sites = []
        for address in (cache, cache + 1):
            for register in range(16):
                lo, hi = predicates.movw_pair_words(address, register)
                for cond in (0xe, 0x0):
                    pair = struct.pack('<II', (lo & 0x0fffffff) | (cond << 28),
                                       (hi & 0x0fffffff) | (cond << 28))
                    for base, data in corpus.regions:
                        offset = data.find(pair)
                        while offset >= 0:
                            site = base + offset + 8
                            offset = data.find(pair, offset + 1)
                            if site % 4:
                                continue
                            if address != cache:
                                return []
                            word, = corpus.words(site, 1)
                            if cond == 0xe and register == 3 and word in (0xe5d33000, 0xe5d30001):
                                continue
                            if cond == 0x0 and register == 3 and word == 0x05d30001:
                                continue
                            if cond == 0xe and register == 4 and word == 0xe5c40000:
                                sites.append(site)
                                continue
                            return []
        return sites
    if stride != 4:
        return []

    view = inspect(corpus)
    first, second = view.incoming(cache), view.incoming(cache + 4)
    if first or second:
        if any(r['kind'] != 'WRITE' for r in first):
            return []
        if {(r['site'], r['function'], r['kind']) for r in second} != {
                (r['site'] + 16, r['function'], 'WRITE') for r in first}:
            return []
        return [r['site'] for r in first]

    # A compact function catalog has no data xrefs. Accept only the two
    # known loads and the paired writer checked in full by the caller.
    sites = []
    for address in (cache, cache + 4):
        for register in range(16):
            pair = struct.pack('<II', *predicates.movw_pair_words(address, register))
            for base, data in corpus.regions:
                offset = data.find(pair)
                while offset >= 0:
                    site = base + offset + 8
                    offset = data.find(pair, offset + 1)
                    if site % 4:
                        continue
                    if address != cache:
                        return []
                    word, = corpus.words(site, 1)
                    if register == 3 and word in (0xe5933000, 0xe5930004):
                        continue
                    if register != 4 or word != 0xe5840000:
                        return []
                    sites.append(site)
    return sites


def cached_gpio_contacts(corpus, entry, gpio):
    """Prove a two-contact predicate and every writer of its sampled GPIO cache."""
    if corpus.arch != 'arm32':
        return None
    words = None
    for count in (18, 17, 16, 15):
        try:
            words = corpus.words(entry, count)
            break
        except ValueError:
            continue
    if words is None or words[0] != 0xe52db004 or words[1] != 0xe28db000:
        return None
    if words[5] not in (0xe3530000, 0xe3530001):
        return None
    from .control_interfaces import address_pair
    try:
        cache = address_pair(corpus, entry + 8, 3)
    except ValueError:
        return None
    if words[4] == 0xe5933000:
        stride = 4
        if len(words) < 16 or words[6] != 0x13a00000 or words[10] != 0xe5930004:
            return None
        try:
            repeated = address_pair(corpus, entry + 32, 3)
        except ValueError:
            return None
        if repeated != cache:
            return None
        if len(words) >= 17 and words[7] == 0x1a000005 and words[11:17] == (
                0xe3500001, 0x13a00000, 0x03a00001, 0xe28bd000, 0xe8bd0800, 0xe12fff1e):
            levels = [words[5] & 1, 1]
            size = 68
        elif words[7] == 0x1a000004 and words[11:16] == (
                0xe2700001, 0x33a00000, 0xe28bd000, 0xe8bd0800, 0xe12fff1e):
            levels = [words[5] & 1, 0]
            size = 64
        else:
            return None
    elif words[4] == 0xe5d33000:
        stride = 1
        try:
            if (len(words) >= 18
                    and words[6:11] == (0x13a00000, 0x0a000002, 0xe28bd000, 0xe49db004, 0xe12fff1e)
                    and address_pair(corpus, entry + 44, 3) == cache
                    and words[13:18] == (0xe5d30001, 0xe3500001, 0x13a00000, 0x03a00001, 0xeafffff5)):
                levels = [words[5] & 1, 1]
                size = 72
            elif (len(words) >= 17
                    and words[6:8] == (0x13a00000, 0x1a000005)
                    and address_pair(corpus, entry + 32, 3) == cache
                    and Shape(7, (), 'ae923e69cb56f829f643e66b700109c272d77cab8a48a013f1564c4441e26dc2').matches(words[10:17])):
                levels = [words[5] & 1, 1]
                size = 68
            # X100F reloads the same two bytes and branches to a shared return.
            elif (len(words) >= 18 and words[6:8] == (0x13a00000, 0x1a000006)
                    and address_pair(corpus, entry + 32, 3) == cache
                    and Shape(8, (), '87df6b0e24c4dc029bf7ff0035f0d280d2fe1480872fc3be47982ff3c71d3657').matches(words[10:18])):
                levels = [words[5] & 1, 1]
                size = 72
            elif (len(words) >= 17 and words[6:8] == (0x13a00000, 0x1a000005)
                    and address_pair(corpus, entry + 32, 3) == cache
                    and Shape(7, (), 'ba987fab25315229889a6ebb8e7c97013a592fd606b535376b78bb00f819c274').matches(words[10:17])):
                levels = [words[5] & 1, 0]
                size = 68
            elif (address_pair(corpus, entry + 24, 3, condition=0x0) == cache
                    and Shape(7, (), '35df7eb5e17f525b297ebfa69eb1602a653c99b754171f7385bb40e118f3db2a').matches(words[8:15])):
                levels = [words[5] & 1, 0]
                size = 60
            else:
                return None
        except ValueError:
            return None
    else:
        return None
    writers = contact_writer_sites(corpus, cache, stride)
    if not writers:
        return None
    store0 = 0xe5840000 if stride == 4 else 0xe5c40000
    store1 = 0xe5840004 if stride == 4 else 0xe5c40001
    pins = None
    proofs = []
    for site in writers:
        start = site - 20
        writer = corpus.words(start, 10)
        if (writer[5] != store0 or writer[9] != store1
                or address_pair(corpus, start + 12, 4) != cache):
            return None
        selected = []
        for offset in (0, 24):
            pair = corpus.words(start + offset, 2)
            if pair[0] & 0xfffff000 != 0xe3a00000 or pair[0] & 0xff0:
                return None
            if pair[1] & 0xfff0f000 != 0xe3400000:
                return None
            source = (pair[0] & 0xff) | predicates.movw_immediate(pair[1]) << 16
            if source >> 16 >= 16 or source & 0xffff >= 16:
                return None
            if predicates.arm_call(start + offset + 8, writer[(offset + 8) // 4]) not in gpio:
                return None
            selected.append(dict(port=source >> 16, pin=source & 0xffff))
        if pins is not None and pins != selected:
            return None
        pins = selected
        proofs.append(dict(address=start, size=40, sha256=hashlib.sha256(corpus.read(start, 40)).hexdigest()))
    if pins[0] == pins[1]:
        return None
    return dict(kind='gpio_contacts', pins=pins, levels=levels, via_callback=entry,
        predicate_proof=dict(address=entry, size=size,
            sha256=hashlib.sha256(corpus.read(entry, size)).hexdigest(), writers=proofs))


def _gpio_input_port(address):
    """EXR II GPIO port whose input register lies at one address."""
    delta = address - GPIO_BASE
    if delta < GPIO_INPUT_OFFSET or delta >= GPIO_STRIDE * 16:
        return None
    if delta % GPIO_STRIDE != GPIO_INPUT_OFFSET:
        return None
    return delta // GPIO_STRIDE


def _left_shift(ins, operand):
    shift = getattr(operand, 'shift', None)
    if shift is None or shift.type == 0:
        return 0
    if shift.type != ARM_SFT_LSL or type(shift.value) is not int or shift.value < 0:
        return None
    return shift.value


def direct_gpio_contacts(corpus, entry):
    """Prove a stub passing an expected code to one shared direct-pin contact reader."""
    if corpus.arch != 'arm32':
        return None
    try:
        stub_words = corpus.words(entry, 5)
        stub = corpus.instructions(entry, 20)
    except (ValueError, KeyError, IndexError):
        return None
    if (len(stub_words) != 5 or stub is None or len(stub) != 5
            or (stub_words[0], stub_words[1], stub_words[4]) !=
            (0xe92d4800, 0xe28db004, 0xe8bd8800)):
        return None
    mov, call = stub[2], stub[3]
    if (mov.mnemonic not in ('mov', 'movs', 'movw') or len(mov.operands) != 2
            or mov.operands[0].type != CS_OP_REG
            or mov.reg_name(mov.operands[0].reg) != 'r0'
            or mov.operands[1].type != CS_OP_IMM):
        return None
    expected = mov.operands[1].imm & 0xffffffff
    if (call.mnemonic != 'bl' or len(call.operands) != 1
            or call.operands[0].type != CS_OP_IMM):
        return None
    shared = call.operands[0].imm
    try:
        code = corpus.instructions(shared, 21 * 4)
    except (ValueError, KeyError, IndexError):
        return None
    if code is None or len(code) != 21:
        return None
    if [ins.mnemonic for ins in code[:3]] != ['push', 'add', 'mvn']:
        return None
    mvn = code[2]
    if (len(mvn.operands) != 2 or mvn.operands[0].type != CS_OP_REG
            or mvn.operands[1].type != CS_OP_IMM):
        return None
    base_register = mvn.operands[0].reg
    base = (~mvn.operands[1].imm) & 0xffffffff
    loaded, addresses = {}, []
    for ins in code[3:7]:
        if (ins.mnemonic != 'ldr' or len(ins.operands) != 2
                or ins.operands[0].type != CS_OP_REG
                or ins.operands[1].type != CS_OP_MEM):
            return None
        mem = ins.operands[1].mem
        if mem.base != base_register or mem.index != 0:
            return None
        address = (base + mem.disp) & 0xffffffff
        if _gpio_input_port(address) is None:
            return None
        loaded[ins.reg_name(ins.operands[0].reg)] = address
        addresses.append(address)
    if (len(set(addresses)) != 2 or addresses[0] != addresses[1]
            or addresses[2] != addresses[3]):
        return None
    tokens, index = {}, 7
    while index < len(code) and code[index].mnemonic != 'cmp':
        ins = code[index]
        operands = ins.operands
        if ins.mnemonic == 'ubfx':
            if (len(operands) != 4 or operands[0].type != CS_OP_REG
                    or operands[1].type != CS_OP_REG
                    or operands[2].type != CS_OP_IMM or operands[3].type != CS_OP_IMM
                    or operands[3].imm != 1 or not 0 <= operands[2].imm < 32):
                return None
            source = ins.reg_name(operands[1].reg)
            if source not in loaded:
                return None
            tokens[ins.reg_name(operands[0].reg)] = {
                0: (loaded[source], operands[2].imm)}
            loaded.pop(ins.reg_name(operands[0].reg), None)
        elif ins.mnemonic == 'lsl':
            if (len(operands) != 2 or operands[0].type != CS_OP_REG
                    or operands[1].type != CS_OP_REG):
                return None
            shift = _left_shift(ins, operands[1])
            source = ins.reg_name(operands[1].reg)
            if shift is None or source not in tokens:
                return None
            tokens[ins.reg_name(operands[0].reg)] = {
                position + shift: token for position, token in tokens[source].items()}
            loaded.pop(ins.reg_name(operands[0].reg), None)
        elif ins.mnemonic == 'orr':
            if (len(operands) != 3 or
                    any(operand.type != CS_OP_REG for operand in operands)):
                return None
            first, second = ins.reg_name(operands[1].reg), ins.reg_name(operands[2].reg)
            shift_first, shift_second = _left_shift(ins, operands[1]), _left_shift(ins, operands[2])
            if (shift_first is None or shift_second is None or first not in tokens
                    or second not in tokens):
                return None
            combined = {}
            for name, shift in ((first, shift_first), (second, shift_second)):
                for position, token in tokens[name].items():
                    result = position + shift
                    if result >= 32 or result in combined:
                        return None
                    combined[result] = token
            tokens[ins.reg_name(operands[0].reg)] = combined
            loaded.pop(ins.reg_name(operands[0].reg), None)
        else:
            return None
        index += 1
    if index + 6 != len(code):
        return None
    compare = code[index]
    if compare.mnemonic != 'cmp' or len(compare.operands) != 2:
        return None
    names = [compare.reg_name(operand.reg) for operand in compare.operands
             if operand.type == CS_OP_REG]
    if len(names) != 2 or 'r0' not in names:
        return None
    result_register = next(name for name in names if name != 'r0')
    if result_register not in tokens:
        return None

    def return_constant(ins, mnemonic, immediate):
        return (ins.mnemonic == mnemonic and len(ins.operands) == 2
                and ins.operands[0].type == CS_OP_REG
                and ins.reg_name(ins.operands[0].reg) == 'r0'
                and ins.operands[1].type == CS_OP_IMM
                and ins.operands[1].imm == immediate)

    tail = code[index + 1:]
    if (not return_constant(tail[0], 'movne', 0)
            or not return_constant(tail[1], 'moveq', 1)
            or [ins.mnemonic for ins in tail[2:]] != ['sub', 'pop', 'bx']):
        return None
    result = tokens[result_register]
    positions = sorted(result)
    if positions != list(range(len(positions))) or not 2 <= len(positions) <= 8:
        return None
    if not 0 <= expected < 1 << len(positions):
        return None
    ports = {address: _gpio_input_port(address) for address in set(addresses)}
    pins, levels = [], []
    for bit in positions:
        address, source_bit = result[bit]
        if not 0 <= source_bit < 16:
            return None
        pins.append(dict(port=ports[address], pin=source_bit))
        levels.append((expected >> bit) & 1)
    if len({(pin['port'], pin['pin']) for pin in pins}) != len(pins):
        return None
    return dict(kind='gpio_contacts', pins=pins, levels=levels, via_callback=entry,
        predicate_proof=dict(address=entry, size=len(stub_words) * 4,
            sha256=hashlib.sha256(corpus.read(entry, len(stub_words) * 4)).hexdigest(),
            code=expected, shared=dict(address=shared, size=len(code) * 4,
                sha256=hashlib.sha256(corpus.read(shared, len(code) * 4)).hexdigest())))


def four_gpio_contacts(corpus, entry, gpio, physical_key):
    """Prove a four-contact GPIO priority-chain predicate (e.g., 8-direction stick)."""
    if corpus.arch != 'arm32' or physical_key is None:
        return None
    try:
        words = corpus.words(entry, 51)
    except ValueError:
        return None
    if words[0:3] != (0xe92d48f0, 0xe28db014, 0xe1a06000):
        return None
    if words[46:51] != (0xe5d63000, 0xe1530000, 0x13a00000, 0x03a00001, 0xe8bd88f0):
        return None
    pins = []
    for idx, dest_mov in ((3, 0xe1a04000), (7, 0xe1a07000), (11, 0xe1a05000), (15, None)):
        w0, w1, call = words[idx], words[idx + 1], words[idx + 2]
        if w0 & 0xfffff000 != 0xe3a00000 or w0 & 0xff0 or (w0 & 0xff) >= 16:
            return None
        if w1 & 0xfff0f000 != 0xe3400000:
            return None
        port = predicates.movw_immediate(w1)
        if port >= 16:
            return None
        if predicates.arm_call(entry + (idx + 2) * 4, call) not in gpio:
            return None
        if dest_mov is not None and words[idx + 3] != dest_mov:
            return None
        pins.append((port, w0 & 0xff))
    if len(set(pins)) != 4:
        return None
    branches = (
        (18, (0xe1843005, 0xe31300ff), 20, 21, 0x0a000017, (0, 2)),
        (22, (0xe1843000, 0xe31300ff), 24, 25, 0x0a000013, (0, 3)),
        (26, (0xe3540000,), 27, 28, 0x0a000010, (0,)),
        (29, (0xe1873005, 0xe31300ff), 31, 32, 0x0a00000c, (1, 2)),
        (33, (0xe1873000, 0xe31300ff), 35, 36, 0x0a000008, (1, 3)),
        (37, (0xe3570000,), 38, 39, 0x0a000005, (1,)),
        (40, (0xe3550000,), 41, 42, 0x0a000002, (2,)),
        (43, (0xe3500000, 0x13a00000), 45, None, None, (3,)),
    )
    keys = {}
    for start, fixed, mov_idx, br_idx, br_word, active in branches:
        if words[start:start + len(fixed)] != fixed:
            return None
        if br_idx is not None and words[br_idx] != br_word:
            return None
        mov = words[mov_idx]
        if mov & 0xffffff00 != 0x03a00000:
            return None
        key = mov & 0xff
        if key == 0 or key in keys:
            return None
        keys[key] = active
    if physical_key not in keys:
        return None
    active = set(keys[physical_key])
    ordered = sorted((pin, 0 if i in active else 1) for i, pin in enumerate(pins))
    return dict(
        kind='gpio_contacts',
        pins=[dict(port=p, pin=n) for (p, n), _ in ordered],
        levels=[lvl for _, lvl in ordered],
        via_callback=entry,
        predicate_proof=dict(address=entry, size=204,
            sha256=hashlib.sha256(corpus.read(entry, 204)).hexdigest()))


def callback_inputs(corpus,entry,gpio,adc,calibration,scan=None,row_index=None):
    if corpus.arch == 'arm32':
        status=serial_status.callback_input(corpus,entry)
        if status is not None:return [status]
        contacts=cached_gpio_contacts(corpus,entry,gpio)
        if contacts is None:
            contacts=direct_gpio_contacts(corpus,entry)
        if contacts is None and scan is not None and row_index is not None:
            contacts=four_gpio_contacts(corpus,entry,gpio,scan['rows'][row_index]['physical'])
        if contacts is not None:return [contacts]
    retained = predicates.retained_three_band_adc(corpus, entry, adc)
    if retained is not None:return [retained]
    literal=predicates.literal_callback_adc_intervals(corpus,entry,adc)
    if literal is not None:return [literal]
    interval = predicates.callback_adc_intervals(corpus,entry,adc,calibration)
    if interval is not None:return [interval]
    conjunction = predicates.callback_adc_conjunction(corpus,entry,adc,calibration)
    if conjunction is not None:return [conjunction]
    if scan is not None:
        conditional = predicates.conditional_callback_adc_intervals(corpus,entry,adc,scan)
        if conditional is not None:
            # The callback names its row through a lookup cell; it must be this row.
            if conditional.pop('own_row') != row_index:
                raise ValueError('Conditional ADC callback names another scanner row')
            return [conditional]
    size = predicates.callback_extent(corpus,entry)
    result = []
    arg = 'x0' if corpus.arch == 'aarch64' else 'r0'
    for site,target,args in corpus.call_arguments(entry,size):
        source = args.get(arg)
        if target in gpio and source is not None and source >> 16 <= 31 and source & 0xffff <= 31:
            result.append(dict(kind='gpio',port=source>>16,pin=source&0xffff,
                               via_callback=entry,conditions_unresolved=True))
    for ins,address in corpus.load_references(entry,size):
        if ins.mnemonic not in ('ldrh','ldrsh'):continue
        for base in adc:
            if base <= address < base+32 and (address-base)%2 == 0:
                result.append(dict(kind='adc',channel=(address-base)//2,
                                   via_callback=entry,conditions_unresolved=True))
    return list({tuple(sorted(item.items())):item for item in result}.values())


def inline_gpio_sampler(corpus, entry):
    """Check the complete EXR II inline GPIO read and literal comparison."""
    words = Shape(29, (), '1ef63b41a461228f35db5928d2ad96b910a513de3697abd75fcc530638198b8a')
    raw = corpus.read(entry, len(words)*4)
    if not matches(words, struct.unpack('<'+'I'*len(words), raw)):
        return None
    return dict(address=entry, size=len(raw), sha256=hashlib.sha256(raw).hexdigest(),
                reader=None, gpio_base=GPIO_BASE, gpio_stride=GPIO_STRIDE,
                input_offset=GPIO_INPUT_OFFSET)


def direct_gpio_sampler(corpus, gpio, scan):
    """Prove the ARM32 kind-2 comparison before interpreting its expected level."""
    if corpus.arch != 'arm32':
        return None
    # In the 28-byte layout the record pointer is preserved in one register and
    # the literal expected level, read at +0x12 by the kind-2 branch only, in
    # the other; its kinds 3/4 resolve a configuration key. Compilers chose
    # either allocation: record in r5 and level in r4 (X70), or the two swapped
    # (X-T2 4.41 0xc98a98). Both compare the reader's result with the level and
    # store the match at record +0x16. The wide-record paths are checked separately.
    layouts = (('record_r5', Shape(14, (8,), '9d6bf16d414b3a4183e4adbe912fcaa32a37bfb57fe6ab898b71f226807e9706')),
               ('record_r4', Shape(14, (8,), '29101f8147945e8576ba15c0d8bf38ad0d9b7daca6d956e6de6e93b4bfc7f185')))
    accepted = []
    for entry in sampler_entries(corpus, scan):
        if scan['stride']==32:
            # The kind-2 dispatch skips the ADC branches and enters the
            # complete direct comparison. Expected level is a u32 at +20;
            # sampled result is stored at +26, not the old record's +22.
            raw=corpus.read(entry,140)
            actual=struct.unpack('<35I',raw)
            head=(0xe92d4830,0xe28db00c,0xe1a04000,0xe5d03009,
                  0xe3530002,0x0a000014)
            tail=(0xe5905014,0xe590000c,None,0xe1550000,
                  0x03a03001,0x13a03000,0xe5c4301a,0xe8bd8830)
            if (actual[:6]==head
                    and matches(tail, actual[27:])
                    and actual[29]>>24==0xeb
                    and predicates.arm_call(entry+116,actual[29]) in gpio):
                accepted.append(dict(address=entry,size=len(raw),
                    sha256=hashlib.sha256(raw).hexdigest(),
                    reader=predicates.arm_call(entry+116,actual[29])))
            continue
        inline = inline_gpio_sampler(corpus, entry)
        if inline is not None:
            accepted.append(inline)
            continue
        raw = corpus.read(entry, 14 * 4)
        actual = struct.unpack('<14I', raw)
        layout = next((name for name, words in layouts
                       if matches(words, actual)), None)
        if layout is None:
            continue
        call = actual[8]
        if call >> 24 != 0xeb:
            continue
        displacement = ((call & 0xffffff) ^ 0x800000) - 0x800000
        reader = entry + 8 * 4 + 8 + displacement * 4
        if reader not in gpio:
            continue
        accepted.append(dict(address=entry, size=len(raw),
                             sha256=hashlib.sha256(raw).hexdigest(), reader=reader, layout=layout))
    if not accepted and scan['stride'] == 32:
        # A loop may dispatch kind 2 to an in-function comparison block.
        # Require the kind load, equality branch, the exact comparison/store
        # sequence and its call to an independently located GPIO reader.
        view = inspect(corpus)
        for entry in sampler_entries(corpus, scan):
            try:
                code = view.code(entry, 0x800)
                for index in range(len(code) - 2):
                    load, cmp, branch = code[index:index + 3]
                    if (load.bytes != bytes.fromhex('0930d4e5') or
                            cmp.bytes != bytes.fromhex('020053e3') or
                            branch.mnemonic != 'beq' or len(branch.operands) != 1 or
                            branch.operands[0].type != 2):
                        continue
                    target = branch.operands[0].imm
                    if not (entry <= target and target + 28 <= entry + view.size(entry)):
                        continue
                    raw = corpus.read(target, 28)
                    actual = struct.unpack('<7I', raw)
                    shape = (0xe594a014, 0xe594000c, None, 0xe15a0000,
                             0x03a03001, 0x13a03000, 0xe5c4301a)
                    if not matches(shape, actual):
                        continue
                    if actual[2] >> 24 != 0xeb:
                        continue
                    reader = predicates.arm_call(target + 8, actual[2])
                    if reader not in gpio:
                        continue
                    accepted.append(dict(address=entry, size=view.size(entry),
                        sha256=hashlib.sha256(corpus.read(entry, view.size(entry))).hexdigest(),
                        reader=reader, layout='loop_kind2', dispatch=load.address, block=target))
            except (ValueError, KeyError):
                continue
    return accepted[0] if len(accepted) == 1 else None


def inverted_gpio_sampler(corpus,sampler,gpio,scan):
    """Prove the wide-record kind-3/4 path: source GPIO != lower u32.

    This path does not interpret the upper field as a startup-triplet index.
    Its polarity is separate from the older timed GPIO reader below.
    """
    if corpus.arch!='arm32' or sampler is None or scan['stride']!=32:return None
    entry=sampler['address']
    head=Shape(8, (), 'ec5543e8d577d50cc09801ee9a6bb93343748f446e713004712ea348b41d9d5e')
    dispatch=(0xe3530001,0x0a00000d,0xe2432003,0xe6ef2072,
              0xe3520001,0x9a000026)
    branch=(0xe5905010,0xe590000c,None,0xe1550000,
            0x13a03001,0x03a03000,0xe5c4301a,0xe8bd8830)
    first=corpus.read(entry,32);second=corpus.read(entry+0xac,24)
    raw=corpus.read(entry+0x160,32);words=struct.unpack('<8I',raw)
    if (not matches(head, struct.unpack('<8I',first)) or second!=struct.pack('<6I',*dispatch)
            or not matches(branch, words)
            or words[2]>>24!=0xeb):return None
    reader=predicates.arm_call(entry+0x168,words[2])
    if reader not in gpio:return None
    def proof(address,data):
        return dict(address=address,size=len(data),sha256=hashlib.sha256(data).hexdigest())
    return dict(dispatch=[proof(entry,first),proof(entry+0xac,second)],
                sampler=proof(entry+0x160,raw),reader=reader)


def inline_timed_gpio_polarity(corpus, sampler, scan):
    """Older EXR II sampler inlines both GPIO read and startup conversion."""
    if sampler.get('reader') is not None:return None
    entry=sampler['address']
    pattern=Shape(36, (4, 5), '7f8900bb055b5a19724d0397699cc02189b8d0ec091642ae84eb9c966db08ff2')
    raw=corpus.read(entry+0x138,len(pattern)*4)
    words=struct.unpack('<36I',raw)
    if not matches(pattern, words):return None
    if corpus.read(entry+0x74,8)!=struct.pack('<II',0xe3530000,0x1a00001a):return None
    if corpus.read(entry+0xe8,8)!=struct.pack('<II',0xe3530001,0x1a000011):return None
    from .control_interfaces import address_pair,proof
    base=address_pair(corpus,entry+0x148,3)
    indices=[r['upper'] for r in scan['rows'] if r['kind'] in (3,4)]
    if not indices or max(indices)>254:return None
    count=max(indices)+1
    corpus.read(base,count*12)
    return dict(base=base,count=count,sampler=proof(corpus,entry+0x138,len(raw)),
                dispatch=[proof(corpus,entry+offset,8) for offset in (0x74,0xe8)])


def timed_gpio_polarity(corpus, sampler, gpio, scan):
    """Prove the timed GPIO branch and its immutable startup-triplet lookup.

    The record's upper word is an index, not a GPIO level. Interpret it only
    after checking the comparison, boolean conversion and complete bounded
    table reader. These are host locator observations, never device behavior.
    """
    if sampler is None or corpus.arch != 'arm32':
        return None
    inline = inline_timed_gpio_polarity(corpus,sampler,scan)
    if inline is not None:return inline
    branch = Shape(14, (5, 8), '6cb834c94037f4c712c7229a37043b15f3aa9bdfaed9161d7324963791ff76d4')
    boolean = Shape(18, (6,), '84f64444ff7b156ba282da955a1155435695d6484d2f51b1b38243f43bdfacc8')
    lookup = Shape(20, (2, 5, 6), '472e5076f9e3db45d86a3f656dfd0faf21ac9571ca4be6016e322efd460a23bb')
    def checked(address, pattern):
        raw = corpus.read(address, len(pattern) * 4)
        words = struct.unpack('<' + 'I' * len(pattern), raw)
        if not matches(pattern, words):
            raise ValueError('Unrecognized timed GPIO polarity implementation')
        return words, dict(address=address, size=len(raw), sha256=hashlib.sha256(raw).hexdigest())
    # Follow the actual non-GPIO/non-ADC dispatch, preserving the kind in r3.
    # A matching but unreachable instruction sequence is not a wiring proof.
    dispatch = []
    for offset, expected in [(0x38,(0xe3530000,0x1a00001a)),
                             (0xac,(0xe3530001,0x1a00001c))]:
        raw = corpus.read(sampler['address']+offset,8)
        if raw != struct.pack('<II',*expected):
            return None
        dispatch.append(dict(address=sampler['address']+offset,size=8,
                             sha256=hashlib.sha256(raw).hexdigest()))
    address = sampler['address'] + 0x128
    try:
        words, sample_proof = checked(address, branch)
        if predicates.arm_call(address + 8 * 4, words[8]) not in gpio:
            return None
        convert = predicates.arm_call(address + 5 * 4, words[5])
        words, boolean_proof = checked(convert, boolean)
        reader = predicates.arm_call(convert + 6 * 4, words[6])
        words, lookup_proof = checked(reader, lookup)
        if words[2] & 0xffffff00 != 0xe3500000:
            return None
        bound = words[2] & 0xff
        if not 1 <= bound < 255:
            return None
        if words[5] & 0xfff0f000 != 0xe300c000 or words[6] & 0xfff0f000 != 0xe340c000:
            return None
        base = predicates.movw_immediate(words[5]) | predicates.movw_immediate(words[6]) << 16
        corpus.read(base, (bound + 1) * 12)
        return dict(base=base, count=bound+1,
            dispatch=dispatch,sampler=sample_proof, conversion=boolean_proof, lookup=lookup_proof)
    except (ValueError, KeyError):
        return None


def encoder_inputs(corpus,gpio):
    """Recover checked encoder descriptor graphs, without polling."""
    if corpus.arch == 'arm32':
        from .control_interfaces import arm_encoders, arm_fixed_encoder, arm_transition_encoder
        try:return arm_encoders(corpus,gpio)
        except ValueError as error:
            corpus.diagnostics.append(dict(locator='controls.encoder_records',rejected=str(error)))
        try:return arm_transition_encoder(corpus,gpio)
        except ValueError as error:
            corpus.diagnostics.append(dict(locator='controls.encoder_transitions',rejected=str(error)))
        return arm_fixed_encoder(corpus)
    if corpus.arch != 'aarch64':return {}
    view = inspect(corpus)
    samplers = members(corpus,None,[('x100vi-131',0x14e0534)])
    checked = False
    for entry in samplers:
        code = view.code(entry,0x400)
        calls = [target for _,target in view.calls(entry)]
        if (any(calls.count(target)==2 for target in gpio)
                and any(i.mnemonic=='ldr' and i.operands[-1].type==3 and i.operands[-1].mem.disp==64 for i in code)
                and any(i.mnemonic=='orr' for i in code)
                and any((i.mnemonic=='orr' and i.operands[-1].shift.value==1)
                        or (i.mnemonic=='lsl' and i.operands[-1].type==2 and i.operands[-1].imm==1)
                        or (i.mnemonic=='add' and len(i.operands)==3 and all(op.type==1 for op in i.operands)
                            and i.operands[0].reg==i.operands[1].reg==i.operands[2].reg)
                        or (i.mnemonic=='ubfiz' and i.operands[2].imm==1) for i in code)):
            checked = True
    if not checked:raise ValueError('No checked GPIO quadrature sampler')
    def initialize(entry):
        code = view.code(entry,0x400)
        if not any(i.mnemonic=='add' and i.operands[-1].type==2 and i.operands[-1].imm==40 for i in code):
            raise ValueError('Encoder initializer lacks the 40-byte record stride')
        refs = list(corpus.load_references(entry,view.size(entry)))
        counts = [(ins,address) for ins,address in refs if ins.mnemonic=='ldr'
                  and ins.reg_name(ins.operands[0].reg).startswith('w')]
        if not counts:raise ValueError('Encoder initializer lacks its descriptor count')
        count = corpus.words(counts[0][1],1)[0]
        if not 2 <= count <= 32:raise ValueError('Invalid encoder descriptor count')
        bases = {address-16 for ins,address in refs if ins.mnemonic=='ldr'
                 and ins.reg_name(ins.operands[0].reg).startswith('x')
                 and ins.operands[-1].type==3 and ins.operands[-1].mem.disp==16}
        bases.update(value['value'] for value in corpus.constants(entry,view.size(entry))
                     if value['register'].startswith('x') and len(value['instructions'])<=2)
        accepted = []
        for base in bases:
            sources = {}
            try:
                for index in range(count):
                    raw = corpus.read(base+index*40,40)
                    physical = struct.unpack_from('<I',raw)[0]
                    if not physical or raw[9] not in (1,2):raise ValueError('Invalid encoder row')
                    if raw[9] != 1:continue
                    descriptor = struct.unpack_from('<Q',raw,16)[0]
                    if corpus.words(descriptor+56,1)[0] != 0:continue
                    if corpus.words(descriptor+4,1)[0] != 4:raise ValueError('Unsupported encoder phase count')
                    selector = corpus.pointers(descriptor+64)[0]
                    lookup,kind,pointer = corpus.pointers(selector,3)
                    if kind not in (0,1):continue
                    if sorted(corpus.read(lookup,4)) != [0,1,2,3]:raise ValueError('Encoder phase map is not a four-state permutation')
                    if kind == 0:
                        pins = corpus.words(pointer,2)
                        if any(pin>>16>31 or pin&0xffff>31 for pin in pins):raise ValueError('Invalid encoder GPIO pins')
                        source = dict(kind='gpio_quadrature',pins=[dict(port=pin>>16,pin=pin&0xffff) for pin in pins],conditions_unresolved=True)
                    elif kind == 1:
                        channels = [corpus.words(pointer,1)[0],corpus.words(pointer+24,1)[0]]
                        if max(channels)>31:raise ValueError('Invalid encoder ADC channels')
                        source = dict(kind='adc_quadrature',channels=channels,conditions_unresolved=True)
                    else:continue
                    sources[physical] = [source]
                accepted.append(sources)
            except ValueError:continue
        if len(accepted)!=1:raise ValueError('Encoder initializer lacks one checked descriptor graph')
        return accepted[0]
    return view.choose('input_encoder_initialize',members(corpus,None,[('x100vi-131',0x14dfe24)]),initialize)


def unique_calibration(results, calibration):
    """Require one reader before publishing configuration-based intervals."""
    callback_calibrations = {v['calibration']['reader']: v['calibration']
                             for values in results.values() for v in values
                             if 'calibration' in v}
    if calibration is not None:
        callback_calibrations[calibration['reader']] = calibration
    calibration = next(iter(callback_calibrations.values())) if len(callback_calibrations) == 1 else None
    if len(callback_calibrations) > 1:
        # The catalog exposes one calibration reader. Do not publish intervals
        # whose offsets would be interpreted through an ambiguous reader.
        for values in results.values():
            for value in values:
                intervals = list(value.get('intervals', ()))
                if 'interval' in value:
                    intervals.append(value['interval'])
                intervals.extend(term['interval'] for term in value.get('terms', ()))
                if ('calibration' in value or
                        any(interval.get('kind') == 'configuration_u16' for interval in intervals)):
                    value['conditions_unresolved'] = True
    return calibration

def locate(corpus,debug):
    if not debug:raise ValueError('Input lookup requires the local debug key vocabulary')
    scan = scanner(corpus)
    mapping = translation(corpus,scan,debug)
    gpio,adc = reader_sources(corpus,scan)
    direct_gpio = direct_gpio_sampler(corpus,gpio,scan) if scan['stride'] in (28,32) else None
    timed_gpio = timed_gpio_polarity(corpus,direct_gpio,gpio,scan) if scan['stride']==28 else None
    inverted_gpio = inverted_gpio_sampler(corpus,direct_gpio,gpio,scan)
    observer = predicates.scanner_observer(corpus,scan)
    calibration = predicates.calibrated_adc_reader(corpus,sampler_entries(corpus,scan))
    results = {}
    for row_index,row in enumerate(scan['rows']):
        if row['flags'] & 1 or row['physical'] not in mapping:continue
        kind,source = row['kind'],row['source']
        values = []
        if kind in (0,1):
            values = [dict(kind='adc',channel=source,
                           interval=dict(kind='configuration_u16' if kind == 1 else 'literal',
                                         lower=row['lower'],upper=row['upper']))]
        elif kind in (2,3,4) and source != 0xffffffff:
            values = [dict(kind='gpio',port=source>>16,pin=source&0xffff)]
            if kind == 2 and row['upper'] in (0,1) and direct_gpio is not None:
                values[0].update(active_level=row['upper'],
                    active_level_proof=dict(sampler=direct_gpio, record_address=row['address'],
                        record_bytes=corpus.read(row['address'],scan['stride']).hex()))
            elif kind in (3,4) and inverted_gpio is not None and row['lower'] in (0,1):
                values[0].update(active_level=1-row['lower'],
                    active_level_proof=dict(**inverted_gpio,record_address=row['address'],
                        record_bytes=corpus.read(row['address'],scan['stride']).hex()))
            elif kind in (3,4) and timed_gpio is not None and row['upper'] < timed_gpio['count']:
                address = timed_gpio['base'] + row['upper'] * 12
                raw = corpus.read(address,12)
                value = struct.unpack_from('<I',raw,8)[0]
                values[0].update(active_level=int(value not in (0,2)),
                    active_level_proof=dict(**timed_gpio,index=row['upper'],triplet_address=address,
                        triplet_bytes=raw.hex(),record_address=row['address'],
                        record_bytes=corpus.read(row['address'],scan['stride']).hex()))
        elif kind == 5:
            try:
                values = callback_inputs(corpus,source,gpio,adc,calibration,scan,row_index)
                for value in values:
                    if 'predicate_proof' in value:
                        value['expected_result'] = row['upper']
                        if row['upper'] not in (0,1):value['conditions_unresolved'] = True
            except ValueError as error:
                corpus.diagnostics.append(dict(locator='controls.callback_input',entry=source,rejected=str(error)))
        if values:
            for value in values:
                value['scanner_record'] = dict(address=row['address'],stride=scan['stride'],
                    physical=row['physical'],kind=kind,source=source,lower=row['lower'],upper=row['upper'])
            results.setdefault(mapping[row['physical']],[]).extend(values)
    try:
        for physical,values in encoder_inputs(corpus,gpio).items():
            event = (physical if corpus.entry['generation'].get('processor') == 'EXR Processor II'
                     else mapping.get(physical))
            if event is not None:results.setdefault(event,[]).extend(values)
    except ValueError as error:
        corpus.diagnostics.append(dict(locator='controls.encoder_input',rejected=str(error)))
    calibration = unique_calibration(results, calibration)
    size=scan['count']*scan['stride']
    return InputLocations(results,dict(calibration=calibration,scanner=observer),dict(
        base=scan['base'],count=scan['count'],stride=scan['stride'],lookup=scan['lookup'],
        sha256=hashlib.sha256(corpus.read(scan['base'],size)).hexdigest()))
