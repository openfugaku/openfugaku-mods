"""XP4's stock RAM-preloaded branch, independent of storage redirection."""
import json
import struct
from tools import firmware_registry as registry
from tools.code_shape import Shape
from tools.bringup.locators.firmware_image import FirmwareImage
from .image import extent, sha
from .locate import words, mov_half, call_target


def branch(at, word, condition):
    if word >> 24 != (condition << 4) | 0xa:
        raise ValueError('Changed XP4 conditional branch')
    return at+8+((((word&0xffffff)^0x800000)-0x800000)<<2)


def locate(code, table_address, table_data, header):
    flag=header['ram_loader']['loader_mode_flag']
    matches=[]
    for at in range(0x400,min(len(code)-0x200,0x2000),4):
        w=words(code,at,24)
        if w[2:4]!=(0xe5933000,0xe3530001) or w[7:9]!=(0xe3a02001,0xe5832008):
            continue
        try:
            address=mov_half(w[0],3,False)|(mov_half(w[1],3,True)<<16)
            table=mov_half(w[5],3,False)|(mov_half(w[6],3,True)<<16)
        except ValueError:
            continue
        if address!=flag['address'] or table!=table_address:
            continue
        normal_table=branch(at+16,w[4],0)
        if w[18:22]!=w[:4]:
            raise ValueError('XP4 loader mode tests disagree')
        preloaded=branch(at+88,w[22],1)
        if words(code,normal_table+12,3)!=(0xe3a03000,0xe3a02b01,0xe1a01000):
            raise ValueError('Changed XP4 normal 0x400-byte section-table copy')
        if words(code,preloaded,3)!=(0xe3a02000,0xe5941010,0xe594000c):
            raise ValueError('Changed XP4 preloaded kernel BSS clear')
        p=words(code,preloaded+12,6)
        clear=call_target(preloaded+12,p[0])
        ready=call_target(preloaded+24,p[3])
        if p[1]!=0xe3500000 or branch(preloaded+20,p[2],1)!=preloaded+36:
            raise ValueError('Changed XP4 BSS completion branch')
        if p[4]!=0xe3500000 or branch(preloaded+32,p[5],0)!=preloaded+24:
            raise ValueError('Changed XP4 BSS completion poll')
        e=words(code,preloaded+36,10)
        if e[2:5]!=(0xe5942004,0xe592200c,0xe5832000) or e[7:]!=(0xe5952004,0xe592200c,0xe5832000):
            raise ValueError('Changed XP4 preloaded entry-pointer selection')
        kernel_slot=mov_half(e[0],3,False)|(mov_half(e[1],3,True)<<16)
        app_slot=mov_half(e[5],3,False)|(mov_half(e[6],3,True)<<16)
        load_calls=at+0x6c
        loaders=[call_target(load_calls+n*4,words(code,load_calls+n*4,1)[0]) for n in range(3)]
        if words(code,load_calls+12,1)[0]!=0xe1a06000:
            raise ValueError('Changed XP4 normal kernel/module/application load sequence')
        prologs=[pos for pos in range(0x400,at,4) if words(code,pos,2)==(0xe92d4870,0xe28db010)]
        if len(prologs)!=1 or flag['value']!=1 or words(table_data,8,1)[0]!=0:
            raise ValueError('XP4 loader entry or stock preloaded values differ')
        matches.append(dict(core0_entry=prologs[0],mode_test=at,mode_flag=address,
            source_sha256=sha(extent(code,prologs[0],preloaded+0x60-prologs[0])),
            normal_table_branch=at+16,normal_table_copy=normal_table,
            normal_load_calls=[dict(address=load_calls+n*4,target=target) for n,target in enumerate(loaders)],
            preloaded_branch=at+88,preloaded_path=preloaded,
            kernel_entry_pointer=kernel_slot,application_entry_pointer=app_slot,
            descriptor_lookup=call_target(at+52,w[13]),
            bss_clear=clear,bss_ready=ready,
            table_preloaded_store=at+32,table_preloaded_address=table+8,
            edits=[dict(address=address,old=1,new=0,what='select stock XP4 RAM-preloaded loader branch'),
                   dict(address=table+8,old=0,new=1,what='XP4 section table preloaded flag')],
            semantics='Mode 0 bypasses stock section-table/kernel/module/application flash copies; uses the stock RAM-entry initialization path, retains kernel BSS clearing and entry selection, and leaves storage drivers unchanged'))
    if len(matches)!=1:
        raise ValueError('No unique stock XP4 RAM-preloaded branch')
    tail=header['continuation']['offset']
    matches[0]['header_edits']=[dict(address=tail+0x18,old=0xeb00000a,new=0xe320f000,
        what='skip first-stage flash-to-RAM loader copy; retain card RAM image')]
    return matches[0]


def require(value, message):
    if not value:
        raise ValueError(message)


def native_file_bindings(image, module_address):
    """Pin the stock asynchronous file SDK and its private-semaphore ABI."""
    def unique_prefix(expected):
        needle = struct.pack('<' + 'I' * len(expected), *expected)
        found = []
        for base, data in image.regions:
            at = data.find(needle)
            while at >= 0:
                found.append(base + at)
                at = data.find(needle, at + 4)
        require(len(found) == 1, 'No unique native SDK routine prefix')
        return found[0]

    def proof(address):
        ranges = image.function_ranges(address)
        require(len(ranges) == 1 and ranges[0][0] == address, 'Incomplete native SDK body')
        size = ranges[0][1] - address
        return dict(address=address, size=size, sha256=sha(image.read(address, size)))

    opened = unique_prefix((0xe92d48f0, 0xe28db014, 0xe24dd008, 0xe1a07000,
                            0xe1a04001, 0xe1a05002, 0xe1a00001))
    w = image.words(opened, 32)
    require(w[12:14] == (0xe2400041, 0xe7936100) and w[18] == 0xe7933106
            and w[20:24] == (0xe1a02005, 0xe1a01004, 0xe1a00007, 0xe12fff33),
            'Changed native file-open argument/drive routing')
    drive_map = mov_half(w[10], 3, False) | mov_half(w[11], 3, True) << 16
    table_cell = mov_half(w[16], 3, False) | mov_half(w[17], 3, True) << 16
    slot = w[19] & 0xfff
    require(w[19] & ~0xfff == 0xe5933000 and slot in (0x64, 0x8c),
            'Unknown native file SDK vtable')
    result = dict(open=proof(opened), table_cell=table_cell,
                  table_address=module_address, drive_map=drive_map)
    for name, displacement in (('read', 4), ('close', 12), ('seek', 20)):
        found = []
        # The checked SDK keeps these handle wrappers beside open. Their
        # implementation preserves callback/handle/count/buffer arguments.
        for address in range(opened + result['open']['size'], opened + 0x400, 4):
            try:
                start, end = image.function_at(address)
            except ValueError:
                continue
            if address != start or not 48 <= end - start <= 128:
                continue
            instructions = image.instructions(start, end-start)
            if not any(i.mnemonic == 'ldr' and i.operands[-1].type == 3
                       and i.operands[-1].mem.disp == slot + displacement for i in instructions):
                continue
            if not any(c['value'] == table_cell for c in image.constants(start, end-start)):
                continue
            require(image.words(start, 1)[0] == 0xe3510000,
                    'Native file handle wrapper lacks its null-handle check')
            if name in ('read', 'close'):
                writes = {image.register(i, reg) for i in instructions for reg in i.regs_access()[1]}
                require(not writes.intersection({'r0', 'r1', 'r2', 'r3'}),
                        'Native file wrapper changes request arguments')
            else:
                require(any(i.mnemonic == 'str' and i.operands[-1].type == 3
                            and image.register(i, i.operands[-1].mem.base) == 'sp'
                            and i.operands[-1].mem.disp == 0 for i in instructions)
                        and any(i.mnemonic == 'ldrb' and i.operands[-1].type == 3
                                and image.register(i, i.operands[-1].mem.base) == 'fp'
                                and i.operands[-1].mem.disp == 4 for i in instructions)
                        and sum(i.mnemonic == 'blx' for i in instructions) == 1,
                        'Native seek lacks the checked fifth stack argument')
            found.append(proof(start))
        require(len(found) == 1, f'No unique native file {name} wrapper')
        result[name] = found[0]
    created = unique_prefix((0xe92d4830, 0xe28db00c, 0xe24dd010, 0xe3a03000,
                             0xe50b3018, 0xe50b1014, 0xe50b1010, 0xe2505000))
    result['create_semaphore'] = proof(created)
    for name, delta, size, operation in (('wait_semaphore', 0x16c, 80, 0x18),
                                         ('signal_semaphore', 0x1bc, 108, 0x19)):
        p = proof(created + delta)
        require(p['size'] == size and image.words(p['address'], 3) ==
                (0xe92d4830, 0xe28db00c, 0xe1a05000)
                and any(i.mnemonic == 'mov' and i.op_str.startswith('r0, #')
                        and i.operands[1].type == 2 and i.operands[1].imm == operation
                        for i in image.instructions(p['address'], size)),
                'Changed native semaphore wait/signal ABI')
        result[name] = p
    return result




INDEXED_READER = Shape(57, (4, 5, 8, 14, 15, 17, 21, 32, 35, 39, 44, 48, 49, 50, 51, 52, 53, 54, 55, 56), 'c5fe925ab165be9714482963bde3b73f95617bfeeb2de00b90a49650920e7f08')


def firmware_readers(firmware_id):
    image = FirmwareImage(firmware_id)
    # Complete GCC caller frame and request/callback loop, with only bindings
    # and relative branch/call displacements excluded from the grammar.
    prefix = struct.pack('<4I', 0xe92d4ff0, 0xe28db020, 0xe24dd01c, 0xe1a07003)
    matches = []
    for base, data in image.regions:
        at = data.find(prefix)
        while at >= 0:
            code = data[at:at + 0xe4]
            if len(code) == 0xe4:
                w = words(code, 0, 57)
                if INDEXED_READER.matches(w):
                    address = base + at
                    state = mov_half(w[4], 3, False) | mov_half(w[5], 3, True) << 16
                    cache = call_target(address + 60, w[15])
                    translate = call_target(address + 68, w[17])
                    read = call_target(address + 128, w[32])
                    require(image.words(translate, 6) == (
                        0xe52db004, 0xe28db000, 0xe280020f,
                        0xe28bd000, 0xe49db004, 0xe12fff1e),
                        'Changed XP4 firmware-offset to flash-aperture translation')
                    matches.append(dict(address=address, size=len(code), sha256=sha(code),
                        enabled_byte=state, cache_maintenance=cache, translate=translate,
                        read=read, read_site=address + 128, block_bytes=0x20000,
                        block_limit=0x17f, aperture=0xf0000000))
            at = data.find(prefix, at + 4)
    require(len(matches) == 1, 'No unique XP4 indexed firmware-read boundary')
    binding = matches[0]
    byte_readers = []
    prefix = struct.pack('<4I', 0xe92d4830, 0xe28db00c, 0xe1a05002, 0xe1a04001)
    for base, data in image.regions:
        at = data.find(prefix)
        while at >= 16:
            start = at - 16
            code = data[start:start + 68]
            if len(code) == 68:
                w = words(code, 0, 17)
                if w[2] == 0xe1500003 and w[9:13] == (0xe3a03001, 0xe1a02005, 0xe1a01000, 0xe1a00004) and w[14:] == (0xe8bd8830, 0xe3e0001d, 0xe12fff1e):
                    address = base + start
                    require(call_target(address + 32, w[8]) == binding['translate'],
                            'Byte/indexed firmware readers disagree on flash translation')
                    limit = mov_half(w[0], 3, False) | mov_half(w[1], 3, True) << 16
                    byte_readers.append(dict(address=address, size=68, sha256=sha(code),
                        limit=limit + 1, read=call_target(address + 52, w[13])))
            at = data.find(prefix, at + 4)
    require(len(byte_readers) == 1, 'No unique XP4 byte-offset firmware reader')
    binding['byte_reader'] = byte_readers[0]
    return binding


def preload_facts(firmware_id, recipe):
    """Locate preplaced outputs, transient defaults and native file bindings."""
    image = FirmwareImage(firmware_id)
    entry = registry.load(firmware_id)
    plan = recipe['plan']
    bias = recipe['setup']['dat_offset']
    table = next(row for row in plan['regions'] if row['name'] == 'section table')
    table_address = table['address']
    flash_table = table['source']['dat_offset'] - bias
    readers = firmware_readers(firmware_id)
    indexed = readers['address']
    byte = readers['byte_reader']['address']
    witnesses = {}

    def proof(address, size):
        return dict(address=address, size=size, sha256=sha(image.read(address, size)))

    def body(address):
        ranges = image.function_ranges(address)
        require(len(ranges) == 1, 'Preload routine has split or incomplete coverage')
        witnesses[address] = proof(address, ranges[0][1] - address)
        return ranges[0][1] - address

    def callers(target):
        result = set()
        for site in image.direct_call_sites(target):
            try:
                result.add(image.function_at(site)[0])
            except ValueError:
                # Unclassified sites are not used as instruction-edit evidence.
                continue
        return sorted(result)

    def calls(address):
        return [(ins.address, ins.operands[0].imm, before)
                for ins, before, _ in image.dataflow(address, body(address))
                if ins.mnemonic == 'bl']

    flag_readers = []
    for base, data in image.regions:
        for offset in range(0, len(data) - 32, 4):
            if words(data, offset, 1)[0] != 0xe52db004 or words(data, offset + 16, 1)[0] != 0xe5d30008:
                continue
            address = base + offset
            if any(c['value'] == table_address for c in image.constants(address, 32)):
                flag_readers.append(address)
    require(len(flag_readers) == 1, 'No unique section-preloaded flag reader')
    flag_reader = flag_readers[0]
    body(flag_reader)
    sections = {}
    lookup = None
    discards = []
    for address in callers(flag_reader):
        found = calls(address)
        if not found or 'r0' not in found[0][2]:
            continue
        ident = found[0][2]['r0'][0]
        if ident not in (6, 7):
            continue
        require(ident not in sections, 'Ambiguous preloaded section loader')
        sections[ident] = address
        if lookup is None:
            lookup = found[0][1]
        require(lookup == found[0][1], 'Preloaded loaders disagree on section lookup')
        selected = [site for site, target, before in found
                    if target == indexed and before.get('r3', (None,))[0] == 0]
        require(len(selected) == 1 if ident == 6 else len(selected) in (0, 2),
                'Changed preloaded-only read calls')
        if ident == 7 and not selected:
            # Some revisions already bypass the entire overlay transfer loop.
            flag_site = next(site for site, target, _ in found if target == flag_reader)
            gate = image.words(flag_site + 4, 2)
            require(gate[0] == 0xe3500000 and gate[1] >> 24 == 0x0a,
                    'Unknown stock overlay-preloaded gate')
            target = flag_site + 8 + 8 + ((((gate[1] & 0xffffff) ^ 0x800000) - 0x800000) << 2)
            last_read = max(site for site, called, _ in found if called == indexed)
            require(any(i.mnemonic == 'b' and i.operands[0].imm > last_read
                        for i in image.instructions(flag_site + 12, target - flag_site - 12)),
                    'Overlay preloaded branch does not bypass every transfer')
        discards += [proof(site, 4) for site in selected]
    require(set(sections) == {6, 7}, 'Missing preloaded main or overlay loader')
    resources = []
    for address in callers(indexed):
        found = calls(address)
        if found and found[0][1] == lookup and found[0][2].get('r0', (None,))[0] in (1, 2):
            require(not any(target == flag_reader for _, target, _ in found), 'Unexpected resource preload branch')
            resources.append(proof(address, body(address)))
    require(len(resources) == 2, 'No unique pair of already-placed resource loaders')
    # A resource entry may be removed only when its non-reader calls are the
    # same logging/decompressor operations used by the section loaders. Refuse
    # additional initialization or non-stack stores instead of dropping them.
    loader_calls = [row for address in sections.values() for row in calls(address)]
    allowed_targets = {target for _, target, _ in loader_calls}
    for resource in resources:
        for _, target, before in calls(resource['address']):
            if target in allowed_targets:
                continue
            require(before.get('r0', (None,))[0] == 0x20000 and before.get('r1', (None,))[0] == 2,
                    'Resource loader has additional initialization')
        for instruction in image.instructions(resource['address'], resource['size']):
            if instruction.mnemonic.startswith('str'):
                require(image.register(instruction, instruction.operands[-1].mem.base) in ('sp', 'fp'),
                        'Resource loader has a non-stack store')

    wrappers = [address for address in callers(byte) if body(address) == 60
                and len(calls(address)) == 1]
    require(len(wrappers) == 1, 'No unique block-to-byte firmware wrapper')
    wrapper = wrappers[0]
    defaults_size = flash_table - 0xc0000
    require(defaults_size in (0x80000, 0xa0000), 'Unknown defaults allocation')
    data_tables = []
    fixed = []
    config_helpers = []
    table_clients = []
    for address in callers(wrapper):
        size = body(address)
        insns = image.instructions(address, size)
        # The default-settings slice reader bounds requests by its source view.
        if any(i.mnemonic == 'cmp' and i.operands[-1].type == 1
               and before.get(image.register(i, i.operands[-1].reg), (0,))[0]
                   << i.operands[-1].shift.value == defaults_size
               for i, before, _ in image.dataflow(address, size)):
            config_helpers.append(address)
        constants = image.constants(address, size)
        count = 35 if any(i.mnemonic == 'cmp' and any(o.type == 2 and o.imm == 34 for o in i.operands)
                          for i in insns) else 7 if size == 72 else 1
        candidates = []
        for constant in constants:
            at = constant['value']
            try:
                rows = [image.words(at + index * 12, 3) for index in range(count)]
            except ValueError:
                continue
            if not all(offset % 0x20000 == 0 and 0 < blocks <= 16 and
                       offset + blocks * 0x20000 <= entry['source']['size'] - bias and
                       0 < output < output + blocks * 0x20000 <= plan['size']
                       for offset, blocks, output in rows):
                continue
            candidates.append((at, rows))
        if count in (7, 35):
            require(len(candidates) == 1, 'Ambiguous selectable resource table')
            at, rows = candidates[0]
            witnesses[at] = proof(at, count * 12)
            data_tables.extend((offset, blocks * 0x20000) for offset, blocks, _ in rows)
        elif size == 108 and candidates:
            require(len(candidates) == 1, 'Ambiguous fixed source-table client')
            at, rows = candidates[0]
            witnesses[at] = proof(at, 12)
            offset, blocks, output = rows[0]
            fixed.append((offset, blocks * 0x20000, output, 'source-table data'))
            table_clients.append(address)
        for _, target, before in calls(address):
            if target == wrapper and size == 48 and all(reg in before for reg in ('r1', 'r2')):
                offsets = [c['value'] for c in constants if c['register'] == 'r0'
                           and c['value'] % 0x20000 == 0 and 0 < c['value'] < entry['source']['size'] - bias]
                if len(offsets) == 1:
                    before = dict(before, r0=(offsets[0] >> 17, []))
            if target == wrapper and all(reg in before for reg in ('r0', 'r1', 'r2')):
                block, count_blocks, output = (before[reg][0] for reg in ('r0', 'r1', 'r2'))
                if count_blocks and block * 0x20000 < entry['source']['size'] - bias:
                    fixed.append((block * 0x20000, count_blocks * 0x20000, output, 'fixed resource data'))
    require(len(config_helpers) == 1 and len(table_clients) == 1 and len(fixed) == 2,
            f'Missing configuration or fixed resource clients: {config_helpers}, {table_clients}, {fixed}')
    require(any(c['value'] == 0xc0000 for c in image.constants(config_helpers[0], body(config_helpers[0]))),
            'Configuration source does not match the checked defaults allocation')
    require(len(data_tables) == 42, 'Missing language/font bank tables')

    # Select the stock RAM-defaults path, relocating both of its source pointers
    # into the checked span immediately before the section table, or transient image tail.
    defaults_address = table_address - defaults_size
    occupied = [(a, a + size) for _, size, a, _ in fixed]
    occupied += [(r['address'], r['address'] + r['source']['decoded_size']) for r in plan['regions']]
    occupied += [(r['address'], r['address'] + r['size']) for r in plan['bss']]
    if any(defaults_address < end and start < defaults_address + defaults_size for start, end in occupied):
        defaults_address = (plan['size'] + 0xffff) & ~0xffff
    edits = []
    flag_sets = []
    config_writes = []
    configuration_initializers = set()
    for address in callers(config_helpers[0]):
        size = body(address)
        constants = image.constants(address, size)
        if not any(0x7500000 <= c['value'] < 0x7500000 + defaults_size for c in constants):
            continue
        flags = set()
        for constant in constants:
            value = constant['value']
            if 0x7500000 <= value < 0x7500000 + defaults_size:
                at = constant['instructions'][0]
                old = image.words(at, 1)[0]
                new_value = defaults_address + value - 0x7500000
                if old & 0x0ff00000 == 0x03000000:
                    require(len(constant['instructions']) == 2, 'Unpaired RAM defaults pointer')
                    for site, value_part in zip(constant['instructions'], (new_value & 0xffff, new_value >> 16)):
                        previous = image.words(site, 1)[0]
                        replacement = (previous & ~0xf0fff) | ((value_part & 0xf000) << 4) | (value_part & 0xfff)
                        edits.append(dict(address=site, old=previous, new=replacement, what='startup defaults source'))
                elif old & 0x0fe00000 == 0x03a00000:
                    choices = []
                    for rotation in range(16):
                        for immediate_value in range(256):
                            shift = rotation * 2
                            decoded = ((immediate_value >> shift) | (immediate_value << (32-shift))) & 0xffffffff if shift else immediate_value
                            if decoded == new_value:
                                choices.append((old & ~0xfff) | rotation << 8 | immediate_value)
                    require(bool(choices), 'RAM defaults pointer is not an A32 immediate')
                    edits.append(dict(address=at, old=old, new=choices[0], what='startup defaults source'))
                elif old & 0x0f7f0000 == 0x051f0000:
                    literal = at + 8 + (old & 0xfff) * (1 if old & 0x800000 else -1)
                    edits.append(dict(address=literal, old=value, new=new_value, what='startup defaults source'))
                else:
                    raise ValueError('Unsupported RAM defaults pointer construction')
            try:
                if image.words(value, 1)[0] != 1:
                    continue
            except ValueError:
                continue
            after = constant['instructions'][-1] + 4
            instruction = image.instructions(after, 4)[0]
            if instruction.mnemonic in ('ldr', 'ldrb') and instruction.operands[-1].mem.disp == 0:
                flags.add(value)
        flag_sets.append(flags)
        # The configuration initializer clears a fixed working view before
        # copying defaults. Keep transient staging outside that view.
        for _, _, before in calls(address):
            if before.get('r1', (None,))[0] == 0 and before.get('r2', (0,))[0] >= 0x100000:
                amount = before['r2'][0]
                destinations = [before['r0'][0]] if 'r0' in before else [c['value'] for c in constants]
                if 'r0' not in before:
                    destinations += [state[image.register(ins, ins.operands[0].reg)][0]
                                     for ins, state, _ in image.dataflow(address, size)
                                     if ins.mnemonic == 'str' and image.register(ins, ins.operands[0].reg) in state]
                for start in destinations:
                    if plan['size'] <= start < start + amount < 0x7500000:
                        row = dict(name='configuration working view', address=start, size=amount)
                        if row not in config_writes:
                            config_writes.append(row)
                        configuration_initializers.add(address)
    flags = set.intersection(*flag_sets) if flag_sets else set()
    require(len(flags) == 1 and 2 <= len(edits) <= 4 and config_writes,
            f'Incomplete stock RAM-defaults selection or working view: {flag_sets}, {edits}, {config_writes}')
    defaults_flag = flags.pop()
    edits.append(dict(address=defaults_flag, old=1, new=0, what='select startup configuration defaults'))
    require(len(configuration_initializers) == 1, 'No unique configuration initialization lifetime')
    configuration_initializer = configuration_initializers.pop()
    configuration_calls = [proof(site, 4) for site in image.direct_call_sites(configuration_initializer)]
    require(configuration_calls, 'No configuration initialization callers to retire staging')

    from tools.firmware_bytes import read_inverted
    inverted = read_inverted(registry.source_path(entry), size=entry['source']['size'], sha256=entry['source']['sha256'])
    def source(offset, size):
        data = extent(inverted, bias + offset, size)
        return dict(dat_offset=bias + offset, size=size, decoded_size=size, compression='raw', sha256=sha(data))
    resident = [dict(name='configuration defaults', offset=0xc0000, address=None,
                     source=source(0xc0000, defaults_size))]
    for offset, size, address, name in fixed:
        resident.append(dict(name=name, offset=offset, address=address, source=source(offset, size)))
    # Section 8 has no descriptor destination; its consumers select a slice and
    # provide an output address. Retain that data once alongside selectable banks.
    table_data = extent(inverted, table['source']['dat_offset'], 0x400)
    rows = [words(table_data, at, 9) for at in range(0x40, 0x1cc, 36)]
    raw_resource = next(row for row in rows if row[0] == 2)
    placed_resource = next(r for r in plan['regions'] if r['name'] == 'resources2')
    initialized = placed_resource['source']['decoded_size']
    require(raw_resource[1] == placed_resource['address'] and raw_resource[8] == 0
            and raw_resource[6] % 0x20000 == 0
            and raw_resource[6] >= initialized, 'Unknown raw resource allocation')
    placements = []
    if raw_resource[6] > initialized:
        placements.append(dict(name='raw resource block padding', address=raw_resource[1] + initialized,
                               source=source(raw_resource[5] + initialized, raw_resource[6] - initialized)))
    section9 = next(row for row in rows if row[0] == 9)
    require(any(offset == section9[5] and size == section9[6] for offset, size, _, _ in fixed),
            'Fixed resource request disagrees with section-9 descriptor')
    section8 = [row for row in rows if row[0] == 8]
    require(len(section8) == 1 and 0 <= section8[0][6] <= 0x40000
            and section8[0][6] % 0x20000 == 0, 'Unknown section-8 slice allocation')
    if section8[0][6]:
        data_tables.append((section8[0][5], section8[0][6]))
    merged = []
    for offset, size in sorted(set(data_tables)):
        if merged and offset <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1], offset + size))
        else:
            merged.append((offset, offset + size))
    for offset, end in merged:
        resident.append(dict(name='selectable resource bank', offset=offset, address=None,
                             source=source(offset, end-offset)))
    return dict(address_limit=0x20000000, enabled_byte=readers['enabled_byte'],
                byte_limit=readers['byte_reader']['limit'],
                byte_reader={k:readers['byte_reader'][k] for k in ('address','size','sha256')},
                indexed_reader={k:readers[k] for k in ('address','size','sha256')},
                cache_maintenance=proof(readers['cache_maintenance'], body(readers['cache_maintenance'])),
                discards=discards, resources=resources, witnesses=list(witnesses.values()),
                edits=edits, placements=placements, ranges=resident, exclusions=config_writes,
                defaults=dict(address=defaults_address, size=defaults_size, flag=defaults_flag,
                              initialize=proof(configuration_initializer, body(configuration_initializer)),
                              calls=configuration_calls),
                native_file=native_file_bindings(image, next(r['address'] for r in plan['regions']
                                                             if r['name'] == 'module3')))
