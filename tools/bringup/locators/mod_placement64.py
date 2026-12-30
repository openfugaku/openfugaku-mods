"""Bounded capture observations for AArch64 placement research, never admission.

Zero bytes establish occupancy at acquisition only. No result from this module
is a mod target or a free-memory fact; ownership and lifetime remain unknown.
All firmware addresses and source identities belong to reviewed input facts.
"""
import hashlib
import json
import mmap
import re


def interval(row):
    address, size = row['address'], row['size']
    if (type(address) is not int or type(size) is not int
            or address < 0 or size <= 0 or address + size > 1 << 64):
        raise ValueError('Invalid unsigned address interval')
    return address, address + size


def digest(value):
    return hashlib.sha256(value).hexdigest()


def inspect_capture(entry, facts, capture, *, static=None):
    """Read a hash-bound capture; report missing coverage without filling holes.

    Optional static exclusions are the result of memory_map64.locate, not a
    free-memory inventory. Even complete zero coverage with no overlap cannot
    satisfy the ownership, translation-context or application-readiness gaps.
    """
    if entry['cpu']['arch'] != 'aarch64':
        raise ValueError('Placement observations require AArch64')
    if (type(facts.get('schema')) is not int or facts['schema'] != 1
            or facts.get('firmware_id') != entry['id']
            or facts.get('firmware_sha256') != entry['source']['sha256']):
        raise ValueError('Placement facts firmware identity mismatch')
    source = facts['capture']
    start, end = interval(source)
    if not re.fullmatch(r'[0-9a-f]{64}', source['sha256']):
        raise ValueError('Invalid capture digest')
    candidates = facts['candidates']
    cells = facts.get('cells', [])
    names = [row['name'] for row in [*candidates, *cells]]
    if (not candidates or any(not isinstance(name, str) or not name for name in names)
            or len(set(names)) != len(names)):
        raise ValueError('Observation names must be nonempty and unique')
    for row in [*candidates, *cells]:
        interval(row)
    if any(row['size'] not in (4, 8) for row in cells):
        raise ValueError('Scalar observation must be four or eight bytes')
    exclusions = []
    if static is not None:
        if (static.get('firmware_id') != entry['id']
                or static.get('firmware_sha256') != entry['source']['sha256']):
            raise ValueError('Static exclusions firmware identity mismatch')
        exclusions = static['fixed_reservations']
        for row in exclusions:
            interval(row)
    # An exact source size prevents short slicing from masquerading as zeros.
    with capture.open('rb') as stream:
        stream.seek(0, 2)
        if stream.tell() != source['size']:
            raise ValueError('Capture size mismatch')
        with mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            if digest(data) != source['sha256']:
                raise ValueError('Capture SHA-256 mismatch')

            def observe(row, scalar=False):
                lo, hi = interval(row)
                covered = start <= lo and hi <= end
                result = dict(name=row['name'], address=lo, size=hi-lo,
                              covered=covered, sha256=None)
                if covered:
                    raw = data[lo-start:hi-start]
                    result['sha256'] = digest(raw)
                    if scalar:
                        result['value'] = int.from_bytes(raw, 'little')
                    else:
                        result['nonzero_bytes'] = len(raw) - raw.count(0)
                        result['observed_zero'] = result['nonzero_bytes'] == 0
                elif scalar:
                    result['value'] = None
                else:
                    result.update(nonzero_bytes=None, observed_zero=None)
                if not scalar:
                    result['arena_aligned'] = lo % 0x4000 == 0 and (hi-lo) % 0x4000 == 0
                    result['known_overlaps'] = [r['name'] for r in exclusions
                                               if lo < interval(r)[1] and interval(r)[0] < hi]
                return result

            observations = [observe(row) for row in candidates]
            values = [observe(row, True) for row in cells]
    return dict(schema=1, firmware_id=entry['id'],
                firmware_sha256=entry['source']['sha256'],
                capture=dict(address=start, size=end-start, sha256=source['sha256'],
                             context=source['context']),
                observations=observations, cells=values,
                static_exclusions_checked=static is not None,
                static_exclusions=[{key: row[key] for key in ('name', 'address', 'size')}
                                   for row in exclusions],
                locator_failures=static['locator_failures'] if static is not None else [],
                candidate_free_ranges=[], target_generated=False,
                unknown=['complete stock reservation inventory', 'arena ownership and lifetime',
                         'qualified veneer island', 'active translation context and permissions',
                         'application load readiness'],
                limits=['Historical occupancy only; zero bytes do not establish free memory.',
                        'Scalar cells are observations, not an active architectural table walk.',
                        'No camera access or firmware execution.'])


def audit(entry, capture):
    """Combine retained occupancy with available hash-checked static exclusions.

    Missing prerequisite locators/inputs are explicit gaps, never zero-filled
    evidence. Neither successful checks nor partial results authorize placement.
    """
    from tools import firmware_registry as registry
    facts = json.loads((entry['_dir'] / 'mod-placement-facts.json').read_text())
    # Check the capture before doing optional static work.
    result = inspect_capture(entry, facts, capture)
    try:
        from . import memory_map64
        # The registry validates source identity and section size; bind actual
        # mapped bytes as well before inspecting function/table contracts.
        manifest = registry.mapped_manifest(entry)
        for section in manifest['sections']:
            with (registry.ROOT / section['file']).open('rb') as stream:
                if hashlib.file_digest(stream, 'sha256').hexdigest() != section['sha256']:
                    raise ValueError('Mapped section SHA-256 mismatch')
        seeds = json.loads((entry['_dir'] / 'memory-reservations-facts.json').read_text())
        static = memory_map64.locate(memory_map64.SeedImage(entry['id'], seeds), facts=seeds)
    except (ImportError, OSError, ValueError, KeyError, registry.RegistryError) as error:
        # Error strings may contain local capture or firmware paths.
        result['static_exclusion_failure'] = type(error).__name__
    else:
        if (static['firmware_id'] != entry['id']
                or static['firmware_sha256'] != entry['source']['sha256']):
            raise ValueError('Static exclusions firmware identity mismatch')
        exclusions = static['fixed_reservations']
        for row in exclusions:
            interval(row)
        for row in result['observations']:
            lo, hi = interval(row)
            row['known_overlaps'] = [r['name'] for r in exclusions
                                    if lo < interval(r)[1] and interval(r)[0] < hi]
        result.update(static_exclusions_checked=True,
                      static_exclusions=[{key: row[key] for key in ('name', 'address', 'size')}
                                         for row in exclusions],
                      locator_failures=static['locator_failures'])
    return result
