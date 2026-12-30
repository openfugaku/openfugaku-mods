"""Graded stock-name candidates and exact-base, byte-checked data references.

This stage never executes firmware or publishes facts. Every corpus function
grade is a build input; only a strict mod walkthrough establishes working
behavior. Pointer evidence does not establish object size, layout, lifetime
or hardware behavior.
"""
from bisect import bisect_right
from collections import Counter, OrderedDict, defaultdict
import csv
from difflib import SequenceMatcher
import hashlib
import json
import os
from pathlib import Path
import re

from capstone import Cs, CS_GRP_CALL, CS_GRP_JUMP, CS_GRP_RET
from capstone.arm import ARM_SFT_INVALID, ARM_SFT_LSL

from tools import firmware_registry as registry
from .corpus import CachedQueries, CommittedFamilies, Corpus
from .menu_layout import materialized

GRADES = ('identical', 'same-code', 'call-site', 'weak')
CODE_CACHE_WORDS = 8192
CODE_DECODE_CHUNK_BYTES = 4096
# Stock input setters log one `$INPUT eMode<Name>` trace each. Neighbouring
# setters share code shape, so a shifted field layout pairs them by shape alone.
INPUT_SETTER = 'ui_input_set_'
INPUT_LOG = b'\t$INPUT '
INPUT_LOG_BYTES = 256


def _skip_to_next_code_word(code, code_size, offset, user_data):
    """Skip only the remainder of an undecodable four-byte code window."""
    return min(4 - offset % 4, code_size - offset)


def control_transfer(instruction):
    return (any(instruction.group(g) for g in (CS_GRP_CALL, CS_GRP_JUMP, CS_GRP_RET))
            or any(instruction.reg_name(r) == 'pc' for r in instruction.regs_access()[1]))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def canonical(address, alias):
    """The finite RAM alias never includes SRAM or MMIO at the top of A32."""
    return address-alias if alias and alias <= address < alias*2 else address


def reference_symbols():
    # The maintained reference names are inputs, never a target address table.
    from ..mod_target import decomp_tools
    mod, _, _, _ = decomp_tools()
    return mod.build.read_symbols('app')


REFERENCE_FIRMWARE = 'x70-110'


def require_reference_firmware(families):
    """Refuse an index without the reference body before it resolves nothing.

    Every source-side query is keyed on the reference firmware, and a narrowed
    index silently drops a firmware it does not hold, which turns one missing
    input into an empty witness for every name. Name the missing input instead.
    """
    if isinstance(families, CommittedFamilies):
        if families.has_firmware(REFERENCE_FIRMWARE):
            return
        raise ValueError(
            f'the committed function-bound slices have no {REFERENCE_FIRMWARE} to resolve against; '
            'a committed reference slice is required before locating mod symbols')
    stats = getattr(families, 'stats', None)
    if not callable(stats):
        raise TypeError('reference firmware validation requires committed bounds or a native corpus index')
    inventory = stats()
    if not isinstance(inventory, dict) or not isinstance(inventory.get('firmwares'), dict):
        raise TypeError('native corpus index stats must include a firmware inventory')
    indexed = inventory['firmwares']
    if REFERENCE_FIRMWARE in indexed:
        return
    known = ', '.join(sorted(indexed)) or 'none'
    command = ("python -c \"from tools import corpus; "
               f"corpus.ensure_index(firmwares={{'{REFERENCE_FIRMWARE}'}})\"")
    raise ValueError(f'the corpus index has no {REFERENCE_FIRMWARE} to resolve against '
                     f'({len(indexed)} firmwares indexed: {known}); add it with '
                     f'{command} before locating mod symbols')


class Resolver:
    def __init__(self, target, *, index=None, reviewed=(), evidence=None):
        self.target = target
        self.index = index if index is not None else target.families
        self.source = Corpus('x70-110', families=self.index, index_path=target.index_path)
        self.source_alias = registry.number(self.source.entry['cpu']['uncached_alias'])
        self.target_alias = registry.number(target.entry['cpu']['uncached_alias'])
        # A target without an uncached alias has no alias-derived hardware boundary
        # and no alias offset to add back.
        self.target_hardware_floor = self.target_alias*2 if self.target_alias else None
        self._features, self._views, self._pointers = {}, {}, {}
        self._code, self._code_words = OrderedDict(), 0
        self._candidates, self._signatures = {}, {}
        self._regions = None
        self.reviewed_pairs = {int(row['x70_address'], 0): row for row in reviewed}
        # Independent binding evidence (binding_evidence.py), by X70 name.
        self.binding_evidence = dict(evidence or {})

    def features(self, member):
        key = member['id']
        if key not in self._features:
            self._features[key] = self.index.features(key)
        return self._features[key]

    def view(self, member):
        key = member['key']
        identity = key['firmware'], key['unit']
        if identity not in self._views:
            root = self.source if key['firmware'] == self.source.entry['id'] else self.target
            self._views[identity] = root.in_unit(key['unit'])
        return self._views[identity]

    def code(self, member):
        key = member['id']
        if key in self._code:
            self._code.move_to_end(key)
            return self._code[key]
        ranges = self.features(member)['ranges']
        code = self._decode_ranges(member, ranges)
        # Detailed Capstone objects retain native allocations. A single name
        # can nominate many functions, so name batching cannot bound this cache.
        # Eviction changes only reuse: every comparison still sees all bytes.
        while self._code and self._code_words + len(code) > CODE_CACHE_WORDS:
            self._code_words -= len(self._code.popitem(last=False)[1])
        if len(code) <= CODE_CACHE_WORDS:
            self._code[key] = code
            self._code_words += len(code)
        return code

    def _decoder(self, member):
        view = self.view(member)
        decoder = Cs(view.decoder.arch, view.decoder.mode)
        decoder.detail = True
        if view.decoder.syntax is not None:
            decoder.syntax = view.decoder.syntax
        decoder.skipdata_setup = ('.word', _skip_to_next_code_word, None)
        decoder.skipdata = True
        return view, decoder

    def _decode_ranges(self, member, ranges):
        view, decoder = self._decoder(member)
        code = []
        for lo, hi in ranges:
            for start in range(lo, hi, CODE_DECODE_CHUNK_BYTES):
                size = min(CODE_DECODE_CHUNK_BYTES, hi - start)
                try:
                    data = view.read(start, size)
                except ValueError:
                    # A function range can cross adjacent mapped regions even
                    # when each original four-byte read was independently valid.
                    # Preserve that case's exact read/decode behavior.
                    code.extend(i for address in range(start, start + size, 4)
                                for i in view.instructions(address, min(4, hi - address)))
                    continue
                code.extend(i for i in decoder.disasm(data, start) if i.id != 0)
        return code

    def _code_window(self, member, lo, hi):
        """Decode only original body-word windows intersecting [lo, hi)."""
        key = member['id']
        cached = self._code.get(key)
        if cached is not None:
            self._code.move_to_end(key)
            return [i for i in cached if lo <= i.address < hi]

        windows = []
        for body_lo, body_hi in self.features(member)['ranges']:
            start = max(lo, body_lo)
            end = min(hi, body_hi)
            if start >= end:
                continue
            start = body_lo + (start - body_lo) // 4 * 4
            end = min(body_hi, body_lo + (end - body_lo + 3) // 4 * 4)
            windows.append((start, end))
        return self._decode_ranges(member, windows)

    def pin(self, member):
        view = self.view(member)
        ranges = self.features(member)['ranges']
        raw = b''.join(view.read(lo, hi-lo) for lo, hi in ranges)
        return dict(**member['key'], ranges=ranges, sha256=digest(raw))

    def direct_calls(self, member):
        """Decode indexed calls at their token positions, including range separators."""
        sites = []
        for lo, hi in self.features(member)['ranges']:
            sites.extend(range(lo, hi, 4))
            sites.append(None)
        view = self.view(member)
        result = []
        for token, target in self.features(member)['calls']:
            if not 0 <= token < len(sites) or sites[token] is None:
                raise ValueError('Indexed call token escapes its function body')
            site = sites[token]
            code = view.instructions(site, 4)
            if (len(code) != 1 or not code[0].group(CS_GRP_CALL)
                    or len(code[0].operands) != 1 or code[0].operands[0].type != 2
                    or code[0].operands[0].imm != target):
                raise ValueError('Indexed direct call disagrees with instruction bytes')
            result.append(dict(site=site, offset=site-member['key']['address'], target=target))
        return result

    def reviewed(self, member):
        """A reviewed pair is the only candidate; both pinned bodies must still match."""
        key = member['key']
        if key['firmware'] != self.source.entry['id'] or key['unit'] != 'main':
            return None
        row = self.reviewed_pairs.get(key['address'])
        if row is None:
            return None
        hits = self.index.find(firmware=self.target.entry['id'], unit=row['other_unit'] or 'main',
                               address=int(row['other_address'], 0))
        if (len(hits) != 1 or self.pin(member)['sha256'] != row['x70_sha256']
                or self.pin(hits[0])['sha256'] != row['other_sha256']):
            raise ValueError(row['name'] + ': reviewed pair differs from the indexed bodies')
        return dict(member=hits[0], grade='call-site', origin='review')

    def candidates(self, member, name=None):
        identity = member['id'], name
        if identity in self._candidates:
            return self._candidates[identity]
        key = member['key']
        found = {}
        for p in self.index.pairs_for(member['id'], self.target.entry['id']):
            other = p['other']
            hits = self.index.find(firmware=other['firmware'], unit=other['unit'], address=other['address'])
            if len(hits) == 1:
                found[hits[0]['id']] = dict(member=hits[0], grade=p['grade'], origin='pair')
        if name:
            for hit in self.index.find(name, firmware=self.target.entry['id']):
                grades = [d['grade'] for d in hit.get('name_donors', [])
                          if all(d[k] == key[k] for k in ('firmware', 'unit', 'address'))]
                if grades:
                    found.setdefault(hit['id'], dict(member=hit, grade=min(grades, key=GRADES.index), origin='name'))
        for hit in self.index.candidates(member['id'], self.target.entry['id']):
            found.setdefault(hit['function']['id'], dict(member=hit['function'], grade=hit['grade'],
                                                        origin=','.join(hit['origins'])))
        if self.target.entry['id'] == self.source.entry['id']:
            found[member['id']] = dict(member=member, grade='identical', origin='self')
        result = list(found.values())
        reviewed = self.reviewed(member)
        if reviewed is not None:
            # Keep a stronger index grade when the index agrees with the review.
            grades = [c['grade'] for c in result if c['member']['id'] == reviewed['member']['id']
                      and c['grade'] in GRADES] + [reviewed['grade']]
            result = [dict(reviewed, grade=min(grades, key=GRADES.index))]
        result = self.apply_binding_evidence(name, key, result)
        self._candidates[identity] = result
        return result

    def refuse_contradicted(self, name, row):
        """Refuse a function row, from any locator, that its binding evidence contradicts."""
        evidence = self.binding_evidence.get(name)
        if (evidence is not None and evidence['verdict'] == 'contradicted'
                and row.get('kind') == 'function'
                and (row.get('address'), row.get('unit', 'main'))
                == (int(evidence['other_address'], 0), evidence['other_unit'])):
            raise ValueError(f"{name}: binding evidence contradicts {row['address']:#x}: "
                             + '; '.join(evidence['signals']))

    def apply_binding_evidence(self, name, key, result):
        """A confirmed evidence row raises its candidate to call-site and records the signals;
        a contradicted row removes its candidate. Rows pin both addresses and the target unit."""
        row = self.binding_evidence.get(name) if name else None
        if (row is None or key['firmware'] != self.source.entry['id']
                or int(row['x70_address'], 0) != key['address']):
            return result
        address, unit = int(row['other_address'], 0), row['other_unit']
        updated = []
        for candidate in result:
            member = candidate['member']['key']
            if (member['address'], member['unit']) != (address, unit):
                updated.append(candidate)
            elif row['verdict'] == 'confirmed':
                grade = min(candidate['grade'], 'call-site', key=GRADES.index)
                updated.append(dict(candidate, grade=grade, binding_evidence=list(row['signals'])))
            elif row['verdict'] != 'contradicted':
                updated.append(candidate)
        return updated

    def pointers(self, member):
        if member['id'] in self._pointers:
            return self._pointers[member['id']]
        code, view = self.code(member), self.view(member)
        addresses = [ins.address for ins in code]
        transfers = {ins.address for ins in code if control_transfer(ins)}
        transfer_sites = sorted(transfers)
        # The shared decoder recognizes spelling/predicates. A reference
        # witness also needs one uninterrupted construction: calls may clobber
        # the low register, and a branch need not reach the high instruction.
        result = []
        for pointer in materialized(code):
            sites = pointer['sites']
            next_transfer = bisect_right(transfer_sites, sites[0])
            if next_transfer == len(transfer_sites) or transfer_sites[next_transfer] >= sites[-1]:
                result.append(pointer)
        for ins in code:
            ops = ins.operands
            if (re.fullmatch(r'ldr(?:eq|ne|hs|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le)?', ins.mnemonic)
                    and len(ops) == 2 and ops[1].type == 3):
                mem = ops[1].mem
                if ins.reg_name(mem.base) == 'pc' and not mem.index:
                    pool = ins.address+8+mem.disp
                    result.append(dict(value=view.words(pool, 1)[0], register=ins.reg_name(ops[0].reg),
                        condition=ins.mnemonic[3:], sites=[ins.address], pool=pool))
        for item in result:
            item['consumer'] = None
            derived = {item['register']}
            site = item['sites'][-1]
            start = bisect_right(addresses, site)
            stop = bisect_right(addresses, site + 256, lo=start)
            for ins in code[start:stop]:
                if any(o.type == 3 and ins.reg_name(o.mem.base) in derived for o in ins.operands):
                    item['consumer'] = ins.address
                    break
                aliases = set()
                if ins.mnemonic in ('add', 'sub', 'mov') and len(ins.operands) >= 2:
                    if (ins.operands[1].type == 1 and ins.reg_name(ins.operands[1].reg) in derived
                            and all(o.type == 2 for o in ins.operands[2:])):
                        aliases.add(ins.reg_name(ins.operands[0].reg))
                derived.difference_update(ins.reg_name(r) for r in ins.regs_access()[1])
                derived.update(aliases)
                if not derived or ins.address in transfers:
                    break
        # Effective accesses can name an exact field or a split base+index.
        # Keep their actual arithmetic; this is not a nearby-address guess.
        known = {}
        completed = {p['sites'][-1]: p for p in result}
        for ins in code:
            ops = ins.operands
            for op in ops:
                if op.type != 3 or ins.reg_name(op.mem.base) == 'pc':
                    continue
                base = known.get(ins.reg_name(op.mem.base))
                index = known.get(ins.reg_name(op.mem.index)) if op.mem.index else (0, [])
                if (base is not None and index is not None and not ins.writeback
                        and op.shift.type in (ARM_SFT_INVALID, ARM_SFT_LSL)):
                    value = base[0] + (index[0] << op.shift.value)*(-1 if op.subtracted else 1) + op.mem.disp
                    if not 0 <= value <= 0xffffffff:
                        continue
                    sites = sorted(set(base[1]+index[1]))
                    if sites:
                        result.append(dict(value=value, register=ins.reg_name(op.mem.base),
                            condition=str(ins.cc), sites=sites, consumer=ins.address, form='effective',
                            base=base[0], index=index[0], displacement=op.mem.disp))
            value = None
            if ins.mnemonic in ('mov', 'movw', 'mvn') and len(ops) == 2:
                if ops[1].type == 2:
                    value = (ops[1].imm if ins.mnemonic != 'mvn' else ~ops[1].imm & 0xffffffff, [ins.address])
                elif ops[1].type == 1 and ops[1].shift.type == ARM_SFT_INVALID:
                    old = known.get(ins.reg_name(ops[1].reg))
                    if old is not None:
                        value = old[0], [*old[1], ins.address]
            elif (ins.mnemonic in ('add', 'sub', 'rsb') and len(ops) == 3
                  and ops[2].type in (1, 2)
                  and ops[2].shift.type in (ARM_SFT_INVALID, ARM_SFT_LSL)):
                left = known.get(ins.reg_name(ops[1].reg))
                right = ((ops[2].imm, []) if ops[2].type == 2 else known.get(ins.reg_name(ops[2].reg)))
                if left is not None and right is not None:
                    shifted = right[0] << ops[2].shift.value
                    value = ((shifted-left[0] if ins.mnemonic == 'rsb' else
                              left[0]+shifted*(-1 if ins.mnemonic == 'sub' else 1)) & 0xffffffff,
                             sorted(set([*left[1], *right[1], ins.address])))
            if ins.address in completed:
                p = completed[ins.address]
                if not p['condition']:
                    value = p['value'], p['sites']
            for reg in ins.regs_access()[1]:
                known.pop(ins.reg_name(reg), None)
            if value is not None and ops and ops[0].type == 1:
                known[ins.reg_name(ops[0].reg)] = value
            if ins.address in transfers:
                known.clear()
        self._pointers[member['id']] = result
        return result

    def signature(self, member, lo, hi, focus=None):
        """Preserve registers, conditions, scalars and fields; relax used pointers."""
        signatures = self._signatures
        key = (member['id'], lo, hi,
               None if focus is None else (focus.get('form'), focus.get('consumer')))
        if key not in signatures:
            signatures[key] = self._signature_from_code(
                member, lo, hi, focus, self._code_window(member, lo, hi)
            )
        return signatures[key]

    def _signature_from_code(self, member, lo, hi, focus, code):
        """Build a signature from whole-body or window-decoded instructions."""
        view = self.view(member)
        code = [i for i in code if lo <= i.address < hi]
        pointers = [p for p in self.pointers(member) if p['consumer'] is not None
                    and all(lo <= a < hi for a in [*p['sites'], p['consumer']])]
        sites = {a: (p, n) for p in pointers for n, a in enumerate(p['sites'])}
        pools = {p['pool']: p for p in pointers if 'pool' in p}
        out = []
        by_address = {i.address: i for i in code}
        for a in range(lo, hi, 4):
            if a in pools:
                out.append(('pointer-pool',))
                continue
            ins = by_address.get(a)
            if ins is None:
                out.append(('bytes', view.read(a, min(4, hi-a)).hex()))
            elif a in sites:
                p, n = sites[a]
                if not ins.mnemonic.startswith(('movw', 'movt')) and ins.mnemonic != 'mov':
                    out.append((ins.mnemonic, re.sub(r'#-?(?:0x[0-9a-f]+|\d+)',
                                                     '<address-part>', ins.op_str)))
                    continue
                out.append(('pointer-literal' if 'pool' in p else 'pointer-half',
                            ins.reg_name(ins.operands[0].reg), str(ins.cc),
                            'high' if ins.mnemonic.startswith('movt') else 'low'))
            else:
                # Calls and branches keep their actual targets here. Local
                # reference witnesses cannot borrow an unrelated call edge.
                operands = ins.op_str
                if focus and focus.get('form') == 'effective' and a == focus['consumer']:
                    operands = re.sub(r'\[([^\]]*)\]',
                        lambda m: re.sub(r', #-?(?:0x[0-9a-f]+|\d+)', ', <field-address>', m[0]), operands)
                out.append((ins.mnemonic, operands))
        return out

    def local_witness(self, left, lp, right, rp):
        if (lp['consumer'] is None or rp['consumer'] is None
                or lp['register'] != rp['register'] or lp['condition'] != rp['condition']
                or lp.get('form') != rp.get('form')
                or ['pool' in lp, len(lp['sites'])] != ['pool' in rp, len(rp['sites'])]):
            raise ValueError('Pointer materialization/use contract differs')
        distances = lambda p: [a-p['sites'][0] for a in [*p['sites'], p['consumer']]]
        if distances(lp) != distances(rp):
            raise ValueError('Pointer setup and memory-use offsets differ')
        def bounds(member, pointer):
            low = pointer['sites'][0]
            high = pointer['consumer']+4
            spans = [(a, b) for a, b in self.features(member)['ranges'] if a <= low < high <= b]
            if len(spans) != 1:
                raise ValueError('Pointer and consumer lack one bounded code span')
            return max(spans[0][0], low-8), high
        la, lb = bounds(left, lp)
        ra, rb = bounds(right, rp)
        # Require equal context lengths; never silently truncate a differing prefix.
        if lb-la != rb-ra or self.signature(left, la, lb, lp) != self.signature(right, ra, rb, rp):
            raise ValueError('Pointer use has different instructions, registers, conditions or fields')
        def pin(member, lo, hi, pointer):
            view = self.view(member)
            value = dict(function=self.pin(member), address=lo, size=hi-lo,
                         sha256=digest(view.read(lo, hi-lo)), pointer=pointer)
            if 'pool' in pointer:
                value['literal_sha256'] = digest(view.read(pointer['pool'], 4))
            return value
        return dict(source=pin(left, la, lb, lp), target=pin(right, ra, rb, rp))

    def input_logs(self, member):
        """Distinct NUL-terminated `$INPUT` trace texts this body materializes."""
        view, texts = self.view(member), set()
        for p in self.pointers(member):
            try:
                if view.read(p['value'], len(INPUT_LOG)) != INPUT_LOG:
                    continue
                raw = bytearray()
                while len(raw) < INPUT_LOG_BYTES and (byte := view.read(p['value']+len(raw), 1)) != b'\0':
                    raw.extend(byte)
            except ValueError:
                continue
            if len(raw) == INPUT_LOG_BYTES:
                raise ValueError('Unterminated $INPUT trace text')
            texts.add(bytes(raw))
        return frozenset(texts)

    def input_setter(self, name, reference, address, logs, refused):
        """Bind the one target body that materializes the reference setter's own trace."""
        if len(logs) != 1:
            raise ValueError('Input setter identity needs exactly one $INPUT trace text')
        text, = logs
        needle = text + b'\0'
        sites = []
        for base, data in self.target.regions:
            at = data.find(needle)
            while at >= 0:
                sites.append(base+at)
                at = data.find(needle, at+1)
        members = {}
        for site in sites:
            for function, _ in self.index.references_to(self.target.entry['id'], site, 'main'):
                members[function['id']] = function
        if len(members) != 1:
            raise ValueError(f'{len(members)} target bodies reference the $INPUT trace; one is required')
        member, = members.values()
        if self.input_logs(member) != logs:
            raise ValueError('Target body materializes other $INPUT trace texts')
        if [i.mnemonic for i in self.code(member)] != [i.mnemonic for i in self.code(reference)]:
            raise ValueError('Target body instruction sequence differs from the reference setter')
        key = member['key']
        self.target.diagnostics.append(dict(locator='symbol_resolution.input_setter_log', symbol=name,
            log=text.decode('ascii', errors='replace'), strings=sites,
            source=self.pin(reference), target=self.pin(member), refused=refused))
        return dict(address=key['address'], unit=key['unit'], reference_address=address,
                    kind='function', grade='weak')

    def xe2_reviewed_paf_workers(self):
        # The reviewed ROM spans include each worker's literal pools.
        workers = (
            (self.source, 'paf_task', 0x013480a0, 0x01348980, 0x01348978,
             '6702a73d78b88d1cc8a55d9d888e15f2d6ec1157fe318c3a18288c52e73304a7'),
            (self.target, 'paf_worker', 0x01369b48, 0x0136a450, 0x0136a444,
             'c368f672ced821063efa2b1171d64c302ec69149dce83a9bb4c8718469556695'),
        )
        for corpus, name, start, end, pool, sha256 in workers:
            firmware = corpus.entry['id']
            members = self.index.find(name, firmware=firmware, unit='main')
            if len(members) != 1 or members[0]['key']['address'] != start:
                raise ValueError(f'{firmware}: no unique reviewed PDAF worker')
            member, = members
            view = self.view(member)
            if digest(view.read(start, end-start)) != sha256:
                raise ValueError(f'{firmware}: reviewed PDAF worker bytes changed')
            yield firmware, start, end, pool, sha256, view, member

    def xe2_paf_task_request(self, address):
        """Bind the request base through the two reviewed stock workers."""
        if address != 0x015f7c24:
            raise ValueError('PDAF request reference address differs from the reviewed base')
        # Both workers receive queue 0x43 into fp-0x30 and dispatch 0x5300
        # and 0x5301. The entry load is saved at fp-0x28 and feeds the
        # callback, parameter, area and buffer reads at +0, +4, +8 and +0xc.
        # The parameter copy differs (X70 0x50, X-E2 0x58), so this binding
        # is limited to the request base. The spans include the literal pools.
        witnesses = []
        for firmware, start, end, pool, sha256, _, member in self.xe2_reviewed_paf_workers():
            pointers = [p for p in self.pointers(member)
                        if p['sites'] == [start+0xc] and p.get('pool') == pool
                        and p['register'] == 'r3' and not p['condition']]
            if len(pointers) != 1:
                raise ValueError(f'{firmware}: no unique PDAF request literal load')
            witnesses.append(dict(firmware=firmware, span=[start, end], sha256=sha256,
                                  pointer=pointers[0]))
        source, target = (witness['pointer']['value'] for witness in witnesses)
        if source != address or target != 0x01618844 or self.data_unit('main', target) != 'main':
            raise ValueError('PDAF request literal does not identify the reviewed base')
        self.target.diagnostics.append(dict(locator='symbol_resolution.xe2_paf_task_request',
            symbol='paf_task_request', witnesses=witnesses,
            limit='Static request base correspondence only'))
        return dict(address=target, unit='main', reference_address=address,
                    kind='data', grade='reference-verified')

    def xe2_operation_dispatch_loader_request(self, address):
        """Bind the loader wrapper reached by both reviewed PDAF request paths."""
        if address != 0x01347f5c:
            raise ValueError('Loader dispatch reference address differs from the reviewed entry')
        wrappers = (
            (address, 0x009def28,
             'da8986e389833b9cc0883984ea92369656c55c3543334967306c2e0353e8aba1'),
            (0x01369a04, 0x009ed5e8,
             '5a5d2cba3268cb6d69376ca96848c8f7b8a9dcdc9da203c5097ef90aad83719c'),
        )
        witnesses = []
        for worker, (entry, forward, sha256) in zip(self.xe2_reviewed_paf_workers(), wrappers):
            firmware, start, end, _, worker_sha256, view, _ = worker
            calls = []
            # In the pinned worker bytes both calls pass channel 7, with
            # request widths 0x10 and 0x18 respectively.
            for offset, opcode, width in ((0x588, 0xebfffe4b, 0x10), (0x6a0, 0xebfffe05, 0x18)):
                site = start + offset
                call, = view.instructions(site, 4)
                if (int.from_bytes(call.bytes, 'little') != opcode
                        or call.mnemonic != 'bl' or call.operands[0].imm != entry):
                    raise ValueError(f'{firmware}: reviewed PDAF worker call differs')
                calls.append(dict(site=site, opcode=opcode, target=entry, channel=7, width=width))
            members = self.index.find(firmware=firmware, unit='main', address=entry)
            if len(members) != 1:
                raise ValueError(f'{firmware}: no unique loader dispatch function')
            wrapper, = members
            span = [entry, entry + 0x10]
            if ([list(r) for r in self.features(wrapper)['ranges']] != [span]
                    or digest(view.read(entry, 0x10)) != sha256):
                raise ValueError(f'{firmware}: reviewed loader dispatch body differs')
            forward_site = entry + 8
            call, = view.instructions(forward_site, 4)
            if call.mnemonic != 'bl' or call.operands[0].imm != forward:
                raise ValueError(f'{firmware}: loader dispatch no longer calls the reviewed forwarder')
            witnesses.append(dict(firmware=firmware, span=span, sha256=sha256,
                                  worker_span=[start, end], worker_sha256=worker_sha256,
                                  worker_calls=calls, forward_site=forward_site, forward=forward))
        # Reviewed X-E2 downstream path: cpu_submit_call (0x00950c7c) to
        # cpu_submit_job (0x00950ae0), request 0x6a00 at 0x00950bec and
        # queue submission at 0x00950c14. The resolver checks the wrapper edge.
        self.target.diagnostics.append(dict(
            locator='symbol_resolution.xe2_operation_dispatch_loader_request',
            symbol='operation_dispatch_loader_request', witnesses=witnesses,
            limit='Static worker calls and complete wrappers through the forwarder call edge'))
        return dict(address=witnesses[-1]['span'][0], unit='main', reference_address=address,
                    kind='function', grade='call-site')

    def data(self, name, address):
        if name == 'paf_task_request' and self.target.entry['id'] == 'xe2-411':
            return self.xe2_paf_task_request(address)
        from . import x100t_af_data
        if name in x100t_af_data.NAMES and self.target.entry['id'] in x100t_af_data.TARGET_FIRMWARES:
            return x100t_af_data.resolve(self, name, address)
        if (name == 'ov48u_override_category'
                and self.target.entry['id'] == 'xt1-552'):
            from . import xt1_photo_category
            return xt1_photo_category.resolve(self, name, address)
        if self.target.entry['id'] == 'xt1-552':
            from . import xt1_record_groups
            if name in xt1_record_groups.SYMBOLS:
                return xt1_record_groups.resolve(self, name, address)
            from . import xt1_metadata_modes
            if name == xt1_metadata_modes.SYMBOL:
                return xt1_metadata_modes.resolve(self, name, address)
        original = canonical(address, self.source_alias)
        source_alias = address != original
        references = {}
        variants = {address, original}
        if 0 <= original < self.source_alias:
            variants.add(original+self.source_alias)
        for value in variants:
            for member, _ in self.index.references_to(self.source.entry['id'], value):
                references[member['id']] = member
        votes, attempts, rejected = defaultdict(dict), [], Counter()
        for left in references.values():
            lp = [p for p in self.pointers(left) if canonical(p['value'], self.source_alias) == original]
            if not lp:
                continue
            for candidate in self.candidates(left):
                # A relocation shape alone cannot distinguish cloned state
                # accessors (notably the two kernels). Family/weak-link
                # nominations carry independent caller evidence; shape-only
                # nominations remain visible to function analysis.
                if candidate['origin'] == 'relocation-shape':
                    rejected['Unanchored relocation-shape nomination'] += 1
                    continue
                right = candidate['member']
                for p in lp:
                    for q in self.pointers(right):
                        target = canonical(q['value'], self.target_alias)
                        if target == 0:
                            continue
                        # RAM and top-of-address-space hardware are different
                        # namespaces, even when a broad numeric mask coincides.
                        if (self.target_hardware_floor is not None
                                and (original >= self.source_alias*2) != (target >= self.target_hardware_floor)):
                            continue
                        if (p['value'] != canonical(p['value'], self.source_alias)) != (q['value'] != target):
                            continue
                        try:
                            proof = self.local_witness(left, p, right, q)
                        except (ValueError, KeyError) as error:
                            rejected[str(error)] += 1
                            continue
                        value = target+(self.target_alias or 0) if source_alias else target
                        unit = self.data_unit(right['key']['unit'], target)
                        if unit is None:
                            continue
                        witness = dict(grade=candidate['grade'], **proof)
                        votes[unit, value][left['key']['address']] = witness
        all_identities = {key: list(value.values()) for key, value in votes.items()}
        for (unit, target), proofs in sorted(all_identities.items()):
            attempts.append(dict(address=target, unit=unit, witnesses=proofs,
                independent_functions=len(proofs)))
        self.target.diagnostics.append(dict(locator='symbol_resolution.data', symbol=name,
            reference_address=address, candidates=attempts, rejected=dict(rejected)))
        identities = {key: proofs for key, proofs in all_identities.items() if len(proofs) >= 2}
        if len(identities) != 1:
            from . import paired_data, paired_object, resource_catalog
            # Language catalog accessors embed each body's caption-domain bound,
            # so their exact-instruction witnesses pair with the reference only
            # where that bound happens to agree.
            if name in resource_catalog.CONTRACTS:
                return resource_catalog.resolve(self, name, address)
            try:
                if (name in paired_object.CONTRACTS
                        and self.target.entry['id'] in paired_object.TARGET_FIRMWARES):
                    return paired_object.resolve(self, name, address)
                return paired_data.resolve(self, name, address)
            except ValueError as error:
                paired_error = str(error)
            if len(all_identities) == 1 and not identities:
                raise ValueError('Fewer than two independent exact-base reference functions: '
                                 + paired_error)
            raise ValueError(f'{len(identities)} exact-base reference results; unique target required: '
                             + paired_error)
        (unit, target), proofs = next(iter(identities.items()))
        return dict(address=target, unit=unit, reference_address=address,
                    kind='data', grade='reference-verified')

    def menu_data(self, name, address):
        """Exact source object identity through independently checked graph roles."""
        from . import record_slot_descriptors
        if name in record_slot_descriptors.CONTRACTS:
            return record_slot_descriptors.resolve(self, name, address)
        from . import contrast_plan
        if name in contrast_plan.CONTRACTS:
            return contrast_plan.resolve(self, name, address)
        from . import record_object_data
        if name in record_object_data.CONTRACTS:
            return record_object_data.resolve(self, name, address)
        from . import metadata_tables
        if name in metadata_tables.CONTRACTS:
            return metadata_tables.resolve(self, name, address)
        from . import draw_cache_data
        if name in draw_cache_data.CONTRACTS:
            return draw_cache_data.resolve(self, name, address)
        from . import setting_compatibility
        if name in setting_compatibility.CONTRACTS:
            return setting_compatibility.resolve(self, name, address)
        from . import canvas_data
        if name in canvas_data.CONTRACTS:
            return canvas_data.resolve(self, name, address)
        from . import kernel_data
        if name in kernel_data.CONTRACTS:
            return kernel_data.resolve(self, name, address)
        from . import event_data
        if name in event_data.CONTRACTS:
            return event_data.resolve(self, name, address)
        from . import routine_data
        if name in routine_data.CONTRACTS:
            return routine_data.resolve(self, name, address)
        from . import request_arguments
        if name in request_arguments.CONTRACTS:
            return request_arguments.resolve(self, name, address)
        from . import keyboard_data
        if name in keyboard_data.CONTRACTS:
            return keyboard_data.resolve(self, name, address)
        from . import focus_state
        if name == focus_state.SYMBOL:
            return focus_state.resolve(self, name, address)
        from . import fn_diagram_markers
        if name in fn_diagram_markers.CONTRACTS:
            return fn_diagram_markers.resolve(self, name, address)
        from . import menu_layout
        left = menu_layout.tree(self.source)
        right = menu_layout.tree(self.target)
        source_names = menu_layout.enum_names(self.source, 'UI_MENU_KIND_SETUP')
        try:
            target_names = menu_layout.enum_names(self.target, 'UI_MENU_KIND_SETUP')
        except ValueError:
            # The 2013 bodies (X20, X100S, X-Q1) carry no menu-kind strings.
            # Their roots' roles come from the checked tab page instead.
            from .menu_core import MENU_ROLE_KINDS
            target_names = {kind: right['roles'][role] for role, kind in MENU_ROLE_KINDS.items()
                            if role in right['roles']}
        matches = {}
        for role, root in source_names.items():
            if str(root) not in left['nodes']:
                continue
            source_node = left['nodes'][str(root)]
            for field in ('address', 'children', 'records'):
                if source_node[field] != canonical(address, self.source_alias):
                    continue
                if role not in target_names or str(target_names[role]) not in right['nodes']:
                    continue
                target_root = target_names[role]
                target_node = right['nodes'][str(target_root)]
                value = target_node[field]
                if not value:
                    raise ValueError('Target graph has no '+field+' for '+role)
                row = dict(address=value, unit=menu_layout.roots(self.target)['unit'],
                    reference_address=address, kind='data', grade='semantic-data',
                    fact='menu_tree', field=f'nodes.{target_root}.{field}',
                    reference_field=f'nodes.{root}.{field}')
                matches[row['unit'], row['address']] = row
                self.target.diagnostics.append(dict(locator='symbol_resolution.menu_data',symbol=name,
                    role=role, source=source_node, target=target_node, value=row))
        if len(matches) != 1:
            if matches:
                raise ValueError('Canonical source symbol has ambiguous checked menu-role bindings')
            from . import menu_data
            try:
                return menu_data.resolve(self.source, self.target, address)
            except ValueError as named_error:
                # Bodies without menu-kind and setting names (the 2013 UI
                # generation) still name every row by its stock caption.
                from . import menu_captions
                try:
                    return menu_captions.resolve(self.source, self.target,
                                                 canonical(address, self.source_alias))
                except ValueError as caption_error:
                    raise ValueError(f'{named_error}; captions: {caption_error}') from caption_error
        return next(iter(matches.values()))

    def data_unit(self, unit, address):
        if self.target_hardware_floor is not None and address >= self.target_hardware_floor:
            return 'main'
        if self._regions is None:
            self._regions = {u: [(a, a+len(data)) for a, data in registry.regions(self.target.entry, u)]
                             for u in registry.unit_names(self.target.entry) if u != 'main'}
        banks = [u for u, spans in self._regions.items()
                 if any(a <= address < b for a, b in spans)]
        if unit in banks:
            return unit
        if len(banks) > 1:
            return None
        return banks[0] if banks else 'main'

    def function(self, name, reference, address, confirmations, *, analyze_shape=True):
        if name == 'operation_dispatch_loader_request' and self.target.entry['id'] == 'xe2-411':
            return self.xe2_operation_dispatch_loader_request(address)
        # X30 retains a byte-identical query for numeric root 0x9a, but that
        # root now names ADV mode, not the source's custom-set presentation.
        # Its semantic menu role takes precedence over the numeric-body grade.
        if name == 'ov48_query_kind4_code_9a' and self.target.entry['id'] == 'x30-103':
            from . import reviewed_body
            return reviewed_body.resolve(self, name, reference, address)
        # The MVTG table and its dispatch path determine this EXIF hook's identity.
        # An indexed match for the handler alone cannot validate the table.
        from . import codec_exif
        if name == codec_exif.SYMBOL and self.target.entry['id'] in codec_exif.TARGET_FIRMWARES:
            return codec_exif.resolve(self, name, reference, address)
        # Same-shape accessors of a shifted struct grade identical on the wrong field.
        from . import configuration_accessors
        if (name in configuration_accessors.CONTRACTS
                and self.target.entry['id'] in configuration_accessors.TARGET_FIRMWARES):
            return configuration_accessors.resolve(self, name, reference, address)
        from . import reviewed_address
        if reviewed_address.handles(self.target.entry['id'], name):
            return reviewed_address.resolve(self, name, reference, address)
        candidates = self.candidates(reference, name)
        attempts, selected, refused = [], {}, []
        logs = self.input_logs(reference) if name.startswith(INPUT_SETTER) else frozenset()
        for candidate in candidates:
            member, grade = candidate['member'], candidate['grade']
            key = member['key']
            confirmation = confirmations.get(name, {})
            accepted_values = [dict(address=key['address'], unit=key['unit'])]
            if key['unit'] == 'main':
                accepted_values.append(key['address'])
            confirmed = (confirmation.get('emulator_confirmed') in ('strict', 'discovery')
                         and confirmation.get('value') in accepted_values)
            eligible = grade in GRADES
            attempt = dict(grade=grade, origin=candidate['origin'], source=self.pin(reference),
                target=self.pin(member), emulator_confirmed=confirmed, eligible=eligible)
            if logs and eligible and self.input_logs(member) - logs:
                # A same-shape neighbour logging another setting is not this setter.
                attempt.update(eligible=False, refused='$INPUT trace text differs')
                refused.append(key['address'])
                eligible = False
            if analyze_shape:
                attempt['shape'] = self.function_shape(reference, member)
            attempts.append(attempt)
            if eligible:
                identity = key['unit'], key['address']
                previous = selected.get(identity)
                if previous is None or GRADES.index(grade) < GRADES.index(previous['grade']):
                    selected[identity] = dict(address=key['address'], unit=key['unit'],
                        reference_address=address, kind='function', grade=grade)
                    if candidate.get('binding_evidence'):
                        selected[identity]['evidence'] = dict(binding=candidate['binding_evidence'])
        if selected:
            best = min(GRADES.index(row['grade']) for row in selected.values())
            selected = {key: row for key, row in selected.items() if GRADES.index(row['grade']) == best}
        self.target.diagnostics.append(dict(locator='symbol_resolution.function', symbol=name,
                                            candidates=attempts))
        if not selected and refused:
            return self.input_setter(name, reference, address, logs, refused)
        if len(selected) != 1:
            from . import profile_mode
            if (not selected and name in profile_mode.CONTRACTS
                    and self.target.entry['id'] != self.source.entry['id']
                    and self.target.entry.get('generation', {}).get('processor') == 'EXR Processor II'):
                return profile_mode.resolve(self, name, reference, address)
            from . import ordered_twin
            if name in ordered_twin.PAIRS and len(selected) == 2:
                return ordered_twin.resolve(self, name, reference, address, selected)
            from . import film_picker_panel
            if (name in film_picker_panel.ROLES
                    and self.target.entry['id'] in film_picker_panel.TARGET_FIRMWARES):
                return film_picker_panel.resolve(self, name, reference, address)
            from . import section_loader
            if name in section_loader.SYMBOLS:
                return section_loader.resolve(self, name, reference, address)
            from . import startup_roles
            if name in startup_roles.ROLE_SYMBOLS:
                symbols = reference_symbols()
                bundle = self.target.cached('startup_roles', lambda:
                    startup_roles.locate_startup_roles(self.source, self.target, symbols))
                adapted = startup_roles.resolver_adapter(bundle, symbols, [name])
                self.target.diagnostics.extend(adapted['diagnostics'])
                return adapted['symbols'][name]
            from . import operation_through
            if name == operation_through.SYMBOL:
                return operation_through.resolve(self, name, reference, address)
            from . import metadata_tables
            if name == metadata_tables.SCALER:
                return metadata_tables.resolve(self, name, address)
            from . import openvg_finish
            if name in openvg_finish.CONTRACTS:
                return openvg_finish.resolve(self, name, reference, address)
            from . import secondary_messages
            if name in secondary_messages.CONTRACTS:
                return secondary_messages.resolve(self, name, reference, address)
            from . import overlay_poll
            if name == overlay_poll.SYMBOL:
                return overlay_poll.resolve(self, name, reference, address)
            from . import option_action
            if name in option_action.CONTRACTS:
                return option_action.resolve(self, name, reference, address)
            from . import hdmi_stop
            if name == hdmi_stop.SYMBOL:
                return hdmi_stop.resolve(self, name, reference, address, candidates)
            from . import menu_action_word
            if name in menu_action_word.CONTRACTS:
                return menu_action_word.resolve(self, name, reference, address)
            from . import record_field_accessor
            if name in record_field_accessor.CONTRACTS:
                return record_field_accessor.resolve(self, name, address)
            from . import menu_theme_title
            if name == menu_theme_title.SYMBOL:
                return menu_theme_title.resolve(self, name, reference, address)
            if name == codec_exif.SYMBOL:
                return codec_exif.resolve(self, name, reference, address)
            from . import dcf_rectangle_completion
            if name == dcf_rectangle_completion.SYMBOL:
                return dcf_rectangle_completion.resolve(self, name, address)
            from . import display_functions
            if name in display_functions.CONTRACTS:
                return display_functions.resolve(self, name, reference, address)
            from . import reviewed_body
            if name in reviewed_body.RENDERERS and self.target.entry['id'] in reviewed_body.RENDERER_FIRMWARES:
                return reviewed_body.resolve_renderer(self, name, reference, address)
            if name in reviewed_body.NAMES and self.target.entry['id'] in reviewed_body.TARGET_FIRMWARES:
                return reviewed_body.resolve(self, name, reference, address)
            from . import panel_function
            if name in panel_function.CONTRACTS:
                return panel_function.resolve(self, name, reference, address)
            from . import wrapper_forward
            if name in wrapper_forward.CONTRACTS:
                return wrapper_forward.resolve(self, name, reference, address)
            from . import setting_setters
            if name in setting_setters.CONTRACTS:
                return setting_setters.resolve(self, name, reference, address)
            from . import prefix_function
            if not selected and name in prefix_function.CONTRACTS:
                return prefix_function.resolve(self, name, reference, address)
            from . import button_preview
            if name == button_preview.SYMBOL:
                return button_preview.resolve(self, name, reference, address)
            from . import choice_carousel
            if name in choice_carousel.CONTRACTS:
                return choice_carousel.resolve(self, name, reference, address)
            from . import kernel_functions
            if name in kernel_functions.CONTRACTS:
                return kernel_functions.resolve(self, name, reference, address)
            from . import storage_api
            if name in storage_api.CONTRACTS:
                return storage_api.resolve(self, name, reference, address, confirmations)
            from . import menu_scenes
            if name in menu_scenes.CALLBACKS:
                return menu_scenes.resolve(self, name, reference, address)
            if name in menu_scenes.RENDERER_CALLBACKS:
                return menu_scenes.resolve_renderer(self, name, reference, address)
            from . import keyboard_data
            if name in keyboard_data.TEXT_RENDERERS:
                return keyboard_data.resolve_renderer(self, name, reference, address)
            from . import ui_machine_actions
            if name in ui_machine_actions.SYMBOLS:
                return ui_machine_actions.resolve(self, name, reference, address)
            from . import ui_name_enums
            if name.startswith(ui_name_enums.PREFIX):
                return ui_name_enums.resolve(self, name, reference, address)
            from . import digital_focal_length
            if name in digital_focal_length.SYMBOLS:
                return digital_focal_length.resolve(self, name, reference, address)
            from . import event_function
            if not selected and name in event_function.CONTRACTS:
                return event_function.resolve(self, name, address)
            from . import menu_functions
            if not selected and name in menu_functions.CONTRACTS:
                return menu_functions.resolve(self, name, reference, address, confirmations)
            from . import menu_notices
            if not selected and menu_notices.handles(name, self.target.entry['id']):
                return menu_notices.resolve(self, name, reference, address, confirmations)
            from . import setting_apply
            if not selected and name in setting_apply.CONTRACTS:
                if self.target.entry['id'] in setting_apply.TARGET_FIRMWARES:
                    return setting_apply.resolve(self, name, reference, address)
                return setting_apply.resolve_calls(self, name, reference, address)
            from . import profile_copy
            if not selected and name in profile_copy.CONTRACTS:
                return profile_copy.resolve(self, name, reference, address)
            from . import configuration_read_byte
            if (name == configuration_read_byte.SYMBOL
                    and self.target.entry['id'] == configuration_read_byte.TARGET_FIRMWARE):
                return configuration_read_byte.resolve(self, name, reference, address)
            from . import unique_caller
            if name in unique_caller.CONTRACTS:
                return unique_caller.resolve(self, name, reference, address)
            from . import adjustment_hooks
            if (name in adjustment_hooks.CONTRACTS
                    and self.target.entry['id'] in adjustment_hooks.TARGET_FIRMWARES):
                return adjustment_hooks.resolve(self, name, reference, address)
            from . import overlay_calls
            try:
                return overlay_calls.resolve(self, name, reference, address)
            except ValueError as alignment:
                from . import caller_alignment
                try:
                    return caller_alignment.resolve(self, name, reference, address)
                except ValueError as caller_error:
                    from . import forwarder_thunk
                    try:
                        return forwarder_thunk.resolve(self, name, reference, address)
                    except ValueError as forwarder_error:
                        from . import data_accessor
                        try:
                            return data_accessor.resolve(self, name, reference, address)
                        except ValueError as accessor_error:
                            raise ValueError(
                                f'{len(candidates)} graded candidates, {len(selected)} best-grade results; '
                                f'a unique best-grade match is required; {alignment}; '
                                f'{caller_error}; {forwarder_error}; {accessor_error}') from accessor_error
        return next(iter(selected.values()))

    def function_shape(self, source, target):
        """Observational instruction evidence; never function-map eligibility."""
        counts = [sum((hi-lo+3)//4 for lo, hi in self.features(m)['ranges']) for m in (source, target)]
        if max(counts) > 6000:
            return dict(status='bounded comparison unavailable', source_words=counts[0], target_words=counts[1])
        rows = []
        for member in (source, target):
            shape, addresses = [], []
            for lo, hi in self.features(member)['ranges']:
                shape.extend(self.signature(member, lo, hi))
                addresses.extend(range(lo, hi, 4))
            rows.append((shape, addresses))
        left, right = rows[0][0], rows[1][0]
        blocks = [b for b in SequenceMatcher(None, left, right, autojunk=False).get_matching_blocks() if b.size]
        return dict(status='compared', equal=left == right, source_words=len(left), target_words=len(right),
            matched_words=sum(b.size for b in blocks),
            blocks=[dict(source=rows[0][1][b.a], target=rows[1][1][b.b], words=b.size) for b in blocks],
            source_shape_sha256=digest(repr(left).encode()), target_shape_sha256=digest(repr(right).encode()),
            interpretation='Registers, conditions, scalars and fields retained; used address materializations relocate. '
                           'Shape evidence does not confirm a changed-code locator by execution.')


def reviewed_pairs(entry):
    """Rows of the firmware's ledger mod-pairs-reviewed.tsv."""
    path = registry.path(entry, 'ledger') / 'mod-pairs-reviewed.tsv'
    return list(csv.DictReader(path.open(), delimiter='\t')) if path.is_file() else []


def unresolved_reason(error, default):
    """The published reason a name stayed unresolved; facts never carry a host path.

    A failed file read names its file relative to the checkout, or by its name
    alone when it lies outside the checkout."""
    if isinstance(error, OSError) and error.filename is not None:
        path = Path(os.path.abspath(os.fsdecode(error.filename)))
        try:
            shown = path.relative_to(registry.ROOT).as_posix()
        except ValueError:
            shown = path.name
        return f'{error.strerror or type(error).__name__}: {shown}'
    return str(error) or default


def locate(corpus, names, *, analyze_shapes=False):
    """Return graded rows; expensive observational shape diagnostics are opt-in."""
    selected, unresolved = {}, {}
    names = set(names)
    from . import pinned_mod_symbols
    contracts = pinned_mod_symbols.contracts(corpus.entry['id'])
    for name in sorted(names & contracts.keys()):
        try:
            selected[name] = contracts[name].resolve(corpus, name)
        except (ValueError, KeyError, OSError, registry.RegistryError) as error:
            unresolved[name] = str(error) if str(error) else 'Pinned contract failed'
    names -= contracts.keys()
    if not names:
        return dict(symbols=selected, unresolved=unresolved)
    # The check is cached per corpus: the caller resolves one name at a time.
    corpus.cached('reference-firmware', lambda: require_reference_firmware(corpus.families))
    symbols = reference_symbols()
    def make_resolver():
        families = corpus.families
        # Pair matching only queries x70-110 against the selected target. A
        # stored index otherwise loads every firmware for the first graph query.
        if corpus.entry['id'] != 'x70-110' and hasattr(families, 'subset'):
            families = families.subset({'x70-110', corpus.entry['id']})
        from .. import binding_evidence
        return Resolver(corpus, index=CachedQueries(families), reviewed=reviewed_pairs(corpus.entry),
                        evidence=binding_evidence.read(corpus.entry))
    resolver = corpus.cached('symbol_resolution', make_resolver)
    path = corpus.entry['_dir']/'facts.json'
    document = json.loads(path.read_text()) if path.is_file() else {}
    if document and document.get('firmware_sha256') != corpus.entry['source']['sha256']:
        raise ValueError('Locator confirmation facts belong to different firmware bytes')
    confirmations = document.get('facts', {})
    for name in sorted(set(names)):
        try:
            from . import record_slot_descriptors
            if name in record_slot_descriptors.CONTRACTS and name not in symbols:
                selected[name] = resolver.menu_data(name, None)
                continue
            address = symbols[name]
            reference = resolver.index.find(firmware=resolver.source.entry['id'], unit='main', address=address)
            if len(reference) > 1:
                raise ValueError('Reference symbol has ambiguous function identity')
            if reference:
                row = resolver.function(name, reference[0], address, confirmations,
                                        analyze_shape=analyze_shapes)
                resolver.refuse_contradicted(name, row)
                selected[name] = row
            else:
                try:
                    selected[name] = resolver.data(name, address)
                except ValueError as direct_error:
                    try:
                        selected[name] = resolver.menu_data(name, address)
                    except (ValueError, KeyError, OSError, registry.RegistryError) as graph_error:
                        raise ValueError(str(direct_error)+'; graph: '
                                         +unresolved_reason(graph_error, '')) from graph_error
        except (ValueError, KeyError, OSError, registry.RegistryError) as error:
            unresolved[name] = unresolved_reason(error, 'Reference name is absent')
    return dict(symbols=selected, unresolved=unresolved)
