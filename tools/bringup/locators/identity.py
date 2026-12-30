"""Static USB identity sources; writable configuration is never a fixed identity."""
import re
import struct

from capstone.arm import ARM_OP_IMM, ARM_OP_MEM, ARM_OP_REG
from tools import firmware_registry as registry

from .facts import fact
from .remote_menu import cfgdata_location


def routine(corpus, entry, limit=0x100):
    result = []
    for instruction in corpus.instructions(entry, limit):
        result.append(instruction)
        if (instruction.mnemonic == 'pop' and 'pc' in instruction.op_str
                or instruction.mnemonic == 'bx' and instruction.op_str == 'lr'
                or instruction.mnemonic == 'ret'):
            break
    return result


def immediate_stores(code):
    """Known byte stores, with unknown writes and calls invalidating constants."""
    known = {}
    for ins in code:
        ops = ins.operands
        if ins.mnemonic == 'strb' and ops[0].reg in known and ops[1].type == ARM_OP_MEM:
            yield ins, known[ops[0].reg] & 0xff, ops[1].mem
        value = None
        if ins.mnemonic in ('mov', 'movw') and len(ops) == 2:
            if ops[1].type == ARM_OP_IMM:
                value = ops[1].imm
            elif ops[1].type == ARM_OP_REG:
                value = known.get(ops[1].reg)
        elif ins.mnemonic == 'movt' and ops[0].reg in known:
            value = (known[ops[0].reg] & 0xffff) | ops[1].imm << 16
        elif ins.mnemonic == 'mvn' and ops[1].type == ARM_OP_IMM:
            value = ~ops[1].imm & 0xffffffff
        for reg in ins.regs_access()[1]:
            known.pop(reg, None)
        if ins.mnemonic in ('bl', 'blx'):
            for name in ('r0', 'r1', 'r2', 'r3', 'ip', 'lr'):
                known = {r:v for r,v in known.items() if ins.reg_name(r) != name}
        if value is not None:
            known[ops[0].reg] = value


def _unnamed_aarch64_version(corpus, name, probe):
    """Candidates are functions that load both version keys with MOVZ W0.

    A unit whose mapped bytes lack either MOVZ holds no candidate, so its
    function boundaries are read only when both appear.
    """
    from .service_session import aligned_pattern_sites
    hits = set()
    for unit in registry.unit_names(corpus.entry):
        view = corpus.in_unit(unit)
        sites = [list(aligned_pattern_sites(view, (0x52800000 | key << 5).to_bytes(4, 'little')))
                 for key in (0x204, 0x205)]
        if not all(sites):
            continue
        found = None
        for key_sites in sites:
            functions = set()
            for site in key_sites:
                try:
                    functions.add((unit, view.function_at(site)[0]))
                except ValueError:
                    continue
            found = functions if found is None else found & functions
        hits |= found
    candidates = [dict(key=dict(address=entry, unit=unit), family=None, name_donors=[])
                  for unit, entry in sorted(hits)]
    return corpus.verify_candidates(name, candidates, probe)[0]


def internal_version(corpus):
    if corpus.entry.get('id') == 'xa3-222':
        from .xa3_identity import locate_internal_version
        return locate_internal_version(corpus)
    def probe(view, entry):
        size=view.function_at(entry)[1]-entry if view.arch=='aarch64' else 0xb0
        code = view.instructions(entry,size) if view.arch=='aarch64' else routine(view,entry,size)
        arg0,arg1=('x0','x1') if view.arch=='aarch64' else ('r0','r1')
        direct={}
        for site,target,args in view.call_arguments(entry,len(code)*4):
            if args.get(arg0) not in (0x204,0x205) or arg1 not in args:continue
            setter=routine(view,target,0x60)
            if any(i.mnemonic=='strb' and i.operands[1].type==ARM_OP_MEM and i.operands[1].mem.index for i in setter):
                direct[args[arg0]]=(target,args[arg1]&0xff)
        stores = {mem.disp:value for _,value,mem in immediate_stores(code) if mem.disp in (0x204, 0x205)}
        if set(direct)=={0x204,0x205} and direct[0x204][0]==direct[0x205][0]:
            major,minor=direct[0x204][1],direct[0x205][1]
        elif set(stores) == {0x204, 0x205}:
            location = cfgdata_location(view)['value']
            if location['address'] not in [c['value'] for c in view.constants(entry, len(code) * 4)]:
                raise ValueError('Version byte stores do not reference the checked configuration base')
            major, minor = stores[0x204], stores[0x205]
        else:
            pairs = []
            for site, target, args in view.call_arguments(entry, len(code) * 4):
                if not {'r0', 'r1'} <= args.keys():
                    continue
                setter = routine(view, target, 0x40)
                keys = [arguments.get('r0') for _,_,arguments in view.call_arguments(target, len(setter) * 4)]
                if keys == [0x204, 0x205]:
                    pairs.append((args['r0'], args['r1']))
            if len(set(pairs)) != 1:
                raise ValueError('Version initialization lacks one checked configuration byte pair')
            major, minor = pairs[0]
        if any(not 0 <= v <= 0x99 or v & 15 > 9 or v >> 4 > 9 for v in (major, minor)):
            raise ValueError('Internal version bytes are not BCD')
        value = f'{(major >> 4) * 10 + (major & 15)}.{minor:02x}'
        return value, dict(initializer=entry, configuration_offsets=[0x204, 0x205], bytes=[major, minor])
    name='cfg_initialize' if corpus.arch=='aarch64' else 'configuration_copy_storage_page'
    try:
        value = corpus.verified_any_unit(name, probe)[0]
    except ValueError as family_error:
        if corpus.entry.get('generation', {}).get('processor') == 'EXR Processor Pro':
            try:
                value = corpus.verified_any_unit('configuration_load_page', probe)[0]
                return fact(value, 'identity.internal_version')
            except ValueError:
                pass
        if corpus.arch == 'aarch64' and '0 candidates' in str(family_error):
            return fact(_unnamed_aarch64_version(corpus, name, probe), 'identity.internal_version')
        if corpus.arch != 'arm32':
            raise
        from .service_session import inspect
        hits = set()
        for unit in registry.unit_names(corpus.entry):
            view = corpus.in_unit(unit)
            inspection = inspect(view)
            for key in (0x204, 0x205):
                for site in inspection.immediate_sites(key):
                    try:
                        entry, _ = view.function_at(site)
                    except ValueError:
                        continue
                    hits.add((unit, entry))
            if corpus.entry.get('generation', {}).get('processor') in ('EXR Processor', 'EXR Processor Pro'):
                # The version keys can be STRB displacements rather than MOV
                # arguments (X100 2.11 0x7a5884, EXR Pro). Require both stores in
                # one bounded initializer; probe still checks their values and
                # configuration base.
                stores = []
                for key in (0x204, 0x205):
                    entries = set()
                    for base, data in view.regions:
                        for offset in range(0, len(data) - 3, 4):
                            word = int.from_bytes(data[offset:offset+4], 'little')
                            if word & 0xfff00fff == 0xe5c00000 | key:
                                try:
                                    entries.add(view.function_at(base + offset)[0])
                                except ValueError:
                                    pass
                    stores.append(entries)
                hits.update((unit, entry) for entry in stores[0] & stores[1])
        candidates = [dict(key=dict(address=entry, unit=unit), family=None, name_donors=[])
                      for unit, entry in sorted(hits)]
        try:
            value = corpus.verify_candidates(name, candidates, probe)[0]
        except ValueError as structural_error:
            raise ValueError(f'{family_error}; {structural_error}') from structural_error
    return fact(value, 'identity.internal_version')


def checked_usb(corpus):
    def probe(view, entry):
        code = routine(view, entry, 0xd0)
        checks = [i for i in code if i.mnemonic == 'cmp' and i.op_str == 'r2, #3']
        if len(checks) != 1:
            raise ValueError('USB identity selector lacks the service mode branch')
        branch = next((i for i in code if i.address == checks[0].address + 4), None)
        if branch is None or branch.mnemonic != 'bne':
            raise ValueError('USB identity selector branch polarity changed')
        primary_start = branch.operands[0].imm
        descriptors = []
        for constant in view.constants(entry, len(code) * 4):
            try:
                raw = view.read(constant['value'], 18)
                if raw[:2] == b'\x12\x01' and raw[7] in (8, 16, 32, 64) and raw[17] == 1:
                    descriptors.append((constant, raw))
            except ValueError:
                continue
        if len(descriptors) != 2:
            raise ValueError('USB selector lacks two device descriptors')
        if not descriptors[0][0]['instructions'][0] < primary_start <= descriptors[1][0]['instructions'][0]:
            raise ValueError('Device descriptors are not in the expected service/primary branches')
        reads = {}
        for site, target, args in view.call_arguments(entry, len(code) * 4):
            following = next((i for i in code if i.address == site + 4), None)
            if (following and following.mnemonic == 'strb' and following.op_str.startswith('r0, ')
                    and following.operands[1].type == ARM_OP_MEM and 'r0' in args):
                reads[following.operands[1].mem.disp] = dict(offset=args['r0'], reader=target)
        if set(reads) != {8, 9, 10, 11, 15, 16}:
            raise ValueError('Unrecognized dynamic USB descriptor fields')
        service_constant, service = descriptors[0]
        return dict(service=dict(vendor_id=int.from_bytes(service[8:10], 'little'),
                                 product_id=int.from_bytes(service[10:12], 'little')),
                    configuration=dict(vendor=[reads[8]['offset'], reads[9]['offset']],
                                       product=[reads[10]['offset'], reads[11]['offset']],
                                       reader=reads[8]['reader'])), dict(selector=entry, service_descriptor=service_constant['value'],
                                       primary_descriptor=descriptors[1][0]['value'])
    def locate():
        if corpus.entry.get('id') == 'xa3-222':
            from .xa3_identity import locate_usb_identity
            value, diagnostics = locate_usb_identity(corpus)
            corpus.diagnostics.append(diagnostics)
            return value
        if corpus.arch=='arm32':
            try:return corpus.verified_any_unit('usb_select_device_identity',probe)[0]
            except ValueError:pass
        from .static_paths import usb_selectors,usb_selector
        return corpus.verify_candidates('referenced USB identity selector',usb_selectors(corpus),usb_selector)[0]
    return corpus.cached('USB identity',locate)


def usb_service_ids(corpus):
    return fact(checked_usb(corpus)['service'], 'identity.usb_service_ids')


def usb_identity_configuration(corpus):
    return fact(checked_usb(corpus)['configuration'], 'identity.usb_identity_configuration')


def usb_normal_ids(corpus):
    """Update factory defaults; live writable configuration can differ."""
    from .usb_normal_identity import locate
    return locate(corpus)


def product_name_terms(entry):
    """The registry model's spellings a product-name scan has to rule out."""
    model = entry.get('model')
    if not model:
        return []
    bare = model.replace('-', '')
    return sorted({model, bare, bare[0] + '-' + bare[1:]})


def product_name_absence(corpus):
    """Rule out a stored product-name string in every mapped unit.

    X100S, X20, XQ1 and XQ2 have no 19-key configuration-default table and no
    console model handler, and their product getter copies its text from a RAM
    literal. The only remaining source would be a literal string, so scanning
    ASCII and UTF-16LE for the registry model's spellings either finds it or
    proves it absent; consumers then use the registered body name.
    """
    terms = product_name_terms(corpus.entry)
    if not terms:
        return None
    hits = {}
    for term in terms:
        ascii_form, wide_form = term.encode('ascii'), term.encode('utf-16-le')
        hits[term] = sum(data.count(ascii_form) + data.count(wide_form)
                         for unit in registry.unit_names(corpus.entry)
                         for _, data in corpus.in_unit(unit).regions)
    if any(hits.values()):
        return None
    return dict(verified=True, terms=terms, hits=hits,
                method='ASCII and UTF-16LE scan of every mapped unit')


def product_model(entry, facts):
    """The located stock name, else the registered body the image belongs to.

    Consumers such as the card-file catalog and service setup only need a
    printable identity; on the four bodies whose product_names fact carries a
    verified absence, the registered model is that identity.
    """
    value = facts.get('product_names', {}).get('value') or {}
    names = (value.get('configuration_defaults') or []) + (value.get('console') or [])
    return names[0] if names else entry['model']


def counted_reads(corpus, reader):
    """Counted byte loops over the configuration reader:
    `mov r0,rK; bl reader; strb r0,[rD,#d]; add rK,rK,#1; ...; cmp rK,rE; bne`,
    with rK and rE set by constants just before the loop head, either on the
    fall-through path or before an unconditional `b` to it. Returns sorted
    half-open key ranges with their sites."""
    import array
    found = {}
    for base, data in corpus.regions:
        words = array.array('I', bytes(data[:len(data) & ~3]))
        for index, word in enumerate(words):
            if word >> 24 != 0xeb:
                continue
            site = base + 4 * index
            offset = (word & 0xffffff) << 2
            if offset & 0x2000000:
                offset -= 0x4000000
            if site + 8 + offset != reader:
                continue
            try:
                head, = corpus.instructions(site - 4, 4)
                tail = corpus.instructions(site + 4, 0x18)
            except ValueError:
                continue
            if head.mnemonic != 'mov' or head.op_str.split(', ')[0] != 'r0' or head.operands[1].type != ARM_OP_REG:
                continue
            counter = head.op_str.split(', ')[1]
            names = [(i.mnemonic, i.op_str) for i in tail]
            if ('add', f'{counter}, {counter}, #1') not in names:
                continue
            compare = next((i for i in tail if i.mnemonic == 'cmp' and i.op_str.startswith(counter + ', ')), None)
            if compare is None or compare.operands[1].type != ARM_OP_REG:
                continue
            branch = tail[tail.index(compare) + 1] if tail.index(compare) + 1 < len(tail) else None
            if branch is None or branch.mnemonic != 'bne' or branch.operands[0].imm != head.address:
                continue
            store = tail[0]
            if store.mnemonic != 'strb' or store.op_str.split(', ')[0] != 'r0':
                continue
            limit = compare.op_str.split(', ')[1]
            def constants(before):
                values = {}
                for i in corpus.instructions(before - 0x10, 0x10):
                    value = (i.operands[1].imm if i.mnemonic in ('mov', 'movw')
                             and len(i.operands) == 2 and i.operands[1].type == ARM_OP_IMM else None)
                    for register in i.regs_access()[1]:
                        values.pop(i.reg_name(register), None)
                    if i.mnemonic in ('b', 'bne', 'beq', 'bl', 'bx', 'pop'):
                        values = {}
                    elif value is not None:
                        values[i.op_str.split(', ')[0]] = value
                return values
            origins = [constants(head.address)]
            try:
                entry, end = corpus.function_at(site)
                for i in corpus.instructions(entry, end - entry):
                    if i.mnemonic == 'b' and i.operands[0].imm == head.address:
                        origins.append(constants(i.address))
            except ValueError:
                pass
            ranges = {(o[counter], o[limit]) for o in origins if counter in o and limit in o}
            if len(ranges) != 1:
                continue
            (start, stop), = ranges
            if 0 <= start < stop and stop - start <= 0x40:
                found[(start, stop)] = dict(start=start, stop=stop, loop=head.address, store=store.op_str)
    return [found[k] for k in sorted(found)]


def exrpro_product_names(corpus):
    """EXR Processor Pro has no 19-byte 0x15c getter. Its USB identity builder
    copies text key ranges from the checked configuration reader in counted
    loops; the names are those ranges in the verified factory configuration
    image that hold one printable `X...` model string."""
    from .usb_normal_identity import factory_defaults
    _, data, configuration = factory_defaults(corpus)
    reader = configuration['reader']
    names, rows = set(), []
    for row in counted_reads(corpus, reader):
        text = bytes(data[row['start']:row['stop']])
        name, separator, padding = text.partition(b'\0')
        if (name.startswith(b'X') and separator and not padding.strip(b'\0')
                and all(32 <= b < 127 for b in name)):
            names.add(name.decode('ascii'))
            rows.append(dict(row, text=name.decode('ascii')))
    if len(names) != 1:
        raise ValueError('EXR Processor Pro identity loops lack one factory product string')
    corpus.diagnostics.append(dict(symbol='configuration product defaults', reader=reader,
        counted_reads=rows, limits='Update factory configuration defaults; static, not executed.'))
    return fact(dict(configuration_defaults=sorted(names), console=[]), 'identity.product_names')


def terminated_reads(corpus, reader):
    """Text loops over the configuration reader that stop at a NUL byte:
    `add r0,rK,#a; add r0,r0,#b; bl reader; strb r0,[rD,rK]; cmp r0,#0; beq out;
    add rK,rK,#1; cmp rK,#n; bne`, with rK cleared just before the loop. Returns
    the half-open key ranges [a + b, a + b + n) with their sites."""
    found = []
    for site in corpus.direct_call_sites(reader):
        try:
            code = corpus.instructions(site - 8, 0x24)
            before = corpus.instructions(site - 0x18, 0x10)
        except ValueError:
            continue
        shape = ['add', 'add', 'bl', 'strb', 'cmp', 'beq', 'add', 'cmp', 'bne']
        if [i.mnemonic for i in code] != shape:
            continue
        first, second, _, store, zero, leave, step, bound, again = code
        if any(i.operands[-1].type != ARM_OP_IMM for i in (first, second, step, bound)):
            continue
        counter = first.reg_name(first.operands[1].reg)
        limit = bound.operands[1].imm
        if (not first.op_str.startswith(f'r0, {counter}, ') or not second.op_str.startswith('r0, r0, ')
                or not re.fullmatch(rf'r0, \[(?!{counter}\b)\w+, {counter}\]', store.op_str)
                or zero.op_str != 'r0, #0' or leave.operands[0].imm <= again.address
                or step.op_str != f'{counter}, {counter}, #1' or bound.reg_name(bound.operands[0].reg) != counter
                or again.operands[0].imm != first.address or not 0 < limit <= 0x40):
            continue
        writes = [i for i in before if counter in {i.reg_name(r) for r in i.regs_access()[1]}]
        if not writes or (writes[-1].mnemonic, writes[-1].op_str) != ('mov', f'{counter}, #0'):
            continue
        if any(i.mnemonic.startswith('b') for i in before[before.index(writes[-1]):]):
            continue
        start = first.operands[2].imm + second.operands[2].imm
        found.append(dict(start=start, stop=start + limit, loop=first.address))
    return found


def exr_product_names(corpus):
    """The EXR Processor has no 19-byte 0x15c getter. Its USB device information
    builder (X100 2.11 0xa0d3f0) copies the model name from the configuration up
    to a NUL byte; the name is that text in the factory configuration image."""
    from .usb_normal_identity import factory_defaults
    _, data, configuration = factory_defaults(corpus)
    names, rows = set(), []
    for row in terminated_reads(corpus, configuration['reader']):
        name, separator, _ = bytes(data[row['start']:row['stop']]).partition(b'\0')
        if name and separator and all(32 <= b < 127 for b in name):
            names.add(name.decode('ascii'))
            rows.append(dict(row, text=name.decode('ascii')))
    if len(names) != 1:
        raise ValueError(f'EXR Processor device information loops name {len(names)} factory products')
    corpus.diagnostics.append(dict(symbol='configuration product defaults', reader=configuration['reader'],
        terminated_reads=rows, limits='Update factory configuration defaults; static, not executed.'))
    return fact(dict(configuration_defaults=sorted(names), console=[]), 'identity.product_names')


def product_names(corpus):
    if corpus.entry.get('id') == 'xa3-222':
        from .xa3_identity import locate_product_names
        return locate_product_names(corpus)
    def getter(view, entry):
        code = routine(view, entry, 0x40)
        if not any(i.mnemonic == 'mov' and i.op_str == 'r2, #0x13' for i in code):
            raise ValueError('Product getter lacks its 19-byte text copy')
        if not any(i.mnemonic == 'strb' and i.operands[1].type == ARM_OP_MEM
                   and i.operands[1].mem.disp == 19 for i in code):
            raise ValueError('Product getter lacks its text terminator')
        return entry, dict(copy_bytes=19)
    try:entry,_=corpus.verified_any_unit('configuration_copy_text_15c',getter)
    except ValueError:
        from .static_paths import product_getter
        try:entry=product_getter(corpus)
        except ValueError:
            processor = corpus.entry.get('generation', {}).get('processor')
            if processor == 'EXR Processor':
                return exr_product_names(corpus)
            if processor != 'EXR Processor Pro':
                raise
            return exrpro_product_names(corpus)
    defaults = set()
    for unit in registry.unit_names(corpus.entry):
        view = corpus.in_unit(unit)
        # Overlay views also include main bytes; set semantics deduplicate them.
        for base,data in view.regions:
            for stride,key_width in ((4,2),(8,4)):
                offset=0;key_format='<H' if key_width==2 else '<I'
                while (offset:=data.find(struct.pack(key_format,0x15c),offset))>=0:
                    raw=data[offset:offset+19*stride];start=offset;offset+=key_width
                    if len(raw)!=19*stride or any(struct.unpack_from(key_format,raw,stride*i)[0]!=0x15c+i
                        or raw[stride*i+key_width+1:stride*(i+1)].strip(b'\0') for i in range(19)):continue
                    text=bytes(raw[stride*i+key_width] for i in range(19));name,separator,padding=text.partition(b'\0')
                    if name and separator and not padding.strip(b'\0') and all(32<=b<127 for b in name):
                        defaults.add(name.decode('ascii'));corpus.diagnostics.append(dict(
                            symbol='configuration product defaults',unit=unit,table=base+start,getter=entry))
    console = []
    def model(view, address):
        names = set()
        for c in view.constants(address, 0x28):
            try:
                text = view.read(c['value'], 32).split(b'\0', 1)[0]
                if text.startswith(b'X') and all(32 <= b < 127 for b in text):
                    names.add(text.decode('ascii'))
            except ValueError:
                continue
        if len(names) != 1:
            raise ValueError('Console model handler lacks one product string')
        return sorted(names), dict(handler=address)
    try:
        console = corpus.verified_any_unit('console_command_model', model)[0]
    except ValueError:
        pass
    if not defaults and not console:
        absent = product_name_absence(corpus)
        if absent is not None:
            return fact(None, 'identity.product_names', absent=absent)
        raise ValueError('Product getter reads camera configuration; no ROM product-name default found')
    return fact(dict(configuration_defaults=sorted(defaults), console=console), 'identity.product_names')
