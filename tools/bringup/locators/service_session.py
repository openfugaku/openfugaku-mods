"""Static stock-service paths for contributor RAM dumps; no firmware execution."""
import csv
import json
import sqlite3
import struct
import weakref

from tools import firmware_registry as registry
from .facts import fact


def _function_rows(entry, unit):
    """Rows from the firmware's committed function-bound slice."""
    from tools import function_bounds

    return {row.entry: dict(entry=f'{row.entry:08x}', end=f'{row.end:08x}',
                            body_ranges=row.body_ranges)
            for row in function_bounds.read(entry, unit)}


class Inspection:
    def __init__(self, corpus):
        self.c = weakref.proxy(corpus)
        # Without a registered function export there are no frozen references.
        self.path = (registry.unit_path(corpus.entry, 'corpus', corpus.unit)
                     if 'corpus' in corpus.entry.get('paths', {}) else None)
        self.functions = _function_rows(corpus.entry, corpus.unit)
        self._incoming = {}

    def size(self, entry):
        row = self.functions[entry]
        return int(row['end'], 16) + 1 - entry

    def code(self, entry, maximum=0x10000):
        size = self.size(entry)
        if size > maximum:
            raise ValueError('Function exceeds the bounded static inspection window')
        # ARM inline jump tables must not truncate inspection of later cases.
        return [ins for offset in range(0, size // 4 * 4, 4)
                for ins in self.c.instructions(entry + offset, 4)]

    def args(self, site):
        calls = list(self.c.call_arguments(site - 32, 36))
        return calls[-1][2] if calls and calls[-1][0] == site else {}

    def calls(self, entry):
        return [(ins.address, ins.operands[0].imm) for ins in self.code(entry)
                if ins.mnemonic == 'bl']

    def constants(self, entry):
        values = {v['value'] for v in self.c.constants(entry, self.size(entry))}
        values.update(ins.operands[-1].imm for ins in self.code(entry)
                      if ins.mnemonic in ('mov', 'movw') and ins.operands[-1].type == 2)
        for ins, before, after in self.c.dataflow(entry, self.size(entry)):
            if ins.mnemonic in ('mov', 'movw', 'movt', 'movk', 'movz', 'add', 'adr', 'adrp') and ins.operands:
                known = after.get(self.c.register(ins, ins.operands[0].reg))
                if known is not None:
                    values.add(known[0])
        return values

    def incoming(self, target):
        if target not in self._incoming:
            found = []
            def keep(row):
                found.append(dict(site=int(row['from'],16),
                                  function=int(row['from_function'],16) if row['from_function'] else None,
                                  kind=row['type']))
            if self.path is None:
                self._incoming[target] = found
                return found
            cache = self.path/'index.sqlite'
            if cache.is_file():
                from tools.index_arm_corpus import SCHEMA_VERSION,sql_address
                db = sqlite3.connect(cache.resolve().as_uri()+'?mode=ro',uri=True)
                try:
                    db.row_factory = sqlite3.Row
                    metadata = dict(db.execute('SELECT key,value FROM metadata'))
                    report = json.loads((self.path/'export.json').read_text())
                    if (metadata.get('schema_version') != str(SCHEMA_VERSION)
                            or metadata.get('analysis_snapshot_sha256') != report['analysis_snapshot_sha256']
                            or metadata.get('firmware_sha256') != report['firmware_sha256']):
                        raise ValueError('Frozen-corpus lookup cache belongs to a different snapshot')
                    for row in db.execute('SELECT * FROM refs WHERE to_address=?',(sql_address(target),)):
                        keep(row)
                finally:
                    db.close()
            elif (self.path / 'xrefs.tsv').is_file():
                with (self.path / 'xrefs.tsv').open() as stream:
                    for row in csv.DictReader(stream, delimiter='\t'):
                        # Frozen references also name stack/register spaces.
                        # Only concrete memory addresses can match this query.
                        try:
                            address = int(row['to'],16)
                        except ValueError:
                            continue
                        if address == target:
                            keep(row)
            self._incoming[target] = found
        return self._incoming[target]

    def callers(self, target):
        # Derive direct callers from the registered instruction bytes. Frozen
        # Ghidra references are optional and unavailable in clean CI checkouts.
        found = set()
        for site in self.c.direct_call_sites(target):
            try:
                entry, _ = self.c.function_at(site)
                if any(pc == site and callee == target for pc, callee in self.calls(entry)):
                    found.add(entry)
            except (ValueError, KeyError):
                continue
        return sorted(found)

    def patterns(self, pattern):
        return aligned_pattern_sites(self.c, pattern)

    def strings(self, text):
        needle = text.encode() + b'\0'
        return [base + offset for base, data in self.c.regions
                for offset in all_offsets(data, needle)]

    def immediate_calls(self, value):
        if self.c.arch == 'aarch64':
            words = [0x52800000 | value << 5]
        else:
            words = a32_immediate_words(value, (0,))
        for word in words:
            for address in self.patterns(struct.pack('<I', word)):
                for ins in self.c.instructions(address + 4, 4):
                    if ins.mnemonic == 'bl':
                        yield address, ins.address, ins.operands[0].imm

    def immediate_sites(self, value):
        if self.c.arch == 'aarch64':
            words = [0x52800000 | value << 5 | reg for reg in range(31)]
        else:
            words = a32_immediate_words(value, range(15))
        return (address for word in words for address in self.patterns(struct.pack('<I',word)))

    def choose(self, symbol, entries, probe):
        # Names/weak candidates come from the combined index. Structural
        # witnesses also work before a newly published corpus enters that index.
        named = (self.c.families.find(symbol, firmware=self.c.entry['id'], unit=self.c.unit)
                 if self.c.has_families else self.c.bounds_members(symbol, unit=self.c.unit))
        candidates = set(entries) | {m['key']['address'] for m in named}
        accepted, attempts = {}, []
        for entry in sorted(candidates):
            try:
                value = probe(entry)
            except (ValueError, KeyError, IndexError, registry.RegistryError) as error:
                attempts.append(dict(entry=entry, rejected=str(error)))
            else:
                accepted[json.dumps(value, sort_keys=True)] = value
                attempts.append(dict(entry=entry, value=value))
        self.c.diagnostics.append(dict(symbol=symbol, named_candidates=named, candidates=attempts))
        if len(accepted) != 1:
            reasons = '; '.join(sorted({a['rejected'] for a in attempts if 'rejected' in a}))
            raise ValueError(f'{symbol}: {len(accepted)} verified results from {len(candidates)} candidates'
                             + (f' ({reasons})' if reasons else ''))
        return next(iter(accepted.values()))


def aligned_pattern_sites(corpus, pattern):
    """Word-aligned addresses of `pattern` in the unit's mapped bytes; needs no function export."""
    for base, data in corpus.regions:
        offset = 0
        while (offset := data.find(pattern, offset)) >= 0:
            address = base + offset
            offset += 1
            if address % 4 == 0:
                yield address


def inspect(corpus):
    result = corpus.cached('service inspection', lambda: Inspection(corpus))
    # Corpus caches are shared by temporary unit views. A cached inspection
    # may outlive the view that created it; use the caller's live equivalent.
    result.c = weakref.proxy(corpus)
    return result


def a32_immediate_words(value, registers):
    """MOVW and every encodable rotated-immediate MOV load of value."""
    words = ([0xe3000000 | ((value & 0xf000) << 4) | (value & 0xfff) | reg << 12 for reg in registers]
             if 0 <= value <= 0xffff else [])
    for rotation in range(16):
        imm = (value << 2*rotation | value >> (32 - 2*rotation)) & 0xffffffff if rotation else value
        if imm < 256:
            words += [0xe3a00000 | reg << 12 | rotation << 8 | imm for reg in registers]
    return words


def arm32_constant_references(corpus, address):
    """MOVW candidates from bytes, checked against bounded function constants."""
    found = {}
    low = address & 0xffff
    for register in range(15):
        word = 0xe3000000 | ((low & 0xf000) << 4) | (low & 0xfff) | register << 12
        for site in corpus.patterns(struct.pack('<I', word)):
            try:
                entry, end = corpus.function_at(site)
                if end - entry > 0x2000 or address not in {
                        c['value'] for c in corpus.constants(entry, end - entry)}:
                    continue
                found[entry] = (dict(key=dict(address=entry, unit=corpus.unit),
                                     instructions=(end-entry)//4, family=None, name_donors=[]),
                                dict(kind='checked constant', site=site, target=address))
            except (ValueError, KeyError):
                continue
    return list(found.values())


def all_offsets(data, pattern):
    offset = 0
    while (offset := data.find(pattern, offset)) >= 0:
        yield offset
        offset += 1


def key_names(corpus):
    def locate():
        view = inspect(corpus)
        candidates = {r['function'] for address in view.strings('KEY_JIGBOOT')
                      for r in view.incoming(address) if r['function'] is not None}
        arg = 'w0' if corpus.arch == 'aarch64' else 'r0'
        def mapper(entry):
            flow = {ins.address: before for ins, before, after in corpus.dataflow(entry, view.size(entry))}
            names = {}
            code = view.code(entry)
            for ins, branch in zip(code, code[1:]):
                if (ins.mnemonic != 'cmp' or ins.reg_name(ins.operands[0].reg) != arg
                        or branch.mnemonic not in ('beq', 'b.eq')):
                    continue
                operand = ins.operands[1]
                key = (operand.imm if operand.type == 2 else
                       flow[ins.address].get(corpus.register(ins, operand.reg), (None,))[0])
                if key is None:
                    continue
                target = branch.operands[0].imm
                for constant in corpus.constants(target, 8):
                    if constant['register'] not in ('r0', 'x0'):
                        continue
                    try:
                        raw = corpus.read(constant['value'], 32).split(b'\0', 1)[0]
                    except ValueError:
                        continue
                    if raw.startswith(b'KEY_'):
                        names[raw.decode()] = key
            if not {'KEY_UP', 'KEY_S2', 'KEY_USB', 'KEY_JIGBOOT'} <= set(names):
                raise ValueError('Key mapper lacks four checked comparison/string branches')
            return dict(mapper=entry, keys=names)
        return view.choose('ui_key_code_name', candidates, mapper)
    return corpus.cached('service key names', locate)


def entry_conditions(corpus):
    view = inspect(corpus)
    names = key_names(corpus)
    keys = names['keys']
    arg = 'x0' if corpus.arch == 'aarch64' else 'r0'
    candidates = set()
    for _, site, target in view.immediate_calls(keys['KEY_JIGBOOT']):
        try:
            entry, _ = corpus.function_at(site)
            if view.size(entry) <= 0x1000:
                candidates.add(entry)
        except ValueError:
            continue
    def selector(entry):
        calls = [(site, target, view.args(site)) for site, target in view.calls(entry)]
        readers = {target for _, target, args in calls if args.get(arg) == keys['KEY_JIGBOOT']}
        readers = {reader for reader in readers if {keys['KEY_S2']} <=
                   {args.get(arg) for _, target, args in calls if target == reader}}
        if len(readers) != 1 or 0xff80 not in view.constants(entry):
            raise ValueError('Boot selector lacks JIGBOOT/S2 and default-ff80 branches')
        reader = readers.pop()
        code = view.code(entry)
        by_address = {ins.address: ins for ins in code}
        reads = {site: args.get(arg) for site, target, args in calls if target == reader}
        def checked_branch(site):
            # The read value is compared with 1, after at most one copy into
            # another register (X100F 2.12 keeps the first key in r5).
            compare = by_address.get(site+4)
            if (compare is not None and compare.mnemonic in ('mov', 'cpy') and len(compare.operands) == 2
                    and compare.op_str.split(', ')[1] in ('r0', 'w0')
                    and compare.op_str.split(', ')[0] not in ('r0', 'w0')):
                compare = by_address.get(site+8)
            branch = by_address.get(compare.address+4) if compare is not None else None
            if (compare is None or compare.mnemonic != 'cmp'
                    or compare.op_str not in ('r0, #1', 'w0, #1') or branch is None):
                raise ValueError('Boot key is not checked against 1 with the expected branch')
            return branch
        def checked(site, branch_names):
            branch = checked_branch(site)
            if branch.mnemonic not in branch_names:
                raise ValueError('Boot key is not checked against 1 with the expected branch')
            return branch.operands[-1].imm
        chords = []
        for site, key in reads.items():
            if key not in (keys['KEY_JIGBOOT'],keys['KEY_USB']) or reads.get(site+16) != keys['KEY_S2']:
                continue
            failure = checked(site, ('bne', 'b.ne'))
            last = checked_branch(site+16)
            if last.mnemonic in ('bne', 'b.ne'):
                # S2 falls through to the event (X-T20, X-T2).
                if last.operands[-1].imm != failure:
                    continue
                success = by_address.get(last.address+4)
                if success is None:
                    continue
                event_start = success.operands[0].imm if success.mnemonic == 'b' else success.address
            elif last.mnemonic in ('beq', 'b.eq'):
                # S2 branches to the event and falls through to the failure (X100F 2.12).
                if last.address+4 != failure:
                    continue
                event_start = last.operands[-1].imm
            else:
                raise ValueError('Boot key is not checked against 1 with the expected branch')
            event_calls = [(s,t,a.get(arg)) for s,t,a in calls if event_start <= s < event_start+8]
            first = [(s,k) for s,k in reads.items() if s < site and
                     checked_equal_target(by_address, s) == site-4]
            for earlier in (site-16, site-20):
                if not first and earlier in reads:
                    if checked(earlier,('bne','b.ne')) == failure:
                        first = [(earlier,reads[earlier])]
            if len(event_calls) == 1 and len(first) == 1:
                chords.append((first[0][1],key,event_calls[0]))
        if len(chords) != 1:
            raise ValueError('No unique physical-key/JIGBOOT/S2 branch chain')
        first, middle, (event_site, updater, event) = chords[0]
        first_names = [name for name,key in keys.items() if key == first]
        if len(first_names) != 1:
            raise ValueError('Physical chord first key lacks a unique checked name')
        return dict(selector=entry, key_name_mapper=names['mapper'], flag_reader=reader,
                    event_updater=updater, event=event, physical_keys=[first_names[0], 'KEY_S2'],
                    required_boot_key=dict(name='KEY_JIGBOOT' if middle == keys['KEY_JIGBOOT'] else 'KEY_USB', value=middle),
                    default_service_pid=0xff80, usb_condition=None)
    result = view.choose('ui_dispatch_events_from_mode_flags', candidates, selector)
    try:
        result['usb_condition'] = (boot_source(corpus,keys['KEY_JIGBOOT'])
            if result['required_boot_key']['name'] == 'KEY_JIGBOOT' else
            dict(key='KEY_USB',value=keys['KEY_USB'],required=1))
    except ValueError as error:
        corpus.diagnostics.append(dict(locator='service_entry.usb_condition',rejected=str(error)))
    return fact(result, 'service_session.entry_conditions')


def checked_equal_target(code, site):
    compare, branch = code.get(site+4), code.get(site+8)
    if (compare is not None and compare.mnemonic == 'cmp'
            and compare.op_str in ('r0, #1', 'w0, #1')
            and branch is not None and branch.mnemonic in ('beq', 'b.eq')):
        return branch.operands[-1].imm
    return None


def boot_source(corpus, key):
    view = inspect(corpus)
    candidates = set()
    for site in view.immediate_sites(key):
        try:
            entry,_ = corpus.function_at(site)
            if view.size(entry) < 0x200:
                candidates.add(entry)
        except ValueError:
            pass
    def producer(entry):
        code = view.code(entry)
        arg = 'x0' if corpus.arch == 'aarch64' else 'r0'
        calls = [(site,target,view.args(site)) for site,target in view.calls(entry)]
        reads = [(site,target,args[arg]) for site,target,args in calls
                 if args.get(arg,0) >= 0xf0000000 and args[arg] % 4 == 0]
        if not reads and corpus.arch == 'arm32':
            return gpio_pin_source(corpus, view, entry, code, calls, key)
        if not reads or len({address for _,_,address in reads}) != 1:
            raise ValueError('Boot-key producer lacks one MMIO source')
        if not any(ins.mnemonic in ('and','ands') and ins.operands[-1].type == 2
                   and ins.operands[-1].imm == 1 for ins in code):
            raise ValueError('Boot-key producer lacks its bit-0 mask')
        emit = [ins for ins in code if ins.mnemonic in ('mov','movw')
                and ins.operands[-1].type == 2 and ins.operands[-1].imm == key]
        if len(emit) != 1:
            raise ValueError('Boot-key emission is not unique')
        for _,target,_ in reads:
            check_register_load(corpus, target)
        conditions = []
        if corpus.arch == 'aarch64':
            gating = [i for i in code if i.mnemonic == 'tbnz' and i.operands[1].imm == 6]
            mcu = [(site,target) for site,target,args in calls if args.get(arg) == 0xe]
            query = [(site,target,args) for site,target,args in corpus.call_arguments(entry,view.size(entry)) if args.get('x1') == 6]
            if len(gating) != 1 or len(mcu) != 1 or len(query) != 1:
                raise ValueError('Additional USB/MCU boot conditions are unresolved')
            conditions.append(dict(controller_query=query[0][1],query=6,response=2,
                                   mcu_reader=mcu[0][1],mcu_register=14,bit=6,required=0))
        elif len(calls) != 2:
            raise ValueError('Additional boot-source calls require review')
        return dict(producer=entry,register=reads[0][2],bit=0,required=1,
                    additional_conditions=conditions)
    return view.choose('key_jigboot_boot_source',candidates,producer)


def check_register_load(corpus, target):
    try:
        helper = corpus.instructions(target,0x30)
    except ValueError:
        if 'kernel' not in registry.unit_names(corpus.entry):
            raise ValueError('Boot MMIO reader is in a kernel unit that has not been published')
        helper = corpus.in_unit('kernel').instructions(target,0x30)
    end = next((n for n,i in enumerate(helper) if i.mnemonic in ('ret','bx')),None)
    if end is None:
        raise ValueError('MMIO reader does not return in the checked leaf')
    helper = helper[:end+1]
    if (sum(i.mnemonic == 'ldr' and i.operands[-1].type == 3
            and i.reg_name(i.operands[-1].mem.base) in ('r0','x0') for i in helper) != 1
            or any(i.mnemonic.startswith('b') and i.mnemonic != 'bx' for i in helper)):
        raise ValueError('MMIO helper is not one direct register load')


def gpio_pin_source(corpus, view, entry, code, calls, key):
    """X-Processor Pro: the producer passes an encoded pin (bank << 16 | bit) to a
    pin reader, which returns (register(index, bank) >> bit) & 1, and emits the key
    when that is 1. The register accessor selects a per-index base from a jump
    table and adds a 0x40-byte bank stride."""
    if len(calls) != 2:
        raise ValueError('Additional boot-source calls require review')
    emit = [ins for ins in code if ins.mnemonic in ('mov','movw')
            and ins.operands[-1].type == 2 and ins.operands[-1].imm == key]
    if len(emit) != 1:
        raise ValueError('Boot-key emission is not unique')
    pins = []
    for site, reader, args in calls:
        pin = args.get('r0')
        if pin is None or pin >> 16 > 0xf or pin & 0xffff > 31:
            continue
        # The first comparison of the result, before any other call, is against 1,
        # and its BNE skips the emission.
        after = [ins for ins in code if site < ins.address < emit[0].address]
        n = next((n for n, ins in enumerate(after) if ins.mnemonic in ('cmp','bl')), None)
        if (n is not None and n + 1 < len(after) and after[n].mnemonic == 'cmp'
                and after[n].op_str == 'r0, #1' and after[n+1].mnemonic == 'bne'
                and after[n+1].operands[0].imm > emit[0].address):
            pins.append((reader, pin))
    if len(pins) != 1:
        raise ValueError('Boot-key producer lacks one pin read checked against 1')
    reader, pin = pins[0]
    bank, bit = pin >> 16, pin & 0xffff
    body = view.code(reader, 0x100)
    accessors = []
    for site, target, args in corpus.call_arguments(reader, view.size(reader)):
        index = args.get('r0')
        at = next(ins for ins in body if ins.address == site)
        shift = [ins for ins in body if ins.address < site and ins.mnemonic == 'lsr'
                 and ins.reg_name(ins.operands[0].reg) == 'r1' and ins.op_str.endswith(', #0x10')
                 and argument_register(corpus, body, ins, ins.operands[1].reg) == 'r0']
        tail = [ins for ins in body if ins.address > at.address][:3]
        if (index is not None and shift and len(tail) == 3
                and tail[0].mnemonic == 'uxth' and tail[1].mnemonic == 'lsr'
                and tail[1].op_str == f'r0, r0, {tail[0].reg_name(tail[0].operands[0].reg)}'
                and tail[2].mnemonic == 'and' and tail[2].op_str == 'r0, r0, #1'):
            accessors.append((target, index))
    if len(accessors) != 1:
        raise ValueError('Pin reader lacks one register read shifted by the pin bit')
    accessor, index = accessors[0]
    register, leaf = gpio_register(corpus, view, accessor, index, bank)
    check_register_load(corpus, leaf)
    return dict(producer=entry, register=register, bit=bit, required=1, additional_conditions=[],
                pin_reader=reader, register_accessor=accessor, register_index=index, bank=bank)


def gpio_register(corpus, view, accessor, index, bank):
    """The address the accessor reads for (index, bank), and its read helper."""
    code = view.code(accessor, 0x200)
    bounds = {ins.reg_name(ins.operands[0].reg): ins.operands[1].imm for ins in code[:6]
              if ins.mnemonic == 'cmp' and ins.operands[1].type == 2}
    table = next((ins for ins in code if ins.mnemonic == 'ldrls' and ins.op_str == 'pc, [pc, r0, lsl #2]'), None)
    if table is None or bounds.get('r0', -1) < index or bounds.get('r1', -1) < bank:
        raise ValueError('Register accessor lacks a bounded index jump table and bank check')
    case = corpus.words(table.address + 8 + 4*index, 1)[0]
    values = dict(r0=None, r1=bank)
    for ins in corpus.instructions(case, 0x20):
        ops = ins.operands
        name = lambda n: ins.reg_name(ops[n].reg)
        if ins.mnemonic == 'b':
            join = ops[0].imm
            break
        if ins.mnemonic == 'movw':
            values[name(0)] = ops[1].imm
        elif ins.mnemonic == 'movt' and values.get(name(0)) is not None:
            values[name(0)] = values[name(0)] & 0xffff | ops[1].imm << 16
        elif ins.mnemonic == 'lsl' and ins.op_str.startswith(f'{name(0)}, {name(1)}, #') and values.get(name(1)) is not None:
            # Capstone keeps an immediate LSL as a shifted register operand.
            values[name(0)] = values[name(1)] << ops[1].shift.value
        elif ins.mnemonic in ('add','sub') and values.get(name(1)) is not None:
            right = ops[2].imm if ops[2].type == 2 else values.get(name(2))
            if right is None:
                raise ValueError('Register accessor case uses an unknown operand')
            values[name(0)] = values[name(1)] + (right if ins.mnemonic == 'add' else -right)
        else:
            raise ValueError(f'Register accessor case has an unchecked {ins.mnemonic}')
    else:
        raise ValueError('Register accessor case does not join the read')
    register = values['r0'] & 0xffffffff if values['r0'] is not None else None
    if register is None or register < 0xf0000000 or register % 4:
        raise ValueError('Register accessor case does not form an MMIO address')
    joined = corpus.instructions(join, 0x10)
    if ([i.mnemonic for i in joined[:3]] != ['cmp','beq','bl'] or joined[0].op_str != 'r0, #0'):
        raise ValueError('Register accessor join does not read through one helper')
    return register, joined[2].operands[0].imm


def control_edges(code):
    edges = {}
    for ins in code:
        successors = [ins.address+4]
        if ins.mnemonic == 'b':
            successors = [ins.operands[0].imm]
        elif ins.mnemonic.startswith('b') and ins.mnemonic not in ('bl','blx','blr','bx'):
            successors.append(ins.operands[-1].imm)
        elif ins.mnemonic in ('cbz','cbnz','tbz','tbnz'):
            successors.append(ins.operands[-1].imm)
        elif (ins.mnemonic in ('ret','bx') or
              (ins.mnemonic.startswith(('pop','ldm')) and 'pc' in ins.op_str)):
            successors = []
        edges[ins.address] = successors
    return edges


def predecessors_of(code, targets):
    """Direct case-block paths to a call, bounded by architectural returns."""
    reverse = {}
    for pc,successors in control_edges(code).items():
        for successor in successors:
            reverse.setdefault(successor,set()).add(pc)
    pending, seen = list(targets), set()
    while pending:
        pc = pending.pop()
        if pc not in seen:
            seen.add(pc)
            pending.extend(reverse.get(pc,()))
    return seen


def audit_address_uses(corpus, code, load, calls):
    """Follow pointer aliases on every direct path to the memory helpers."""
    relevant = predecessors_of(code,calls)
    positions = {i.address:i for i in code}
    edges = control_edges(code)
    initial = corpus.register(load,load.operands[0].reg)
    pending,seen,reached = [(load.address+4,frozenset([initial]))],set(),set()
    while pending:
        pc,roots = pending.pop()
        if pc not in relevant or (pc,roots) in seen:
            continue
        seen.add((pc,roots))
        ins = positions[pc]
        if pc in calls:
            arg = 'x1' if corpus.arch == 'aarch64' else 'r1'
            if arg not in roots:
                raise ValueError('Memory helper loses the original target address')
            reached.add(pc)
            continue
        reads = {corpus.register(ins,r) for r in ins.regs_access()[0]} & roots
        origin = False
        if reads:
            if ins.mnemonic not in ('mov','cpy') or len(ins.operands) != 2 or ins.operands[1].type != 1:
                raise ValueError('Dispatcher tests or transforms the target address or an alias')
            origin = corpus.register(ins,ins.operands[1].reg) in roots
        after = set(roots) - {corpus.register(ins,r) for r in ins.regs_access()[1]}
        if origin:
            after.add(corpus.register(ins,ins.operands[0].reg))
        for successor in edges[pc]:
            pending.append((successor,frozenset(after)))
    if reached != set(calls):
        raise ValueError('Not every memory helper is reached from the address-field load')


def address_windows(c, code):
    """EXR Pro's start-address policy, matched exactly or not at all:

        add  rT, rA, #-alias        ; rT = start - alias
        cmn  rA, #-(limit+1)        ; start > limit ...
        cmnhi rT, #-(limit+1)       ; ... and start - alias > limit
        bhi  <result 2>

    accepts a start in [0, limit] or [alias, alias+limit]; the end of the
    copy is not checked. Ranges are {start, size} of permitted start addresses. Returns
    (start register, policy instruction addresses, the bhi, ranges) or None.
    """
    if c.arch != 'arm32':
        return None
    found = []
    for a, b, d, e in zip(code, code[1:], code[2:], code[3:]):
        if not (a.mnemonic == 'add' and b.mnemonic == 'cmn' and d.mnemonic == 'cmnhi' and e.mnemonic == 'bhi'):
            continue
        if (len(a.operands) != 3 or a.operands[2].type != 2 or b.operands[1].type != 2
                or d.operands[1].type != 2 or b.operands[1].imm != d.operands[1].imm):
            continue
        start, shifted = c.register(a, a.operands[1].reg), c.register(a, a.operands[0].reg)
        if c.register(b, b.operands[0].reg) != start or c.register(d, d.operands[0].reg) != shifted:
            continue
        limit = -b.operands[1].imm & 0xffffffff
        alias = -a.operands[2].imm & 0xffffffff
        if not 0 < limit < alias:
            continue
        found.append((start, {a.address, b.address, d.address}, e,
                      [dict(start=0, size=limit + 1), dict(start=alias, size=limit + 1)]))
    if len(found) > 1:
        raise ValueError('Byte copy has more than one start-address window test')
    return found[0] if found else None


def byte_copy(view, entry):
    c = view.c
    code = view.code(entry, 0x180)
    arg0 = 'x0' if c.arch == 'aarch64' else 'r0'
    calls = view.calls(entry)
    gates = [(site, target) for site, target in calls if view.args(site).get(arg0) == 0xf7]
    if len(gates) != 1:
        raise ValueError('Byte copy lacks one checked configuration-F7 call')
    window = address_windows(c, code)
    policy = window[1] if window else set()
    conditional = ('beq', 'bne', 'cbz', 'cbnz', 'b.hi', 'b.ne', 'b.eq') + (('bhi',) if window else ())
    branches = [ins for ins in code if ins.mnemonic in conditional and not (window and ins.address == window[2].address)]
    if len(branches) != 3:
        raise ValueError('Byte copy has additional or unsupported conditional checks')
    if not any(ins.mnemonic == 'mov' and ins.op_str in ('r0, #2', 'w0, #2') for ins in code):
        raise ValueError('Disabled byte copy lacks its result 2')
    roots = {('x' if c.arch == 'aarch64' else 'r') + str(n): (n, 0) for n in range(3)}
    accesses, count_tests = [], set()
    for ins in code:
        before = dict(roots)
        ops = ins.operands
        if ins.address in policy:
            # The window test reads the untransformed start address; its scratch result is no address.
            if ins.mnemonic == 'add' and roots.get(window[0]) != (1, 0):
                raise ValueError('Start-address window does not test the original address argument')
            for reg in ins.regs_access()[1]:
                roots.pop(c.register(ins, reg), None)
            continue
        if (ins.mnemonic == 'cbz' or ins.mnemonic == 'cmp' and ops[-1].type == 2 and ops[-1].imm == 0):
            if before.get(c.register(ins,ops[0].reg)) == (0,0):
                count_tests.add(ins.address)
        origin = None
        if ins.mnemonic in ('mov', 'cpy') and len(ops) == 2 and ops[1].type == 1:
            origin = roots.get(c.register(ins, ops[1].reg))
        elif (ins.mnemonic in ('add', 'sub') and len(ops) == 3
              and ops[1].type == 1 and ops[2].type == 2):
            source = roots.get(c.register(ins, ops[1].reg))
            if source is not None:
                origin = source[0], source[1] + ops[2].imm * (1 if ins.mnemonic == 'add' else -1)
        if ins.mnemonic in ('ldrb', 'strb') and ops[1].type == 3:
            source = before.get(c.register(ins, ops[1].mem.base))
            if source is None or source[1] + ops[1].mem.disp != 0:
                raise ValueError('Byte-loop address is transformed or has an unchecked displacement')
            accesses.append((ins.mnemonic, source[0]))
        # Source/target pointers may only be copied, predecremented by one
        # (ARM's paired preincrement), or used by the byte access. In
        # particular, masks, range tests, indirect policies and MMU operations
        # cannot hide behind a successful LDRB/STRB match.
        for reg in ins.regs_access()[0]:
            source = before.get(c.register(ins, reg))
            if source is not None and source[0] in (1, 2):
                if ins.mnemonic not in ('mov', 'cpy', 'sub', 'add', 'ldrb', 'strb', 'cmp'):
                    raise ValueError('Unsupported use of a byte-loop address')
        for reg in ins.regs_access()[1]:
            roots.pop(c.register(ins, reg), None)
        if ins.mnemonic == 'bl':
            for reg in ([f'r{n}' for n in range(4)] if c.arch == 'arm32' else [f'x{n}' for n in range(19)]):
                roots.pop(reg, None)
        if origin is not None:
            roots[c.register(ins, ops[0].reg)] = origin
    if accesses not in ([('ldrb', 1), ('strb', 2)], [('ldrb', 2), ('strb', 1)]):
        raise ValueError('Byte loop does not copy between the original address and payload arguments')
    load,store = [ins for ins in code if ins.mnemonic in ('ldrb','strb')]
    if load.operands[0].reg != store.operands[0].reg or store.address != load.address+4:
        raise ValueError('Byte loop does not store exactly the byte it just loaded')
    if c.arch == 'aarch64' and len(calls) != 1:
        raise ValueError('AArch64 byte loop calls an uninspected address-policy helper')
    if c.arch == 'aarch64':
        if ([ins.mnemonic for ins in branches] != ['cbz', 'cbz', 'b.hi']
                or branches[0].op_str.split(',')[0] != 'w0'):
            raise ValueError('Byte-loop conditions differ from F7/count/iteration checks')
        count = branches[1].op_str.split(',')[0]
        if branches[1].address not in count_tests:
            raise ValueError('Byte-loop zero-count branch does not test the original count')
        loop = next((i for i in code if i.address == branches[2].address - 4), None)
        if loop is None or loop.mnemonic != 'cmp' or loop.op_str.split(',')[0] != count:
            raise ValueError('Byte-loop backedge does not compare the remaining byte count')
        index = load.operands[1].mem.index
        increment = next((i for i in code if i.address == store.address+4),None)
        if (not index or store.operands[1].mem.index != index
                or c.register(loop,loop.operands[1].reg) != c.register(load,index)
                or branches[2].operands[-1].imm != load.address
                or increment is None or increment.mnemonic != 'add'
                or increment.operands[0].reg != index or increment.operands[1].reg != index
                or increment.operands[-1].type != 2 or increment.operands[-1].imm != 1):
            raise ValueError('Byte loop is not the original base plus a shared byte index')
        # Full instruction envelope, including return/error blocks. Unknown
        # instructions must be reviewed before absence-of-policy is asserted.
        if any(ins.mnemonic not in {'stp','mov','str','bl','and','cbz','ldrb','strb',
                                    'add','cmp','b.hi','ldp','ldr','ret','b'} for ins in code):
            raise ValueError('Unreviewed instruction in AArch64 byte-copy path')
    else:
        if [ins.mnemonic for ins in branches] != ['beq', 'beq', 'bhi' if window else 'bne']:
            raise ValueError('ARM byte-loop conditions differ from F7/count/iteration checks')
        compare = next(i for i in code if i.address == branches[0].address-4)
        if compare.mnemonic != 'cmp' or compare.op_str != 'r0, #0':
            raise ValueError('ARM byte-loop first branch is not the F7 result test')
        if branches[1].address-4 not in count_tests:
            raise ValueError('ARM byte-loop zero-count branch does not test the original count')
        if window:
            refused = next((i for i in code if i.address == window[2].operands[0].imm), None)
            if (refused is None or refused.op_str != 'r0, #2'
                    or not branches[0].address < window[2].address < branches[1].address
                    or branches[0].operands[0].imm != refused.address
                    or branches[2].operands[0].imm != load.address):
                raise ValueError('Start-address window does not refuse with the gate result before the copy')
    return dict(entry=entry, reader=gates[0][1], read=accesses[0][1] == 1,
                software_address_ranges=window[3] if window else [])


def memory_paths(corpus):
    def locate():
        view = inspect(corpus)
        candidates = set()
        for _, site, target in view.immediate_calls(0xf7):
            try:
                entry, _ = corpus.function_at(site)
                if view.size(entry) <= 0x180:
                    candidates.add(entry)
            except (ValueError, KeyError):
                continue
        copies = []
        for entry in candidates:
            try:
                copies.append(byte_copy(view, entry))
            except ValueError:
                pass
        reads = [copy for copy in copies if copy['read']]
        writes = [copy for copy in copies if not copy['read']]
        if (len(reads) != 1 or len(writes) != 1 or reads[0]['reader'] != writes[0]['reader']
                or reads[0]['software_address_ranges'] != writes[0]['software_address_ranges']):
            raise ValueError('No unique paired F7-gated read/write byte loops')
        read, write = reads[0]['entry'], writes[0]['entry']
        common = set(view.callers(read)) & set(view.callers(write))
        def dispatcher(entry):
            code = view.code(entry, 0x1000)
            calls = dict(view.calls(entry))
            starts = {}
            for operation, target in ((2, read), (3, write)):
                sites = [site for site, callee in calls.items() if callee == target]
                if len(sites) != 1:
                    raise ValueError('Dispatcher lacks one read/write call')
                selections = [b.operands[0].imm if b.mnemonic in ('beq','b.eq') else b.address+4 for a, b in zip(code, code[1:])
                              if a.mnemonic == 'cmp' and a.operands[-1].type == 2
                              and a.operands[-1].imm == operation and b.mnemonic in ('beq', 'b.eq','bne','b.ne')]
                if not any(start <= sites[0] < start + 0x40 for start in selections):
                    raise ValueError('Read/write call is not on the checked operation branch')
                starts[target] = next(start for start in selections if start <= sites[0] < start+0x40)
            # `sub rX, rC, #1; cmp rX, #N; bhi` tests the unsigned request
            # count minus one against N, so it admits N + 1 bytes. N is read
            # from the firmware here, never assumed: the same shape appears on
            # unrelated operation paths (the operation-5 check), and only the
            # predecessor filter below decides which bound governs the memory
            # operations.
            bounds = [(first.address, second.operands[-1].imm)
                      for first, second, third in zip(code, code[1:], code[2:])
                      if first.mnemonic == 'sub' and len(first.operands) == 3
                      and first.operands[-1].type == 2 and first.operands[-1].imm == 1
                      and second.mnemonic == 'cmp' and second.operands[-1].type == 2
                      and third.mnemonic in ('bhi', 'b.hi')
                      and first.operands[0].reg == second.operands[0].reg]
            if not bounds:
                raise ValueError('Unsigned count-minus-one bound is unresolved')
            # EXR Pro copies the request pointer first (cpy r2,r0) and loads the fields through
            # the copy, conditionally on the operation (ldreq). Only copies made before r0 is
            # written are request bases.
            bases = {'r0', 'x0'}
            for ins in code:
                if ins.mnemonic in ('mov', 'cpy') and len(ins.operands) == 2 and ins.operands[1].type == 1 \
                        and corpus.register(ins, ins.operands[1].reg) in bases:
                    bases.add(corpus.register(ins, ins.operands[0].reg)); continue
                if {corpus.register(ins, r) for r in ins.regs_access()[1]} & {'r0', 'x0'} or ins.group(1):
                    break
            conditional = ('ldr',) + (tuple('ldr'+cc for cc in ('eq','ne')) if corpus.arch == 'arm32' else ())
            loads = {ins.operands[-1].mem.disp: ins for ins in code
                     if ins.mnemonic in conditional and ins.operands[-1].type == 3
                     and corpus.register(ins, ins.operands[-1].mem.base) in bases}
            if not {16, 28, 32} <= set(loads):
                raise ValueError('Request operation/address/count fields are unresolved')
            if corpus.arch == 'aarch64' and not loads[28].reg_name(loads[28].operands[0].reg).startswith('w'):
                raise ValueError('Wire address is not the checked zero-extended 32-bit field')
            address_reg = corpus.register(loads[28], loads[28].operands[0].reg)
            count_reg = corpus.register(loads[32], loads[32].operands[0].reg)
            before_copy = predecessors_of(code, [s for s,t in calls.items() if t in (read,write)])
            positions = {ins.address: ins for ins in code}
            common = [(pc, limit) for pc, limit in bounds if pc in before_copy
                      and corpus.register(positions[pc], positions[pc].operands[1].reg) == count_reg]
            if not common:
                raise ValueError('Memory operations do not use the checked request count bound')
            for pc, _ in common:
                branch = positions[pc + 8]
                rejected = branch.operands[0].imm
                if (rejected not in positions or rejected in before_copy
                        or branch.address + 4 not in before_copy):
                    raise ValueError('Over-limit branch does not leave the memory-copy paths')
            if len({limit for _, limit in common}) != 1:
                raise ValueError('Memory operations carry conflicting request count bounds')
            bound_limit = common[0][1]
            if not 0 <= bound_limit <= 0xff:
                raise ValueError('Memory count bound exceeds the 256-byte request payload capacity')
            maximum_bytes = bound_limit + 1
            audit_address_uses(corpus,code,loads[28],[s for s,t in calls.items() if t in (read,write)])
            for ins in code:
                if ins.address in before_copy and address_reg in {corpus.register(ins,r) for r in ins.regs_access()[0]}:
                    if ins.mnemonic not in ('mov', 'cpy', 'stp', 'str', 'push'):
                        raise ValueError('Dispatcher tests or transforms the target address')
            for target in (read, write):
                site = next(site for site,callee in calls.items() if callee == target)
                aliases = {address_reg:'address',count_reg:'count'}
                for ins in code:
                    if not starts[target] <= ins.address < site:
                        continue
                    origin = None
                    if ins.mnemonic in ('mov','cpy') and ins.operands[1].type == 1:
                        origin = aliases.get(corpus.register(ins,ins.operands[1].reg))
                    for reg in ins.regs_access()[1]:
                        aliases.pop(corpus.register(ins,reg),None)
                    if origin is not None:
                        aliases[corpus.register(ins,ins.operands[0].reg)] = origin
                prefix = 'x' if corpus.arch == 'aarch64' else 'r'
                if aliases.get(prefix+'1') != 'address' or aliases.get(prefix+'0') != 'count':
                    raise ValueError('Byte-copy arguments are not the original address and count')
            constants = view.constants(entry)
            # 0x124 = 36 + 256 for reads, 0x11c for the rest. EXR Pro answers every
            # operation with 0x11c, so its read response carries 0x11c - 36 = 248 data bytes.
            if 0x11c not in constants:
                raise ValueError('Debug response lengths differ')
            read_response = 0x124 if 0x124 in constants else 0x11c
            roots = []
            for caller in view.callers(entry):
                values = view.constants(caller)
                if 0x200001 in values:
                    roots.append(caller)
            if len(roots) != 1:
                raise ValueError('Dispatcher lacks one checked command-0x200001 parent')
            root = roots[0]
            site = next(s for s,t in view.calls(root) if t == entry)
            request = view.args(site).get('x0' if corpus.arch == 'aarch64' else 'r0')
            if request is None:
                raise ValueError('Command root does not supply a checked request buffer')
            if any(address == request+28 for ins,address in corpus.load_references(root,view.size(root))):
                raise ValueError('Command root inspects the target-address field')
            return dict(dispatcher=entry, command_dispatcher=roots[0], read=read, write=write,
                        reader=reads[0]['reader'], count_checks=[pc for pc, _ in bounds],
                        maximum_bytes=maximum_bytes, read_response_bytes=read_response,
                        software_address_ranges=reads[0]['software_address_ranges'])
        return view.choose('usb_service_debug_dispatch', common, dispatcher)
    return corpus.cached('service memory paths', locate)


def memory_fact(corpus, operation):
    path = memory_paths(corpus)
    # The request-count bound is the firmware's own checked comparison, so the
    # byte limits follow the image instead of a constant. `response_bytes` (and
    # `response_data_offset`) stay declared internal metadata copied from the
    # dispatcher's reply-extent stores: they are not a runtime wire length and
    # are not an input to any owned-runtime profile.
    value = dict(command=0x200001, operation=operation, command_dispatcher=path['command_dispatcher'],
                 dispatcher=path['dispatcher'], handler=path['read' if operation == 2 else 'write'],
                 request=dict(operation_offset=16, address_offset=28, size_offset=32, payload_offset=36),
                 address_bits=32, address_space='cpu-virtual', alignment_bytes=1,
                 minimum_bytes=1, maximum_bytes=path['maximum_bytes'],
                 software_address_ranges=path['software_address_ranges'],
                 debug_gate=dict(configuration_key=247, condition='nonzero'),
                 uses_mmu_bypass=False)
    if operation == 2:
        response = path['read_response_bytes']
        value.update(response_data_offset=36, response_bytes=response,
                     maximum_bytes=min(path['maximum_bytes'], response-36))
    else:
        value.update(code_region_exclusion=False, response_bytes=284)
        value['software_permitted_code_bases'] = [int(stream['base'],0)
            for stream in corpus.entry['unpack']['streams']
            if stream.get('executable') and int(stream['base'],0) < 2**32]
    return fact(value, 'service_session.memory_read' if operation == 2 else 'service_session.memory_write')


def memory_read(corpus):
    return memory_fact(corpus, 2)


def memory_write(corpus):
    return memory_fact(corpus, 3)


def unchanged_aarch64_keys(view, entry, keys):
    """Constant propagation on the remapper's out-of-range return paths.

    No calls, memory values or architectural state are evaluated. A key that
    enters an unknown block is rejected, rather than calling its helper.
    """
    c = view.c
    code = {ins.address:ins for ins in view.code(entry,0x200)}
    for key in keys:
        known, flags, seen, pc = {'x0':key}, None, set(), entry
        while pc not in seen:
            seen.add(pc)
            ins = code[pc]; ops = ins.operands
            before = dict(known)
            def value(operand):
                if operand.type == 2:
                    return operand.imm << operand.shift.value
                return before.get(c.register(ins,operand.reg))
            result = None
            if ins.mnemonic in ('mov','movz'):
                result = value(ops[1])
            elif ins.mnemonic == 'movk':
                old = before.get(c.register(ins,ops[0].reg))
                if old is not None:
                    result = (old & ~(0xffff << ops[1].shift.value)) | value(ops[1])
            elif ins.mnemonic in ('add','sub'):
                a,b = value(ops[1]),value(ops[2])
                if a is not None and b is not None:
                    result = a+b if ins.mnemonic == 'add' else a-b
            elif ins.mnemonic == 'cmp':
                a,b = value(ops[0]),value(ops[1])
                if a is None or b is None:
                    raise ValueError('Configuration remap comparison is not constant for the requested key')
                flags = a & 0xffffffff,b & 0xffffffff
            elif ins.mnemonic.startswith('b.'):
                if flags is None or ins.mnemonic not in ('b.ls','b.hi','b.eq','b.ne'):
                    raise ValueError('Unsupported configuration remap branch')
                a,b = flags
                take = {'b.ls':a<=b,'b.hi':a>b,'b.eq':a==b,'b.ne':a!=b}[ins.mnemonic]
                pc = ops[0].imm if take else pc+4
                continue
            elif ins.mnemonic == 'ret':
                if before.get('x0') != key:
                    raise ValueError('Configuration key is remapped')
                break
            elif ins.mnemonic not in ('stp','str','ldp','ldr'):
                raise ValueError('Configuration key reaches an unreviewed remap block')
            for reg in ins.regs_access()[1]:
                known.pop(c.register(ins,reg),None)
            if result is not None:
                known[c.register(ins,ops[0].reg)] = result & (0xffffffff if ins.reg_name(ops[0].reg).startswith('w') else 0xffffffffffffffff)
            pc += 4
        else:
            raise ValueError('Configuration remap path loops')


def debug_enable(corpus):
    """Recover the cfg RAM byte setter and its bounded service callback."""
    view = inspect(corpus)
    reader = memory_paths(corpus)['reader']
    remaps = view.calls(reader)
    if len(remaps) != 1:
        raise ValueError('Configuration reader does not have one key remapper')
    remapper = remaps[0][1]
    from .usb_normal_identity import unchanged_keys
    if corpus.arch == 'arm32':
        unchanged_keys(corpus,remapper,[0xa3,0xf7])
    else:
        unchanged_aarch64_keys(view,remapper,[0xa3,0xf7])
    reader_cells = {address for ins,address in corpus.load_references(reader,view.size(reader))}
    setters = []
    for entry in view.callers(remapper):
        if view.size(entry) > 0x80:
            continue
        code = view.code(entry)
        cells = {address for ins,address in corpus.load_references(entry,view.size(entry))}
        if (view.calls(entry) == [(site,remapper) for site,_ in view.calls(entry)]
                and len(view.calls(entry)) == 1 and reader_cells & cells
                and sum(ins.mnemonic == 'strb' for ins in code) == 1
                and not any(ins.mnemonic.startswith(('b.','cb','tb')) or ins.mnemonic in ('beq','bne','bhi','bls') for ins in code)):
            try:
                verify_ram_setter(view,entry,remapper,reader_cells & cells)
            except ValueError:
                continue
            setters.append(entry)
    if len(setters) != 1:
        raise ValueError('No unique RAM-only configuration byte setter')
    setter = setters[0]
    candidates = [entry for entry in view.callers(setter) if view.size(entry) < 0x200]
    def callback(entry):
        calls = view.calls(entry)
        writes = [site for site,target in calls if target == setter]
        code = view.code(entry)
        special = [(compare,branch) for compare,branch in zip(code,code[1:])
                   if compare.mnemonic == 'cmp' and compare.operands[-1].type == 2
                   and compare.operands[-1].imm == 0x80 and branch.mnemonic in ('bne','b.ne','beq','b.eq')]
        if len(writes) != 1 or len(special) != 1:
            raise ValueError('Not the service callback with the offset-80 special case')
        compare, branch = special[0]
        earlier = [ins for ins in code if ins.address < branch.address]
        if sum(ins.group(1) and ins.mnemonic not in ('b','bx','bl','blx','blr') for ins in earlier) != 4:
            raise ValueError('Configuration callback has additional pre-App80 conditions')
        prefix = 'x' if corpus.arch == 'aarch64' else 'r'
        # Either (offset - 1) + count or (count - 1) + offset; X-Processor Pro
        # subtracts from the count and adds a saved copy of the offset.
        spans = [(a,b) for a,b in zip(code,code[1:])
                 if a.mnemonic == 'sub' and len(a.operands) == 3 and a.operands[1].type == 1
                 and a.operands[-1].type == 2 and a.operands[-1].imm == 1
                 and b.mnemonic == 'add' and b.operands[-1].type == 1
                 and a.operands[0].reg == b.operands[0].reg == b.operands[1].reg
                 and {argument_register(corpus,code,a,a.operands[1].reg),
                      argument_register(corpus,code,b,b.operands[-1].reg)} == {prefix+'1',prefix+'2'}]
        if not spans and corpus.arch == 'arm32':
            spans = spilled_argument_spans(code)
        if len(spans) != 1:
            raise ValueError('Configuration callback lacks its checked offset-1+count span')
        end_register = corpus.register(spans[0][0],spans[0][0].operands[0].reg)
        flow = {ins.address:before for ins,before,after in corpus.dataflow(entry,view.size(entry))}
        bounds = []
        for ins,jump in zip(code,code[1:]):
            if (spans[0][1].address < ins.address < spans[0][1].address+20 and ins.mnemonic == 'cmp'
                    and corpus.register(ins,ins.operands[0].reg) == end_register
                    and jump.mnemonic in ('bhi','bcs','bhs','b.hi')):
                operand = ins.operands[-1]
                limit = (operand.imm << operand.shift.value if operand.type == 2 else
                         flow[ins.address].get(corpus.register(ins,operand.reg),(0,))[0])
                bounds.append(limit + (jump.mnemonic in ('bhi','b.hi')))
        if len(bounds) != 1 or bounds[0] <= 0xf7:
            raise ValueError('Configuration callback does not admit the F7 byte span')
        if any(ins.mnemonic in ('str','strb','strh') and ins.operands[-1].type == 3
               and ins.reg_name(ins.operands[-1].mem.base) not in ('sp','fp','r11') for ins in code):
            raise ValueError('Configuration callback has an additional non-stack store')
        if any(target != setter for site,target in calls if site < branch.address):
            raise ValueError('Configuration callback has an additional pre-special-case call')
        if not writes[0] < compare.address:
            raise ValueError('Offset-80 branch does not bypass the remaining calls')
        bypass = branch.operands[0].imm if branch.mnemonic in ('bne','b.ne') else branch.address+4
        epilogue = [ins for ins in code if bypass <= ins.address < bypass+24]
        end = next((n for n,ins in enumerate(epilogue) if ins.mnemonic == 'ret'
                    or ins.mnemonic.startswith(('pop','ldm')) and 'pc' in ins.op_str),None)
        if ((end is None or any(ins.mnemonic not in ('mov','pop','ldr','ldp','add') for ins in epilogue[:end]))
                and not spilled_direct_return(code,bypass)):
            raise ValueError('Non-80 callback path is not a direct return')
        # A referenced ROM table, first slot writer and second slot reader,
        # distinguishes this callback from unrelated per-byte setters.
        tables = list(view.patterns(struct.pack('<Q' if corpus.pointer_size == 8 else '<I',entry)))
        tables = [table for table in tables if view.incoming(table)]
        if len(tables) != 1:
            raise ValueError('Service callback table is not uniquely referenced')
        return dict(command=0x1a0002, operation=3, memory_bank=1,
                    page=0, offset=0xf7, size=1, enabled_value=1,
                    callback=entry, callback_template=tables[0], setter=setter, reader=reader,
                    configuration_span_limit=bounds[0],
                    key_remapper=remapper, requires_f7=False,
                    effect='active-configuration-ram', persists=False,
                    save_required_for_persistence=True)
    return fact(view.choose('usb_service_configuration_write',candidates,callback),
                'service_session.debug_enable')


FRAME_REGISTERS = ('fp','r11')


def frame_slot(ins, mnemonic):
    """The frame offset that `mnemonic rN,[fp,#offset]` addresses, else None."""
    if ins.mnemonic != mnemonic or len(ins.operands) != 2 or ins.operands[1].type != 3:
        return None
    memory = ins.operands[1].mem
    return memory.disp if ins.reg_name(memory.base) in FRAME_REGISTERS and not memory.index else None


def spilled_argument_spans(code):
    """(count - 1) + offset where unoptimized code keeps r1 and r2 in frame slots.

    X-H1 2.15 0x17d57d8 stores r0..r3 on entry, then reloads the count, subtracts
    one and adds the reloaded offset. The slots must hold only those arguments.
    """
    slots = {}
    for ins in code:
        slot = frame_slot(ins,'str')
        if slot is None:
            if ins.group(1) or ins.mnemonic == 'ldr':
                break
            continue
        slots.setdefault(slot,ins.reg_name(ins.operands[0].reg))
    offset_slots = [slot for slot,name in slots.items() if name == 'r1']
    count_slots = [slot for slot,name in slots.items() if name == 'r2']
    if len(offset_slots) != 1 or len(count_slots) != 1:
        return []
    if sum(frame_slot(ins,'str') in (offset_slots[0],count_slots[0]) for ins in code) != 2:
        return []
    spans = []
    for n,sub in enumerate(code):
        if (n == 0 or sub.mnemonic != 'sub' or len(sub.operands) != 3 or sub.operands[-1].type != 2
                or sub.operands[-1].imm != 1 or sub.operands[0].reg != sub.operands[1].reg
                or frame_slot(code[n-1],'ldr') != count_slots[0]
                or code[n-1].operands[0].reg != sub.operands[0].reg):
            continue
        for m in range(n+1,min(n+6,len(code))):
            add = code[m]
            if (add.mnemonic == 'add' and len(add.operands) == 3 and add.operands[-1].type == 1
                    and add.operands[0].reg == add.operands[1].reg == sub.operands[0].reg
                    and frame_slot(code[m-1],'ldr') == offset_slots[0]
                    and code[m-1].operands[0].reg == add.operands[-1].reg):
                spans.append((sub,add))
                break
    return spans


def spilled_direct_return(code, start):
    """Follow a path that sets a frame-held result, branches and returns, with no call."""
    at = {ins.address:ins for ins in code}
    pc = start
    for _ in range(12):
        ins = at.get(pc)
        if ins is None:
            return False
        if ins.mnemonic.startswith(('pop','ldm')) and 'pc' in ins.op_str:
            return True
        if ins.mnemonic == 'b':
            pc = ins.operands[0].imm
            continue
        if (ins.mnemonic not in ('mov','ldr','str','sub')
                or ins.mnemonic in ('ldr','str') and frame_slot(ins,ins.mnemonic) is None):
            return False
        pc += ins.size
    return False


def argument_register(corpus, code, at, register):
    """The argument register whose entry value `register` still holds at `at`,
    following plain register copies in straight-line order; else None."""
    prefix = 'x' if corpus.arch == 'aarch64' else 'r'
    held = {prefix+str(n): prefix+str(n) for n in range(4)}
    # A call keeps only copies in callee-saved registers.
    saved = {f'x{n}' for n in range(19,29)} if prefix == 'x' else {f'r{n}' for n in range(4,12)}
    for ins in code:
        if ins.address >= at.address:
            break
        ops = ins.operands
        source = (held.get(corpus.register(ins,ops[1].reg))
                  if ins.mnemonic in ('mov','cpy') and len(ops) == 2 and ops[1].type == 1 else None)
        for reg in ins.regs_access()[1]:
            held.pop(corpus.register(ins,reg),None)
        if ins.mnemonic in ('bl','blx','blr'):
            held = {r: a for r, a in held.items() if r in saved}
        if source is not None:
            held[corpus.register(ins,ops[0].reg)] = source
    return held.get(corpus.register(at,register))


def verify_ram_setter(view,entry,remapper,cells):
    c = view.c
    prefix = 'x' if c.arch == 'aarch64' else 'r'
    roots = {prefix+'0':'key',prefix+'1':'byte'}
    loads = {ins.address:address for ins,address in c.load_references(entry,view.size(entry))}
    stored = False
    for ins in view.code(entry):
        before = dict(roots); ops = ins.operands; origin = None
        if ins.mnemonic in ('mov','cpy') and len(ops) == 2 and ops[1].type == 1:
            origin = before.get(c.register(ins,ops[1].reg))
        elif ins.mnemonic == 'and' and ops[-1].type == 2 and ops[-1].imm == 255:
            origin = before.get(c.register(ins,ops[1].reg))
        elif ins.mnemonic == 'ldr' and loads.get(ins.address) in cells:
            origin = 'cfg-base'
        elif ins.mnemonic == 'bl':
            if ins.operands[0].imm != remapper or before.get(prefix+'0') != 'key':
                raise ValueError('Setter changes its key before remapping')
        elif ins.mnemonic == 'strb':
            mem = ops[-1].mem
            if (before.get(c.register(ins,ops[0].reg)) != 'byte'
                    or before.get(c.register(ins,mem.base)) != 'cfg-base'
                    or before.get(c.register(ins,mem.index)) != 'key' or mem.disp != 0):
                raise ValueError('Setter does not store the supplied byte at cfg-base + key')
            stored = True
        for reg in ins.regs_access()[1]:
            roots.pop(c.register(ins,reg),None)
        if ins.mnemonic == 'bl':
            for n in range(19 if c.arch == 'aarch64' else 4):
                roots.pop(prefix+str(n),None)
            roots[prefix+'0'] = 'key'
        if origin is not None:
            roots[c.register(ins,ops[0].reg)] = origin
    if not stored:
        raise ValueError('Setter has no checked byte store')


def service_exit(corpus):
    view = inspect(corpus)
    reader = memory_paths(corpus)['reader']
    candidates = set()
    for _,site,target in view.immediate_calls(0xa3):
        if target == reader:
            try:
                entry,_ = corpus.function_at(site)
                if view.size(entry) <= 0x400:
                    candidates.add(entry)
            except ValueError:
                pass
    def reset(entry):
        code = view.code(entry)
        sites = [site for site,target in view.calls(entry)
                 if target == reader and view.args(site).get('x0' if corpus.arch == 'aarch64' else 'r0') == 0xa3]
        if len(sites) != 1:
            raise ValueError('Reset lacks one A3 guard read')
        guard = sites[0]
        following = [ins for ins in code if guard < ins.address <= guard+12]
        if corpus.arch == 'aarch64':
            branches = [ins for ins in following if ins.mnemonic == 'cbnz' and ins.op_str.startswith('w0,')]
            bypass = 'nonzero'
        else:
            branches = [branch for compare,branch in zip(following,following[1:])
                        if compare.mnemonic == 'cmp' and compare.op_str == 'r0, #1' and branch.mnemonic == 'beq']
            bypass = 'equals-1'
            nonzero = [branch for compare,branch in zip(following,following[1:])
                       if compare.mnemonic == 'cmp' and compare.op_str == 'r0, #0' and branch.mnemonic == 'bne']
            if nonzero:
                branches,bypass = nonzero,'nonzero'
        if len(branches) != 1:
            raise ValueError('Reset A3 branch is not the known comparison')
        branch = branches[0]
        end = next((ins.address for ins in code if ins.address > branch.address and ins.mnemonic == 'b'),
                   branch.operands[-1].imm)
        body_calls = [(site,target) for site,target in view.calls(entry)
                      if branch.address < site < end]
        if len(body_calls) != 3 or view.args(body_calls[0][0]).get('x0' if corpus.arch == 'aarch64' else 'r0') != 1:
            raise ValueError('A3 does not guard the three operation-1 defaults calls')
        completions = []
        for caller in view.callers(entry):
            if view.size(caller) > 0x60:
                continue
            calls = view.calls(caller)
            if len(calls) == 2 and calls[0][1] == entry and view.args(calls[0][0]).get('x0' if corpus.arch == 'aarch64' else 'r0') == 1:
                completions.append(caller)
        if len(completions) != 1:
            raise ValueError('No unique operation-1 teardown completion')
        completion = completions[0]
        slots = list(view.patterns(struct.pack('<Q' if corpus.pointer_size == 8 else '<I',completion)))
        if len(slots) != 1:
            raise ValueError('Teardown completion is not in one action table')
        link = None
        if corpus.arch == 'arm32':
            # The UI message whose system input runs this completion (table-driven machines).
            from .state_machines import jig_deinit_link
            try:
                link = jig_deinit_link(corpus, completion, slots[0])
            except ValueError as error:
                corpus.diagnostics.append(dict(locator='service_exit.jig_deinit_link', rejected=str(error)))
        return dict(completion=completion, action_slot=slots[0], reset=entry, operation=1,
                    guard_key=0xa3, skip_defaults_when=bypass,
                    defaults_loader=body_calls[0][1], settings_append=body_calls[1][1],
                    peripheral_reset=body_calls[2][1],
                    physical_power_off_validated=False,
                    jig_deinit_link=link)
    return fact(view.choose('profile_reset_modes',candidates,reset),'service_session.service_exit')
