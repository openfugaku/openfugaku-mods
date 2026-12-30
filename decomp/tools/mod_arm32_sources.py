"""Immutable original-source admission and pure emulator-plan preparation."""
from dataclasses import dataclass
import hashlib
import re
import struct


def digest(data):
    return hashlib.sha256(data).hexdigest()


def interval(address, size):
    if type(address) is not int or type(size) is not int or size <= 0 or not 0 <= address < address + size <= 1 << 32:
        raise ValueError('invalid nonwrapping source interval')
    return address, address + size


def disjoint(ranges):
    ordered = sorted(ranges)
    if any(a[1] > b[0] for a, b in zip(ordered, ordered[1:])):
        raise ValueError('overlapping declared intervals')


@dataclass(frozen=True)
class SourceSpan:
    identifier: str
    address: int
    data: bytes

    def __post_init__(self):
        if not isinstance(self.identifier, str) or not self.identifier or not isinstance(self.data, bytes):
            raise ValueError('source span requires immutable bytes and an identifier')
        interval(self.address, len(self.data))

    def identity(self):
        return dict(id=self.identifier, address=self.address, size=len(self.data), sha256=digest(self.data))


class Sources:
    def __init__(self, firmware_sha256, spans, *, input_files=()):
        if not isinstance(firmware_sha256, str) or not re.fullmatch('[0-9a-f]{64}', firmware_sha256):
            raise ValueError('original firmware identity must be SHA-256')
        self.firmware_sha256 = firmware_sha256
        self.spans = tuple(spans)
        self.input_files = tuple(input_files)
        if len({s.identifier for s in self.spans}) != len(self.spans):
            raise ValueError('duplicate source identifier')
        disjoint([interval(s.address, len(s.data)) for s in self.spans])

    def owner(self, address, size):
        lo, hi = interval(address, size)
        matches = [s for s in self.spans if s.address <= lo and hi <= s.address + len(s.data)]
        if len(matches) != 1:
            raise ValueError('range must be inside exactly one original source span')
        return matches[0]

    def read(self, address, size):
        s = self.owner(address, size)
        return s.data[address-s.address:address-s.address+size]

    def word(self, address):
        if type(address) is not int or address % 4:
            raise ValueError('unaligned source word')
        return struct.unpack('<I', self.read(address, 4))[0]

    def identities(self):
        return [s.identity() for s in self.spans]


def admit_dat(data, expected_sha256, expected_size, windows):
    """Validate and transform the same immutable DAT bytes used for planning."""
    if not isinstance(data, bytes) or len(data) != expected_size or digest(data) != expected_sha256:
        raise ValueError('original DAT identity mismatch')
    spans = []
    for w in windows:
        offset, size, address = w['offset'], w['size'], w['address']
        interval(address, size)
        if type(offset) is not int or offset < 0 or offset + size > len(data):
            raise ValueError('DAT window outside source')
        body = data[offset:offset+size]
        if w['transform'] == 'xor-ff':
            body = body.translate(bytes(255-i for i in range(256)))
        elif w['transform'] != 'identity':
            raise ValueError('unsupported DAT transform')
        if digest(body) != w['sha256']:
            raise ValueError('transformed source window mismatch')
        spans.append(SourceSpan(w['id'], address, body))
    return Sources(expected_sha256, spans)


def validate_bindings(sources, bindings):
    result, entries = {}, set()
    for b in bindings:
        name, address, size = b['name'], b['address'], b['size']
        if not isinstance(name, str) or not name.isascii() or not name.isidentifier() or name in result or address in entries or address % 4:
            raise ValueError('duplicate or invalid named source binding')
        owner = sources.owner(address, size)
        if owner.identifier != b['source_span_id'] or digest(sources.read(address, size)) != b['sha256']:
            raise ValueError('binding source/hash mismatch')
        if b['kind'] == 'function':
            if not isinstance(b.get('prototype'), str) or not b['prototype'] or b.get('abi') != 'aapcs32-le':
                raise ValueError('function needs reviewed prototype and ABI')
        elif b['kind'] == 'data-word':
            if size != 4 or type(b['expected']) is not int or sources.word(address) != b['expected']:
                raise ValueError('data-word binding mismatch')
        else:
            raise ValueError('unsupported binding kind')
        result[name] = dict(b)
        entries.add(address)
    return result


@dataclass(frozen=True)
class PreparedApplication:
    patches: tuple
    payloads: tuple
    source_identities: tuple
    patch_receipts: tuple


def validate_capabilities(manifest):
    if (manifest.get('schema') != 'arm32-emulator-mod.v1' or manifest.get('backend') != 'arm32-emulator'
            or manifest.get('mode') != 'emulator' or manifest.get('live_safe') is not False
            or manifest.get('ready_for_hardware') is not False or manifest.get('arch') != 'arm32'
            or manifest.get('abi') != 'aapcs32-le' or type(manifest.get('hook_record_version')) is not int
            or manifest['hook_record_version'] != 1):
        raise ValueError('not a checked emulator-only artifact')


def prepare_application(manifest, originals, region_bytes, *, backing, reserved=()):
    """Pure all-plan preflight. No board exists and no source bytes are changed.

    ``originals`` must contain actual original image/payload bytes, not merely
    hashes supplied by an untrusted manifest. ``reserved`` names the caller's
    complete fixture/scratch/stack/sentinel intervals, excluding source spans.
    Loaded artifacts must first pass ``mod_arm32.load_artifact`` ELF checks.
    """
    validate_capabilities(manifest)
    from decomp.tools.mod_arm32_calls import backend_policy,call_site,call_word
    policy=backend_policy(manifest.get('emulator_policy'))
    actual = {s['id']: s for s in originals.identities()}
    declared = manifest['sources']
    if (manifest['firmware_sha256'] != originals.firmware_sha256
            or len({s['id'] for s in declared}) != len(declared)
            or any(actual.get(s['id']) != s for s in declared)):
        raise ValueError('actual original source identities differ from plan')
    bounds = interval(manifest['arena']['address'], manifest['arena']['size'])
    memory = interval(backing[0], backing[1]-backing[0])
    if not memory[0] <= bounds[0] < bounds[1] <= memory[1]:
        raise ValueError('arena outside actual caller backing')
    source_ranges = [interval(s.address, len(s.data)) for s in originals.spans]
    caller_ranges = list(reserved)
    for a, z in source_ranges+caller_ranges:
        interval(a, z-a)
        if not memory[0] <= a < z <= memory[1]:
            raise ValueError('original/caller interval outside actual backing')
    if any(a < d and c < z for a, z in source_ranges for c, d in caller_ranges):
        raise ValueError('original source collides with caller fixture/stack/sentinel')
    occupied = source_ranges+caller_ranges
    for a, z in occupied:
        interval(a, z-a)
        if bounds[0] < z and a < bounds[1]:
            raise ValueError('arena collides with original or caller memory')
    bindings = validate_bindings(originals, manifest['bindings'])
    payloads = []
    if len(region_bytes) != len(manifest['regions']):
        raise ValueError('region count mismatch')
    for r, data in zip(manifest['regions'], region_bytes):
        lo, hi = interval(r['address'], r['size'])
        if not isinstance(data, bytes) or len(data) != r['size'] or digest(data) != r['sha256']:
            raise ValueError('region bytes/hash mismatch')
        if not bounds[0] <= lo < hi <= bounds[1]:
            raise ValueError('region outside arena')
        payloads.append((lo, data))
    disjoint([interval(a, len(b)) for a, b in payloads])
    state=manifest.get('owned_state',[])
    if state and not policy['owned_state']:raise ValueError('owned state lacks target opt-in')
    state_ranges=[]
    for item in state:
        lo,hi=interval(item['address'],item['size'])
        matches=[(a,d) for a,d in payloads if a<=lo<hi<=a+len(d)]
        if len(matches)!=1 or item['kind'] not in ('data','bss'):
            raise ValueError('owned state escapes compiled payload')
        a,data=matches[0]
        if digest(data[lo-a:hi-a])!=item['initial_sha256']:
            raise ValueError('owned state initial bytes/hash mismatch')
        state_ranges.append((lo,hi))
    disjoint(state_ranges)
    call_hooks=manifest.get('call_hooks',[])
    if call_hooks and 8 not in policy['hooks']:raise ValueError('CALL lacks target opt-in')
    for hook in call_hooks:
        site=call_site(originals,bindings,hook['caller'],hook['callee'],hook['ordinal'])
        if hook!={**site,'callback':hook['callback'],'target':hook['target']}:
            raise ValueError('CALL semantic receipt differs from original pair')
        fn=manifest['functions'].get(hook['callback'])
        if fn is None or fn['address']!=hook['target'] or not any(a<=fn['address']<fn['address']+fn['size']<=a+len(d) for a,d in payloads):
            raise ValueError('CALL callback is not a declared owned function')
        callee=bindings[hook['callee']]
        if any(callee['address']<=w['address']<callee['address']+callee['size'] for w in manifest['words']):
            raise ValueError('CALL requires its original callee body unchanged')
    overrides = manifest['overrides']
    extents = []
    for o in overrides:
        b = bindings[o['name']]
        if b['kind'] != 'function' or o['stock'] != b['address']:
            raise ValueError('override binding mismatch')
        if not any(a <= o['address'] < o['address']+o['size'] <= a+len(d) for a, d in payloads):
            raise ValueError('override outside replacement region')
        extents.append(interval(b['address'], b['size']))
    disjoint(extents)
    immutable=[interval(b['address'],b['size']) for b in bindings.values() if b.get('address_only') is True]
    if any(a<d and c<z for a,z in immutable for c,d in extents):
        raise ValueError('override extent conflicts with immutable address import')
    if any(a<w['address']+4 and w['address']<z for a,z in immutable for w in manifest['words']):
        raise ValueError('planned patch conflicts with immutable address import')
    patches, receipts, seen = [], [], set()
    for w in manifest['words']:
        address = w['address']
        owner = originals.owner(address, 4)
        if (type(w['old']) is not int or owner.identifier not in {s['id'] for s in declared}
                or owner.identifier != w['source_span_id'] or address in seen or originals.word(address) != w['old']):
            raise ValueError('word source/preimage/conflict mismatch')
        if type(w['new']) is not int or not 0 <= w['new'] <= 0xffffffff or w['new'] == w['old']:
            raise ValueError('invalid replacement word')
        b = bindings[w['binding']]
        if w['kind']!='bl' and b['address'] != address:
            raise ValueError('word must equal its named binding address')
        if w['kind'] == 'word':
            if b['kind'] != 'data-word' or b.get('address_only') is True or any(a <= address < z for a, z in extents):
                raise ValueError('WORD is not an independent original data binding')
        elif w['kind'] == 'override-entry':
            from decomp.tools.mod_arm32_elf import branch
            matches = [o for o in overrides if o['name'] == b['name']]
            if b['kind'] != 'function' or len(matches) != 1 or w['new'] != branch(address, matches[0]['address']):
                raise ValueError('override branch differs from declared function')
        elif w['kind']=='bl':
            hooks=[h for h in call_hooks if h['address']==address]
            if len(hooks)!=1 or b['name']!=hooks[0]['caller'] or any(a<=address<z for a,z in extents):
                raise ValueError('CALL word ownership/conflict mismatch')
            hook=hooks[0]
            site=call_site(originals,bindings,hook['caller'],hook['callee'],hook['ordinal'])
            if w.get('semantic_site')!=site or w['old']!=site['old'] or w['new']!=call_word(site,hook['target']):
                raise ValueError('CALL word opcode/condition/destination changed')
        else:
            raise ValueError('unsupported planned word kind')
        replacement = struct.pack('<I', w['new'])
        patches.append((address, replacement))
        receipts.append(dict(w, original_sha256=digest(struct.pack('<I', w['old'])), sha256=digest(replacement)))
        seen.add(address)
    if len([w for w in manifest['words'] if w['kind'] == 'override-entry']) != len(overrides):
        raise ValueError('every override requires exactly one entry word')
    if len([w for w in manifest['words'] if w['kind']=='bl'])!=len(call_hooks):
        raise ValueError('every CALL requires one verified BL word')
    return PreparedApplication(tuple(patches), tuple(payloads), tuple(originals.identities()), tuple(receipts))
