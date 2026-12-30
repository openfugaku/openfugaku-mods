"""Durable static map checkpoints. Cache records are ignored, never facts.

Each name is committed before its progress event. A body checkpoint is written
only after all its locators finish. Interrupted names/bodies therefore retry;
completed names (including explicit unresolved results) survive interruptions.
"""
import ast
import contextlib
import contextvars
import copy
import hashlib
from functools import wraps
import json
import os
from pathlib import Path
import tempfile

SCHEMA = 1
ACTIVE = contextvars.ContextVar('mod_target_cache', default=None)


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def file_hash(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def atomic_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    pending = None
    try:
        with tempfile.NamedTemporaryFile(mode='w', dir=path.parent, prefix='.pending-', delete=False) as stream:
            pending = Path(stream.name)
            json.dump(value, stream, sort_keys=True)
            stream.write('\n')
            stream.flush()
            os.fsync(stream.fileno())
        pending.replace(path)
    finally:
        if pending is not None:
            pending.unlink(missing_ok=True)


def decision_source(source):
    """Hash decision code, excluding CLI, compiler identity and cache scheduling.

    These exclusions do not resolve addresses or accept evidence. collect's
    only ignored syntax is passing the cache parameter to locate_symbols.
    """
    tree = ast.parse(source)
    excluded = {'main', 'input_files', 'input_digest', 'requirements', 'compile_requirements',
                'locate_symbols', 'publish'}
    functions = []
    for node in tree.body:
        if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)) or node.name in excluded:
            continue
        node.decorator_list = [d for d in node.decorator_list
            if not (isinstance(d,ast.Name) and d.id=='_incremental_literal')]
        if node.name == 'collect':
            keywords = [(a,d) for a,d in zip(node.args.kwonlyargs,node.args.kw_defaults) if a.arg!='cache']
            node.args.kwonlyargs = [a for a,d in keywords]
            node.args.kw_defaults = [d for a,d in keywords]
            for call in ast.walk(node):
                if isinstance(call, ast.Call):
                    call.keywords = [k for k in call.keywords if k.arg != 'cache']
        functions.append(ast.dump(node, include_attributes=False))
    return digest(functions)


def source_hashes(root, *, collector_source=None):
    """Conservative locator closure plus the collector's decision functions."""
    paths = set((root/'tools/bringup/locators').glob('*.py'))
    for pattern in ('tools/sd_boot/*.py', 'decomp/app/symbols/**/*.txt',
                    'decomp/firmwares/*/mod-pairs-reviewed.tsv',
                    'decomp/firmwares/*/menu-text-roles.json'):
        paths.update(root.glob(pattern))
    paths.update(root/p for p in ('tools/firmware_registry.py', 'tools/corpus.py',
        'decomp/tools/mod_symbols.py', 'decomp/tools/stock_code.py', 'decomp/tools/mod_layout.py',
        'decomp/tools/build.py', 'emulator/boards/boot_profile.py'))
    hashes = {str(p.relative_to(root)): file_hash(p) for p in sorted(paths)}
    source = collector_source if collector_source is not None else (root/'tools/bringup/mod_target.py').read_text()
    hashes['mod_target.decision_code'] = decision_source(source)
    return hashes


class ResultCache:
    def __init__(self, directory, inputs, *, emit=None, validate=None):
        self.directory = Path(directory)
        self.inputs = copy.deepcopy(inputs)
        self.validate = validate or (lambda:None)
        self.emit = emit or (lambda value: print(json.dumps(value, sort_keys=True), flush=True))

    def _path(self, kind, subject, inputs):
        return self.directory/kind/digest(dict(subject=subject, inputs=inputs))[:2]/(digest(dict(subject=subject, inputs=inputs))+'.json')

    def key_inputs(self, kind, inputs):
        if kind == 'names':
            return {k:v for k,v in inputs.items() if k not in ('boot_inputs','observed_memory')}
        return inputs

    def get(self, kind, subject, inputs=None):
        inputs = self.key_inputs(kind, self.inputs if inputs is None else inputs)
        path = self._path(kind, subject, inputs)
        try:
            row = json.loads(path.read_text())
            if (row['schema'] != SCHEMA or row['subject'] != subject or row['inputs'] != inputs
                    or row['result_sha256'] != digest(row['result'])):
                return None
            return row['result']
        except (OSError, ValueError, KeyError, TypeError):
            return None

    def put(self, kind, subject, result, inputs=None):
        self.validate()
        inputs = self.key_inputs(kind, self.inputs if inputs is None else inputs)
        if self.get(kind, subject, inputs) == result:
            return
        atomic_json(self._path(kind, subject, inputs), dict(schema=SCHEMA, subject=subject,
                    inputs=inputs, result=result, result_sha256=digest(result)))

    def name(self, fid, name, compute):
        self.validate()
        subject = dict(firmware=fid, name=name)
        result = self.get('names', subject)
        reused = result is not None
        if not reused:
            result = compute()
            if set(result['symbols']) | set(result['unresolved']) != {name}:
                raise ValueError('A name checkpoint must contain exactly its requested name')
            self.put('names', subject, result)
        self.emit(dict(firmware=fid, name=name, cached=reused,
                       result=result))
        return copy.deepcopy(result)

    @contextlib.contextmanager
    def active(self):
        token = ACTIVE.set(self)
        try:
            yield self
        finally:
            ACTIVE.reset(token)

    def seed(self, fid, values, *, provenance):
        """Import a completed, identity-checked collection without rerunning it."""
        located = values['mod_symbols']['value']
        for kind in ('symbols', 'unresolved'):
            for name, row in located[kind].items():
                result = dict(symbols={}, unresolved={})
                result[kind][name] = row
                self.put('names', dict(firmware=fid, name=name), result)
        layouts = sorted(values['mod_layouts']['value']['fields'])
        self.put('bodies', dict(firmware=fid, layouts=layouts),
                 dict(values=values, provenance=provenance, projection=projection_key() if fid=='x70-110' else None))
        self.emit(dict(firmware=fid, checkpoint='body', imported=True,
                       mapped=len(located['symbols']), unresolved=len(located['unresolved'])))


def index_generation(path):
    """Content generation, reused only while the file's complete stat is equal."""
    path = Path(path).resolve()
    before = path.stat()
    stamp = dict(path=str(path), size=before.st_size, mtime_ns=before.st_mtime_ns,
                 ctime_ns=before.st_ctime_ns, inode=before.st_ino)
    receipt = path.parent/(path.name+'.map-cache-generation.json')
    try:
        saved = json.loads(receipt.read_text())
    except (OSError, ValueError):
        saved = {}
    if saved.get('stat') == stamp and isinstance(saved.get('sha256'),str) and len(saved['sha256'])==64:
        return saved['sha256']
    value = file_hash(path)
    after = path.stat()
    if (before.st_size, before.st_mtime_ns, before.st_ctime_ns, before.st_ino) != (
            after.st_size, after.st_mtime_ns, after.st_ctime_ns, after.st_ino):
        raise ValueError('Corpus index changed while hashing its generation')
    atomic_json(receipt, dict(stat=stamp, sha256=value))
    return value


def boot_input_hashes(fid, root):
    from tools import firmware_registry as registry
    from .emulator_target import RECIPES
    from tools.emulator.prepare.run_configuration import resolve
    from tools.emulator.prepare.reference_profiles import resolve_parts
    recipe = RECIPES[fid]
    selection = resolve(recipe.configuration_id, overlays=recipe.overlays, firmware_id=fid, root=root)
    references = resolve_parts(registry.load(fid), firmware_profile_id=selection.preset.get('firmware_profile_id'),
        power_on_inputs=selection.power_on_inputs, root=root)
    return {**{name:file_hash(root/name) for name in set(references.refs.values())},
            **{str(path.relative_to(root)):file_hash(path) for path in selection.paths}}


def inputs_for(fid, index_sha256, *, hashes=None):
    from tools import firmware_registry as registry
    from . import mod_target
    from .emulator_target import RECIPES
    root = mod_target.ROOT
    entries = [registry.load(n) for n in dict.fromkeys(('x70-110', fid))]
    units = {}
    for entry in entries:
        for unit in registry.unit_names(entry):
            path = registry.unit_path(entry, 'corpus', unit)/'functions.tsv'
            units[str(path.relative_to(root))] = file_hash(path) if path.is_file() else None
    reference = json.loads((mod_target.TARGETS/'x70-110.json').read_text())
    abi = root/reference['layout_map']
    old = json.loads((entries[-1]['_dir']/'facts.json').read_text())
    return dict(firmware={e['id']: {k:v for k,v in e.items() if not k.startswith('_')} for e in entries},
        index_generation=index_sha256, sources=hashes or source_hashes(root), corpus_boundaries=units,
        reference_abi={str(abi.relative_to(root)):file_hash(abi)},
        boot_inputs=boot_input_hashes(fid, root),
        observed_memory=old['facts'].get('mod_memory') if old['facts'].get('mod_memory',{}).get('emulator_confirmed')=='strict' else None)



def projection_key():
    from . import mod_target
    return digest(sorted({(r.get('fact'),r.get('reference_field'))
        for r in mod_target.reference_symbol_rows() if r.get('reference_field')}))


def collect(fid, index, needs, cache):
    """Reuse a body, extend it for new names, or resume its individual names."""
    from tools import firmware_registry as registry
    from . import mod_target
    from .locators import menu_data
    from .locators.corpus import Corpus
    from .locators.facts import fact
    entry = registry.load(fid)
    old = json.loads((entry['_dir']/'facts.json').read_text())
    mod, _, layout, _ = mod_target.decomp_tools()
    _, fields = layout.load(json.loads((mod_target.TARGETS/'x70-110.json').read_text()))
    names = set(needs['symbols']) | {fields[n]['base_symbol'] for n in needs['layouts']
        if n in fields and fields[n].get('base_symbol')}
    stock=mod.build.read_symbols('app')
    names |= mod_target.confirmed_symbol_names(old['facts'], stock)
    names |= mod_target.published_symbol_names(old['facts'], stock)
    subject = dict(firmware=fid, layouts=sorted(needs['layouts']))
    saved = cache.get('bodies', subject)
    if saved is None:
        with cache.active():
            entry, values, diagnostic = mod_target.collect(fid, index, needs)
        reused = False
    else:
        values = copy.deepcopy(saved['values'])
        located = values['mod_symbols']['value']
        missing = names - located['symbols'].keys() - located['unresolved'].keys()
        with cache.active():
            added, details = mod_target.locate_symbols(fid, index, missing, dict(symbols={}, unresolved={}))
        mod_target.merge_located_symbols(located, added)
        mod_target.retain_published_symbols(located, mod_target.published_symbols(old['facts']), names)
        located = {kind:{n:r for n,r in rows.items() if n in names} for kind,rows in located.items()}
        values['mod_symbols'] = fact(located, 'mod_target.symbols')
        values['mod_requirements'] = fact(needs, 'mod_target.requirements')
        # Newly requested graph-backed names need their linked fields too.
        if (fid == 'x70-110' and saved.get('projection') != projection_key()) or any(r.get('fact') in ('menu_tree','menu_symbol_tables') for r in added['symbols'].values()):
            corpus = Corpus(fid, families=index)
            menu = menu_data.collect(corpus)
            reference = fid == 'x70-110'
            rows = [*mod_target.reference_symbol_rows(),*located['symbols'].values()] if reference else located['symbols'].values()
            values.update(mod_target.project_menu_facts(menu, rows, reference=reference, previous=old['facts'] if reference else None))
        diagnostic = dict(symbol_resolution=details) if missing else {}
        reused = True
    cache.put('bodies', subject, dict(values=values, projection=projection_key() if fid=='x70-110' else None))
    located = values['mod_symbols']['value']
    # Also checkpoint current-run literal/semantic data, not just generic names.
    for kind in ('symbols', 'unresolved'):
        for name, row in located[kind].items():
            result = dict(symbols={}, unresolved={});result[kind][name]=row
            cache.put('names', dict(firmware=fid, name=name), result)
    cache.emit(dict(firmware=fid, checkpoint='body', cached=reused,
                   mapped=len(located['symbols']), unresolved=len(located['unresolved'])))
    return entry, values, diagnostic


class InputGuard:
    """Refuse a write if a pinned input changes during a running collection."""
    def __init__(self, root, inputs, index_path):
        expected = {name:value for name,value in inputs['sources'].items()
                    if name!='mod_target.decision_code'}
        expected.update(inputs['corpus_boundaries'])
        expected.update(inputs['boot_inputs'])
        expected.update(inputs['reference_abi'])
        expected['tools/bringup/mod_target.py'] = file_hash(root/'tools/bringup/mod_target.py')
        self.files = {root/name:value for name,value in expected.items()}
        self.stamps = {}
        self.index_path = Path(index_path)
        self.index_stamp = self.stamp(self.index_path)
        self()

    @staticmethod
    def stamp(path):
        try:
            stat = path.stat()
            return stat.st_size,stat.st_mtime_ns,stat.st_ctime_ns,stat.st_ino
        except FileNotFoundError:
            return None

    def __call__(self):
        if self.stamp(self.index_path)!=self.index_stamp:
            raise ValueError('Corpus index changed during collection; rerun to resume')
        for path, expected in self.files.items():
            stamp = self.stamp(path)
            if path not in self.stamps or stamp != self.stamps[path]:
                actual = file_hash(path) if stamp is not None else None
                if actual != expected:
                    raise ValueError('Map input changed during collection; rerun to resume: '+str(path))
                self.stamps[path] = stamp


class LazyIndex:
    """A full cache hit never loads the multi-gigabyte native corpus index."""
    def __init__(self, open_index):
        self.open_index = open_index
        self.index = None

    def __getattr__(self, name):
        if self.index is None:
            self.index = self.open_index()
        return getattr(self.index, name)


def import_batch(directory, cache_directory, index_path):
    """Adopt completed bodies from the pre-cache shared worker, without replay.

    The old worker recorded firmware hashes and producer hashes. Its remaining
    source closure is retained from its start commit. Later locator changes
    invalidate those records normally; import never changes producer identities.
    """
    import subprocess
    from tools import firmware_registry as registry
    from . import mod_target
    root = mod_target.ROOT
    directory = Path(directory)
    report = json.loads((directory/'summary.json').read_text())
    changes = json.loads((directory/'changes.json').read_text())
    receipt = json.loads((directory.parent/'index-receipt.json').read_text())
    generation = index_generation(index_path)
    if generation != receipt['sha256']:
        raise ValueError('Completed batch belongs to a different index generation')
    old_source = subprocess.check_output(['git','show',report['source_head']+':tools/bringup/mod_target.py'],cwd=root,text=True)
    # Preserve the actual producer generation. A later locator edit makes
    # these records stale; importing must never relabel old results as new code.
    current = source_hashes(root)
    hashes = {}
    for name in current:
        if name == 'mod_target.decision_code':
            hashes[name] = decision_source(old_source)
            continue
        if name in report['source_files']:
            hashes[name] = report['source_files'][name]
            continue
        previous = subprocess.run(['git','show',report['source_head']+':'+name],cwd=root,capture_output=True)
        if previous.returncode == 0:
            hashes[name] = hashlib.sha256(previous.stdout).hexdigest()
    if decision_source(old_source) != current['mod_target.decision_code']:
        raise ValueError('Collector decision code changed since the completed batch')
    try:
        imported_inputs = json.loads((directory/'cache-import.json').read_text())['inputs']
    except (OSError,ValueError,KeyError):
        imported_inputs = {}
    imported = []
    for fid, row in report['bodies'].items():
        entry = registry.load(fid)
        if entry['source']['sha256'] != row['firmware_sha256']:
            raise ValueError('Completed batch firmware changed: '+fid)
        if fid in imported_inputs:
            imported.append(fid)
            continue
        if row.get('producer_inputs'):
            if row['producer_inputs']['index_generation']!=generation:
                raise ValueError('Completed body belongs to a different index generation: '+fid)
            imported_inputs[fid]=row['producer_inputs']
            imported.append(fid)
            continue
        if row.get('extension_source_files'):
            raise ValueError('Extended body has no original cache-import receipt: '+fid)
        inputs = inputs_for(fid, generation, hashes=hashes)
        # Boot/ABI inputs were read by the old worker, not synthesized here.
        from .emulator_target import RECIPES
        reference = json.loads((mod_target.TARGETS/'x70-110.json').read_text())
        for name in (*boot_input_hashes(fid, root), reference['layout_map']):
            previous = subprocess.check_output(['git','show',report['source_head']+':'+str(name)],cwd=root)
            if hashlib.sha256(previous).hexdigest() != file_hash(root/name):
                raise ValueError('Completed batch boot/ABI input changed: '+str(name))
        name = str((entry['_dir']/'facts.json').relative_to(root))
        values = changes[name]['values']
        cache = ResultCache(cache_directory, inputs)
        cache.seed(fid, values, provenance=dict(batch=str(directory), source_files=report['source_files'],
                                               firmware_sha256=row['firmware_sha256']))
        imported.append(fid)
        imported_inputs[fid] = inputs
    atomic_json(directory/'cache-import.json',dict(index_generation=generation, inputs=imported_inputs))
    return imported


def compiler_hashes(mod):
    """The same exact toolchain identity carried by the product snapshot."""
    from decomp.tools import mod_availability
    tools = {name:dict(path=str(path),sha256=file_hash(path)) for name,path in
             (('cc',mod.build.CC),('ld',mod.build.LD),('objcopy',mod.build.OBJCOPY))}
    archive = mod_availability.toolchain_archive(mod)
    tools['libgcc'] = dict(path=str(archive),sha256=file_hash(archive)) if archive else None
    return tools


def missing_literal_names(operation):
    """Resume literal derivation too; cached names retain their checked results."""
    @wraps(operation)
    def locate(fid,index,names):
        cache=ACTIVE.get()
        if cache is not None:
            names=[name for name in names
                   if cache.get('names',dict(firmware=fid,name=name)) is None]
        return operation(fid,index,names)
    return locate
