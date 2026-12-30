"""Bounded A7 RAM-store attribution, independent of stock scheduling state.

The native memory observer cannot watch unbacked MMIO. That coverage gap is
reported separately, never converted to a pass for all loader stores.
"""
from . import xpp_audit_run as audit


def complement(spans):
    result, cursor = [], 0
    for low, high in sorted(spans):
        if low > cursor:
            result.append((cursor, low))
        cursor = max(cursor, high)
    if cursor < 1 << 32:
        result.append((cursor, 1 << 32))
    return result


def allocations(spec, sf, bootstrap, patch):
    rows = [dict(name='stage-2-image', start=0, end=sf['stage2']['size']),
            dict(name='stage-2-scratch', start=sf['stage2']['size'], end=sf['payload']['address']),
            dict(name='ROM-call-SRAM', start=0xfff0d000, end=0xfff0e000),
            dict(name='SFV2-result', start=bootstrap['result_address'],
                 end=bootstrap['result_address']+16)]
    for name in ('hooks', 'reader', 'stack', 'result'):
        low, high = bootstrap['flash_layout'][name]
        rows.append(dict(name='flash-loader-'+name, start=low, end=high))
    for name in ('unit6_loaded', 'unit7_map'):
        site = sf['hooks'][name]['address']
        rows.append(dict(name='fixed-hook-site-'+name, start=site, end=site+4))
    flag = sf['stage2']['boot_source_flag']['address']
    rows.append(dict(name='stage-2-boot-source-flag', start=flag, end=flag+4))
    staging = spec['staging']
    rows.append(dict(name='ROM-patch-staging', start=staging['address'], end=staging['address']+staging['size']))
    if patch is not None:
        from tools.boot_patch import format as fmt
        try:
            decoded = fmt.decode(patch)
        except ValueError:
            pass  # Invalid envelopes receive no patch destination allowances.
        else:
            r = spec['resident_space']
            rows.append(dict(name='patch-resident', start=r['address'], end=r['address']+r['size']))
            immediate = spec['immediate_ranges']
            for index, run in enumerate(decoded.immediate):
                if any(row['address'] <= run.address and
                       run.address + len(run.new) <= row['address'] + row['size']
                       for row in immediate):
                    rows.append(dict(name=f'declared-patch-run-{index}', start=run.address,
                                     end=run.address+len(run.new)))
            for index, run in enumerate((r for group in decoded.groups for r in group.runs),
                                        start=len(decoded.immediate)):
                if run.new:
                    rows.append(dict(name=f'declared-patch-run-{index}', start=run.address, end=run.address+len(run.new)))
    return rows


# The resident runs on a borrowed stock stack. A larger local area needs a review
# of that stack's headroom, not a wider allowance here.
RESIDENT_LOCAL_LIMIT = 0x80


def resident_local_bytes(prologue):
    """Return the locals reserved by the resident's exact A32 prologue, or None.

    The compiler chooses the size, so it is read from ``sub sp, sp, #imm8``
    (rotation zero). It must keep the AAPCS 8-byte stack alignment after the
    nine-register push and stay within ``RESIDENT_LOCAL_LIMIT``.
    """
    if (len(prologue) != 3 or prologue[:2] != (0xe92d4ff0, 0xe1a04000)
            or prologue[2] & 0xffffff00 != 0xe24dd000):
        return None
    size = prologue[2] & 0xff
    if not 0 < size <= RESIDENT_LOCAL_LIMIT or (36+size) % 8:
        return None
    return size


def resident_frames(patch):
    """Name only call frames proved by the shipped A32 prologues and wrapper.

    This is not a stock-stack allowance: the PC, entry SP, live SP and exact
    machine instructions all have to identify one of these allocated frames.
    An unrecognized compiler layout receives no deeper frame allowance.
    """
    if patch is None:
        return []
    import struct
    from tools.boot_patch import format as fmt
    try:
        decoded = fmt.decode(patch)
    except ValueError:
        return []
    base = decoded.resident_address + fmt.RESIDENT_DATA_OFFSET
    wrapper = decoded.resident_address + decoded.apply_entry
    code = decoded.apply_code
    def words(address, count):
        offset = address-base
        if offset < 0 or offset+count*4 > len(code):
            return ()
        return struct.unpack_from('<'+'I'*count, code, offset)
    prologue = words(wrapper, 10)
    if (len(prologue) != 10 or prologue[:6] !=
            (0xe92d4007, 0xe58d3000, 0xe1a03002, 0xe1a02001, 0xe1a01000, 0xe59f0008)
            or prologue[6] & 0xff000000 != 0xeb000000
            or prologue[7:] != (0xe28dd00c, 0xe49df004, decoded.resident_address)):
        return []
    relative = prologue[6] & 0xffffff
    if relative & 0x800000:
        relative -= 1 << 24
    callee = wrapper+24+8+relative*4
    if callee >= wrapper:
        return []
    callee_prologue = words(callee, 3)
    local_bytes = resident_local_bytes(callee_prologue)
    if local_bytes is None:
        return []
    evidence = dict(apply_code_sha256=audit.sha256(code),
                    wrapper_prologue=list(prologue), callee_prologue=list(callee_prologue),
                    hook_save_bytes=56, wrapper_save_bytes=16,
                    callee_save_bytes=36, callee_local_bytes=local_bytes)
    return [dict(name='resident-wrapper-frame', source_start=wrapper, source_end=wrapper+36,
                 frame_bytes=56+16, evidence=evidence),
            dict(name='resident-apply-frame', source_start=callee, source_end=wrapper,
                 frame_bytes=56+16+36+local_bytes, evidence=evidence)]


class StoreAudit:
    def __init__(self, session, source_ranges, targets):
        self.session, self.sources, self.targets = session, source_ranges, targets
        self.initial_sources = list(source_ranges)
        self.initial_targets = list(targets)
        self.counts, self.bad, self.violations = {}, {}, []
        self.windows = self.stores = self.host_stores = 0
        self.active = False
        self.frames = {}
        self.resident_frames = resident_frames(getattr(session, 'patch', None))
        self.borrowed_frames = {}

    def begin(self):
        if not self.active:
            s = self.session
            ranges = [(r['base'], r['base']+r['size']) for r in s.ram_ranges]
            try:
                # Write-only: the loader runs from watched RAM, and a fetch or read record
                # would count against the bound like a store.
                s.board.native.memory_write_watch_begin(ranges, limit=1_000_000,
                                                        exclude_pcs=complement(self.sources))
            except (AttributeError, TypeError):
                # A FujiMod build whose write watch takes no PC exclusion.
                s.board.native.memory_watch_begin(ranges, limit=1_000_000,
                                                  exclude_pcs=complement(self.sources))
            self.active = True
            s._memory_active = True
            s._memory_window_start = s.clock()

    def accept(self, record, host=False):
        address, size = record['physical'], record['size']
        target = next((r['name'] for r in self.targets
                       if r['start'] <= address and address+size <= r['end']), None)
        if target is None:
            # The assembly hook reserves exactly 56 bytes before calling the
            # resident. Deeper resident frames are deliberately not inferred.
            for core, high in self.frames.items():
                if record.get('core') == core and high-56 <= address and address+size <= high:
                    target = f'hook-register-save-core-{core}'
                    break
                for frame in self.resident_frames:
                    low = high-frame['frame_bytes']
                    if (record.get('core') == core
                            and frame['source_start'] <= record.get('pc', -1) < frame['source_end']
                            and low <= record.get('sp', -1) <= high-56
                            and low <= address and address+size <= high-56):
                        target = f"{frame['name']}-core-{core}"
                        key = (target, low, high-56)
                        self.borrowed_frames[key] = dict(name=target, start=low, end=high-56,
                                                         evidence=frame['evidence'])
                        break
                if target is not None:
                    break
        if host:
            self.host_stores += 1
        else:
            self.stores += 1
        key = (record.get('pc'), target)
        row = self.counts.setdefault(key, dict(pc=record.get('pc'), target=target, stores=0,
                                              first_address=address, last_end=address+size))
        row['stores'] += 1
        row['first_address'] = min(row['first_address'], address)
        row['last_end'] = max(row['last_end'], address+size)
        if target is None:
            key = (record.get('pc'), address, size)
            bad = self.bad.setdefault(key, dict(record, count=0))
            bad['count'] += 1

    def flush(self, rearm=False):
        if not self.active:
            return
        s = self.session
        state = s.board.native.memory_watch_state()
        if state.get('violation'):
            self.violations.append(state['violation'])
        for record in state.get('records', []):
            if record.get('source') == 'cpu-write':
                if not any(a <= record['pc'] < b for a,b in self.sources):
                    self.violations.append('native PC exclusion did not retain only loader code')
                self.accept(record)
        s.board.native.memory_watch_end()
        self.active = s._memory_active = False
        self.windows += 1
        if rearm:
            self.begin()

    def result(self):
        self.flush()
        return audit.result('loader-ram-writes', 'fail' if self.bad else 'unchecked' if self.violations or not self.stores else 'pass',
            'loader RAM stores outside named allocations' if self.bad else
            'incomplete RAM store observation' if self.violations or not self.stores else
            'all observed loader CPU and host ROM RAM stores target named allocations',
            dict(cpu_stores=self.stores, host_rom_stores=self.host_stores, windows=self.windows,
                 initial_source_pc_ranges=self.initial_sources, post_reset_source_pc_ranges=self.sources, initial_allowed=self.initial_targets, post_reset_allowed=self.targets, counts=list(self.counts.values()),
                 resident_frame_policy=self.resident_frames, borrowed_frames=list(self.borrowed_frames.values()),
                 unexpected=list(self.bad.values()), violations=self.violations,
                 scope='Backed RAM only; MMIO is not observable with this API'))
