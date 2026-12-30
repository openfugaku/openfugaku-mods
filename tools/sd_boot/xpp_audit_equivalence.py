"""Exact accepted-flash/SD-boot-v2 RAM differential at continuation boundaries.

All differing RAM byte ranges are retained in referenced ignored artifacts.
Only exact loader allocations from checked facts are exempted. There is no
inferred stock-write mask, percentage threshold or golden-file regeneration.
"""
import json
from pathlib import Path
import struct
from itertools import islice

from . import xpp_audit_run as audit, xpp_audit_rom
from .xpp_audit_loader import LoaderSession
from . import xpp_sd_boot_v2_loader as loader


class ReferenceUnavailable(ValueError):
    """The unchanged accepted builder cannot construct this reference."""


class ReferenceSession(audit.Session):
    def __init__(self, subject, firmware_id, observer, *, delay=0, delay_ticks=0, observe_reset=False):
        from fujimod.emulator.board import make_board
        self.observer = observer
        self.delay = delay
        self.delay_ticks = delay_ticks
        self.observe_reset = observe_reset
        self.reset_observation = None
        self.delay_receipt = None
        self.spec, self.sf, _, self.mapping, _, _ = loader.load(firmware_id)
        def factory(definition, assets):
            definition, assets, _ = xpp_audit_rom.prepare(definition, assets)
            self.ram_ranges = definition.execution['ram']
            return make_board(definition, assets)
        super().__init__(subject, firmware_id, persistent=False, board_factory=factory)
        self.vectors = {self.sf['payload']['address'] + i*4: i for i in range(3)}
        self.pending = {}
        self.reset_entry = loader.flash.load(firmware_id)['reset_entry']
        self.add_points([*self.vectors, *([self.reset_entry] if delay or delay_ticks or observe_reset else [])])

    def on_instruction(self, core, pc):
        if core == 0:
            if pc == self.reset_entry and self.reset_observation is None:
                from .xpp_audit_timing import inject_delay, inject_tick_delay
                self.reset_observation = dict(instructions=self.clock(), ticks=self.board.virtual_ticks,
                                              core_instructions=list(self.board.native.instructions))
                self.board.native.instruction_resume(core, pc)
                self.points.discard(pc)
                if self.delay_ticks:
                    self.delay_receipt = inject_tick_delay(self.board, self.delay_ticks)
                elif self.delay:
                    self.delay_receipt = inject_delay(self.board, self.delay)
                self._apply_points()
                return True
            if pc in self.vectors:
                group = self.vectors[pc]
                if group == 0:
                    continuation = self.board.native.reg_read(core, audit.REGS[3])
                elif group == 1:
                    sp = self.board.native.reg_read(core, audit.SP_JSON)
                    continuation = struct.unpack('<I', self.board.read_memory(sp+24, 4, core))[0]
                else:
                    continuation = self.sf['hooks']['unit7_map']['call']
                self.pending[continuation] = group
                self.add_points([continuation])
            elif pc in self.pending:
                self.observer(self, self.pending.pop(pc))
                self.points.discard(pc)
                self._apply_points()
        return super().on_instruction(core, pc)

    def finish(self):
        if self.names.get(self.read_mode()) == 'REC':
            self.observer(self, 3)
        return super().finish()



class ResetObservedLoaderSession(LoaderSession):
    def __init__(self, *args, **options):
        super().__init__(*args, **options)
        self.reset_observation = None
        self.reset_entry = self.bootstrap['reset_entry']
        self.add_points([self.reset_entry])

    def on_instruction(self, core, pc):
        if core == 0 and pc == self.reset_entry and self.reset_observation is None:
            self.reset_observation = dict(instructions=self.clock(), ticks=self.board.virtual_ticks,
                                          core_instructions=list(self.board.native.instructions))
            self.points.discard(self.reset_entry)
            self._apply_points()
        return super().on_instruction(core, pc)

def allowed_ranges(spec, sf, manifest, reference_manifest, rom, resident_present):
    """Exact named allocations; staging is never exempted after handoff."""
    layout = manifest['flash_layout']
    ranges = [dict(name='stage-2-image', start=0, end=sf['stage2']['size'],
                   evidence='segment-loader.json stage2.size'),
              dict(name='stage-2-scratch', start=sf['stage2']['size'], end=sf['payload']['address'],
                   evidence='segment-loader.json payload.address; stage-2 BSS/stacks below payload'),
              dict(name='SFV2-result', start=manifest['result_address'], end=manifest['result_address']+16,
                   evidence='fixed-loader manifest result_address'),
              dict(name='ROM-call-SRAM', start=rom['stack'] & ~0xfff, end=(rom['stack'] & ~0xfff)+0x1000,
                   evidence='explicit graph ROM callee substitution SRAM; rom-api.json stack/filesystem')]
    for owner, owned in (('fixed', layout), ('accepted', reference_manifest['layout'])):
        for name in ('hooks', 'reader', 'stack', 'result'):
            low, high = owned[name]
            ranges.append(dict(name=f'{owner}-flash-loader-{name}', start=low, end=high,
                               evidence=f'{owner} loader manifest layout.{name}'))
    if resident_present:
        r = spec['resident_space']
        ranges.append(dict(name='resident-space', start=r['address'], end=r['address']+r['size'],
                           evidence='sd-boot-v2.json resident_space; valid patch publishes an apply entry'))
    # Coalesce only overlapping allocations, keeping the evidence names. The
    # RAM comparator splits adjacent ranges and never widens their bounds.
    rows = []
    for row in sorted(ranges, key=lambda r: (r['start'], r['end'])):
        if rows and row['start'] < rows[-1]['end']:
            previous = rows[-1]
            previous['end'] = max(previous['end'], row['end'])
            previous['name'] += '+' + row['name']
            previous['evidence'] += '; ' + row['evidence']
        else:
            rows.append(dict(row))
    return rows


def run(firmware_id, full, subject, patch, output, full_card_directory=None, *, capture_selected=False,
        built=None):
    from . import xpp_audit_ram as ram
    from toolchains import arm_gnu
    from tools import firmware_registry as registry
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    if built is None:
        _, built = loader.build(firmware_id, toolchain=arm_gnu.bin_directory(registry.ROOT))
    manifest = built
    spec, sf, ff, _, rom, _ = loader.load(firmware_id)
    reference_files, reference_manifest = accepted_reference(
        firmware_id, full, patch, output / 'accepted-reference', full_card_directory)
    from .xpp_audit_loader import LoaderSubject
    reference_subject = LoaderSubject(full, reference_files)
    references, compared, counts = {}, [], {}
    reference_counts, selected_counts, captures = {}, {}, {}
    def key(group):
        index = counts.get(group, 0)
        counts[group] = index+1
        return f'{group}-{index}'
    def reference(session, group):
        label = key(group)
        reference_counts[label] = dict(instructions=session.clock(), ticks=session.board.virtual_ticks)
        references[label] = [ram.snapshot(session.board, row['base'], row['size'],
            output / f'reference-{label}-{index}.bin') for index, row in enumerate(session.ram_ranges)]
    baseline = ReferenceSession(reference_subject, firmware_id, reference, observe_reset=capture_selected)
    try:
        baseline.run(600_000_000)
        baseline_drawn = baseline.drawn()
        baseline_result = baseline.finish()
    finally:
        baseline.board.close()
    counts.clear()
    def compare(session, group):
        label = key(group)
        selected_counts[label] = dict(instructions=session.clock(), ticks=session.board.virtual_ticks)
        if label not in references:
            compared.append(dict(boundary=label, result='fail', reason='accepted flash reference boundary was not observed'))
            return
        state = struct.unpack('<I', session.board.read_physical(spec['resident_space']['address']+28, 4))[0]
        present = bool(struct.unpack('<I', session.board.read_physical(manifest['result_address']+8, 4))[0])
        allowed = allowed_ranges(spec, sf, manifest, reference_manifest, rom, present)
        rows = [ram.compare(session.board, record,
                            [(r['start'], r['end'], r['name']) for r in allowed],
                            capture=output / f'selected-{label}-{index}.bin' if capture_selected else None)
                for index, record in enumerate(references[label])]
        if capture_selected:
            captures[label] = [r['captured'] for r in rows]
        path = output / f'differences-{label}.json'
        path.write_text(json.dumps(dict(boundary=label, allowed=allowed, ram=rows), indent=2)+'\n')
        compared.append(dict(boundary=label, result='fail' if any(r['outside_bytes'] for r in rows) else 'pass',
            differing_bytes=sum(r['differing_bytes'] for r in rows),
            outside_bytes=sum(r['outside_bytes'] for r in rows),
            first_differing_ranges=list(islice((d for r in rows for d in r['ranges']), 16)),
            first_outside_ranges=list(islice((d for r in rows for d in r['ranges']
                                              if d['allowed'] is None), 16)),
            ranges_file=str(path), ranges_sha256=audit.sha256(path.read_bytes()),
            resident_state=state, allowed=allowed))
    selected_class = ResetObservedLoaderSession if capture_selected else LoaderSession
    session = selected_class(subject, firmware_id, patch=patch, observer=compare,
                             built=built, persistent=False)
    try:
        session.run(600_000_000)
        selected_drawn = session.drawn()
        selected_result = session.finish()
    finally:
        session.board.close()
    seen = {row['boundary'] for row in compared}
    absent = sorted(set(references) - seen)
    groups = {int(label.split('-')[0]) for label in seen}
    failures = [r for r in compared if r['boundary'] == '0-0' and r['result'] == 'fail']
    if (absent or groups != {0, 1, 2, 3} or baseline_result['failure'] or
            selected_result['failure'] or not baseline_drawn or not selected_drawn):
        failures.append(dict(missing_pairs=absent, observed_groups=sorted(groups),
                             reference_failure=baseline_result['failure'], loader_failure=selected_result['failure'],
                             reference_drew=baseline_drawn, loader_drew=selected_drawn))
    if any(o['group'] == 0 for o in selected_result['loader']['observations']):
        if selected_result['loader']['staging_zero_at_kernel'] is not True:
            failures.append(dict(staging='not zero at kernel handoff'))
    return audit.result('loader-equivalence', 'fail' if failures else 'pass',
        'kernel RAM differs outside exact named loader ranges or a comparison boundary is missing' if failures else
        'kernel RAM equals the accepted empty flash loader outside exact allocations; later RAM differences are informational',
        dict(pairing='accepted empty flash loader' if patch is None else 'accepted from-card flash loader',
             reference_files={n: dict(bytes=len(d), sha256=audit.sha256(d)) for n,d in reference_files.items()},
             reference_manifest=reference_manifest,
             reference_counts=reference_counts, selected_counts=selected_counts,
             reference_reset=baseline.reset_observation,
             selected_reset=getattr(session, 'reset_observation', None),
             selected_snapshots=captures,
             boundaries=compared, coverage_failures=failures, reference_mode=baseline_result['timeline'][-1]['name'],
             loader_mode=selected_result['timeline'][-1]['name'],
             baseline_snapshots=references))


def accepted_reference(firmware_id, full, patch, output, full_card_directory=None):
    """Use the unchanged accepted builders; never approximate a refused reference."""
    from . import xpp_flash_loader as flash, xpp_segment_loader as segments
    from toolchains import arm_gnu
    from tools import firmware_registry as registry
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    sf, _, stage2, ffsys = segments.load(firmware_id)
    ff = flash.load(firmware_id)
    compiler = arm_gnu.bin_directory(registry.ROOT)
    if patch is None:
        canonical = segments.build(stage2, [], sf, toolchain=compiler)
        reader, provenance = flash.compile_reader(ff, sf, toolchain=compiler)
        ffboot, layout = flash.transport(reader, canonical.ffboot[sf['payload']['address']:],
                                         ff, sf, toolchain=compiler)
        files = {'ffboot.bin': ffboot, 'ffsys.bin': ffsys}
        manifest = dict(kind='accepted-flash-empty-patch-set', layout=layout,
                        compiler=provenance, tables=canonical.tables,
                        stage2_sha256=audit.sha256(stage2))
    else:
        if full_card_directory is None:
            raise ValueError('accepted patched reference requires a composed full-image directory')
        pair = output / 'full-image-pair'
        pair.mkdir(exist_ok=True)
        (pair / 'stock-ffboot.bin').write_bytes(audit.stock_card(firmware_id).ffboot)
        (pair / 'ffboot.bin').write_bytes(full.ffboot)
        (pair / 'ffsys.bin').write_bytes(full.ffsys)
        try:
            files, manifest = flash.from_card(firmware_id, pair, toolchain=compiler)
        except ValueError as error:
            raise ReferenceUnavailable(str(error)) from error
    for name, data in files.items():
        (output / name).write_bytes(data)
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
    return files, manifest
