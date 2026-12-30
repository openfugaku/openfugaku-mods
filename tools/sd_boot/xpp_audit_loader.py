"""Conservative SD boot v2 loader audit, separate from the full-image mod checks.

Graph runs explicitly substitute the three ROM file calls. They execute the
shipped loader and stock flash path; they are not ROM or camera evidence.
Exact RAM differences and ordered flash operations are checked separately;
missing flash payload history remains an explicit unchecked check.
"""
import json
from pathlib import Path
import struct
import time

from tools import stock_facts
from tools import firmware_registry as registry
from . import xpp_audit_run as audit, xpp_mods

KIND = 'xpp-fixed-sd-boot-v2-loader'


def is_loader(directory):
    path = Path(directory) / 'manifest.json'
    return path.is_file() and json.loads(path.read_text()).get('kind') == KIND


def files_record(files):
    return {name: dict(bytes=len(data), sha256=audit.sha256(data))
            for name, data in files.items()}


def identity(files, rebuilt, patch=None, expected_patch=None, error=None):
    differences = [name for name in ('ffboot.bin', 'ffsys.bin')
                   if files.get(name) != rebuilt.get(name)]
    evidence = dict(actual=files_record(files), rebuilt=files_record(rebuilt),
                    rebuilt_patch_sha256=None if expected_patch is None else audit.sha256(expected_patch))
    if differences:
        return audit.result('loader-identity', 'fail',
                            'fixed loader files differ from the source rebuild',
                            dict(evidence, different=differences))
    if error:
        return audit.result('loader-identity', 'unchecked', error, evidence)
    if patch is not None and expected_patch is None:
        return audit.result('loader-identity', 'unchecked',
                            'patch has no declared mods receipt to rebuild', evidence)
    if patch != expected_patch:
        return audit.result('loader-identity', 'fail',
                            'FMPATCH.BIN differs from the declared mods rebuild', evidence)
    return audit.result('loader-identity', 'pass',
                        'fixed loader files and declared patch rebuild byte-identically', evidence)


class LoaderSubject(audit.Subject):
    def __init__(self, full, files, *, device_order_regions=()):
        super().__init__('sd-boot-v2', files['ffboot.bin'], files['ffsys.bin'],
                         audit=full.audit, regions=full.regions, words=full.words,
                         entries=full.entries, data=full.data, code=full.code,
                         instruction_spans=full.instruction_spans,
                         symbols=full.symbols, source=full.source, ram_image=full.ram_image)
        self.full = full
        self._device_order_regions = device_order_regions

    @property
    def device_order_regions(self):
        return self._device_order_regions


def word_group(address, mapping, early_units):
    for unit in mapping['units']:
        if unit['address'] <= address and address+4 <= unit['address']+unit['source']['decoded_size']:
            if unit['id'] in early_units:
                return 0
            if unit['id'] in (6, 7):
                return unit['id']-5
    raise ValueError(f'declared word {address:#x} is outside initialized patchable firmware units')


class LoaderSession(audit.Session):
    """Only mount/open/read are host substitutions; hooks and resident execute."""
    def __init__(self, subject, firmware_id, *, patch, observer=None, built=None,
                 definition_hook=None, **options):
        from . import xpp_audit_rom
        from . import xpp_sd_boot_v2_loader as loader
        from fujimod.emulator.board import make_board
        self.observer = observer
        self.definition_hook = definition_hook
        self.patch = patch
        self.offset = 0
        self.rom_calls = []
        self.observations = []
        self.ready_words = set()
        self.map_range = None
        self.pending = {}
        self.spec, self.sf, self.bootstrap, self.mapping, _, _ = loader.load(firmware_id)
        self.word_groups = {audit.number(w['address']): word_group(audit.number(w['address']),
            self.mapping, self.sf['early_units']) for w in subject.words}
        def factory(definition, assets):
            definition, assets, self.rom = xpp_audit_rom.prepare(definition, assets)
            self.ram_ranges = definition.execution['ram']
            if self.definition_hook is not None:
                definition = self.definition_hook(definition) or definition
            self.device_order_definition = definition
            return make_board(definition, assets)
        files = dict(options.pop('card_files', None) or {})
        if patch is not None:
            files['FMPATCH.BIN'] = patch
        super().__init__(subject, firmware_id, card_files=files,
                         board_factory=factory, flash_operations=True, **options)
        self.rom_points = {self.rom[name]: name for name in ('mount', 'open', 'read')}
        self.vectors = {self.sf['payload']['address'] + index * 4: index for index in range(3)}
        self.add_points([*self.rom_points, *self.vectors])
        from . import xpp_audit_stores
        from toolchains import arm_gnu
        if built is None:
            _, built = loader.build(firmware_id, toolchain=arm_gnu.bin_directory(registry.ROOT))
        self.store_reset = self.bootstrap['reset_entry']
        self.store_initial = True
        self.store_hooks = set()
        self.store_returns = {}
        layout = built['flash_layout']
        targets = xpp_audit_stores.allocations(self.spec, self.sf, built, patch)
        sources = [(0, layout['stub_size']),
                   (built['entry_address'], len(subject.ffboot)),
                   tuple(layout['reader']), tuple(layout['hooks']),
                   (self.spec['resident_space']['address'],
                    self.spec['resident_space']['address']+self.spec['resident_space']['size'])]
        # Loader-only scenarios have independent unchanged full-image mod checks;
        # their memory observer records loader stores instead of stock mod reads.
        if self._memory_active:
            self.board.native.memory_watch_end()
            self._memory_active = False
        self.store_audit = xpp_audit_stores.StoreAudit(self, sources, targets)
        self.add_points([self.store_reset])
        self.store_audit.begin()

    def flush_memory_watch(self, *, rearm=True):
        if hasattr(self, 'store_audit'):
            self.store_audit.flush(rearm=rearm)
        else:
            super().flush_memory_watch(rearm=rearm)


    def on_instruction(self, core, pc):
        if core == 0 and pc == self.store_reset and self.store_initial:
            self.store_audit.flush()
            self.store_initial = False
            self.store_audit.sources = self.store_audit.sources[3:]
            self.store_audit.targets = [r for r in self.store_audit.targets
                                        if r['name'] != 'ROM-patch-staging']
        if pc in self.vectors:
            self.store_hooks.add(core)
            self.store_audit.frames[core] = self.board.native.reg_read(core, audit.SP_JSON)
            group = self.vectors[pc]
            if group == 0:
                destination = self.board.native.reg_read(core, audit.REGS[3])
            elif group == 1:
                destination = struct.unpack('<I', self.board.read_memory(
                    self.store_audit.frames[core]+24, 4, core))[0]
            else:
                destination = self.sf['hooks']['unit7_map']['call']
            self.store_returns[core, destination] = group
            self.add_points([destination])
            self.store_audit.begin()
        elif (core, pc) in self.store_returns:
            self.store_returns.pop((core, pc))
            self.store_audit.flush()
            self.store_hooks.discard(core)
            self.store_audit.frames.pop(core, None)
            if pc not in self.pending and not any(p == pc for c,p in self.store_returns):
                self.points.discard(pc)
                self._apply_points()
            if self.store_hooks:
                self.store_audit.begin()
        if pc in self.rom_points:
            self.rom_call(core, pc)
            return True
        if core == 0 and pc in self.vectors:
            group = self.vectors[pc]
            if group == 2:
                self.map_range = tuple(self.board.native.reg_read(core, audit.REGS[n]) for n in (0,1))
            if group == 0:
                continuation = self.board.native.reg_read(core, audit.REGS[3])
            elif group == 1:
                sp = self.board.native.reg_read(core, audit.SP_JSON)
                continuation = struct.unpack('<I', self.board.read_memory(sp + 24, 4, core))[0]
            else:
                continuation = self.sf['hooks']['unit7_map']['call']
            self.pending[continuation] = group
            self.add_points([continuation])
            if group == 0:
                staging = self.spec['staging']
                self.staging_zero = not any(self.board.read_memory(
                    staging['address'], staging['size'], 0))
        elif core == 0 and pc in self.pending:
            group = self.pending.pop(pc)
            self.observe(group)
            if not any(p == pc for c,p in self.store_returns):
                self.points.discard(pc)
            self._apply_points()
        return super().on_instruction(core, pc)

    def rom_call(self, core, pc):
        args = [self.board.native.reg_read(core, audit.REGS[n]) for n in range(4)]
        name = self.rom_points[pc]
        status = 0
        if name == 'open':
            if bytes(self.board.read_memory(args[1], 12, core)) != b'FMPATCH.BIN\0':
                raise ValueError('loader requested an undeclared file')
            status = 1 if self.patch is None else 0
            if self.patch is not None:
                self.board.write_memory(self.rom['filesystem'] + 0x20,
                                        struct.pack('<I', len(self.patch)), core)
        elif name == 'read':
            if self.patch is None or args[2] > 0xffff:
                raise ValueError('invalid ROM substitute read')
            data = self.patch[self.offset:self.offset + args[2]]
            self.board.write_memory(args[1], data, core)
            self.board.write_memory(args[3], struct.pack('<H', len(data)), core)
            self.offset += len(data)
        if name == 'open' and self.patch is not None:
            self.store_audit.accept(dict(source='host-ROM-open', pc=pc, core=core,
                physical=self.rom['filesystem']+0x20, size=4), host=True)
        elif name == 'read':
            for address, size in ((args[1], len(data)), (args[3], 2)):
                if size:
                    self.store_audit.accept(dict(source='host-ROM-read', pc=pc, core=core,
                        physical=address, size=size), host=True)
        self.rom_calls.append(dict(name=name, arguments=args, status=status))
        self.board.native.reg_write(core, audit.REGS[0], status)
        self.board.native.reg_write(core, audit.PC_JSON,
                                   self.board.native.reg_read(core, audit.LR_JSON))
        # Resume after redirecting PC: otherwise the one-shot skip marker
        # suppresses the next call to this same ROM entry.
        self.board.native.instruction_resume(core, pc)

    def observe(self, group):
        if group in (0,1):
            self.ready_words.update(a for a,g in self.word_groups.items() if g <= group)
        elif group == 2:
            low, size = self.map_range
            self.ready_words.update(a for a,g in self.word_groups.items()
                                    if g < 2 or low <= a and a+4 <= low+size)
        else:
            self.ready_words.update(self.word_groups)
        rows, words = [], []
        full = self.subject.full.ffboot
        for low, high in self.subject.code:
            rows.append(compare_bytes('mod-code-rodata', low, full[low:high],
                bytes(self.board.read_physical(low, high-low))))
        for word in self.subject.words:
            address = audit.number(word['address'])
            if address in self.ready_words:
                words.append(compare_bytes(word.get('symbol') or word.get('name') or 'word',
                    address, full[address:address+4], bytes(self.board.read_physical(address, 4))))
        self.observations.append(dict(group=group, instructions=self.clock(), ranges=rows, words=words))
        if self.observer is not None:
            self.observer(self, group)

    def finish(self):
        if self.names.get(self.read_mode()) == 'REC':
            self.observe(3)
        record = dict(ram_writes=self.store_audit.result(), rom_substitutions=self.rom_calls,
                      patch_bytes_read=self.offset,
                      staging_zero_at_kernel=getattr(self, 'staging_zero', None),
                      observations=self.observations,
                      stage2_flag=struct.unpack('<I', self.board.read_memory(
                          self.sf['stage2']['boot_source_flag']['address'], 4, 0))[0],
                      result=list(struct.unpack('<4I', self.board.read_memory(self.bootstrap['layout']['result'] + 0x40, 16, 0))))
        return dict(super().finish(), loader=record)


def compare_bytes(name, address, expected, actual):
    import numpy as np
    if len(expected) != len(actual):
        return dict(name=name, address=hex(address), bytes=len(actual), error='extent mismatch')
    differences = np.flatnonzero(np.frombuffer(expected, dtype='u1') != np.frombuffer(actual, dtype='u1'))
    return dict(name=name, address=hex(address), bytes=len(actual),
                expected_sha256=audit.sha256(expected), actual_sha256=audit.sha256(actual),
                differing_bytes=len(differences),
                first_differences=[hex(address + int(i)) for i in differences[:16]])



def patched_destinations(run):
    observations = run['loader']['observations']
    groups = {o['group'] for o in observations}
    if groups != {0,1,2,3}:
        return audit.result('loader-patched-destinations', 'unchecked',
                            'not every trigger and idle REC was observed', dict(groups=sorted(groups)))
    rows = [r for o in observations for r in (*o['ranges'], *o['words'])]
    bad = [r for r in rows if r.get('error') or r['differing_bytes']]
    return audit.result('loader-patched-destinations', 'fail' if bad else 'pass',
        'patched words or immutable mod bytes differ from the full-image card at a trigger or REC' if bad else
        'every ready declared word and immutable mod byte equals the full-image card at every trigger and REC',
        dict(ranges=rows))

def operation_sequence(records):
    return [{k:v for k,v in row.items() if k != 'tick'} if isinstance(row, dict) else row
            for row in records]


def boot_check(firmware_id, name, run, stock, goal, control, subject):
    if stock is None:
        return audit.result(name, 'unchecked', 'stock scenario did not run')
    if goal == 'UPDATE':
        row = audit.updater_state(run, stock, audit._names_for(firmware_id), audit.updater_final(firmware_id))
    elif goal == 'JIG':
        row = audit.jig_state(run, stock, control, subject, audit._names_for(firmware_id))
    else:
        rows = dict(trajectory=audit.equivalence_check(run, stock, control, {}, goal),
                    persistent=audit.diff_check(run, stock, subject, control))
        row = audit.combine(rows)
    row = dict(row, id=name)
    state = run.get('loader', {}).get('result')
    if state is not None and (state[0] != 0x32564653 or state[2] != 0 or state[1] == 0):
        return audit.result(name, 'fail', 'missing/invalid patch published an apply entry or success',
                            dict(result=state))
    if run.get('loader', {}).get('stage2_flag', 0) != 0:
        return audit.result(name, 'fail', 'stage-2 flash-loading flag was not cleared')
    if run.get('scenario_error'):
        return audit.result(name, 'fail', 'loader scenario failed', dict(error=run['scenario_error']))
    if run.get('flash') is not None and stock.get('flash') is not None:
        if run['flash'] != stock['flash']:
            return audit.result(name, 'fail', 'loader flash contents differ from stock')
    mine_ops, stock_ops = run.get('flash_operations'), stock.get('flash_operations')
    if mine_ops is not None and stock_ops is not None and operation_sequence(mine_ops) != operation_sequence(stock_ops):
        return audit.result(name, 'fail', 'ordered flash operation records differ from stock',
                            dict(loader=mine_ops, stock=stock_ops))
    if row['result'] == 'pass' and (mine_ops is None or stock_ops is None):
        row.update(result='unchecked', reason='ordered flash operation records are unavailable')
    if row['result'] == 'pass':
        # Older native records have only extents and order. A later erase
        # can hide different program bytes from the final-overlay check.
        if not mine_ops:
            history = 'pass: no flash program or erase'
        elif all(isinstance(operation, dict) and
                 (operation.get('kind') == 'erase' or operation.get('payload_sha256'))
                 for operation in mine_ops):
            history = 'pass: ordered flash operations and program payload hashes match'
        else:
            history = 'unchecked: program payload hashes are not exposed'
        row['evidence'] = dict(comparison=row.get('evidence'),
                               loader_operations=mine_ops, stock_operations=stock_ops,
                               payload_history=history)
    return row


def jig_accepted(run, reference, subject, firmware_id, control, *, patched=False):
    """Deciding flash-path JIG comparison; no persistent byte is masked."""
    state = audit.jig_state(run, reference, control, subject, audit._names_for(firmware_id))
    mine, theirs = run.get('flash_operations'), reference.get('flash_operations')
    operations = audit.result('ordered-flash',
        'unchecked' if mine is None or theirs is None else
        'pass' if operation_sequence(mine) == operation_sequence(theirs) else 'fail',
        'ordered erase/program completions compared without elapsed ticks',
        dict(loader=mine, accepted=theirs))
    loader = run.get('loader') or {}
    result = loader.get('result')
    valid = (result is not None and result[0] == 0x32564653 and
             (result[1] == 0 and result[2] != 0 if patched else result[1] != 0 and result[2] == 0)
             and loader.get('stage2_flag') == 0)
    invariants = audit.result('loader-state', 'pass' if valid and not run.get('scenario_error') else 'fail',
        'loader result, apply entry, stage-2 flag and scenario checked',
        dict(result=result, stage2_flag=loader.get('stage2_flag'), error=run.get('scenario_error')))
    stores = loader.get('ram_writes') or audit.result('loader-ram-writes','unchecked','RAM stores were not attributed')
    return dict(audit.combine(dict(state=state, ordered_flash=operations, invariants=invariants,
                                   ram_stores=stores)), id='loader-jig-accepted')


def accepted_jig_reference(firmware_id, plain, root):
    from . import xpp_audit_equivalence as equivalence, xpp_audit_rom
    from fujimod.emulator.board import make_board
    files, manifest = equivalence.accepted_reference(firmware_id, plain, None, root/'accepted-empty-jig-card')
    def factory(definition, assets):
        definition, assets, _ = xpp_audit_rom.prepare(definition, assets)
        return make_board(definition, assets)
    runs, records = [], []
    for name in ('accepted-empty-jig', 'accepted-empty-jig-control'):
        session = audit.Session(LoaderSubject(plain, files), firmware_id, usb=True,
                                flash_operations=True, board_factory=factory)
        try:
            logs = audit.jig_scenario(session)
            run = audit.normal(dict(session.finish(), log=logs))
        finally:
            session.board.close()
        path = root/f'{name}.json'
        path.write_text(json.dumps(run,indent=2)+'\n')
        records.append(dict(path=str(path),sha256=audit.sha256(path.read_bytes())))
        runs.append(run)
    control = audit.control_of(*runs)
    return runs[0], control, dict(runs=records, control=control,
                                  files=files_record(files), manifest=manifest)


def receipt_directories(declared, firmware_id):
    """Resolve source mods; library/generated owners are verified after rebuilding."""
    from . import xpp_availability
    catalog = xpp_availability.compiled_mod_directories(firmware_id)
    directories, seen = [], set()
    for row in declared['mods']:
        name = row['name']
        if name in seen:
            raise ValueError(f'duplicate receipt owner: {name}')
        seen.add(name)
        if name in catalog:
            directories.append(catalog[name])
        elif not name.startswith('lib-'):
            raise ValueError(f'unknown mod receipt owner: {name}')
    if not directories:
        raise ValueError('patch receipt declares no source mods')
    return directories


def verify_receipt_closure(declared, manifest):
    if declared['mods'] != manifest['mods']:
        raise ValueError('rebuilt mod/library source closure differs from the receipt')


def run_loader_one(firmware_id, target, patch, script, settings, built, *, preserve=None,
                   cache_path=None):
    """One loader-card start in a worker process: the scenario script and its normalised run.

    The worker also writes the run's preserved copy and cache entry, so the parent never
    serialises the large record again."""
    session = LoaderSession(target, firmware_id, patch=patch, built=built, **settings)
    try:
        logs = getattr(audit, script)(session)
        run = audit.normal(dict(session.finish(), log=logs))
    finally:
        session.board.close()
    if cache_path is not None:
        cached = Path(cache_path)
        cached.parent.mkdir(parents=True, exist_ok=True)
        temporary = cached.with_suffix('.tmp')
        temporary.write_text(json.dumps(run))
        temporary.replace(cached)
    if preserve is not None:
        Path(preserve).write_text(json.dumps(run, indent=2) + '\n')
    return run


def run_equivalence(firmware_id, full, subject, patch, output, full_card_directory, built):
    """The accepted-flash RAM differential in a worker process; raises ReferenceUnavailable."""
    from . import xpp_audit_equivalence
    return xpp_audit_equivalence.run(firmware_id, full, subject, patch, output,
                                     full_card_directory, built=built)


def run_report(firmware_id, card, **options):
    from . import xpp_sd_boot_v2_loader as loader
    from . import xpp_audit_equivalence
    from toolchains import arm_gnu
    from tools.boot_patch.xpp import load_facts
    from tools.boot_patch.build import build_boot_patch
    phase_times = []
    started = time.monotonic()
    directory = Path(card)
    root = Path(options.pop('work') or registry.ROOT / 'out/audit-sd-boot-v2')
    root.mkdir(parents=True, exist_ok=True)
    files = {name: (directory / name).read_bytes() for name in ('ffboot.bin', 'ffsys.bin')}
    patch_path = directory / 'FMPATCH.BIN'
    patch = patch_path.read_bytes() if patch_path.exists() else None
    if patch is not None:
        files['FMPATCH.BIN'] = patch
    rebuilt, built = loader.build(firmware_id, toolchain=arm_gnu.bin_directory(registry.ROOT))
    phase_times.append(dict(name='loader-build', seconds=round(time.monotonic() - started, 1)))
    started = time.monotonic()
    receipt = directory / 'receipt.json'
    expected_patch = None
    device_order_regions = ()
    device_order_symbols = {}
    if patch is not None and receipt.is_file():
        declared = json.loads(receipt.read_text())
        mods = receipt_directories(declared, firmware_id)
        codegen = {'thumb': True} if '-DXPP_THUMB_MODS=1' in (declared.get('flags') or []) else {}
        arm_size_policy = declared.get('arm_size_policy', False)
        if type(arm_size_policy) is not bool:
            raise ValueError('Patch receipt arm_size_policy must be boolean')
        if arm_size_policy:
            codegen['arm_size_policy'] = True
        full, manifest, full_dir = audit.built_card(firmware_id, mods, root / 'full-image', **codegen)
        verify_receipt_closure(declared, manifest)
        expected_patch = build_boot_patch(load_facts(firmware_id),
            registry.source_path(registry.load(firmware_id)), root / 'full-image/build')
        if patch == expected_patch:
            device_order_regions, device_order_symbols = full.regions, full.symbols
        elif audit.sha256(patch) == declared['patch_sha256']:
            device_order_regions = declared['regions']
            build_manifest = root / 'full-image/build/manifest.json'
            if audit.sha256(build_manifest.read_bytes()) == declared['manifest_sha256']:
                device_order_symbols = full.symbols
    else:
        full = audit.stock_card(firmware_id)
        full_dir = root / 'full-stock'
        full_dir.mkdir(exist_ok=True)
        for name, data in (('ffboot.bin', full.ffboot), ('ffsys.bin', full.ffsys)):
            (full_dir / name).write_bytes(data)
        manifest = dict(target=firmware_id, firmware_sha256=registry.load(firmware_id)['source']['sha256'],
                        audit=full.audit, regions=[], mods=[])
        (full_dir / 'manifest.json').write_text(json.dumps(dict(kind='card', **manifest)))
    phase_times.append(dict(name='full-image-build', seconds=round(time.monotonic() - started, 1)))
    if options.get('stock_cache') is None:
        options['stock_cache'] = root / 'stock-cache'
    identity_row = identity(files, rebuilt, patch, expected_patch)
    subject = LoaderSubject(full, files, device_order_regions=device_order_regions)
    plain = audit.stock_card(firmware_id)
    # An invalid file is an explicit corrupt envelope, not an unchecked valid patch.
    variants = {'selected': patch, 'missing': None, 'invalid': b'FMBPATCH-invalid-audit-envelope'.ljust(128, b'!')}
    if patch is None:
        variants.pop('selected')
    loader_runs = {}
    boot_rows = {}
    informational_jig = {}
    accepted_jig_rows = {}
    jig_reference = jig_reference_evidence = jig_control = None
    if options.get('jig', True) and not options.get('quick', False):
        jig_reference, jig_control, jig_reference_evidence = accepted_jig_reference(firmware_id, plain, root)
    selected_rows = {}
    quick = options.get('quick', False)
    scripts = [('rec-play', 'quick_scenario' if quick else 'scenario', {}, 'REC')]
    if options.get('setup', True) and not quick:
        scripts.append(('setup', 'setup_scenario', dict(profile=False), 'SETUP_REC'))
    if options.get('jig', True) and not quick:
        scripts.append(('jig', 'jig_scenario', dict(usb=True), 'JIG'))
    if options.get('updater', True) and not quick and audit.updater_declared(firmware_id):
        scripts.append(('updater', 'updater_scenario',
                        dict(disp_back=True, card_files=audit.update_file(firmware_id)), 'UPDATE'))
    # Every loader scenario and the RAM differential are independent card starts. Run them in
    # the same bounded pool as the full-image card starts: no scenario waits for another's
    # verdict, and the pool size is the only concurrency limit.
    loader_cache = dict(directory=None, hits=[], misses=[])
    pending = []
    for variant, data in variants.items():
        target = subject if variant == 'selected' else LoaderSubject(plain, files)
        group = loader_runs[variant] = {}
        for name, script, settings, goal in scripts:
            if variant == 'selected' and goal in ('REC', 'SETUP_REC'):
                settings = dict(settings, observe_device_order=True)
            # Reuse only completed fallback runs with identical graph/harness,
            # card bytes, inputs and full reference. Separate cache directories
            # allow the required independent deciding repeats.
            cache_dir = (Path(options['stock_cache']) / 'loader-runs'
                         if options.get('stock_cache') is not False else None)
            material = dict(code=audit._code_fingerprint(firmware_id),
                harness={p.name: audit.sha256(p.read_bytes()) for p in
                         (Path(__file__), Path(__file__).with_name('xpp_audit_rom.py'),
                          Path(__file__).with_name('xpp_audit_stores.py'))},
                files=files_record({k: v for k, v in files.items() if k != 'FMPATCH.BIN'}),
                patch=None if data is None else audit.sha256(data),
                full=audit.sha256(target.full.ffboot), script=script,
                metadata=dict(audit=target.audit, entries=target.entries, data=target.data,
                              code=target.code, words=target.words, regions=target.regions,
                              symbols=target.symbols),
                facts={name: audit.sha256(stock_facts.firmware_file(registry.load(firmware_id), name).read_bytes())
                       for name in ('sd-boot-v2.json', 'segment-loader.json',
                                    'flash-loader.json', 'update-load-map.json')},
                rom_api=audit.sha256((loader.COMPONENT / 'rom-api.json').read_bytes()),
                settings={k: v for k, v in settings.items() if k != 'card_files'},
                card_files=files_record(settings.get('card_files') or {}))
            key = audit.sha256(json.dumps(material, sort_keys=True).encode())
            cached = cache_dir / f'{key}.json' if cache_dir is not None else None
            if cache_dir is not None:
                loader_cache['directory'] = str(cache_dir)
            if cached is not None and cached.is_file():
                group[name] = json.loads(cached.read_text())
                loader_cache['hits'].append(f'{variant}/{name}')
            else:
                loader_cache['misses'].append(f'{variant}/{name}')
                pending.append((variant, name, target, data, script, settings, cached))
    total_starts = len(pending) + 7
    outer_executor = options.pop('executor', None)
    workers = (options.get('workers') or getattr(outer_executor, '_max_workers', None)
               or audit.default_workers(total_starts))
    options.pop('workers', None)
    import concurrent.futures
    import contextlib
    import multiprocessing
    manager = (contextlib.nullcontext(outer_executor) if outer_executor is not None else
               concurrent.futures.ProcessPoolExecutor(
                   max_workers=workers, mp_context=multiprocessing.get_context('spawn')))
    with manager as pool:
        # The full-image card starts queue first (the audit half submits them), then these
        # loader scenarios, longest first: a bounded pool must not idle a worker on a short
        # set-up scenario while a full REC playback waits behind it.
        rank = {'selected': 2, 'invalid': 1, 'missing': 0}
        ordered = sorted(pending, key=lambda item: (item[1] == 'rec-play', rank.get(item[0], 0)),
                         reverse=True)
        futures = {}
        def submit_loader_jobs():
            if futures:
                return
            for variant, name, target, data, script, settings, cached in ordered:
                print(f'loader audit: {variant}/{name}', flush=True)
                futures[variant, name] = (cached, pool.submit(
                    run_loader_one, firmware_id, target, data, script, settings, built,
                    preserve=root / f'{variant}-{name}.json', cache_path=cached))
            futures['equivalence'] = (None, pool.submit(
                run_equivalence, firmware_id, full, subject, patch, root / 'ram-equivalence',
                full_dir, built))
        started = time.monotonic()
        result = audit.run_report(firmware_id, card=full_dir, work=None, flash_operations=True,
                                  executor=pool, workers=workers, submitted=submit_loader_jobs,
                                  **options)
        phase_times.append(dict(name='full-image-runs', seconds=round(time.monotonic() - started, 1)))
        submit_loader_jobs()      # the serial and cache-only full-image halves never call the hook
        loader_started = time.monotonic()
        for key, (cached, future) in futures.items():
            if key == 'equivalence':
                continue
            loader_runs[key[0]][key[1]] = future.result()
        phase_times.append(dict(name='loader-collect', seconds=round(time.monotonic() - loader_started, 1)))
        started = time.monotonic()
        try:
            paired = futures['equivalence'][1].result()
        except xpp_audit_equivalence.ReferenceUnavailable as error:
            paired = audit.result('loader-equivalence', 'unchecked',
                'the unchanged accepted builder refused the reference card', dict(error=str(error)))
        phase_times.append(dict(name='ram-equivalence', seconds=round(time.monotonic() - started, 1)))
    result['manifest'] = manifest
    for variant, data in variants.items():
        target = subject if variant == 'selected' else LoaderSubject(plain, files)
        group = loader_runs[variant]
        for name, script, settings, goal in scripts:
            run = group[name]
            preserved = root / f'{variant}-{name}.json'
            if not preserved.is_file():
                preserved.write_text(json.dumps(run, indent=2) + '\n')
            if name == 'rec-play':
                stock, control = result['runs'].get('stock'), result['control']
            elif name == 'updater':
                stock = result['updater'][1] if result['updater'] else None
                control = dict(equal=True)
            else:
                group_stock = result.get(name) or {}
                stock = group_stock.get('stock')
                control = (audit.control_of(stock, group_stock['control'])
                           if stock and 'control' in group_stock else dict(equal=False, reason='no control'))
            if variant != 'selected':
                row = boot_check(firmware_id, 'loader-boot-stock', run, stock, goal, control, target)
                if name == 'jig':
                    informational_jig[variant] = row
                else:
                    boot_rows[f'{variant}/{name}'] = row
            else:
                reference = (result['runs']['mod'] if name == 'rec-play' else
                             result['updater'][0] if name == 'updater' else
                             result[name]['mod'])
                state_row = audit.equivalence_check(run, reference, dict(equal=True), {}, goal)
                changed = audit.persistent_changes(run['persistent_raw'], reference['persistent_raw'])
                if changed or run.get('flash') != reference.get('flash'):
                    state_row = audit.result('loader-full-card', 'fail',
                        'loader persistent RAM or flash differs from the full-image card',
                        dict(persistent=changed, flash_equal=run.get('flash') == reference.get('flash')))
                mine_ops, reference_ops = run.get('flash_operations'), reference.get('flash_operations')
                if mine_ops is not None and reference_ops is not None:
                    if operation_sequence(mine_ops) != operation_sequence(reference_ops):
                        state_row = audit.result('loader-full-card', 'fail',
                            'ordered flash operations differ from the full-image card',
                            dict(loader=mine_ops, full_image=reference_ops))
                elif state_row['result'] == 'pass':
                    state_row = audit.result('loader-full-card', 'unchecked',
                        'ordered flash operation records are unavailable')
                if run.get('scenario_error'):
                    state_row = audit.result('loader-full-card', 'fail',
                        'loader scenario failed', dict(error=run['scenario_error']))
                if name == 'jig':
                    informational_jig[variant] = dict(state_row, id='loader-full-card')
                else:
                    selected_rows[name] = dict(state_row, id='loader-full-card')
            if name == 'jig':
                accepted_jig_rows[variant] = jig_accepted(run, jig_reference, target, firmware_id, jig_control, patched=variant=='selected')
        loader_runs[variant] = group
    exercised = {s[0] for s in scripts}
    for name in ('rec-play', 'setup', 'updater', 'jig'):
        if name not in exercised:
            boot_rows[f'not-run/{name}'] = audit.result(
                'loader-boot-stock', 'unchecked', f'{name} loader scenario was not run')
    jig_reports = {}
    for name, rows in (('sd-v1', informational_jig), ('accepted', accepted_jig_rows)):
        if rows:
            path = root/f'jig-{name}-comparison.json'
            path.write_text(json.dumps(dict(checks=rows, accepted_reference=jig_reference_evidence,
                informational=name=='sd-v1'),indent=2)+'\n')
            jig_reports[name] = dict(path=str(path),sha256=audit.sha256(path.read_bytes()))
    (root / 'ram-equivalence.json').write_text(json.dumps(paired, indent=2) + '\n')
    chosen = loader_runs['missing' if patch is None else 'selected']['rec-play']
    ram_stores = dict(audit.combine({f'{v}/{s}': r['loader']['ram_writes']
        for v,g in loader_runs.items() for s,r in g.items()}), id='loader-ram-writes')
    mmio_stores = audit.result('loader-mmio-writes', 'unchecked',
        'the A7 memory-watch API cannot observe unbacked MMIO stores')
    all_stores = dict(audit.combine(dict(ram=ram_stores, mmio=mmio_stores)), id='loader-writes')
    loader_rows = [identity_row, paired, patched_destinations(chosen), audit.combine(boot_rows),
                   ram_stores, mmio_stores, all_stores]
    if accepted_jig_rows:
        loader_rows.append(audit.combine(accepted_jig_rows))
    if patch is None:
        loader_rows.append(dict(paired, id='loader-kernel-handoff'))
    if selected_rows:
        loader_rows.append(audit.combine(selected_rows))
    aggregate = audit.combine({r['id']: r for r in loader_rows})
    aggregate['id'] = 'loader'
    payloads = [r.get('flash_operations') for group in loader_runs.values() for r in group.values()]
    payload_gap = audit.result('loader-flash-payload-history',
        'unchecked' if any(p is None or p for p in payloads) else 'pass',
        'program completion records lack payload hashes' if any(p is None or p for p in payloads)
        else 'no flash program or erase in any loader scenario')
    selected = loader_runs.get('selected', {})
    device_order = audit.device_order_report([
        ('full-image/rec-play', result['runs']['mod'], full.symbols),
        ('full-image/setup', (result['setup'] or {}).get('mod'), full.symbols),
        ('loader/rec-play', selected.get('rec-play'), device_order_symbols),
        ('loader/setup', selected.get('setup'), device_order_symbols),
    ])
    lines = audit.explain(device_order)
    if lines:
        device_order['explain'] = lines
    result['checks'] = ([device_order if r['id'] == 'device-order' else r
                         for r in result['checks'] if r['id'] != 'loader'] +
                        loader_rows + [aggregate, payload_gap])
    result['subject'] = subject
    result['card'] = directory
    result['loader_card'] = dict(schema='xpp-sd-boot-v2-card-v1', files=files_record(files))
    result['loader_evidence'] = dict(
        informational_checks=dict(jig_vs_sd_v1=informational_jig),
        jig_decision_basis='Steering 2026-11-16 10:19: accepted-empty flash path; strict SD v1 JIG results are informational',
        accepted_jig_reference=jig_reference_evidence,
        jig_comparison_reports=jig_reports,
        sd_v1_jig_artifacts={v: dict(path=str(root/f'{v}-jig.json'),
            sha256=audit.sha256((root/f'{v}-jig.json').read_bytes())) for v in informational_jig},
        scenarios={v: {s: dict(instructions=r['instructions'], wall=r['wall'],
                    trajectory=r['timeline'], failure=r['failure'], loader=r['loader'])
                    for s, r in group.items()} for v, group in loader_runs.items()},
        full_image_card=dict(ffboot_sha256=audit.sha256(full.ffboot)),
        evidence='Graph board with explicit ROM mount/open/read callee substitutions; no camera evidence')
    result['loader_cache'] = loader_cache
    result['loader_runs'] = {f'{variant}/{name}': row
                             for variant, group in loader_runs.items()
                             for name, row in group.items()}
    result['phase_times'] = phase_times
    return result
