"""Explicit offline timing control for the accepted/v2 empty-patch differential.

The control inserts scratch ARM instructions before native reset and restores
all changed registers and scratch bytes. It changes no device based on a PC.
Disappearing differences are timing-associated evidence, never exemptions.
"""
import csv
import json
from pathlib import Path
import struct

from tools import firmware_registry as registry, stock_facts
from . import xpp_audit_run as audit, xpp_audit_equivalence as paired, xpp_audit_ram as ram
from .xpp_audit_loader import LoaderSession, LoaderSubject

SCRATCH = 0xfff07000  # Inside the explicitly declared graph ROM-substitute RAM.


def inject_delay(board, instructions):
    """Run exactly N scratch instructions, with RAM/R12/CPSR/PC restored afterward."""
    if instructions <= 0:
        raise ValueError('timing control needs a positive instruction count')
    native = board.native
    pc = native.reg_read(0, audit.PC_JSON)
    cpsr = native.reg_read(0, audit.CPSR_JSON)
    r12 = native.reg_read(0, audit.REGS[12])
    if cpsr & 0x20 or not cpsr & 0x80:
        raise ValueError('delay requires ARM state with IRQs masked before native reset')
    old = bytes(board.read_physical(SCRATCH, 16))
    if instructions == 1:
        code = struct.pack('<I', 0xe320f000)  # NOP; explicit harness code, not stock firmware.
        stop = SCRATCH+4
    else:
        # SUBS r12,r12,#1; BNE loop; optional NOP. Two instructions per iteration.
        code = struct.pack('<3I', 0xe25cc001, 0x1afffffd, 0xe320f000)
        stop = SCRATCH+8+(4 if instructions % 2 else 0)
    before, ticks = board.instructions, board.virtual_ticks
    try:
        board.write_physical(SCRATCH, code)
        native.instruction_points(0, [stop])
        native.reg_write(0, audit.REGS[12], max(1, instructions//2))
        native.reg_write(0, audit.PC_JSON, SCRATCH)
        board.run(instructions+1)
        event = native.instruction_event()
        executed = board.instructions-before
        if event != (0, stop) or executed != instructions or board.failure:
            raise ValueError(f'delay did not execute exactly {instructions} instructions: '
                             f'{executed}, event={event}, failure={board.failure}')
        native.instruction_resume(*event)
    finally:
        board.write_physical(SCRATCH, old)
        native.reg_write(0, audit.REGS[12], r12)
        native.reg_write(0, audit.CPSR_JSON, cpsr)
        native.reg_write(0, audit.PC_JSON, pc)
    return dict(requested_instructions=instructions, executed_instructions=executed,
                elapsed_ticks=board.virtual_ticks-ticks, address=hex(SCRATCH),
                executable_bytes=code.hex(), scratch_bytes=16,
                restored=True, modified_registers=['R12', 'CPSR', 'PC'],
                substitution='explicit emulator-only pre-reset idle; no camera evidence')


def inject_tick_delay(board, ticks):
    """Spin in declared scratch code until the board reaches an exact virtual tick."""
    if ticks <= 0:
        raise ValueError('timing control needs positive ticks')
    native = board.native
    saved = {reg: native.reg_read(0, reg) for reg in (audit.PC_JSON, audit.CPSR_JSON, audit.REGS[12])}
    if saved[audit.CPSR_JSON] & 0x20 or not saved[audit.CPSR_JSON] & 0x80:
        raise ValueError('delay requires ARM state with IRQs masked before native reset')
    old = bytes(board.read_physical(SCRATCH, 16))
    code = struct.pack('<I', 0xeafffffe)  # B . ; explicit harness idle, no RAM stores.
    before, started = board.instructions, board.virtual_ticks
    try:
        board.write_physical(SCRATCH, code)
        native.instruction_points(0, [])
        native.reg_write(0, audit.PC_JSON, SCRATCH)
        board.run(ticks*16+16, pause_at_tick=started+ticks)
        if board.virtual_ticks != started+ticks or board.failure:
            raise ValueError(f'tick delay stopped at {board.virtual_ticks}, expected {started+ticks}')
    finally:
        board.write_physical(SCRATCH, old)
        for reg, value in saved.items():
            native.reg_write(0, reg, value)
    return dict(requested_ticks=ticks, elapsed_ticks=board.virtual_ticks-started,
                executed_instructions=board.instructions-before,
                address=hex(SCRATCH), executable_bytes=code.hex(), scratch_bytes=16,
                restored=True, modified_registers=['PC'],
                substitution='explicit emulator-only pre-reset idle until virtual tick; no camera evidence')


class DelayedLoaderSession(LoaderSession):
    def __init__(self, subject, firmware_id, *, observer, delay=0, delay_ticks=0):
        super().__init__(subject, firmware_id, patch=None, observer=observer, persistent=False)
        self.delay, self.delay_ticks, self.delay_receipt = delay, delay_ticks, None
        self.reset_observation = None
        self.reset_entry = self.bootstrap['reset_entry']
        self.add_points([self.reset_entry])

    def on_instruction(self, core, pc):
        if core == 0 and pc == self.reset_entry and self.delay_receipt is None:
            self.reset_observation = dict(instructions=self.clock(), ticks=self.board.virtual_ticks,
                                          core_instructions=list(self.board.native.instructions))
            self.board.native.instruction_resume(core, pc)
            self.points.discard(self.reset_entry)
            self.delay_receipt = (inject_tick_delay(self.board, self.delay_ticks) if self.delay_ticks
                                  else inject_delay(self.board, self.delay))
            self._apply_points()
            return True
        return super().on_instruction(core, pc)


def word(records, address):
    for record in records:
        if record['base'] <= address and address+4 <= record['base']+record['size']:
            with Path(record['path']).open('rb') as source:
                source.seek(address-record['base'])
                return struct.unpack('<I', source.read(4))[0]
    raise ValueError(f'word {address:#x} is outside captured RAM')


def owners(firmware_id, records):
    """Known ledger/fact extents plus observed, explicitly inferred ThreadX records."""
    entry = registry.load(firmware_id)
    output = []
    path = stock_facts.registered_ledger_file(entry, 'symbols.tsv')
    with path.open() as source:
        for row in csv.DictReader(source, delimiter='\t'):
            if row['end'].strip():
                low, high = audit.number(row['address']), audit.number(row['end'])
                output.append((low, high, dict(name=row['name'], source=str(path), kind=row['kind'])))
    mapping = paired.loader.load(firmware_id)[3]
    kernel = next(u for u in mapping['units'] if u['id'] == 0)
    low, size = kernel['bss'], kernel['bss_size']
    record = next(r for r in records if r['base'] <= low and low+size <= r['base']+r['size'])
    with Path(record['path']).open('rb') as source:
        source.seek(low-record['base'])
        data = source.read(size)
    for offset in range(0, len(data)-44, 4):
        values = struct.unpack_from('<11I', data, offset)
        if values[0] != 0x54485244:
            continue
        stack, end, capacity, name_at = values[3], values[4], values[5], values[10]
        if end+1-stack != capacity or not 0 < capacity <= 0x100000:
            continue
        try:
            text_record = next(r for r in records if r['base'] <= name_at < r['base']+r['size'])
            with Path(text_record['path']).open('rb') as source:
                source.seek(name_at-text_record['base'])
                name = source.read(32).split(b'\0')[0].decode('ascii').strip()
            if not name or not all(32 <= ord(c) < 127 for c in name):
                continue
        except (StopIteration, UnicodeError):
            continue
        at = low+offset
        evidence = dict(name=name, tcb=hex(at), inference='THRD id, name at +0x28, consistent stack bounds/size')
        output.append((at, at+44, dict(evidence, kind='observed ThreadX-compatible header')))
        if stack >= kernel['bss']+kernel['bss_size'] and at+0x150 <= low+size:
            output.append((at, at+0x150, dict(evidence,
                kind='ThreadX-compatible slot; inferred 0x150 application-thread stride',
                extent_inferred=True)))
        output.append((stack, end+1, dict(evidence, kind='observed ThreadX-compatible stack')))
    for unit in mapping['units']:
        if unit.get('bss_size'):
            output.append((unit['bss'], unit['bss']+unit['bss_size'],
                dict(name=f'unit-{unit["id"]} BSS; exact stock object unresolved',
                     source='update-load-map.json load_map', kind='BSS extent')))
    return sorted(output, key=lambda r:r[1]-r[0])


def owner_at(table, address):
    return next((dict(row, offset=hex(address-low)) for low,high,row in table
                 if low <= address < high), dict(name='unresolved stock object'))


def classify(firmware_id, files, output):
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    full = audit.stock_card(firmware_id)
    subject = LoaderSubject(full, files)
    strict = paired.run(firmware_id, full, subject, None, output/'original', capture_selected=True)
    (output/'original-strict.json').write_text(json.dumps(strict,indent=2)+'\n')
    evidence = strict['evidence']
    delta = (evidence['selected_counts']['0-0']['instructions']-
             evidence['reference_counts']['0-0']['instructions'])
    ticks = evidence['selected_counts']['0-0']['ticks']-evidence['reference_counts']['0-0']['ticks']
    reset_delta = evidence['selected_reset']['ticks']-evidence['reference_reset']['ticks']
    controls, counts = [], {}
    snapshots = evidence['selected_snapshots'] if reset_delta >= 0 else evidence['baseline_snapshots']
    original_by_label = {r['boundary']:r for r in evidence['boundaries']}
    def observe(session, group):
        index = counts.get(group, 0)
        counts[group] = index+1
        label = f'{group}-{index}'
        if label not in snapshots:
            controls.append(dict(boundary=label, error='original comparison boundary missing'))
            return
        allowed = paired.allowed_ranges(session.spec, session.sf, fixed_manifest,
                                         reference_manifest, rom, False)
        rows = [ram.compare(session.board, r, [(a['start'],a['end'],a['name']) for a in allowed],
                            capture=output/f'control-{label}-{i}.bin')
                for i,r in enumerate(snapshots[label])]
        raw = json.loads(Path(original_by_label[label]['ranges_file']).read_text())
        before = [(d['start'],d['end']) for r in raw['ram'] for d in r['ranges'] if d['allowed'] is None]
        after = [(d['start'],d['end']) for r in rows for d in r['ranges'] if d['allowed'] is None]
        gone, added = ram.subtract_ranges(before, after), ram.subtract_ranges(after, before)
        persisted = ram.subtract_ranges(before, gone)
        captured = [r['captured'] for r in rows]
        table = owners(firmware_id, captured)
        # Only two value triples per boundary: scalar evidence, not a RAM dump.
        examples = [dict(address=hex(a & ~3), owner=owner_at(table, a),
                         reference_value=hex(word(evidence['baseline_snapshots'][label], a & ~3)),
                         v2_value=hex(word(evidence['selected_snapshots'][label], a & ~3)),
                         controlled_value=hex(word(captured, a & ~3))) for a,b in persisted[:2]]
        detail = dict(boundary=label, controlled_ram=rows,
                      disappeared=[dict(start=a,end=b) for a,b in gone],
                      appeared=[dict(start=a,end=b) for a,b in added],
                      persistent_original=[dict(start=a,end=b,owner=owner_at(table,a)) for a,b in persisted],
                      remaining=[dict(start=a,end=b,owner=owner_at(table,a)) for a,b in after])
        path = output/f'classification-{label}.json'
        path.write_text(json.dumps(detail,indent=2)+'\n')
        controls.append(dict(boundary=label, instructions=session.clock(), ticks=session.board.virtual_ticks,
            original_outside_bytes=sum(b-a for a,b in before),
            controlled_outside_bytes=sum(b-a for a,b in after),
            disappeared_bytes=sum(b-a for a,b in gone), appeared_bytes=sum(b-a for a,b in added),
            examples=examples, artifact=str(path), artifact_sha256=audit.sha256(path.read_bytes())))
    from toolchains import arm_gnu
    _, fixed_manifest = paired.loader.build(firmware_id, toolchain=arm_gnu.bin_directory(registry.ROOT))
    reference_files, reference_manifest = paired.accepted_reference(firmware_id, full, None, output/'reference')
    rom = paired.loader.load(firmware_id)[4]
    if reset_delta > 0:
        session = paired.ReferenceSession(LoaderSubject(full, reference_files), firmware_id, observe,
                                          delay_ticks=reset_delta, observe_reset=True)
    elif reset_delta < 0:
        session = DelayedLoaderSession(subject, firmware_id, observer=observe, delay_ticks=-reset_delta)
    else:
        session = paired.ReferenceSession(LoaderSubject(full, reference_files), firmware_id, observe,
                                          observe_reset=True)
    try:
        session.run(600_000_000)
        result = session.finish()
        receipt = session.delay_receipt
    finally:
        session.board.close()
    report = dict(schema='xpp-loader-timing-control-v1', strict=strict,
                  kernel_instruction_delta=delta, kernel_tick_delta=ticks,
                  pre_reset_tick_delta=reset_delta, alignment='pre-reset virtual ticks',
                  controlled_reset=session.reset_observation,
                  entered_reset_ticks=session.reset_observation['ticks']+(receipt['elapsed_ticks'] if receipt else 0),
                  reset_alignment_exact=(session.reset_observation['ticks']+(receipt['elapsed_ticks'] if receipt else 0) ==
                      (evidence['selected_reset']['ticks'] if reset_delta >= 0 else evidence['reference_reset']['ticks'])),
                  shifted='accepted reference' if reset_delta >= 0 else 'v2 loader',
                  delay=receipt, boundaries=controls, failure=result['failure'],
                  interpretation='Differences disappearing under this explicit timing control are '
                    'consistent with timing-derived state; no range exemption or safety approval is inferred.')
    (output/'timing-control.json').write_text(json.dumps(report,indent=2)+'\n')
    return report
