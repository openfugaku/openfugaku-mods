"""Locate FujiMod's target inputs; persist values, regenerate proof transcripts.

Static operation never boots a simulator or opens USB. Static placement remains
execution-unconfirmed until a separate strict cold-boot observation succeeds.
"""
import argparse
import copy
import gc
from collections import defaultdict
from functools import cache
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import struct
import sys
import tempfile

from decomp.tools import stock_code
from tools import firmware_registry as registry
from .locators import xp4_menu_layout
from .locators.facts import fact
from .mod_target_cache import missing_literal_names as _incremental_literal

ROOT = Path(__file__).resolve().parents[2]
TARGETS = ROOT / 'decomp/mods/targets'
BUILD = ROOT / 'tools/bringup/build/mod-target'
_DATA_REFERENCES = {}


def decomp_tools():
    from decomp.tools import mod
    from decomp.tools import mod_symbols
    from decomp.tools import mod_layout
    from decomp.tools import mod_port
    return mod, mod_symbols, mod_layout, mod_port


CONTROL_RING_MENU_IMPORTS = frozenset({
    'ui_control_ring_menu_node',
    'ui_control_ring_menu_children',
    'ui_control_ring_menu_records',
})


def applicable_reference_imports(entry, facts, names):
    """Use the stock choice profile that supplies the binding generator's rows."""
    names = set(names)
    if names.isdisjoint(CONTROL_RING_MENU_IMPORTS):
        return names

    profile = facts.get('stock_choice_inputs', {}).get('value')
    if profile is None:
        path = ROOT / 'decomp/firmwares' / entry['id'] / 'stock-choice-inputs.json'
        try:
            profile = json.loads(path.read_text())
        except FileNotFoundError:
            return names
        if (profile.get('firmware_id') != entry['id']
                or profile.get('firmware_sha256') != entry['source']['sha256']):
            return names

    controls = profile.get('binding_controls')
    if isinstance(controls, list) and 'control_ring' not in controls:
        names -= CONTROL_RING_MENU_IMPORTS
    return names


def shipped_mods():
    return json.loads((ROOT / 'decomp/mods/fujimod.json').read_text())['mods']


def library_target(target):
    """A checked target plus the fields its firmware's catalog facts generate.

    The mod builder resolves target libraries against these fields, so status
    and the plan must use the same target or a library that reads a generated
    field refuses an otherwise complete target.
    """
    from decomp.tools import mod_ninja
    return {**target, **mod_ninja.boot_patch_target_fields(target)}


def requirement_items():
    mod, _, _, _ = decomp_tools()
    # Requirements compile against X70 1.10. A mod for other processors only
    # has no EXR II requirements. Platform-specific target aliases are not firmware IDs.
    exr2_firmwares = {firmware for firmware, entry in registry.entries().items()
                      if entry.get('generation', {}).get('processor') == EXR2}
    candidates = [mod.load_mod(name) for name in shipped_mods()]
    mods = [item for item in candidates if not item['meta'].get('targets')
            or exr2_firmwares.intersection(item['meta']['targets'])]
    target, _ = mod.load_target('x70-110')
    return mods, mod.resolve_libs(mods, target=library_target(target))


def target_lib_names(meta):
    """Every target-selected library name, including processor sections.

    A processor key such as `xp4` holds the same `target_libs` mapping as the
    top level, so both shapes name libraries the X70 build never compiles.
    """
    blocks = [meta] + [value for value in meta.values()
                       if isinstance(value, dict) and 'target_libs' in value]
    return [name for block in blocks
            for names in block.get('target_libs', {}).values() for name in names]


def target_selected_libs(libs):
    """Libraries that only other targets select (lib.json target_libs). They
    are not compiled against X70; their lib.json `symbols` name their needs."""
    mod, _, _, _ = decomp_tools()
    known = {lib['library'] for lib in libs if 'library' in lib}
    pending = [name for lib in libs for name in target_lib_names(lib['meta'])]
    found = {}
    while pending:
        name = pending.pop()
        if name in known or name in found:
            continue
        found[name] = lib = mod.load_lib(name)
        pending += [*lib['libs'], *target_lib_names(lib['meta'])]
    return [found[name] for name in sorted(found)]


def input_files(captured=None):
    """The tracked contents the FujiMod build reads, or the hashes a build recorded.

    `tools.build_fujimod.input_files` is the one implementation: the bundle
    build, the compiled requirements and bring-up status must all compare the
    same content identity or every regeneration reports itself stale."""
    from tools import build_fujimod
    files = tracked_inputs()
    return files if captured is None else {name: captured[name] for name in files if name in captured}


@cache
def tracked_inputs():
    """This checkout's FujiMod input contents, keyed by repository path.

    Requirements compile against X70 1.10, so its bundle inputs are theirs."""
    from tools import build_fujimod
    return build_fujimod.input_files('x70-110')


def input_digest(captured=None):
    from tools import build_fujimod
    if captured is None:
        return current_input_digest()
    return build_fujimod.input_digest(input_files(captured))


@cache
def current_input_digest():
    """The content fingerprint that keys compiled requirements and the mod target."""
    from tools import build_fujimod
    return build_fujimod.input_digest(tracked_inputs())


def requirements():
    """Compile this checkout and key the cache by its HEAD/dirty identity."""
    from tools import build_fujimod
    from .mod_target_cache import ResultCache,compiler_hashes,file_hash
    mod,_,_,_=decomp_tools()
    firmware=registry.load('x70-110')['source']['sha256']
    captured=build_fujimod.source_fingerprint(build_fujimod.read_selection('x70-110'))
    inputs=dict(input_sha256=captured['fingerprint'],toolchain=compiler_hashes(mod),firmware_sha256=firmware)
    cache=ResultCache(BUILD/'cache',inputs)
    subject=dict(selection=shipped_mods())
    previous=cache.get('requirements',subject)
    receipt=BUILD/('requirements-sources-'+str(previous.get('snapshot_sha256'))+'.json') if previous else None
    if previous is not None and receipt.is_file() and file_hash(receipt)==previous['snapshot_sha256']:
        print(json.dumps(dict(checkpoint='requirements',cached=True,input_sha256=previous['input_sha256'])),flush=True)
        return previous
    BUILD.mkdir(parents=True,exist_ok=True)
    source=build_fujimod.source_fingerprint(build_fujimod.read_selection('x70-110'))
    receipt=json.dumps(source,indent=2)+'\n'
    digest=hashlib.sha256(receipt.encode()).hexdigest()
    source_path=BUILD/('requirements-sources-'+digest+'.json')
    source_path.write_text(receipt)
    output=BUILD/('requirements-'+digest+'.json')
    subprocess.run([sys.executable,'-m','tools.bringup.mod_target',
        '--snapshot-requirements',str(source_path),'--requirements-output',str(output)],
        cwd=registry.ROOT,env=dict(os.environ,PYTHONPATH=str(registry.ROOT)),check=True)
    result=json.loads(output.read_text())
    captured=dict(input_sha256=result['input_sha256'],toolchain=source['toolchain'],firmware_sha256=source['firmware_sha256'])
    ResultCache(BUILD/'cache',captured).put('requirements',dict(selection=result['mods']),result)
    return result


def compiled_requirement_objects(build_mode, mods):
    """Compile the selected sources as a Ninja probe and return its staged objects."""
    from decomp.tools import mod_ninja, mod_ninja_probe

    mod, _, _, _ = decomp_tools()
    init = mod.init_mod('image', early=True, late=True)
    source = Path(init['sources'][0])
    unit = mod_ninja_probe.SourceUnit(
        name=init['name'], directory=str(init['directory']),
        sources=(source.name,), flags=tuple(shlex.split(init['flags'])),
        allow_raw=True, include_libraries=(),
    )
    generation = mod_ninja_probe.build(mod_ninja_probe.Request(
        specs=tuple(str(item['directory']) for item in mods),
        units=(unit,), target='x70-110', mode='image',
        build_mode=build_mode, link=False,
    ))
    manifest = mod_ninja.read(generation / 'manifest.json')
    return [(entry['owner'], generation / entry['file']) for entry in manifest['objects']]


def compile_requirements(source):
    """Use release/debug object relocations, libraries and original hook callees."""
    source_digest=source['fingerprint']
    mod, maps, _, port = decomp_tools()
    from decomp.tools import mod_availability
    compiler_symbols=mod_availability.toolchain_symbols(mod)
    mods, libs = requirement_items()
    aliases = {name: source for lib in libs for name, source in lib['aliases'].items()}
    by_owner = defaultdict(set)
    source_read=stock_code.reader(registry.regions(registry.load('x70-110')))
    stock=mod.build.read_symbols('app')
    names_by_address=mod.canonical_symbols_by_address({name:address for name,address in stock.items()
        if maps.re.fullmatch(r'[A-Za-z_]\w*',name)})
    local_symbols=set()
    for build_mode in ('release','debug'):
        objects = compiled_requirement_objects(build_mode, mods)
        summaries = [(owner,path,mod.object_summary(path)) for owner,path in objects]
        defined = set(mod.defined_symbols(summaries)) | compiler_symbols
        local_symbols |= defined
        for owner,path in objects:
            names,hooks = port.object_inputs(path)
            overrides = {h['name'] for h in hooks if h['kind'] == 4}
            for hook in hooks:
                if hook['kind'] not in (1,2) or not hook['site']:continue
                name,offset=hook['site']
                if name not in stock:continue
                address=stock[name]+offset
                branch=mod.decode_branch(int.from_bytes(source_read(address,4),'little'),address)
                if branch and branch['target'] in names_by_address:
                    names.add(names_by_address[branch['target']])
            # An override defines its replacement under the stock name,
            # but still needs the original function's target address.
            by_owner[owner].update(aliases.get(n,n) for n in (names-defined) | overrides)
    by_owner = {owner:sorted(names & stock.keys()) for owner,names in by_owner.items()}
    target_libs = target_selected_libs(libs)
    fields = {m['name']:sorted(set(m['meta'].get('layout_fields',[]))) for m in [*libs,*target_libs,*mods]}
    # A library may name a symbol it calls that the build itself defines (libc and the
    # compiler runtime ship as library objects). Those resolve inside the bundle and are
    # not firmware requirements, so they must not reach the per-body location stage.
    for item in [*libs,*mods]:
        by_owner[item['name']]=sorted(set(by_owner.get(item['name'],[]))
                                      | (set(item['meta'].get('symbols',[])) - local_symbols))
    for item in target_libs:
        by_owner[item['name']]=sorted(set(item['meta'].get('symbols',[])) - local_symbols)
    by_mod = {item['name']: sorted({name for owner in
        [item['name'], *item.get('lib_includes', []), 'x70mod-init']
        for name in by_owner.get(owner, [])}) for item in mods}
    receipt=json.dumps(source,indent=2)+'\n'
    return dict(input_sha256=source_digest,
        snapshot_sha256=hashlib.sha256(receipt.encode()).hexdigest(),mods=shipped_mods(),
        symbols=sorted({n for names in by_owner.values() for n in names}),
        symbols_by_owner=by_owner,symbols_by_mod=by_mod,layouts_by_owner=fields,
        layouts=sorted({n for names in fields.values() for n in names}))


def data_owner(images,bss,unit,address):
    banks=[u for u,ranges in images.items() if u!='main'
           and any(a <= address < a+len(data) for a,data in ranges)]
    if unit in banks:return unit
    if len(banks)==1:return banks[0]
    if banks:return None
    if (any(a <= address < a+len(data) for a,data in images['main'])
            or any(r['address'] <= address < r['address']+r['size'] for r in bss)):
        return 'main'
    return None


@_incremental_literal
def literal_data(fid, index, names):
    """Derive exact-base data and expose paired code views for layout locators."""
    from tools import corpus
    mod, maps, _, _ = decomp_tools()
    left, right = registry.load('x70-110'), registry.load(fid)
    stock = mod.build.read_symbols('app')
    lf = maps.corpus_functions(left)
    lr = stock_code.reader(registry.regions(left))
    pairs = corpus.pair_rows(fid, index=index) if fid != 'x70-110' else [
        dict(x70_entry=f'{a:x}', other_entry=f'{a:x}', grade='identical', other_unit='main') for a in lf]
    pairs=[p for p in pairs if p.get('reference_unit','main')=='main']
    units = {p.get('other_unit', 'main') for p in pairs} | {'main'}
    contexts = {u: (maps.corpus_functions(right, u), stock_code.reader(maps.unit_images(right, u))) for u in units}
    selected, missing, attempts = {}, {}, {}
    data_names = {n: stock[n] for n in names if n in stock and stock[n] not in lf}
    if fid == 'x70-110':
        data = {n: (a, []) for n, a in data_names.items()}
    else:
        images = {u: registry.regions(right, u) for u in registry.unit_names(right)}
        from tools.sd_boot import locate
        bss=locate.locate(fid)['facts']['ram_plans']['value']['full'].get('bss', [])
        def owner(unit,address):return data_owner(images,bss,unit,address)
        key=(left['source']['sha256'],tuple(sorted(set(data_names.values()))))
        if key not in _DATA_REFERENCES:
            alias=registry.number(left['cpu']['uncached_alias'])
            _DATA_REFERENCES[key]={a for a,ranges in lf.items()
                if maps.references_data(lr,ranges,data_names.values(),alias)}
        data_pairs=[p for p in pairs if int(p['x70_entry'],16) in _DATA_REFERENCES[key]]
        data = maps.derive_data(data_pairs, lf, contexts['main'][0], lr, contexts['main'][1], data_names,
            aliases=(registry.number(left['cpu']['uncached_alias']), registry.number(right['cpu']['uncached_alias'])),
            right_units=contexts, data_unit=owner,minimum_witnesses=1)
    for name, address in data_names.items():
        if name not in data:
            missing[name] = 'no consistent exact-base literal derivation in identical code'
            continue
        target, witnesses = data[name]
        unit = witnesses[0].get('other_data_unit', 'main') if witnesses else 'main'
        selected[name] = dict(address=target, unit=unit, reference_address=address,
                              kind='data', grade='literal-identical')
        attempts[name] = witnesses
    return dict(symbols=selected, unresolved=missing), dict(symbol_candidates=attempts), pairs, contexts


def _movw_movt_value(words):
    """Values of the movw/movt pairs in a word list, by destination register."""
    low, values = {}, {}
    for word in words:
        if word & 0x0ff00000 == 0x03000000:
            low[(word >> 12) & 15] = ((word >> 4) & 0xf000) | (word & 0xfff)
        elif word & 0x0ff00000 == 0x03400000 and (word >> 12) & 15 in low:
            register = (word >> 12) & 15
            values[register] = low.pop(register) | ((((word >> 4) & 0xf000) | (word & 0xfff)) << 16)
    return values


def base_literal_witnesses(field, symbol_values, lr, contexts, family, address, low, high):
    """A non-identical family pair whose proof span equals the reference span
    word for word except one movw/movt base: the field's mapped base symbol.

    The base literal is the only difference the field review depends on
    (e.g. INPUT_RECORD_MODE: movw/movt ui_input_settings, ldr +0)."""
    base = symbol_values['symbols'].get(field.get('base_symbol') or '')
    if base is None or base['kind'] != 'data':
        return []
    size = high - low
    if size % 4:
        return []
    source = struct.unpack(f'<{size // 4}I', lr(low, size))
    hits = []
    for p in family:
        unit = p.get('other_unit', 'main')
        other = int(p['other_entry'], 16)
        ranges, rr = contexts[unit]
        start = other + low - address
        if not any(a <= start and start + size <= b for a, b in ranges.get(other, [])):
            continue
        target = struct.unpack(f'<{size // 4}I', rr(start, size))
        differing = [(s, t) for s, t in zip(source, target) if s != t]
        if (not differing or any(s & 0xfff0f000 != t & 0xfff0f000 for s, t in differing)
                or any(s & 0x0fb00000 != 0x03000000 for s, _ in differing)):
            continue
        source_values, target_values = _movw_movt_value(source), _movw_movt_value(target)
        if (len(source_values) == 1 and source_values == {r: base['reference_address'] for r in source_values}
                and target_values == {r: base['address'] for r in source_values}):
            hits.append(dict(unit=unit, address=start, end=start + size, base_literal=base['address']))
    return hits


def layouts(fid, required, symbol_values, pairs, contexts, *, index=None,locator_corpus=None):
    """Transfer only fields whose complete code evidence pairs identically.

    Data proofs need an exact relocated data base and equal bytes. A name or a
    nearby pointer cannot transfer a field, table size, enum or bit layout.
    """
    _, maps, layout, _ = decomp_tools()
    source_target = json.loads((TARGETS / 'x70-110.json').read_text())
    _, fields = layout.load(source_target)
    source = json.loads((ROOT / source_target['layout_map']).read_text())
    reference = registry.load('x70-110')
    lr = stock_code.reader(registry.regions(reference))
    lf = maps.corpus_functions(reference)
    pair_by_entry, family_pairs = defaultdict(list), defaultdict(list)
    for p in pairs:
        family_pairs[int(p['x70_entry'], 16)].append(p)
        if p['grade'] == 'identical':
            pair_by_entry[int(p['x70_entry'], 16)].append(p)
    output, diagnostics = {}, {}
    for name in required:
        field = fields.get(name)
        reason, proofs = None, []
        constants = dict(field['constants']) if field else {}
        if field is None or field['status'] != 'reviewed':
            reason = 'reference field lacks reviewed evidence'
        elif fid == 'x70-110':
            pass
        else:
            for key in field['proofs']:
                proof = source['proofs'][key]
                if proof['firmware'] != 'x70-110' or proof.get('space', 'mapped') != 'mapped':
                    reason = 'evidence is not mapped reference code/data'
                    break
                for low, high in proof['ranges']:
                    low, high = layout.number(low), layout.number(high)
                    covering = [(a, spans) for a, spans in lf.items()
                                if any(lo <= low and high <= hi for lo,hi in spans)]
                    hits = []
                    if len(covering) == 1:
                        address, _ = covering[0]
                        for p in pair_by_entry[address]:
                            unit = p.get('other_unit', 'main')
                            other = int(p['other_entry'], 16)
                            ranges, rr = contexts[unit]
                            start = other + low-address
                            end = start + high-low
                            if any(a <= start and end <= b for a,b in ranges.get(other, [])):
                                # Identical family normalization preserves field
                                # offsets; literal data is separately checked below.
                                hits.append(dict(unit=unit, address=start, end=end))
                        if not hits:
                            hits = base_literal_witnesses(field, symbol_values, lr, contexts,
                                family_pairs[address], address, low, high)
                    else:
                        for value in symbol_values['symbols'].values():
                            if value['kind'] == 'data' and value['reference_address'] == low:
                                rr = contexts[value['unit']][1]
                                if lr(low, high-low) == rr(value['address'], high-low):
                                    hits.append(dict(unit=value['unit'], address=value['address'],
                                                     end=value['address']+high-low))
                    if len({(h['unit'], h['address']) for h in hits}) != 1:
                        reason = f'{key}: no unique identical code/data witness'
                        break
                    proofs.append(dict(proof=key, reference=[low,high], target=hits[0]))
                if reason:
                    break
            base_name = field.get('base_symbol')
            if not reason and base_name and {'SOURCE_BASE', 'BASE'} <= constants.keys():
                mapped = symbol_values['symbols'].get(base_name)
                if mapped is None:
                    reason = 'layout data base unresolved: ' + base_name
                else:
                    constants['BASE'] = mapped['address']
        output[name] = dict(name=name,constants={} if reason else constants,
                            status='incomplete' if reason else 'reviewed',reason=reason)
        diagnostics[name] = dict(reason=reason,reference_constants=constants,witnesses=proofs)
    from .locators.corpus import Corpus
    corpus = locator_corpus or Corpus(fid, families=index)
    values = dict(fields=output)
    from .locators import film_settings, raw_conversion, stage_completion, still_pipeline, stock_occurrences
    # lib/films' and lib/menu-raw-conversion's generators, the target's matte fields and the menu
    # tree's stock occurrences read their fields, which no compiled source requests.
    names = (set(required) | set(still_pipeline.FIELDS) | set(film_settings.FIELDS) | set(raw_conversion.FIELDS)
             | set(stage_completion.FIELDS) | set(stock_occurrences.FIELDS))
    merge_located_layouts(values, located_layouts(corpus, names, symbol_values['symbols']), names)
    return values, dict(layout_candidates=diagnostics, located_layouts=corpus.diagnostics)


def memory_candidates(document, ram_size, *, minimum=0x10000, alignment=0x1000):
    plan = document['facts']['ram_plans']['value']['full']
    alias = registry.number(document.get('uncached_alias', 0)) or 0
    spans = []
    regions = plan.get('regions', [])
    bss = plan.get('bss', [])
    load_end = plan.get('size', 0)
    for r in [*regions, *bss]:
        address = r['address'] & ~alias
        size = r['size'] if 'size' in r else r['source']['decoded_size']
        spans.append((address, address + size))
    spans.sort()
    merged = []
    for lo,hi in spans:
        if merged and lo <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(merged[-1][1],hi))
        else:
            merged.append((lo,hi))
    # Keep direct A32 branches reachable from the loaded application. Large
    # image buffers above the load image are not offered as mod storage.
    ceiling = min(ram_size, load_end)
    cursor, candidates = minimum, []
    for lo,hi in [*merged, (ceiling,ceiling)]:
        start = (cursor+alignment-1) & -alignment
        end = min(lo,ceiling) & -alignment
        if end-start >= minimum:
            candidates.append(dict(address=start, size=end-start))
        cursor = max(cursor,hi)
    return dict(load_end=load_end, candidates=candidates, regions=[],
                bss_clears=[dict(start=r['address'],end=r['address']+r['size']) for r in bss],
                qualification='strict cold-boot memory observation pending')


def within_candidates(regions,candidates):
    return all(any(c['address'] <= r['address'] and r['address']+r['size'] <= c['address']+c['size']
                   for c in candidates) for r in regions)


def intersect_regions(left,right,*,minimum=0x10000,alignment=0x1000):
    from .locators.memory_map import merge
    spans=[]
    for a in left:
        for b in right:
            lo=(max(a['address'],b['address'])+alignment-1) & -alignment
            hi=min(a['address']+a['size'],b['address']+b['size']) & -alignment
            if hi-lo>=minimum:spans.append((lo,hi))
    return [dict(address=lo,size=hi-lo) for lo,hi in merge(spans)]


def memory_from_static(entry,loading,ram_size,static,previous=None):
    """Materialize one locator result, including results from a shared worker."""
    if (static['firmware_id']!=entry['id']
            or static['firmware_sha256']!=entry['source']['sha256']):
        raise ValueError('Static memory map firmware identity mismatch')
    plan=memory_candidates(loading,ram_size)
    plan['candidates']=intersect_regions(plan['candidates'],static['candidate_free_ranges'])
    plan['static_memory_map']=static
    memory=fact(dict(regions=plan['candidates'],bss_clears=plan['bss_clears']),
                'mod_target.static_memory')
    if (previous and previous.get('emulator_confirmed')=='strict'
            and previous['value']['bss_clears']==plan['bss_clears']):
        observed=intersect_regions(previous['value']['regions'],plan['candidates'])
        if observed:
            memory=dict(memory,value=dict(regions=observed,bss_clears=plan['bss_clears']),
                        emulator_confirmed='strict')
    return memory,plan


def static_memory(corpus,loading,ram_size,previous=None):
    """Use checked static exclusions plus loader gaps; preserve observed subsets."""
    from .locators.memory_map import locate
    try:
        static=locate(corpus)
        return memory_from_static(corpus.entry,loading,ram_size,static,previous)
    except (ValueError,KeyError,OSError) as error:
        plan=memory_candidates(loading,ram_size)
        plan.update(candidates=[],failure=str(error))
        return fact(dict(regions=[],bss_clears=plan['bss_clears']),
                    'mod_target.static_memory'),plan


def located_layouts(corpus, names, symbols=None):
    """Fields every semantic layout locator verifies on this firmware.

    `symbols` are the located stock symbols the still-pipeline fields read;
    without them, the body's published `mod_symbols` fact."""
    from .locators import (cpu_workers, film_settings, instax_print, menu_layout, playback_buffers, raw_conversion,
                           settings_translate, stage_completion, still_pipeline, stock_occurrences)
    found = menu_layout.locate(corpus, names)
    found.update(cpu_workers.locate(corpus, names))
    found.update(playback_buffers.locate(corpus, names))
    found.update(instax_print.locate(corpus, names))
    found.update(settings_translate.locate(corpus, names))
    found.update(still_pipeline.locate(corpus, names, symbols))
    found.update(film_settings.locate(corpus, names, symbols))
    found.update(raw_conversion.locate(corpus, names, symbols))
    found.update(stage_completion.locate(corpus, names))
    found.update(stock_occurrences.locate(corpus, names))
    return found


def merge_located_layouts(structures, located, names):
    """Consume semantic locators without masking conflicting verified results."""
    _, _, layout, _ = decomp_tools()
    fields = structures['fields']
    for name, constants in located.items():
        if name not in names:
            raise ValueError(f'Unexpected located layout: {name}')
        if not constants or any(not layout.NAME.fullmatch(k) for k in constants):
            raise ValueError(f'Invalid located layout constants: {name}')
        values = {key: layout.number(value) for key, value in constants.items()}
        previous = fields.get(name, {})
        # A locator may add a new constant; it may not change or drop a verified one.
        if previous.get('status') == 'reviewed' and any(
                values.get(key) != value for key, value in previous['constants'].items()):
            raise ValueError(f'Conflicting verified layout: {name}')
        fields[name] = dict(name=name, constants=values, status='reviewed', reason=None)


def refresh_layout_fields(corpus, previous, names, *, index=None):
    """Recheck only requested fields, preserving every other published value."""
    from .locators import (cpu_workers, film_settings, instax_print, playback_buffers, raw_conversion, settings_translate,
                           stage_completion, still_pipeline, stock_occurrences)
    names=set(names)
    # A field with its own semantic locator may be published for the first time.
    unknown=names-set(previous['fields'])-{cpu_workers.FIELD,instax_print.FIELD,playback_buffers.FIELD,settings_translate.FIELD,
                                           *still_pipeline.FIELDS,*film_settings.FIELDS,*raw_conversion.FIELDS,
                                           *stage_completion.FIELDS,*stock_occurrences.FIELDS}
    if unknown:raise ValueError('Unknown published layout fields: '+', '.join(sorted(unknown)))
    result=copy.deepcopy(previous)
    found=located_layouts(corpus,names)
    remaining=names-found.keys()
    if remaining and index is not None:
        # Structure contracts need relocated code spans, which the semantic
        # locators above do not produce. Recheck them with the same witnesses
        # the full target generation uses.
        _, fields = decomp_tools()[2].load(json.loads((TARGETS/'x70-110.json').read_text()))
        wanted={fields[name].get('base_symbol') for name in remaining if name in fields}
        located,_,pairs,contexts=literal_data(corpus.entry['id'],index,sorted(n for n in wanted if n))
        values,_=layouts(corpus.entry['id'],remaining,located,pairs,contexts,
                         index=index,locator_corpus=corpus)
        for name in remaining:
            field=values['fields'][name]
            if field['status']=='reviewed':found[name]=field['constants']
            else:corpus.diagnostics.append(dict(locator='mod_target.layouts',field=name,
                rejected=field.get('reason') or 'No verified layout witness'))
    # The semantic locator's refusal comes first and names the actual failure;
    # the structure-contract fallback's later reason does not replace it.
    reasons={}
    for item in corpus.diagnostics:
        if 'field' in item and 'rejected' in item:reasons.setdefault(item['field'],item['rejected'])
    for name in names-found.keys():
        result['fields'][name]=dict(name=name,constants={},status='incomplete',
            reason=reasons.get(name,'No verified layout witness'))
    merge_located_layouts(result,found,names)
    for name in names & previous['fields'].keys():
        if result['fields'][name]==previous['fields'][name]:
            result['fields'][name]=copy.deepcopy(previous['fields'][name])
    return result


def merge_located_symbols(selected,located):
    """Keep checked resolutions and refuse disagreement between locators."""
    for name,value in located['symbols'].items():
        previous=selected['symbols'].get(name)
        if previous is not None and (previous['address'],previous['unit'])!=(value['address'],value['unit']):
            raise ValueError('Conflicting verified symbol: '+name)
        selected['symbols'][name]=value
        selected['unresolved'].pop(name,None)
    for name,reason in located['unresolved'].items():
        if name not in selected['symbols']:selected['unresolved'][name]=reason


def reference_data_names(names):
    """The names the reference firmware's published facts record as data objects."""
    if not names:return set()
    path=registry.load('x70-110')['_dir']/'facts.json'
    document=json.loads(path.read_text())
    rows=document.get('facts',{}).get('mod_symbols',{}).get('value',{}).get('symbols',{})
    return {name for name in names if rows.get(name,{}).get('kind')=='data'}


_WORKER_INDEX=None


def _start_locate_worker(index_path):
    """Process-pool initializer: each worker opens the family index once."""
    global _WORKER_INDEX
    from tools import corpus
    _WORKER_INDEX=corpus.open_index(index_path)


def _locate_one(fid,name):
    """One name in a fresh locator context, as the serial loop resolves it."""
    from .locators.corpus import Corpus
    from .locators import symbol_resolution
    view=Corpus(fid,families=_WORKER_INDEX)
    return symbol_resolution.locate(view,[name]),view.diagnostics


def _located_in_parallel(fid,index_path,names,jobs):
    """(located, diagnostics) for each name, in the order of `names`.

    Names resolve independently (the serial loop gives every eight names a fresh
    Corpus over the same read-only index), so they can run in separate processes;
    the caller merges the results in the serial order.
    """
    from tools.process_pool import process_pool
    with process_pool(jobs,initializer=_start_locate_worker,initargs=(str(index_path),))as pool:
        yield from pool.map(_locate_one,[fid]*len(names),names)


def locate_symbols(fid,index,names,checked_data,*,jobs=1,index_path=None):
    """Persist and emit each name before advancing; retain bounded contexts.

    With jobs > 1 and an index path (the located-only stage, which has no result
    cache), names resolve in a process pool and merge in the same order.
    """
    from .locators.corpus import Corpus
    from .locators import symbol_resolution
    from .mod_target_cache import ACTIVE
    cache=ACTIVE.get()
    if any(row['kind']!='data' for row in checked_data['symbols'].values()):
        raise ValueError('Function candidates must pass through the graded resolver')
    selected=copy.deepcopy(checked_data);diagnostics=[]
    if cache is not None:
        for name,row in selected['symbols'].items():
            result=dict(symbols={name:row},unresolved={})
            cache.name(fid,name,lambda result=result:result)
    names = set(names) - selected['symbols'].keys()
    if cache is not None and not names.isdisjoint(CONTROL_RING_MENU_IMPORTS):
        # Cache reuse can request missing names directly from the reference snapshot.
        entry = registry.load(fid)
        facts = json.loads((entry['_dir'] / 'facts.json').read_text())['facts']
        names = applicable_reference_imports(entry, facts, names)
    names = sorted(names)
    # A file-qualified function is a static. X-T30 2.01 and X-T10 1.31 publish
    # their reviewed `supplicant_events:` binding through a pinned contract
    # (locators/pinned_mod_symbols.py); every other file-qualified function
    # stays a non-export.
    from .locators import pinned_mod_symbols
    pinned = set(names) & pinned_mod_symbols.names(fid)
    # A file-qualified data object (`descriptor_selection:descriptor_layout_bank`)
    # is bound by its reference address, like any other data symbol.
    qualified=[n for n in names if ':' in n]
    qualified_data=reference_data_names(qualified)
    for name in qualified:
        if name not in qualified_data and name not in pinned:
            selected['unresolved'][name]='file-qualified static function is not a cross-body export'
    names=[n for n in names if ':' not in n or n in qualified_data or n in pinned]
    if jobs>1 and cache is None and index_path is not None:
        for count,(located,found)in enumerate(_located_in_parallel(fid,index_path,names,jobs),1):
            merge_located_symbols(selected,located)
            diagnostics.extend(found)
            if count%64==0 or count==len(names):
                print(json.dumps(dict(firmware=fid,symbols_checked=count,
                                      symbols_requested=len(names))),flush=True)
        return selected,diagnostics
    for offset in range(0,len(names),8):
        corpus=None
        for name in names[offset:offset+8]:
            def resolve():
                nonlocal corpus
                if corpus is None:corpus=Corpus(fid,families=index)
                return symbol_resolution.locate(corpus,[name])
            located=cache.name(fid,name,resolve) if cache is not None else resolve()
            merge_located_symbols(selected,located)
        if corpus is not None:diagnostics.extend(corpus.diagnostics)
        del corpus
        gc.collect()
        if cache is None and ((offset+8)%64==0 or offset+8>=len(names)):
            print(json.dumps(dict(firmware=fid,symbols_checked=min(offset+8,len(names)),
                                  symbols_requested=len(names))),flush=True)
    return selected,diagnostics


def _replace_if_unchanged(path, expected, replacement):
    """Stage JSON and replace it only while the observed bytes still match."""
    with tempfile.NamedTemporaryFile(mode='wb', dir=path.parent,
                                     prefix=path.name+'.', delete=False) as stream:
        stream.write(replacement)
        pending=Path(stream.name)
    try:
        if path.read_bytes()!=expected:
            return False
        pending.replace(path)
        return True
    finally:
        pending.unlink(missing_ok=True)


def publish_camera_memory(entry):
    """Refresh just the memory fact for a body with a camera declaration."""
    from .locators.loader_bss_memory import locate
    memory = locate(entry)
    path = entry['_dir'] / 'facts.json'
    for _ in range(3):
        expected = path.read_bytes()
        document = json.loads(expected)
        if (document.get('firmware_id') != entry['id']
                or document.get('firmware_sha256') != entry['source']['sha256']):
            raise ValueError('Facts firmware identity mismatch during memory refresh')
        facts = document['facts']
        previous = facts.get('mod_memory', {})
        if previous.get('emulator_confirmed') == 'strict' or previous == memory:
            return previous
        facts['mod_memory'] = memory
        replacement = (json.dumps(document, indent=2) + '\n').encode()
        if _replace_if_unchanged(path, expected, replacement):
            return memory
    raise ValueError('Facts changed during memory refresh; rerun to publish')


def semantic_fact_fields(fid, index, located):
    """Recompute facts named by resolved semantic symbols, not just their rows."""
    from .locators.corpus import Corpus
    from .locators import menu_data, menu_layout

    _, mod_symbols, _, _ = decomp_tools()
    fields = {}
    graphs = {}
    corpus = None
    for row in located.get('symbols', {}).values():
        fact, field = row.get('fact'), row.get('field')
        if fact is None and field is None:
            continue
        if (fact not in ('menu_data_graph', 'menu_tree', 'menu_symbol_tables')
                or not isinstance(field, str) or not field):
            raise ValueError(f'named symbol refresh cannot bind semantic fact {fact!r}')
        if fact not in graphs:
            corpus = corpus or Corpus(fid, families=index)
            graphs[fact] = (menu_data.graph(corpus) if fact == 'menu_data_graph'
                            else menu_data.tables(corpus) if fact == 'menu_symbol_tables'
                            else menu_layout.tree(corpus))
        graph = graphs[fact]
        try:
            value = mod_symbols.fact_field(graph, field)
        except stock_code.SymbolError as error:
            raise ValueError(str(error)) from error
        if value != row.get('address'):
            raise ValueError(f'{field}: resolved field {value!r} differs from symbol address {row.get("address")!r}')
        entry = fields.setdefault(fact, dict(source=graph, fields={}))
        entry['fields'][field] = value
        # A code row is read at its table's row width (menu_data.tables:
        # code_row_bytes, present only where rows are not four words), so the
        # width travels with every code row a refresh publishes.
        if fact == 'menu_symbol_tables' and field.startswith('code.') and 'code_row_bytes' in graph:
            entry['fields']['code_row_bytes'] = graph['code_row_bytes']
        # The symbol loader accepts a graph or table row only beside the unit it
        # was read from (mod_symbols.semantic_binding), so a refresh into a fact
        # that had no rows publishes the unit too.
        if fact != 'menu_tree' and 'unit' in graph:
            entry['fields']['unit'] = graph['unit']
    return fields


def set_fact_field(value, path, new_value, source=None):
    """Set one path, materializing a missing source subtree when possible."""
    _, mod_symbols, _, _ = decomp_tools()
    keys = path.split('.')

    def from_source(prefix):
        try:
            return copy.deepcopy(mod_symbols.fact_field(source, prefix))
        except stock_code.SymbolError as error:
            raise ValueError('semantic fact path is unresolved: ' + path) from error

    parent = value
    materialized = False
    for index, key in enumerate(keys[:-1]):
        if not isinstance(parent, dict):
            raise ValueError('semantic fact path is unresolved: ' + path)
        if key not in parent:
            parent[key] = from_source('.'.join(keys[:index+1]))
            materialized = True
        parent = parent[key]
    if not isinstance(parent, dict):
        raise ValueError('semantic fact path is unresolved: ' + path)
    if keys[-1] not in parent:
        parent[keys[-1]] = from_source(path)
        materialized = True
    changed = materialized or parent[keys[-1]] != new_value
    parent[keys[-1]] = new_value
    return changed


def located_symbol_path(entry):
    """The document a named symbol refresh updates.

    A hand-qualified target may keep its located symbols in a separate
    `mod-target-facts.json` and name it as its `symbol_map`; that file is the
    one the builder reads, so a refresh belongs there instead of `facts.json`.
    """
    target = ROOT/'decomp/mods/targets'/f"{entry['id']}.json"
    if target.is_file():
        declared = json.loads(target.read_text()).get('symbol_map')
        if declared:
            path = ROOT/declared
            if path.name == 'mod-target-facts.json' and path.is_file():
                return path
    return entry['_dir']/'facts.json'


def publish_named_symbols(entry, requested, located, *, index=None, retries=3, superseded=()):
    """Merge a bounded symbol lookup into the latest mod-symbol fact.

    `superseded` names unresolved entries the publishing locator no longer
    offers, because another locator binds them under another name; their
    refusals are dropped.

    Other facts and symbols are read again after a concurrent replacement, so
    a retry publishes the requested names over the latest document. This is
    the repository's compare-before-replace convention; it is not an
    interprocess lock around writers that do not use this helper.
    """
    requested=set(requested)
    if not requested:
        raise ValueError('At least one symbol name is required')
    returned=set(located.get('symbols',{})) | set(located.get('unresolved',{}))
    if returned!=requested:
        raise ValueError('Named symbol result does not match the requested names')
    lookup_unresolved=dict(located.get('unresolved',{}))
    semantic = semantic_fact_fields(entry['id'], index, located) if index is not None else {}
    path=located_symbol_path(entry)
    for attempt in range(retries):
        expected=path.read_bytes()
        document=json.loads(expected)
        if (document.get('firmware_id')!=entry['id']
                or document.get('firmware_sha256')!=entry['source']['sha256']):
            raise ValueError('Facts firmware identity mismatch during named symbol refresh')
        facts=document.get('facts')
        if not isinstance(facts,dict):
            raise ValueError('Facts document has no fact mapping')
        item=facts.get('mod_symbols')
        if (not isinstance(item,dict) or item.get('locator')!='mod_target.symbols'
                or not isinstance(item.get('value'),dict)
                or not isinstance(item['value'].get('symbols'),dict)
                or not isinstance(item['value'].get('unresolved'),dict)):
            raise ValueError('Facts document has no checked mod-symbol value to refresh')
        updated=copy.deepcopy(item)
        previous=copy.deepcopy(updated['value'])
        # An explicitly requested name is being re-resolved: a fresh positive
        # result replaces its stored row, so a wrong earlier binding can be
        # corrected. Unrequested rows still refuse conflicting results.
        for name in requested & set(located.get('symbols',{})):
            updated['value']['symbols'].pop(name,None)
        merge_located_symbols(updated['value'],located)
        drop_ambiguous_weak(updated['value'])
        # A fresh negative result must not leave a resolved name marked as
        # unresolved if that name was already present in the retained map.
        for name in requested:
            if name in updated['value']['symbols']:
                updated['value']['unresolved'].pop(name,None)
        for name in set(superseded) - requested:
            updated['value']['unresolved'].pop(name,None)
        symbol_changed = updated['value'] != previous
        changed_facts=[]
        for fact, refresh in semantic.items():
            item=facts.get(fact)
            if (fact=='menu_data_graph' and isinstance(item,dict) and item.get('value') is None
                    and item.get('locator')=='menu_data.graph'):
                # A graph first located now starts as the projection a full run
                # publishes: its unit and only the paths bound symbols name.
                item=dict(item,value=dict(unit=refresh['source']['unit'],nodes={},slots={}))
            if (not isinstance(item,dict) or not isinstance(item.get('value'),dict)):
                raise ValueError(f'Facts document has no checked {fact} value to refresh')
            updated_fact=copy.deepcopy(item)
            changed_fields=[field for field,value in refresh['fields'].items()
                            if set_fact_field(updated_fact['value'],field,value,refresh['source'])]
            if changed_fields:
                updated_fact['emulator_confirmed']=False
                facts[fact]=updated_fact
                changed_facts.append(dict(fact=fact,fields=sorted(changed_fields)))
        if not symbol_changed and not changed_facts:
            return dict(changed=False, attempts=attempt+1,
                        symbols=sorted(updated['value']['symbols'].keys() & requested),
                        unresolved=lookup_unresolved, facts=[])
        if symbol_changed:
            updated['emulator_confirmed']=False
            facts['mod_symbols']=updated
        replacement=(json.dumps(document,indent=2)+'\n').encode()
        if _replace_if_unchanged(path,expected,replacement):
            return dict(changed=True, attempts=attempt+1,
                        symbols=sorted(updated['value']['symbols'].keys() & requested),
                        unresolved=lookup_unresolved, facts=changed_facts)
    raise ValueError('Facts kept changing during named symbol refresh')


def publish_reference_menu_projection(index, rows, *, retries=3):
    """Add the reference graph fields that body rows name to the reference facts.

    The reference menu facts are projections: they keep only the leaves some
    published body row names in its reference_field (project_menu_facts). A
    named refresh that binds a body node through a reference field no body
    named before would not load until the reference projection also holds it,
    so the reference's own locators reproject it here. Existing leaves must
    keep their values; the reference's symbols and layouts are not touched.
    """
    from .locators.corpus import Corpus
    from .locators import menu_data
    graph_facts = ('menu_data_graph',)
    rows = [row for row in rows if row.get('fact') in graph_facts and row.get('reference_field')]
    if not rows:
        return []
    _, maps, _, _ = decomp_tools()
    path = registry.load('x70-110')['_dir']/'facts.json'
    for attempt in range(retries):
        expected = path.read_bytes()
        document = json.loads(expected)
        facts = document['facts']

        def held(row):
            try:
                maps.fact_field((facts.get(row['fact']) or {}).get('value'), row['reference_field'])
            except stock_code.SymbolError:
                return False
            return True
        if all(held(row) for row in rows):
            return []
        menu = menu_data.collect(Corpus('x70-110', families=index))
        menu = {name: item for name, item in menu.items() if name in graph_facts}
        projected = project_menu_facts(menu, [*reference_symbol_rows(), *rows], reference=True, previous=facts)
        changed = sorted(name for name, item in projected.items()
                         if (facts.get(name) or {}).get('value') != item['value'])
        for name in changed:
            facts[name] = dict(projected[name], emulator_confirmed=False)
        missing = [row['reference_field'] for row in rows if not held(row)]
        if missing:
            raise ValueError('Reference projection lacks named fields: ' + ', '.join(missing))
        if _replace_if_unchanged(path, expected, (json.dumps(document, indent=2)+'\n').encode()):
            return changed
    raise ValueError('Reference facts kept changing during menu projection')


def confirmed_symbol_names(facts,stock):
    """Execution-confirmed stock entries remain useful beyond mod linkage."""
    names=set()
    for name,item in facts.items():
        if name not in stock or item.get('emulator_confirmed') not in ('strict','discovery'):continue
        value=item.get('value')
        if ((isinstance(value,int) and not isinstance(value,bool))
                or (isinstance(value,dict) and set(value)=={'address','unit'})):
            names.add(name)
    return names


def published_symbols(facts):
    """Rows from the last published mod-symbol map, if the fact is present."""
    item=facts.get('mod_symbols')
    value=item.get('value') if isinstance(item,dict) else None
    symbols=value.get('symbols') if isinstance(value,dict) else None
    return symbols if isinstance(symbols,dict) else {}


def published_symbol_names(facts,stock):
    """Previously checked stock bindings remain inputs to the next generation."""
    return {name for name,row in published_symbols(facts).items()
            if name in stock and isinstance(row,dict) and {'address','unit'} <= row.keys()}


def drop_ambiguous_weak(value):
    """Refuse weak function rows that several reference symbols resolve to.

    A weak match is a name or call-shape donor, not proof of the function. When
    distinct reference functions all land on one target address, the address can
    be at most one of them (X-T3: read, write and close storage entries all
    landing on an unrelated one-instruction wrapper), so none is published.
    """
    by_address={}
    for name,row in value['symbols'].items():
        if row.get('kind')=='function' and row.get('grade')=='weak':
            by_address.setdefault((row.get('unit'),row.get('address')),[]).append(name)
    dropped=[]
    for (unit,address),names in by_address.items():
        if len({value['symbols'][n].get('reference_address') for n in names})>1:
            for name in names:
                del value['symbols'][name]
                value['unresolved'][name]=(f'weak match {address:#x} is shared by '
                    +', '.join(sorted(names))+'; a shared weak address proves none of them')
                dropped.append(name)
    return sorted(dropped)


def retain_published_symbols(selected,previous,names):
    """Keep a published binding when a later lookup cannot reproduce it.

    Facts are the durable record for locator runs whose index or local evidence
    was never committed. A fresh positive result at a different address still
    conflicts through merge_located_symbols; only a negative lookup retains
    the earlier row.
    """
    for name in sorted(set(names)):
        row=previous.get(name)
        if row is not None and name not in selected['symbols']:
            selected['symbols'][name]=copy.deepcopy(row)
            selected['unresolved'].pop(name,None)


def bound_layout_names(symbols,names):
    """Layout fields that symbol rows are, or will be, checked against (`fact: mod_layouts`).

    `mod_symbols.load_facts` refuses such a row unless its field is published
    and reviewed, so a binding keeps its field requested after the mods that
    first needed the field stop shipping. Rows retained from the previous facts
    carry their field already; `menu_theme.resolve_data` binds the requested
    names only after the layouts are built, also over a fresh relookup.
    """
    from .locators.menu_theme import DATA_FIELDS
    return ({row['field'] for row in symbols.values() if row.get('fact')=='mod_layouts'}
            | {DATA_FIELDS[name] for name in set(names) & DATA_FIELDS.keys()})


def retain_bound_layouts(structures,previous,names):
    """Keep a bound field's reviewed row when a later lookup cannot reproduce it.

    The layout counterpart of retain_published_symbols: only a negative lookup
    retains the earlier row; a fresh reviewed result replaces it.
    """
    for name in sorted(set(names)):
        row=previous.get(name)
        if (row is not None and row.get('status')=='reviewed'
                and structures['fields'].get(name,{}).get('status')!='reviewed'):
            structures['fields'][name]=copy.deepcopy(row)


def retain_sibling_symbols(selected, facts):
    """Keep what the XP4 sibling locator published through an X70 location run.

    Rows with a `reference_firmware` and refusals marked with its locator name
    (locators/xp4_sibling_symbols) answer names X70 does not have, so an X70
    run neither reproduces nor replaces them.
    """
    from .locators.xp4_sibling_symbols import UNRESOLVED_PREFIX
    item = facts.get('mod_symbols')
    value = item.get('value') if isinstance(item, dict) else None
    if not isinstance(value, dict):
        return
    for name, row in value.get('symbols', {}).items():
        if isinstance(row, dict) and row.get('reference_firmware') and name not in selected['symbols']:
            selected['symbols'][name] = copy.deepcopy(row)
            selected['unresolved'].pop(name, None)
    for name, reason in value.get('unresolved', {}).items():
        if (isinstance(reason, str) and reason.startswith(UNRESOLVED_PREFIX)
                and name not in selected['symbols'] and name not in selected['unresolved']):
            selected['unresolved'][name] = reason


def project_menu_facts(values,rows,*,reference=False,previous=None):
    """Project graph bindings; complete catalog input contracts remain checked."""
    _,maps,_,_=decomp_tools()
    output={}
    for name,item in values.items():
        raw=item['value']
        if raw is None or name in ('menu_symbol_tables','menu_setting_names'):
            output[name]=item;continue
        selected={k:raw[k] for k in ('unit',) if k in raw}
        paths={row['reference_field' if reference else 'field'] for row in rows
               if row.get('fact')==name}
        def leaves(value,prefix=''):
            for key,value in value.items():
                path=prefix+'.'+key if prefix else key
                if isinstance(value,dict):yield from leaves(value,path)
                elif path!='unit':yield path,value
        old=(previous or {}).get(name,{})
        if old.get('locator')==item['locator'] and isinstance(old.get('value'),dict):
            for path,value in leaves(old['value']):
                if maps.fact_field(raw,path)!=value:raise ValueError('Changed checked source menu field: '+path)
                paths.add(path)
        for path in sorted(paths):
            value=maps.fact_field(raw,path);parent=selected;keys=path.split('.')
            for key in keys[:-1]:parent=parent.setdefault(key,{})
            parent[keys[-1]]=value
        output[name]=dict(item,value=selected)
    return output


def reference_symbol_rows():
    """Keep only source graph fields referenced by published body maps."""
    rows=[]
    for entry in registry.entries().values():
        path=entry['_dir']/'facts.json'
        if path.is_file():
            document=json.loads(path.read_text())
            located=document.get('facts',{}).get('mod_symbols',{}).get('value') or {}
            rows.extend(located.get('symbols',{}).values())
    return rows


def stock_units(entry):
    units = registry.unit_names(entry)
    spans = {u: [(a,a+len(b)) for a,b in registry.regions(entry,u)] for u in units}
    conflicts = defaultdict(set)
    for i,a in enumerate(units):
        for b in units[i+1:]:
            if any(lo < end and start < hi for lo,hi in spans[a] for start,end in spans[b]):
                conflicts[a].add(b);conflicts[b].add(a)
    selected = [u for u in units if u == 'main' or not conflicts[u]]
    return dict(selected=selected, excluded={u: sorted(conflicts[u]) for u in units if u not in selected})


def require_exr2(entry):
    """The full location pipeline (symbols, layouts, memory) runs on EXR II images."""
    processor = entry.get('generation', {}).get('processor')
    if processor != EXR2:
        raise ValueError(f"{entry['id']}: mod-target generation supports only EXR Processor II; "
                         f"{processor!r} needs a qualified mod backend, ABI and placement")


EXR2 = 'EXR Processor II'
XP4 = 'X-Processor 4'
GENERATED_PROCESSORS = (EXR2, XP4)
GENERATOR = 'tools.bringup.mod_target'


def require_generated(entry):
    """The processors whose targets this generator writes from located facts."""
    processor = entry.get('generation', {}).get('processor')
    if processor not in GENERATED_PROCESSORS:
        raise ValueError(f"{entry['id']}: mod-target generation supports only {' and '.join(GENERATED_PROCESSORS)}; "
                         f"{processor!r} needs a qualified mod backend, ABI and placement")
    return processor


# The X-Processor 4 target template. Every reviewed XP4 target (xt3-511,
# xt30-201, xe4-201) declares this A7 backend, ABI, settings processor, SD
# card delivery and required image mod; the event delivery is the X-E4 model.
XP4_TARGET = dict(unit='main', arch='arm32', abi='aapcs32-le', backend='xp4',
                  settings_processor='xprocessor4', cpu='cortex-a7',
                  delivery='sd-card ffboot.bin (decomp/mods/lib/ffinit)')
XP4_REQUIRED_MODS = dict(image=['fujimod'], runtime=[])
XP4_EVENT_DELIVERY = ('Declared X-E4 model: load the SD payload via ffinit and dispatch the three boot '
                      'events on the UI thread after settings initialization. No late-start hook is '
                      'located for this body, and delivery is untested.')
# SD card regions, placed in this order at the lowest free XP4_CARD_ALIGNMENT
# boundary of the located card memory: the X-T3 5.11 sizes every reviewed
# XP4 target uses. The code region names its data region.
XP4_CARD_REGIONS = (
    dict(name='located-0-data', size=0x90000, executable=False, writable=True,
         status='located candidate SD card data region'),
    dict(name='located-0', size=0x40000, executable=True, data_region='located-0-data',
         status='located candidate SD card execution region'))
XP4_CARD_ALIGNMENT = 0x10000
XP4_CARD_PAGE = 0x1000
# An explicit option (--xp4-card-evidence) places both card regions, at 4 KiB pages,
# only in the ranges whose recorded evidence of unused memory includes every
# admitted kind (locators/xp4_card_memory `evidenced`). That evidence shows use or
# no access, not that a range is free; the default never admits it.
XP4_EVIDENCE_BASIS = ('Code and data are placed, by an explicit option, at the lowest free 4 KiB page of the '
                      'ranges whose recorded evidence includes every admitted kind (memory-observations.json): '
                      'evidence of use without a visible fault or of no access in an emulator watch, not proof '
                      'that the range is free. Static and unconfirmed; it overrides the census inside those ranges.')
XP4_BASIS = ('Code and data are placed at the lowest free 64 KiB boundary of the unloaded gaps after the '
             'resident modules, less every page code addresses (tools.bringup.locators.xp4_card_memory). '
             'Static only: execution permissions, DMA, later ownership and camera placement are unverified.')
# Where a generated X-Processor 4 target's stock symbols come from: an explicit
# choice, not decided by the generator. 'located' (the default, today's
# behavior) names the located symbol document as the symbol map, so the rows
# `--located-only` locates against X70 1.10 feed the target. They already do
# for X-T3 5.11, whose reviewed symbol_map is facts.json; X-T30 2.01 and X-E4
# 2.01 name a separately committed mod-target-facts.json. 'none' names no
# symbol map, so no stock name resolves and a mod that imports one does not
# build until reviewed XP4 rows exist. Which one generation should use is an
# open question.
XP4_SYMBOL_MAPS = ('located', 'none')
# The facts X-Processor 4 generation adds beside the located-only symbol facts. A
# mod_menu_layout value is the target's menu_layout block (locators/xp4_menu_layout),
# or {"refused": reason} when the body's menu tables do not support one.
# mod_target_defines holds the macros the shared libraries read, as derived by
# locators/xp4_target_fields ({defines, unresolved, evidence}); the target carries the
# derived ones as "defines", which the build renders into a force-included header.
XP4_TARGET_FACTS = ('mod_units', 'mod_layouts', 'mod_memory', 'mod_menu_layout', 'mod_target_defines')
# Load-map roles whose units hold the running application.
APPLICATION_ROLES = ('kernel', 'resident', 'resident-module', 'overlay-arena')


def resident_units(entry, loading):
    """Stock units mapped inside the application's load-map units, without overlapping banks.

    An X-Processor 4 update also unpacks its boot loader continuation (RAM 0)
    and SRAM setup code; neither is part of the running application.
    """
    spans = [(unit['address'], unit['address'] + max(unit['declared_size'], unit['source']['decoded_size']))
             for unit in loading['facts']['load_map']['value']['units']
             if unit['role'] in APPLICATION_ROLES and unit.get('address') is not None]
    selection = stock_units(entry)
    outside = {unit: 'not mapped inside an application load-map unit' for unit in selection['selected']
               if any(not any(lo <= base and base + len(data) <= hi for lo, hi in spans)
                      for base, data in registry.regions(entry, unit))}
    return dict(selected=[unit for unit in selection['selected'] if unit not in outside],
                excluded=selection['excluded'], not_resident=outside)


def located_layout_fields(corpus, names):
    """Every requested field: verified by a semantic layout locator, or incomplete with its rejection."""
    names = set(names)
    found = located_layouts(corpus, names)
    reasons = {item['field']: item['rejected'] for item in corpus.diagnostics
               if 'field' in item and 'rejected' in item}
    values = dict(fields={name: dict(name=name, constants={}, status='incomplete',
                                     reason=reasons.get(name, 'No verified layout witness'))
                          for name in sorted(names)})
    merge_located_layouts(values, found, names)
    return values


def measured_card_sizing(manifest, margin_percent):
    """Card region sizes from one XP4 build's region use plus a stated margin.

    An explicit alternative to the template sizes (`--xp4-card-sizing-from`):
    each region is the build manifest's use plus `margin_percent`, rounded up to
    a 4 KiB page. The target records the result as `card_sizing`, so a
    regeneration reproduces it; the regions stay static and unconfirmed.
    """
    if type(margin_percent) is not int or not 0 <= margin_percent <= 100:
        raise ValueError('card size margin must be a whole percentage from 0 to 100')
    names = [spec['name'] for spec in XP4_CARD_REGIONS]
    used = {region['name']: region['size'] for region in manifest['regions']}
    if sorted(used) != sorted(names):
        raise ValueError('the measured build regions are not the template regions: ' + ', '.join(sorted(used)))
    mods = sorted(item['name'] for item in manifest.get('availability', ())
                  if item.get('available') and not item['name'].startswith('lib-'))
    sizes = {name: -(-used[name] * (100 + margin_percent) // 100) for name in names}
    return dict(policy='measured', margin_percent=margin_percent,
                build=dict(target=manifest['target'], firmware_sha256=manifest['firmware_sha256'], mods=mods),
                used={name: hex(used[name]) for name in names},
                sizes={name: hex((sizes[name] + XP4_CARD_PAGE - 1) & -XP4_CARD_PAGE) for name in names})


def card_specs(card_sizing):
    """The template's card regions, resized by a recorded measured sizing."""
    if card_sizing is None:
        return XP4_CARD_REGIONS
    if card_sizing.get('policy') != 'measured' or set(card_sizing.get('sizes', ())) != {
            spec['name'] for spec in XP4_CARD_REGIONS}:
        raise ValueError('card sizing must be a measured sizing of every template region')
    return tuple(dict(spec, size=int(card_sizing['sizes'][spec['name']], 16)) for spec in XP4_CARD_REGIONS)


def card_placement(candidates, specs=XP4_CARD_REGIONS, alignment=XP4_CARD_ALIGNMENT):
    """Each region at the lowest aligned address inside one candidate, in order, without overlap."""
    placed = {}
    for spec in specs:
        chosen = None
        for candidate in sorted(candidates, key=lambda c: c['address']):
            start = (candidate['address'] + alignment - 1) & -alignment
            end = candidate['address'] + candidate['size']
            while start + spec['size'] <= end:
                clash = [r for r in placed.values()
                         if start < r['address'] + r['size'] and r['address'] < start + spec['size']]
                if not clash:
                    chosen = start
                    break
                start = (max(r['address'] + r['size'] for r in clash) + alignment - 1) & -alignment
            if chosen is not None:
                break
        if chosen is None:
            raise ValueError(f"No located card memory holds {spec['name']} ({spec['size']:#x} bytes)")
        placed[spec['name']] = dict(spec, address=chosen)
    return placed


def evidence_candidates(memory, kinds):
    """(candidate pieces, admitted ranges) whose recorded evidence includes every kind."""
    from .locators.xp4_card_memory import EVIDENCE_KINDS
    kinds = set(kinds)
    if not kinds or not kinds <= set(EVIDENCE_KINDS):
        raise ValueError('card evidence kinds must be among ' + ', '.join(EVIDENCE_KINDS))
    admitted = [row for row in memory.get('evidenced', ()) if kinds <= set(row['kinds'])]
    return [piece for row in admitted for piece in row['free']], admitted


# Card regions a body declares from recorded evidence beside the placed ones, and
# the bulk zero region its executable regions name (decomp/tools/mod_sd_card_a7.py
# card_bulk_region). X-T4 2.12: located-1 is the bulk zero region
# in stock's unused log buffers; located-2 is the larger execution region
# Focal UI builds select. Each row carries its evidence.
DECLARED_CARD_REGIONS = {
    'xt4-212': dict(bulk_region='located-1', regions=(
        dict(
            name='located-1',
            address='0x0949e000',
            size='0x200000',
            executable=False,
            writable=True,
            retained=True,
            status='candidate bulk zero region in the unused xlog buffers 2 and 3, 0x0949e000..0x0969e000 (2 MiB): zero-initialized data only, not on the SD card; the bulk-zero library clears the linked extent at late start. The SD card words xlog_buffer2_clear and xlog_buffer3_clear remove stock\'s boot-time zeroing of it, so nothing in stock writes it after the mods start. Used on a camera since 2026-12-28 (a card with Focal UI, CLARITY, HALATION and pixel shift)',
            evidence='Static: the xlog task calls its start routine (0x012aef7c) once, before its message loop, which stores 0x0929e000 in the write cursor 0x01935f90 and memsets 0x0929e000, 0x0939e000, 0x0949e000 and 0x0959e000 (1 MiB each). Every writer picks buffer 0 or 1; the only code in the main, kernel, resident and overlay units that forms 0x0949e000 or 0x0959e000 is the two memset calls (movw/movt, mov/movt and aligned words). The X-T3 5.11 (0x01163a60) and X-S10 3.11 (0x012d548c) have the same routine and use the same two buffers; the X-S10\'s kept a test pattern through two rounds of use on a camera. It was 0x00e83000..0x00ec3000, which has no room for the late-start buffers.',
        ),
        dict(
            name='located-2',
            address='0x00f83000',
            size='0x9d000',
            executable=True,
            data_region='located-2-data',
            bulk_region='located-1',
            text_region='located-3',
            status='evidence-admitted candidate SD card execution region, 0x00f83000..0x01020000 (643,072 B) for larger mod builds such as Focal UI',
            evidence='Strict emulator cold boot to REC (130M instr) and full GPIO menu drive with the 58-mod flash card (low_window_0xf83000=0, failure=null, violation=null) with CPU and bus watch on 0x00f83000..0x00ff0000: zero accesses; also recorded unused in firmware/xt4/2.12/memory-observations.json. Live emulator L1 table dump at REC (140M instr, ttbr0=0x11c000): L1[0x00f00000] @ 0x11c03c = 0x00f16c06 (section 0x00100000..0x01000000, RW AP=3, XN=0 executable, TEX=110, CB=01, S=1). Capture, playback, DMA, movie and Wi-Fi were not driven and the camera is untested for this region. 0x00ff0000..0x01020000: two FF80 captures on one X-T4 2.12, the second after 30 s without the battery and normal use (stills, a movie, playback, menus), hold no written data there: over the window Capture B has 3.4% of bits set and 92% of them also set in Capture A\'s DRAM power-up content (39,437 one-bit bytes). L1[0x01000000] @ 0x11c040 = 0x0009c401 maps the two 64 KiB pages 0x01000000..0x01020000 read-write and executable (XN=0), stopping before the 4 KiB page at 0x01020000. A buffer stock only fills with zeros would look the same.',
        ),
        # located-2's data region, and a second execution region that holds Focal UI's code.
        dict(
            name='located-2-data',
            address='0x00806000',
            size='0x9a000',
            executable=False,
            writable=True,
            replaces=['located-0', 'located-0-data'],
            status='evidence-admitted candidate SD card data region of located-2 builds, 0x00806000..0x008a0000 (630,784 B): the whole gap between resource unit 1 and the language data. It overlaps located-0 and located-0-data, which a located-2 build does not link',
            evidence='The range is the one card_evidence admits (0x806000..0x8a0000, camera-used and emulator-untouched); located-0-data stops at 0x872000 only because located-0 follows it. Static: stock\'s NOR-to-DRAM copies start at 0x008a0000 (language data, table 0x01677c2c); resource unit 1 ends at 0x00805d0c; no literal, movw/movt pair or data word names an address in 0x00872000..0x008a0000. Camera: in the 2026-11-25 captures no 32-bit word of 0x00806000..0x008a0000 differs from the power-up background by 7 or more bits after a session with a 10 s movie, a burst, a Clarity shot, playback and menus. Not covered: Wi-Fi, USB tethering, HDMI, long movies, firmware update.',
        ),
        dict(
            name='located-3',
            address='0x00da0000',
            size='0x80000',
            executable=True,
            text_owners=['focalized-ui', 'lib-focal', 'lib-clay'],
            status='evidence-admitted candidate second SD card execution region, 0x00da0000..0x00e20000 (524,288 B): the .text of the owners text_owners names (Focal UI), loaded with located-2. Mod code runs there on a camera since 2026-12-28 (Focal UI)',
            evidence='The X-T4 counterpart of the X-T3 5.11 located-2: the 512 KiB between the movie codec images and the resident section table at 0x00e20000. Static: 0x012673dc copies 8 * 128 KiB of NOR 0x02c40000 to 0x00ca0000..0x00da0000, the highest destination of any stock NOR-to-DRAM copy below the section table; no literal, movw/movt pair or data-processing offset names an address in the range; the codec images are byte-equal to the X-T3 5.11 unit 9 (SHA-256 c23923a1...) and nonzero only to 0x00d841c3. Mapping: L1 sections 0x00d16c06 and 0x00e16c06, read-write, XN clear. Camera: in the 2026-11-25 captures no 32-bit word there differs from the power-up background by 7 or more bits after a session with a 10 s movie, a burst, a Clarity shot, playback and menus, while 99% of the words of a buffer that session wrote do. Emulator access watch (stock, 2026-12-12): no access in boot, idle, half press, a still, playback, the switch to movie mode and RAW conversion. Not covered on a camera: Wi-Fi, USB tethering, HDMI, long movies, both codecs, firmware update.',
        ),
    )),
}


def declared_card_regions(fid, placed):
    """(bulk region name or None, declared card rows) of one body, refusing a collision with a placed region."""
    declared = DECLARED_CARD_REGIONS.get(fid)
    if declared is None:
        return None, []
    rows = copy.deepcopy(list(declared['regions']))
    if declared['bulk_region'] not in {row['name'] for row in rows}:
        raise ValueError(f"{fid}: the declared bulk region {declared['bulk_region']} is not a declared card region")
    for row in rows:
        start, size = registry.number(row['address']), registry.number(row['size'])
        overlapped = {name for name, spec in placed.items()
                      if start < spec['address'] + spec['size'] and spec['address'] < start + size}
        # A row may take the place of placed regions it names: no build links both (test_mod_target_xp4).
        if row['name'] in placed or not overlapped <= set(row.get('replaces', ())):
            raise ValueError(f"{fid}: declared card region {row['name']} collides with a placed card region")
    return declared['bulk_region'], rows


def xp4_target(entry, values, symbol_map='located', card_sizing=None, card_evidence=None):
    if symbol_map not in XP4_SYMBOL_MAPS:
        raise ValueError(f'XP4 symbol map must be one of {", ".join(XP4_SYMBOL_MAPS)}: {symbol_map!r}')
    path = str(located_symbol_path(entry).relative_to(ROOT))
    maps = dict(symbol_map=path, layout_map=path) if symbol_map == 'located' else dict(layout_map=path)
    specs, basis, evidence = card_specs(card_sizing), XP4_BASIS, {}
    if card_evidence is None:
        placed = card_placement(values['mod_memory']['value']['regions'], specs)
    else:
        pieces, admitted = evidence_candidates(values['mod_memory']['value'], card_evidence)
        specs = tuple(dict(spec, status='evidence-admitted ' + spec['status'].removeprefix('located ')) for spec in specs)
        placed = card_placement(pieces, specs, alignment=XP4_CARD_PAGE)
        basis = XP4_EVIDENCE_BASIS
        evidence = dict(card_evidence=dict(kinds=sorted(set(card_evidence)), alignment=hex(XP4_CARD_PAGE),
            ranges=[dict(address=hex(row['address']), end=hex(row['end']), kinds=row['kinds'],
                         overridden_census=[hex(value) for value in row['census_values']]) for row in admitted]))
    def region(spec, *keys):
        row = dict(name=spec['name'], address=hex(spec['address']), size=hex(spec['size']))
        row.update({key: spec[key] for key in keys if key in spec})
        return row
    bulk, declared = declared_card_regions(entry['id'], placed)
    code = next(spec for spec in placed.values() if spec['executable'])
    if bulk is not None:
        code = dict(code, bulk_region=bulk)
    cards = [region(code, 'executable', 'data_region', 'bulk_region', 'status'),
             *[region(spec, 'executable', 'writable', 'status')
               for spec in placed.values() if not spec['executable']],
             *declared]
    return dict(name=entry['id'], firmware=entry['id'], firmware_sha256=entry['source']['sha256'],
        **{key: XP4_TARGET[key] for key in ('unit', 'arch', 'abi', 'backend', 'settings_processor')},
        **maps, stock_units=values['mod_units']['value']['selected'],
        cpu=XP4_TARGET['cpu'], delivery=XP4_TARGET['delivery'],
        event_delivery=dict(basis=XP4_EVENT_DELIVERY), required_mods=copy.deepcopy(XP4_REQUIRED_MODS),
        region=region(code), regions=[region(code)], card_regions=cards,
        **({} if card_sizing is None else dict(card_sizing=copy.deepcopy(card_sizing))), **evidence,
        basis=basis, bss_clears=[], uncached_alias=hex(registry.number(entry.get('cpu', {}).get('uncached_alias') or 0)),
        **declared_target_fields(entry['id']),
        **menu_layout_field(values, entry['id']), **defines_field(values, code, DECLARED_DEFINES.get(entry['id'])),
        generated_by=GENERATOR)


# A direct ARM BL reaches PC + 8 + [-32 MiB, 32 MiB - 4] (mod code builds with -marm).
ARM_BRANCH_BACK, ARM_BRANCH_FORWARD = -0x2000000, 0x1fffffc


def direct_branch_reaches(address, size, callee):
    """Whether a BL at every word of [address, address + size) reaches callee."""
    return (callee - (address + 8) <= ARM_BRANCH_FORWARD
            and callee - (address + size - 4 + 8) >= ARM_BRANCH_BACK)


# Target macros a body declares from reviewed evidence that no locator derives; they are added to
# the located defines (a located value for the same macro wins). X-T4 2.12:
# XPP_SHADOW_TONE_ROW: recmenu_image_rows (0x01516a60) index 11 is key 0x2d, as on the X-T3 (read from the
#   image; lib/film-effects/xp4 stops at its own #error without it).
# FM_CUSTOM_EXTRA_RECORD_LIMIT: 20 records per bank (the library default is 40, which sizes the six SETTINGS.JSN
#   document buffers and the JSON token array: +55,872 bytes of the X-T4 mod data region 0x806000..0x872000
#   with noise-reduction's custom-setting extras, overflowing it by 1,136 bytes with the full selection). 20 is
#   FM_CUSTOM_EXTRA_LEGACY_LIMIT, the most an imported CSLOTS.BIN bank holds; a bank with more records in
#   SETTINGS.JSN is refused as a whole (decode returns -22).
# FM_CUSTOM_EXTRAS_MAX: 20 values beside the stock custom-setting record, as the X-T3 5.11 header sets (the
#   library default is 8; the CSLOTS.BIN file is 8 + 7 * 20 * 8 bytes).
# The still request's plane descriptor at request + 0xa0 is {pitch, x, y, w, h, 0, source, memtype}:
#   XPP_STILL_SOURCE_INDEX 6 and XPP_STILL_MEM_TYPE_INDEX 7, seen on three shots and RAW conversions in emulated
#   X-T4 2.12 (2026-12-01). The JPEG main plane is 6240x4160 at pitch 6256 from 0xc0000000 (mapped only during the
#   job), a RAW conversion 6240x4160 at pitch 8640 from 0x1a1f1000; preview 640x480, thumbnail 160x120.
# XPP_STILL_SOURCE_WINDOWS: the exact memory a still source plane may come from, as lo, hi pairs (hi exclusive), one per
#   slot of picture pool 0x23 in the 2.12 image. The camera's pool tables: descriptors at 0x025D03D8 + layout * 0x5F0 +
#   (pool - 0x1b) * 0x14 ({slot count, ?, slot table - 4, ...}), slots at table + 4 with stride 0x1c as {base, size,
#   pitch, pitch, height, ...}; the layout number is a RAM word at 0x0372D4E0. Pool 0x23 holds the JPEG main plane (pitch
#   0x30e0 bytes = 6256 * 2). Layout 0: 0x434e6000, 0x834e6000 and 0xc0000000, each 0x31d4600 long; layout 1: 0x469cc000
#   and 0x49ba1000; layouts 6 and 7 are the RAW conversion's own pool 0x23 slots (0x1a1f1000 and 0x189ce000, 0x44e2600
#   long, pitch 0x4380; the chain does not window-check a RAW conversion source, they are listed so every slot is
#   covered). Layout 2's pool 0x23 (one 0x960000 slot at pitch 0x1400, a 1280-wide frame) is no still plane and is left out. Which slot a shot gets depends on the allocator: the X-T4 camera 2026-12-04 used 0x434e6000 on 4 shots,
#   the emulator uses 0xc0000000. Without this list the two-bank test (XPP_STILL_BANK0/1) would stay in force.
#   tools/bringup/test_still_pool_windows.py checks the list against the image.
XT4_STILL_WINDOWS = ['0x434e6000', '0x466ba600', '0x834e6000', '0x866ba600', '0xc0000000', '0xc31d4600',
                     '0x469cc000', '0x49ba0600', '0x49ba1000', '0x4cd75600',
                     '0x1a1f1000', '0x1e6d3600', '0x189ce000', '0x1ceb0600']
# SET UP > BUTTON/DIAL SETTING (setup_button_table 0x01706494: header idx 0x87, kind 7, id 0x193, parent SETUP_TBL
#   0x01709284): its 19 stock rows are {key, child table} pairs at 0x01706034 (read from the firmware image, ended
#   by {0x7ffffffe, 0}) and its resource records are at 0x017060d4. lib/menu-buttons copies the rows in front of those
#   the controls mod adds; XPP_BUTTONS_ROWS / XPP_BUTTONS_RESOURCES are the words its hooks expect to replace.
XT4_BUTTON_ROWS = ['0x147', '0x150ac58', '0x148', '0x152b668', '0x149', '0x152b868', '0x14c', '0x154da38', '0x14d', '0x154d660', '0x14f', '0x1558d38', '0x14e', '0x1538a50', '0x156', '0x154ec70', '0x157', '0x154ea18', '0x158', '0x1560838', '0x159', '0x14f96a8', '0x15c', '0x1553118', '0x15e', '0x150b880', '0x15f', '0x150d460', '0x154', '0x1534648', '0x162', '0x14dfc48', '0x1d8', '0x155d728', '0x163', '0x155d0f0', '0xaa', '0x154e630']
# SET UP > SCREEN SET-UP (setup_show_table 0x01709084: UIMENUCOM_SETUP_SHOW_TBL in the image's named table array, idx 0x86,
#   kind 7, id 0x192, property 9, parent SETUP_TBL 0x01709284, whose row 0x98 opens it): its 24 stock rows are {key, child
#   table} pairs at 0x01708b0c (read from the firmware image, ended by {0x7ffffffe, 0}) and its resource records, the
#   label in word 2, are at 0x01708bd4. lib/menu copies the rows in front of the mods'
#   (lib/menu/xpp/tests/test_screen_list_xt4.py checks them against the image).
XT4_SCREEN_ROWS = ['0x130', '0x154b020', '0x131', '0x154b2e0', '0x132', '0x154b928', '0x133', '0x1552630', '0x134', '0x15528f0', '0x135', '0x1552f38', '0x136', '0x15569c0', '0x137', '0x1537bf0', '0x138', '0x155adc8', '0x139', '0x154c450', '0x1d1', '0x1534448', '0x13a', '0x1556198', '0x13b', '0x1537c10', '0x13c', '0x1558c70', '0x13d', '0x1538400', '0x13f', '0x155d560', '0x13e', '0x1511408', '0x142', '0x154efc0', '0x143', '0x154f088', '0x144', '0x154eef8', '0x146', '0x154f1c0', '0x1d9', '0x154e6f8', '0x14a', '0x152b530', '0x14b', '0x152b730']
# X-S10 3.11 still request: jpeg_encoder_program (0x0217f890) is the X-T4's and X-E4's encoder (shape ratio 1.000 with
#   the X-T3's 0x01db9cdc and the X-E4's 0x02039514); it reads pitch, x, y, width, height at +0..+0x10 and the plane
#   with ldrd +0x18 (0x0217fa00), so the descriptor at request + 0xa0 is {pitch, x, y, w, h, 0, source, memtype}:
#   XPP_STILL_SOURCE_INDEX 6 and XPP_STILL_MEM_TYPE_INDEX 7. Emulated X-S10 shot (2026-12-19): primary 6240x4160 at
#   pitch 0x1870 from 0x40000000, preview 640x480, thumbnail 160x120, word 7 zero on all three.
# XPP_STILL_STRIDE_WINDOWS (lo, hi, row bytes): memory bank 0 of the X-T4's picture pool 0x53, 74 slots of 6 MB one behind the
# other (pool table 0x025dbd7c). Clarity's output takes ten of them, at any slot; lib/fast-clarity lets the encoder read a
# size L photo there. Its rows, 6,656 pixels, are no other still plane's.
XT4_STILL_STRIDE_WINDOWS = ['0x2023a000', '0x3be3a000', '0x3400']
# XPP_STILL_SOURCE_WINDOWS: every slot of picture pool 0x23, read from the 3.11 image. The pool tables have the X-T4
#   2.12 layout (descriptors at 0x02675DE0 + layout * 0x5F0 + (pool - 0x1b) * 0x14, slots at table + 4 with stride
#   0x1c as {base, size, pitch, ...}). Layout 0: 0x40000000 (the emulator's slot) and 0x60000000; layout 1:
#   0x24551000 and 0x434e6000, each 0x31d4600 long at pitch 0x30e0; layouts 6 and 7 are the RAW conversion's
#   (0x0fdbf000 and 0x2106b000, 0x44e2600 long, pitch 0x4380). Layout 2's one 0x960000 slot at pitch 0x1400 is no still
#   plane and is left out. No window touches the mod's own memory (all in low RAM, below 0x01000000) or the
#   kernel's 1 MiB page-table section at 0x1e100000; the default two-bank test
#   (0x02c00000..0x40000000 and 0x80000000..0xc0000000) would admit them and refuses the 0x40000000 and 0x60000000
#   slots. tools/bringup/test_still_pool_windows.py checks the list against the image.
# XPP_STILL_NAME_EXTENSION_CALL: still_save_name_build (0x02233bb4) appends the file extension (".JPG" / ".RAF" /
#   ".TIF", 5 bytes) to the slot path with the BL at +0x50c (0x022340c0, word 0xebc1d29d, to text_append_counted
#   0x012a8b3c), the X-Pro3 2.00 builder's offset; the X-T20's is +0x434. raw-crop-file's FM_HOOK_BL takes it
#   (decomp/mods/raw-crop-file/tests/test_xs10_naming.py reads the word).
# XPP_CARDIO_STOCK_BUSY_QUERY and its words: lib/cardio answers FM_Cardio_stockBusy from the resident storage
#   module's (0x00e20400) media words without holding back its own jobs. XPP_CARDIO_STOCK_TOKENS 0x00e82118: 16
#   open-file completion tokens (allocator 0x00e31d10 takes semaphore 0x43, scans 0x00e82118..0x00e82154 for a zero
#   word and stores the token; the SD open export 0x00e2f3ec puts it in the open payload). XPP_CARDIO_MEDIA_BUSY
#   0x00e82178: the media task loop 0x00e32914 stores 1 after each receive (0x00e328bc) and 0 after the handler.
#   XPP_CARDIO_MEDIA_LAST 0x00e8217c: the same loop calls 0x012a65f4(0x00e8217c) after every receive, which stores
#   the kernel tick dispatch_elapsed_milliseconds subtracts from. The X-T20 2.11 words of the same names are
#   0x009c054c, 0x009c1880 and 0x009c1884; its held-request counter and pending-format field have no located
#   X-S10 counterpart, so the full gate (XPP_CARDIO_STOCK_GATE) is not declared. Stock FINE+RAW shots in the
#   emulator (2026-12-22): tokens 0 -> 1 -> 0 and busy 0 -> 1 -> 0 around each save, the tick stamped during it.
XS10_STILL_WINDOWS = ['0x40000000', '0x431d4600', '0x60000000', '0x631d4600',
                      '0x24551000', '0x27725600', '0x434e6000', '0x466ba600',
                      '0xfdbf000', '0x142a1600', '0x2106b000', '0x2554d600']
# Focalized UI's X-Processor 4 facts (decomp/mods/focalized-ui, lib/focal/xpp-menu-model) for the X-T4
#   2.12: the REC menu's tab table keys and tab count, its menu table kinds, the setting properties the
#   pages read and write (UI_SETP_* names where the sources gave them), the Q key, the command dials' and
#   the focus lever's keys, and the hidden warm-up's start thresholds (4.5 s of uptime and 600 ms without a key, longer
#   than the X-T3's). The values are the X-T4 branches the X-T3 sources carried, moved here
#   unchanged; targets/xt3-511.h names the X-T3's and targets/xe4-201.json the X-E4's.
XT4_FOCAL_FACTS = dict(
                    FOCAL_XP4_TAB_IMAGE_QUALITY='0x58',
                    FOCAL_XP4_TAB_AF_MF='0x59',
                    FOCAL_XP4_TAB_SHOOTING='0x5a',
                    FOCAL_XP4_TAB_FLASH='0x5b',
                    FOCAL_XP4_TAB_MOVIE='0x5e',
                    FOCAL_XP4_TAB_SET_UP='0x5c',
                    FOCAL_XP4_TAB_MY_MENU='0x5d',
                    FOCAL_XP4_TABS='0x8',
                    FOCAL_XP4_MENU_LIVE_PICKER_KIND='0x2',
                    FOCAL_XP4_MENU_PAGE_KIND='0x7',
                    FOCAL_XP4_MENU_PAGE_KIND_ALT='0x3',
                    FOCAL_XP4_MENU_PAGE_KIND_LIST='0x7',
                    FOCAL_XP4_PROPERTY_INTERVAL='0x3c6',
                    FOCAL_XP4_PROPERTY_FILM='0x42e',
                    FOCAL_XP4_PROPERTY_INFO_PICKER='0x3e3',
                    FOCAL_XP4_PROPERTY_IMAGE_SIZE='0x40f',
                    FOCAL_XP4_PROPERTY_EDIT_FILE_NAME_FIRST='0x71e',
                    FOCAL_XP4_PROPERTY_EDIT_FILE_NAME_SECOND='0x71f',
                    FOCAL_XP4_PROPERTY_CREATE_FOLDER='0x720',
                    FOCAL_XP4_PROPERTY_AUTHOR_INFO='0x4c9',
                    FOCAL_XP4_PROPERTY_COPYRIGHT_INFO='0x4ca',
                    FOCAL_XP4_PROPERTY_EDIT_CUSTOM_NAME='0x4cb',
                    FOCAL_XP4_PROPERTY_ISO_AUTO='0x4ec',
                    FOCAL_XP4_PROPERTY_BUTTON='0x367',
                    FOCAL_XP4_PROPERTY_FN='0x416',
                    FOCAL_XP4_FN_INDEX_Q='0xd', FOCAL_XP4_FN_QUICK_MENU='0x5e',
                    FOCAL_XP4_HANDOFF_COVER_HALF_WIDTH='0x28',
                    FOCAL_XP4_HANDOFF_COVER_HALF_HEIGHT='0x28',
                    # The boot walk 0x01022328 loops over table keys 0 .. 0x1a8.
                    FOCAL_XT3_MENU_TABLE_KEYS='0x1a9',
                    # Stock's UI request words 0x01b796e8 and 0x01b796ec: its key actions' busy check
                    # 0x01146ad8 (the X-S10 3.11's 0x011728e0) reads both; bit 12 is set while the menu opens.
                    FOCAL_XP4_STOCK_UI_REQUESTS='0x01b796e8',
                    FOCAL_XP4_STOCK_UI_MACHINES='0x0',
                    FOCAL_XP4_PROPERTY_DATE_TIME='0x10a',
                    FOCAL_XP4_PROPERTY_DATE_FORMAT='0x10b',
                    FOCAL_XP4_USER_SETTING_ROW='0xdd',
                    FOCAL_XP4_DATE_TIME_ROW='0x96',
                    FOCAL_XP4_PROPERTY_CUSTOM_SELECT='0xc7',
                    FOCAL_XP4_CUSTOM_SETTING_HELD='0x0',
                    FOCAL_XP4_PROPERTY_CUSTOM_EDIT='0xc9',
                    FOCAL_XP4_PROPERTY_CUSTOM_SAVE='0xcb',
                    FOCAL_XP4_PROPERTY_COMMANDER='0x758',
                    FOCAL_XP4_PROPERTY_FLASH_CHANNEL='0x78e',
                    FOCAL_XP4_PROPERTY_LED_LIGHT='0x790',
                    FOCAL_XP4_FLASH_UNIT_STATE='0x24',
                    FOCAL_XP4_PROPERTY_MOVIE_MODE='0x3db',
                    FOCAL_XP4_PROPERTY_MOVIE_SIZE='0x3dd',
                    FOCAL_XP4_PROPERTY_MOVIE_RATE='0x3df',
                    FOCAL_XP4_MOVIE_MODE_KEY='0x8b',
                    # Stock's movie menu (MOVIEMENU_TAB_TBL 0x014f4680): its first tab, MOVIE SETTING 0x014f44a0, has
                    # table key 0x5e; the record mode is 0x2d with the STILL/MOVIE switch at MOVIE (movie_mode.json).
                    FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY='0x5e', FOCAL_XT3_RECORD_MODE_MOVIE='0x2d',
                    FOCAL_XP4_PROPERTY_QUICK_SLOT='0x30a',
                    FOCAL_XP4_QUICK_SELECTABLE_KEY='0x4',
                    FOCAL_XP4_PROPERTY_TOUCH='0xdc',
                    FOCAL_XP4_PROPERTY_FACE_DETECTION='0x3d0',
                    FOCAL_XP4_PROPERTY_FLASH_FUNCTION='0x798',
                    FOCAL_XP4_PROPERTY_BRIGHTNESS='0xeb',
                    FOCAL_XP4_PROPERTY_SETUP_LCD_BRIGHTNESS='0xec',
                    FOCAL_XP4_KEY_Q='0x2b',
                    FOCAL_XP4_KEY_REAR_DIAL_PUSH='0x24',
                    FOCAL_XP4_KEY_REAR_DIAL_LEFT='0x25',
                    FOCAL_XP4_KEY_REAR_DIAL_RIGHT='0x26',
                    FOCAL_XP4_KEY_LEVER_UP='0x3a',
                    FOCAL_XP4_KEY_LEVER_RIGHT='0x3c',
                    FOCAL_XP4_KEY_LEVER_DOWN='0x3e',
                    FOCAL_XP4_KEY_LEVER_LEFT='0x40',
                    FOCAL_XP4_KEY_LEVER_PUSH='0x42',
                    # 0: stock gets the lever's diagonals (0x3b, 0x3d, 0x3f, 0x41) under a Focal page; not tried here.
                    FOCAL_XP4_KEY_STICK_DIAGONALS='0x0',
                    FOCAL_XP4_KEY_FRONT_DIAL_LEFT='0x43',
                    FOCAL_XP4_KEY_FRONT_DIAL_RIGHT='0x44',
                    # Events of no person (xt3_root.c), by the names stock's own table at 0x010455ac gives them: 0x30xx
                    #   and 0x50xx are dial positions, 0x4xxx the aperture ring's, LENS_POWER_* and BIS_POWER_*;
                    #   0x59..0x5c are KEY_LCD_VARI_NORMAL, _MIRROR, _ROTATE and _OFF, the monitor's position, sent
                    #   eight times as the camera starts. The start ends with BIS_POWER_ON, then CAMERA_READY.
                    FOCAL_XP4_KEY_STATES_FROM='0x3000',
                    FOCAL_XP4_KEY_SWITCH_FIRST='0x59',
                    FOCAL_XP4_KEY_SWITCH_LAST='0x5c',
                    FOCAL_XP4_KEY_STABILIZER_ON='0x4024',
                    FOCAL_XP4_KEY_CAMERA_READY='0x8057',
                    FOCAL_XP4_WARM_MIN_UPTIME_MS='0x1f40',
                    FOCAL_XP4_WARM_KEY_IDLE_MS='0x258',
)
# X-T4 2.12 highlight-meter and raw-exposure: the X-S10 3.11's layout, read again
# in the X-T4's twins of its routines. Two values differ from the X-S10 and equal the X-Pro3 2.00's: the normalizer
# tests request +0x50 (0x023746d8), and the scene report's halfwords are at +0x240/+0x242/+0x244 (0x0235cdcc,
# 0x0235cf9c, 0x0235ceb4), the layout header's defaults. The capture is 0x02374e20 and the processor 0x02382e88.
# The clip offset is the unmeasured placeholder 0, as on the X-S10. The Auto base
# range is stock's DEFAULT SENSITIVITY list (0x014e8518, property 0x4fe): ISO160 (0xd) to ISO12800 (0x20).
XT4_METERING = dict(
    XPP_CONTEXT_CORES='0x4', XPP_HIGHLIGHT_INFO_MULTI_ICON='0x0',
    XPP_SETP_PHOTOMETRY='0x3d8', XPP_PHOTOMETRY_RECIPE_KEYS=['0x0', '0x2', '0x3', '0x1'],
    XPP_METERING_NO_PREVIEW_TARGET='0x1',
    XPP_METERING_CAPTURE_COPY_CALL='0x28', XPP_METERING_CAPTURE_REQUEST_BYTES='0xcc',
    XPP_METERING_CAPTURE_REQUEST_INDIRECT='0x1', XPP_METERING_CAPTURE_PHOTOMETRY='0x12',
    XPP_METERING_PRIMARY_CELL_CALL='0x1374',
    XPP_METERING_MEASURE_BYTE='0x8', XPP_METERING_MEASURE_MASK='0x5', XPP_METERING_MEASURE_VALUE='0x5',
    XPP_METERING_PROCESS_COPY_CALL='0xac', XPP_METERING_PROCESS_REQUEST_BYTES='0xc8',
    XPP_METERING_PROCESS_PHOTOMETRY='0x50', XPP_METERING_WORKING_WEIGHT='0x24',
    XPP_METERING_REQUEST_BIAS='0x14', XPP_METERING_REQUEST_SEED='0x10',
    XPP_METERING_JOB_LUMA='0x20', XPP_METERING_JOB_BASELINE='0x30', XPP_METERING_JOB_PROFILE='0x49',
    XPP_METERING_JOB_SECONDARY='0x4d', XPP_METERING_JOB_OPTION='0x6d',
    XPP_METERING_SEND_COPY_CALL='0x174', XPP_METERING_SEND_QUEUE_REGNO='0x6',
    XPP_METERING_RECEIVE_HEADER='0x54', XPP_METERING_RECEIVE_DESCRIPTOR_REGNO='0x5',
    XPP_RAW_ISO_AUTO_LAST='0x7', XPP_RAW_ISO_BASE_FIRST='0xd', XPP_RAW_ISO_BASE_LAST='0x20',
    XPP_RAW_ISO_FALLBACK='0xd', XPP_RAW_HIGHLIGHT_CLIP_OFFSET='0x0')
# What lib/menu-provider-stock/xp4, its views and stock's tone curve need beyond XT4_FOCAL_FACTS (targets/xt3-511.h
#   holds the X-T3 5.11's). Properties by the firmware's own setting names (fujimod/catalog/firmware/xt4/2.12/
#   ui-setting-names.generated.json): UI_SETP_WB, UI_SETP_HIGHLIGHT and UI_SETP_SHADOW. TONE CURVE's two settings hold
#   half steps, +4 to -2 as row keys 0 to 12.
XT4_MENU_FACTS = dict(
    FOCAL_XP4_PROPERTY_WB='0x3af',
    # GRAIN EFFECT's page (I.Q. row 273) and its two lists, as stock's tables name them.
    FOCAL_XP4_PROPERTY_GRAIN_EFFECT='0xcf', FOCAL_XP4_PROPERTY_GRAIN_ROUGHNESS='0xd0',
    FOCAL_XP4_PROPERTY_GRAIN_SIZE='0xd1',
    # EVF BRIGHTNESS (SCREEN SET-UP): AUTO and MANUAL, and MANUAL's level.
    FOCAL_XP4_PROPERTY_EVF_BRIGHTNESS='0xf4', FOCAL_XP4_EVF_BRIGHTNESS_MANUAL='0x1',
    FOCAL_XP4_PROPERTY_EVF_LEVEL='0xed',
    # DELETE PAIRING REG.'s list, and the string setting that holds the first paired device's name; the next follow it.
    FOCAL_XP4_PROPERTY_PAIRING_DELETE='0x1d6', FOCAL_XP4_PROPERTY_DEVICE_NAMES='0x1de',
    # AF RANGE LIMITER, and the setting stock's list of it applies through.
    FOCAL_XP4_PROPERTY_AF_RANGE='0x561', FOCAL_XP4_PROPERTY_AF_RANGE_APPLY='0x56c',
    # CONNECTION MODE.
    FOCAL_XP4_PROPERTY_CONNECTION='0x1a6',
    # LOCK SETTING, and the first and last of FUNCTION SELECTION's boxes.
    FOCAL_XP4_PROPERTY_LOCK='0x2b4', FOCAL_XP4_PROPERTY_LOCK_FIRST='0x2b6', FOCAL_XP4_PROPERTY_LOCK_LAST='0x2f7',
    # MY MENU SETTING's two pages, by stock's table index.
    FOCAL_XP4_TABLE_MY_MENU_STILL='0x24c', FOCAL_XP4_TABLE_MY_MENU_MOVIE='0x24d',
    # EDIT/SAVE QUICK MENU's numbers of slots, for the still pictures and the movies.
    FOCAL_XP4_PROPERTY_QUICK_COUNT='0x35a', FOCAL_XP4_PROPERTY_QUICK_COUNT_MOVIE='0x35b',
    # TIME CODE's START TIME SETTING.
    FOCAL_XP4_PROPERTY_START_TIME='0x400',
    # The pages stock draws as number wheels (focalized-ui/xt3_wheel_editor.c): MOUNT ADAPTOR's focal length, FOCUS
    # BKT's MANUAL and AUTO with the setting that chooses between them, TIME CODE's MANUAL INPUT, the instax printer's
    # SSID and password; and the message ids of their headings.
    FOCAL_XP4_WHEELS_FOCAL_LENGTH='0x13d', FOCAL_XP4_WHEELS_FOCUS_BKT_MANUAL='0x4d9',
    FOCAL_XP4_WHEELS_FOCUS_BKT_AUTO='0x4da', FOCAL_XP4_PROPERTY_FOCUS_BKT='0x4d8',
    FOCAL_XP4_WHEELS_TIME_CODE='0x401', FOCAL_XP4_WHEELS_SSID='0x250', FOCAL_XP4_WHEELS_PASSWORD='0x259',
    FOCAL_XP4_TEXT_FRAMES='0xa76', FOCAL_XP4_TEXT_STEP='0xa77', FOCAL_XP4_TEXT_INTERVAL='0xa78',
    # FULL HD HIGH SPEED REC's page of playback and recording rates.
    FOCAL_XP4_WHEELS_HIGH_SPEED_REC='0x3ea',
    # Those pages as stock's lists, every value on them and the date format first (focalized-ui/xt3_wheel_editor.c): the
    # footer's words, FULL HD HIGH SPEED REC's list, words and icons, MOVIE MODE's notices, and DATE/TIME's zone with
    # stock's tables of the zones (home, and where TIME DIFFERENCE says one has travelled).
    FOCAL_XT3_WHEEL_LISTS='0x1', FOCAL_XP4_TEXT_SET='0x661', FOCAL_XP4_TEXT_CANCEL='0x662',
    FOCAL_XP4_PROPERTY_HIGH_SPEED_REC='0x3e9',
    FOCAL_XP4_TEXT_SLOW_MOTION_2X='0xc3d', FOCAL_XP4_TEXT_SLOW_MOTION_4X='0xc3c', FOCAL_XP4_TEXT_SLOW_MOTION_5X='0xc3b',
    FOCAL_XP4_TEXT_SLOW_MOTION_8X='0xc3a', FOCAL_XP4_TEXT_SLOW_MOTION_10X='0xc39',
    FOCAL_XP4_ICON_PLAYBACK_RATE='0xff000144', FOCAL_XP4_ICON_RECORDING_RATE='0xff000145',
    FOCAL_XP4_ICON_ARROW_RIGHT='0xff00008d',
    FOCAL_XP4_TEXT_HDMI_CLEAN_OUTPUT='0xa49', FOCAL_XP4_TEXT_SHUTTER_BOUND='0xb4c',
    FOCAL_XP4_PROPERTY_TIME_DIFFERENCE='0x111', FOCAL_XP4_PROPERTY_ZONE_HOME='0x119', FOCAL_XP4_PROPERTY_ZONE_LOCAL='0x11a',
    FOCAL_XP4_TABLE_ZONE_HOME='0xae', FOCAL_XP4_TABLE_ZONE_LOCAL='0xeb',
    # INTERVAL TIMER SHOOTING's two pages: its settings, and the words on them.
    FOCAL_XP4_WHEELS_INTERVAL='0x3c5', FOCAL_XP4_TEXT_INTERVAL_TIME='0x11c', FOCAL_XP4_TEXT_NUMBER_OF_TIMES='0x11d',
    FOCAL_XP4_TEXT_LATER='0x11e', FOCAL_XP4_TEXT_ESTIMATED_START='0x11f', FOCAL_XP4_TEXT_START_WAITING='0x481',
    # DATE/TIME's 24H or AM/PM.
    FOCAL_XT3_PROPERTY_CLOCK_HOURS='0x123',
    FOCAL_XP4_TEXT_SSID='0x645', FOCAL_XP4_TEXT_PASSWORD='0x23a',
    XPP_SETP_HIGHLIGHT='0x456', XPP_SETP_SHADOW='0x458', XPP_TONE_CURVE_HALF_KEYS='0x1',
    # focalized-ui/xt3_stock_handoff.c, in reads of 100 ms (two counted per read while the menu is shut). Entering
    # SET UP keeps stock's menu shut for 19 s in the emulator, a wait of stock's own; not measured on a camera.
    FOCAL_XT3_HANDOFF_SHUT_READS='0x1f4',
    # The menu's lists and pages land at once: a gliding list trails a held key.
    FOCAL_XT3_REDUCED_MOTION='0x1',
    # Between a Q tile's icon and its value, in layout units (10 of the X-T4's pixels); the names of its menu that do
    # not fit beside their values have shorter ones (xt3_menu_tree.c).
    FOCAL_XT3_Q_PIECE_GAP='0x8', FOCAL_XT3_SHORT_ROW_NAMES='0x1',
    # The empty glyph stock ends CUSTOM 1 to 7 with (U+F1DB); it kept the value off its column.
    FOCAL_XT3_BLANK_GLYPH='0xf1db',
    # A space between a caption's pictogram and its first word, which stock's rows run together.
    FOCAL_XT3_PICTOGRAM_SPACE='0x1',
    # Q shows no footer hints here: the middle of its rows, in layout units below the title bar, is halfway to the
    # screen's bottom, and in the movie position the middle of the picture between its black bars, where stock's is.
    FOCAL_XT3_Q_MIDDLE_STILL='0xd8', FOCAL_XT3_Q_MIDDLE_MOVIE='0xbf',
    # Q MENU BACKGROUND (UI_SETP_Q_MENU_BG_CLEAR and its movie twin): Q follows it.
    FOCAL_XT3_PROPERTY_Q_BACKGROUND_STILL='0x35c', FOCAL_XT3_PROPERTY_Q_BACKGROUND_MOVIE='0x35d',
    FOCAL_XT3_RAIL_ICON_GROW='0xe',  # as the X-T20's rail (focalized-ui/xpp/theme.h)
    # Leaving a row's stock screen goes back to the Focal row.
    FOCAL_XT3_HANDOFF_RETURNS='0x1',
    # lib/memory/xp4/graphics: the pool is mapped inner non-cacheable, as on the X-S10; the glyph pages lie in it.
    FM_GRAPHICS_POOL_UNCACHED='0x1',
    # focalized-ui/xt3_film_icons.c: lib/memory/xp4/graphics's memory is not cached and the mods' own data has no room for the
    # icon painter's tables, so stock's cached heap lends them for one icon.
    FOCAL_XT3_ICON_WORK_LENT='0x1',
    # lib/menu-provider-stock/xp4 is this body's menu tree (xt3-511.h says what the switch turns on).
    FM_XPP_NATIVE_FOCAL_MENU='0x1')
DECLARED_DEFINES = {
    # X-T30 II 2.04: stock display records at 0x171c67c (LCD) and 0x171c694 (EVF),
    # also present in camera RAM. The 3:2 EVF crop at 0x1692974 starts on row 43.
    'xt30ii-204': dict(XPP_BANK_SELECT_RECALL='0x1',
                       XPP_CARDIO_READ_STREAM='0x1', XPP_MENU_STICK_DOWN='0x3e',
                       XPP_MENU_STICK_EVENTS='0x1', XPP_MENU_STICK_LEFT='0x40',
                       XPP_MENU_STICK_PUSH='0x42', XPP_MENU_STICK_PUSH_IS_OK='0x1',
                       XPP_MENU_STICK_RIGHT='0x3c', XPP_MENU_STICK_UP='0x3a',
                       XPP_OVERLAY_PRESENT_ENABLE='0x1',
                       # movie_enc_open 0x22277fc loads job +0x6010/+0x6014.
                       # Primary RSZ 0x21806d4 and track builder 0x222ab10 call
                       # movie_width/movie_height at these return addresses.
                       FM_MOVIE_FRAME_JOB_SESSION='0x6010', FM_MOVIE_FRAME_JOB_FILE='0x6014',
                       # The RSZ job reader 0x2180000 loads its output size at +0xa26.
                       FM_MOVIE_FRAME_JOB_OUTPUT_SIZE='0xa26',
                       FM_MOVIE_FRAME_WIDTH_FRAME_CALLERS=['0x2180750', '0x222ad18', '0x222af3c', '0x222baf8'],
                       FM_MOVIE_FRAME_HEIGHT_FRAME_CALLERS=['0x2180764', '0x222ad28', '0x222af4c', '0x222bb08'],
                       # movie_profile_build 0x2229bb4: stock rate-control dimensions.
                       FM_MOVIE_FRAME_WIDTH_PROFILE_CALLER='0x2229c80',
                       FM_MOVIE_FRAME_HEIGHT_PROFILE_CALLER='0x2229c9c',
                       XPP_OVERLAY_LCD_WIDTH='0x384', XPP_OVERLAY_LCD_HEIGHT='0x258',
                       XPP_OVERLAY_EVF_WIDTH='0x400', XPP_OVERLAY_EVF_HEIGHT='0x300',
                       XPP_OVERLAY_EVF_LIVE_TOP='0x2b', XPP_OVERLAY_EVF_LIVE_HEIGHT='0x2aa'),
    'xt4-212': dict(XPP_BUTTONS_STOCK_ROWS=XT4_BUTTON_ROWS, XPP_BUTTONS_STOCK_COUNT='0x13',
                    # movie_enc_open 0x224b65c, primary RSZ 0x21a481c,
                    # track builder 0x224ea10 and profile builder 0x224db10.
                    FM_MOVIE_FRAME_JOB_SESSION='0x6018', FM_MOVIE_FRAME_JOB_FILE='0x601c',
                    # The RSZ job reader 0x21a40b0 loads its output size at +0xa2a.
                    FM_MOVIE_FRAME_JOB_OUTPUT_SIZE='0xa2a',
                    FM_MOVIE_FRAME_WIDTH_FRAME_CALLERS=['0x21a4898', '0x224ec78', '0x224ee9c', '0x224fa74'],
                    FM_MOVIE_FRAME_HEIGHT_FRAME_CALLERS=['0x21a48ac', '0x224ec88', '0x224eeac', '0x224fa84'],
                    FM_MOVIE_FRAME_WIDTH_PROFILE_CALLER='0x224dbdc',
                    FM_MOVIE_FRAME_HEIGHT_PROFILE_CALLER='0x224dbf8',
                    XPP_BUTTONS_ROWS='0x01706034', XPP_BUTTONS_RESOURCES='0x017060d4',
                    XPP_STILL_STRIDE_WINDOWS=XT4_STILL_STRIDE_WINDOWS,
                    XPP_SCREEN_STOCK_ROWS=XT4_SCREEN_ROWS, XPP_SCREEN_STOCK_COUNT='0x18',
                    XPP_SCREEN_ROWS='0x01708b0c', XPP_SCREEN_RESOURCES='0x01708bd4',
                    XPP_SHADOW_TONE_ROW='0x2d', FM_CUSTOM_EXTRAS_MAX='0x14', FM_CUSTOM_EXTRA_RECORD_LIMIT='0x14',
                    XPP_STILL_SOURCE_INDEX='0x6', XPP_STILL_MEM_TYPE_INDEX='0x7',
                    XPP_STILL_SOURCE_WINDOWS=XT4_STILL_WINDOWS,
                    # The effect arena in the bulk region: on stock's heap, 425 focus points' FOCUS AREA screen found no
                    # memory left while HALATION was on (2.12 with Focal UI, emulator, 2026-12-27) and the screen froze.
                    XPP_STILL_ARENA_BULK='0x1',
                    # HALATION's light on four cores (lib/still-passes/xpp/light-lanes).
                    XPP_STILL_LIGHT_LANES='0x1',
                    # the drive byte's values in continuous drive (CH and CL) and the pre-shot, lib/still-passes.
                    XPP_STILL_BURST_DRIVES=['0x1', '0x2'],
                    # focalized-ui/xt3_menu_screen.c: UI_SETP_FOCAL_LENGTH_100_PLACE, UI_SETP_FLOGHLG_SETTING,
                    # UI_SETP_MOVIE_SLOT and UI_SETP_SEQUENTIAL_REC_SLOT; the X-T3's numbers for them are sub display
                    # items here. Stock's REC entry (0x0204f398..0x0204f3e4) compares the record mode with 0x2d and
                    # posts the slot of 0xd9 (movie) or 0xdb (still).
                    FOCAL_XT3_FOCAL_LENGTH_PROPERTY='0x13e', FOCAL_XT3_PROPERTY_FLOG_PICKER='0x576',
                    FOCAL_XT3_PROPERTY_SELECT_SLOT_MOVIE='0xd9', FOCAL_XT3_PROPERTY_SELECT_SLOT_STILL='0xdb',
                    # Stock's check box artwork, ICO_MENU_CHECKBOX_ON and ICO_MENU_CHECKBOX_OFF by the firmware's
                    # icon name routine (the compares at 0x01092ae0 and 0x010973c0).
                    FOCAL_XT3_ICON_CHECK_BOX_ON='0xff000136', FOCAL_XT3_ICON_CHECK_BOX_OFF='0xff0005c4',
                    # GRAIN EFFECT's badge in stock's list, ICO_VALS_GRAIN_S_L the first of four (the compare at 0x01097d18).
                    FOCAL_XT3_ICON_GRAIN='0xff000659',
                    # Rows Focal hands to stock's own screens, by this body's setting ids (menu_setting_names); the setting of
                    # each is in test_xp4_focal_facts.py. FORMAT's SLOT 1 and SLOT 2 are commands with stock's confirmation.
                    FOCAL_XT3_LIST_BT_DEVICES='0x1ed', FOCAL_XT3_LIST_MY_MENU='0x37e',
                    FOCAL_XT3_LIST_PAIRING_DELETE='0x1d6', FOCAL_XT3_LIST_PAIRING_SELECT='0x1d5',
                    FOCAL_XT3_LIST_PC_SAVE_DELETE='0x248', FOCAL_XT3_LIST_PLAY_PC_SAVE='0x69a',
                    FOCAL_XT3_LIST_PLAY_PHOTOBOOK='0x6a5', FOCAL_XT3_LIST_SELECT_FOLDER='0x727',
                    FOCAL_XT3_MENU_WB_MOVIE_PROPERTY='0x3b0', FOCAL_XT3_MENU_WB_PROPERTY='0x3af',
                    FOCAL_XT3_MENU_STOCK_LISTS=['0x102', '0x37f', '0x561', '0x135', '0x111', '0x1a6', '0x1a8',
                                                '0x4d5', '0x4d6', '0x13b', '0x3e9', '0x400', '0x4aa',
                                                '0x3c5', '0x264', '0x1bb', '0x249', '0xc9', '0xca',
                                                '0x4e7', '0x116'],
                    # 0xc9 and 0xca are EDIT/SAVE CUSTOM SETTING, still and movie: CUSTOM 1 to 7 each open one page 0xcc or
                    # 0xcd, whose rows (save, name, reset) are commands with stock's confirmation.
                    # 0x4e7 is MULTI EXPOSURE: its table is a popup, so Focal's picker set ON and OFF and could not
                    # reach the exposure modes that ON opens.
                    # Its row shows the exposure mode (0x5ba) while it is ON, as stock's row-value reader 0x039d4cb4 does.
                    # 0x116 is AREA SETTING (table 0x01535248): 38 areas and DAYLIGHT SAVINGS, stock's world map.
                    FOCAL_XT3_MENU_SECOND_LIST_VALUES=['0x4e7'],
                    # Stock's getter 0x0205db58 answers 0x5ba (0x02064f38) only when its check 0x0205be4c passes, and
                    # 0x7ffffffe otherwise; the stored mode is read without the check.
                    FOCAL_XT3_MENU_STORED_CHOICES=['0x5ba'],
                    # The X-S10 3.11's other lists, by the same settings' ids here: the cursor row is the setting, the
                    # page keeps the value it opened with, and BACK puts the live value back.
                    FOCAL_XT3_MENU_ROW_CHOICE_LISTS=['0x3d2', '0x3d3', '0x535', '0x536', '0xf4', '0x3f2', '0x3f3',
                                                     '0x35a', '0x35b'],
                    FOCAL_XT3_MENU_HELD_PAGE_VALUES=['0x111', '0x3af', '0x3b0', '0x35a', '0x35b', '0x4ec', '0x535',
                                                     '0x536', '0x3e9', '0x561'],
                    FOCAL_XT3_MENU_LIVE_BACK_RESTORES=['0xd3', '0xd4', '0x3a6', '0x3e7'],
                    # lib/xpp-gl-session/xt3-511 and lib/xpp-osd-publish/xp4: the Focal frame
                    # renders natively at 900x600 into a 912-pixel-stride pixmap surface; the session
                    # keeps the pixmap's storage over a destroy (freed, the mods' graphics pool filled the 2.2 MB
                    # hole with small blocks and the next create failed) and leaves the GLES drain to lib/xpp-gl/xp4;
                    # the pixmap unbind hook is the BL 0x013b8f34 to graphics_wait_render_buffer_adapter
                    # in the ES release, the twin of the X-T3 5.11 call at 0x0126c95c. The rear screen
                    # scans lib/xpp-osd-publish's own two frames (xp4/scanout_xt4_212.c).
                    XP4_GL_FRAME_WIDTH='0x384', XP4_GL_FRAME_HEIGHT='0x258', XP4_GL_PIXMAP_WIDTH='0x390',
                    XP4_GL_RETAINS_PIXMAP='0x1', XP4_GL_RUN_FINISHES='0x0',
                    XP4_GL_SCANOUT_FRAMES='0x1',
                    XP4_GL_COPY_SUBMIT='0x01374160',
                    XP4_GL_PIXMAP_UNBIND_CALL='0x13b8f34',
                    # recipe-exif / metadata_begin_compression (0x0401a204): JPEG capacity (0x0401a2e4) and bound (0x0401a30c).
                    XPP_SETP_GRAIN='0xd0', XPP_SETP_GRAIN_SIZE='0xd1', XPP_SETP_ISO='0x4ec', XPP_SETP_EXIF_ISO='0x696',
                    XPP_JPEG_CAPACITY_OFFSET='0xc8', XPP_JPEG_BOUND_OFFSET='0xcc',
                    # interval-timer: the call of ae_tv_limits_normalize in
                    # ae_tv_limits_build, the request's exposure mode byte, the EXPOSURE SMOOTHING row, the first id.
                    XP4_INTERVAL_PRIORITY_CALL='0x1d8', XP4_INTERVAL_MODE_OFFSET='0x0', XP4_INTERVAL_MODE_P='0x2c',
                    XP4_INTERVAL_MODE_A='0x2e', XP4_INTERVAL_SMOOTHING_ROW='0xb2', XP4_SETP_INTERVAL_HOUR='0x3c6',
                    # controls/xp4: DEFAULT plus every action linked on the X-T4 2.12 full card.
                    CONTROLS_COMMAND_CONTROL_CAPACITY='0x7', CONTROLS_FN1_BUTTON_CAPACITY='0x9',
                    # lib/menu switches: the I.Q. list and its page tables have the X-S10 3.11's structure row for row
                    # (recmenu_image_rows 0x01516a60; GRAIN EFFECT opens a two-row page there).
                    XPP_MENU_ROW_GREY='0x1', XPP_MENU_ROW_HIDE='0x1', XPP_MENU_RELABEL='0x1',
                    XPP_MENU_NESTED_FLAT='0x1', XPP_MENU_IQ_PAGE_TABLES='0x1',
                    # SHOOTING SETTING takes mod rows (xp4_menu_layout.SECTION_LISTS): INTERVAL PRIORITY MODE.
                    XPP_MENU_SHOOTING='0x1',
                    **xp4_menu_layout.capacity_defines('xt4-212'),
                    # tone-effects: no aperture readout is located, so VIGNETTE reads wide open, as on the X-Pro3 and X-S10.
                    XPP_TONE_NATIVE_MONO='0x1', XPP_TONE_NO_APERTURE='0x1',
                    # internal-data-backup: the catalog's flash window, and its last 64 KiB, which stock's reader refuses
                    # (internal_storage_unread_tail_basis below).
                    FM_INTERNAL_STORAGE_BASE='0xf0000000', FM_INTERNAL_STORAGE_BYTES='0x4000000',
                    FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES='0x10000', FM_INTERNAL_BACKUP_PREFIX=dict(text='XT04'),
                    **XT4_FOCAL_FACTS, **XT4_MENU_FACTS, **XT4_METERING),
    # X-S10 3.11: stock display records at 0x17b8320 (LCD, 720x480) and 0x17b8338 (viewfinder, 1024x768); the
    # 3:2 viewfinder crop at 0x172db94 is the X-T30 II's, 682 rows from row 43. Stock's presents of display 1
    # carry 1024x768 (emulator, eye at the finder, 2026-12-25).
    'xs10-311': dict(XPP_OVERLAY_EVF_WIDTH='0x400', XPP_OVERLAY_EVF_HEIGHT='0x300',
                     XPP_OVERLAY_EVF_LIVE_TOP='0x2b', XPP_OVERLAY_EVF_LIVE_HEIGHT='0x2aa',
                     XPP_STILL_SOURCE_INDEX='0x6', XPP_STILL_MEM_TYPE_INDEX='0x7',
                     XPP_STILL_SOURCE_WINDOWS=XS10_STILL_WINDOWS, XPP_STILL_NAME_EXTENSION_CALL='0x50c',
                     XPP_CARDIO_STOCK_BUSY_QUERY='0x1', XPP_CARDIO_STOCK_TOKENS='0xe82118',
                     XPP_CARDIO_MEDIA_BUSY='0xe82178', XPP_CARDIO_MEDIA_LAST='0xe8217c',
                     XPP_CARDIO_MEDIA_QUIET_MS='0x7d0',
                     # lib/menu-stock-choices/image-size-xt3/step7/image_size.c publishes a native aspect itself, as on the X-T4. Emulator,
                     # 2026-12-22: 16:9 chosen on the Focal page stored eAspect 2, and the next photos were 6240x4160
                     # with RAF record 0x115 2:3; stock's IMAGE SIZE L 16:9 row runs rec_setparam (0x02059c3c) after
                     # the row apply and saves 6240x3512 with 9:16.
                     XP4_ASPECT_PUBLISH='0x1',
                     # lib/focal-host/camera/gl/renderer.c: the camera (2026-12-26) lost a stock request while the menu
                     # warm-up kept core 0 for 830 ms. In a run of 32 ms the shooting task gets 2 or 3 messages; its
                     # mailbox holds 48.
                     FM_FOCAL_GLYPH_JOB_SLICE_MS='0x20',
                     # lib/memory: the pool's sections (0x05cdd000 on) read 0x05f16c12: TEX 110, C 0, B 0,
                     # inner non-cacheable. The glyph pages and the icon painter's tables are concerned.
                     FM_GRAPHICS_POOL_UNCACHED='0x1',
                     # focalized-ui/xt3_root.c: the hidden menu preparation began 1.55 s after the start on the camera
                     # (2026-12-26), in the middle of stock's own start; 33 messages waited for the shooting task.
                     FOCAL_XP4_WARM_MIN_UPTIME_MS='0xfa0'),
}


def defines_field(values, code=None, declared=None):
    """{defines: {macro: value}} from a mod_target_defines fact, or {} without derived defines.

    The fact's calls are the placement-dependent macros: each is defined (as 1) when its
    located callee lies out of a direct branch's reach from the placed code region."""
    derived = values.get('mod_target_defines', {}).get('value')
    if not isinstance(derived, dict):
        return {}
    defines = {**(declared or {}), **copy.deepcopy(derived.get('defines') or {})}
    if code is not None:
        for macro, call in sorted((derived.get('calls') or {}).items()):
            if not direct_branch_reaches(code['address'], code['size'], registry.number(call['address'])):
                defines[macro] = hex(1)
    return dict(defines=dict(sorted(defines.items()))) if defines else {}


def menu_layout_field(values, firmware_id):
    """{menu_layout: block} from a located mod_menu_layout fact, or {} without one."""
    block = values.get('mod_menu_layout', {}).get('value')
    if not isinstance(block, dict) or 'refused' in block:
        return {}
    layout = copy.deepcopy(block)
    if firmware_id == 'xt30ii-204':
        layout.setdefault('section_lists', {}).update(
            connection=dict(table='UIMENUCOM_SETUP_CONNECT_SETTING_TBL', label_word=2),
            playback=dict(table='UIMENUCOM_PLAYMENU_TBL', label_word=1))
    return dict(menu_layout=layout)


def target(entry, values, *, xp4_symbol_map='located', xp4_card_sizing=None, xp4_card_evidence=None):
    if require_generated(entry) == XP4:
        return xp4_target(entry, values, xp4_symbol_map, xp4_card_sizing, xp4_card_evidence)
    path = str((entry['_dir'] / 'facts.json').relative_to(ROOT))
    memory = values['mod_memory']['value']
    basis=('strict cold boot through REC; later modes unobserved'
        if values['mod_memory']['emulator_confirmed']=='strict' else
        'static memory-map and SD loader exclusions; execution unconfirmed')
    return dict(name=entry['id'], firmware=entry['id'], firmware_sha256=entry['source']['sha256'],
        unit='app', cpu='cortex-r4', settings_processor='exr2', library_wiring='exr2',
        stock_units=values['mod_units']['value']['selected'], symbol_map=path, layout_map=path,
        regions=[dict(name=f'located-{i}',address=hex(r['address']),size=hex(r['size']),
                      status=basis)
                 for i,r in enumerate(memory['regions'])], region=None,
        spill_regions=[dict(name=f'located-{i}-spill',address=hex(r['address']),size=hex(r['size']),
                            status=basis,initialization='mod-clear',
                            io_policy='Never use as an SD/NAND read destination.')
                       for i,r in enumerate(memory['regions']) if i >= 1],
        bss_clears=[dict(start=hex(r['start']),end=hex(r['end'])) for r in memory['bss_clears']], uncached_alias=entry['cpu']['uncached_alias'],
        region_status=basis, **flash_update(entry), **font_guard(entry),
        **custom_slot_fields(entry, values),
        **exr2_runtime_fields(entry['id']), **declared_target_fields(entry['id']),
        **matte_target_fields(values), **still_target_fields(values), generated_by=GENERATOR)


# lib/matte's canvas limit: 128 MiB, the canvas policy it applies on every body.
MATTE_CANVAS_MAX_BYTES = '0x08000000'


def matte_target_fields(values):
    """lib/matte's warp-completion block and notifier from the MATTE_COMPLETION layout fact
    (locators/stage_completion.py), with its canvas limit; nothing where it is not located."""
    field = values.get('mod_layouts', {}).get('value', {}).get('fields', {}).get('MATTE_COMPLETION') or {}
    if field.get('status') != 'reviewed':
        return {}
    constants = field['constants']
    return dict(matte_completion_handles=f"{constants['HANDLES']:#010x}",
                matte_completion_notify=f"{constants['NOTIFY']:#010x}",
                matte_canvas_max_bytes=MATTE_CANVAS_MAX_BYTES)


# The still passes' description of a body (lib/still-passes, lib/still-passes/exr2/workers, lib/grain,
# lib/picture-metadata): target fields from the still-pipeline layout facts
# (locators/still_pipeline.py). STILL_ENCODE's SEMAPHORE is 0 where neither the encode start nor
# its completion touches a semaphore.
STILL_TARGET_FIELDS = {
    'STILL_PLANE': dict(MAX_WIDTH='still_plane_max_width', MAX_HEIGHT='still_plane_max_height',
                        MAX_PITCH='still_plane_max_pitch'),
    'RAF_PREVIEW': dict(WIDTH='still_raf_preview_width'),
    'KERNEL_TIMER': dict(RELOAD='still_timer_reload'),
    'STILL_ENCODE': dict(SEMAPHORE='still_encode_semaphore'),
    'STILL_INPUT_SETTINGS': dict(CONT_MODE='still_cont_mode_offset', CCD_RAW='still_ccd_raw_offset'),
    'RAF_TAGS': dict(COUNT='raf_tag_count'),
}


def still_target_fields(values):
    """Target fields from the body's reviewed still-pipeline layout facts."""
    fields = values.get('mod_layouts', {}).get('value', {}).get('fields', {})
    result = {}
    for name, targets in STILL_TARGET_FIELDS.items():
        field = fields.get(name, {})
        if field.get('status') != 'reviewed':
            continue
        for constant, target_field in targets.items():
            if constant in field['constants']:
                result[target_field] = field['constants'][constant]
    if 'raf_tag_count' in result:
        # Every target spells the RAF tag count in decimal text.
        result['raf_tag_count'] = str(result['raf_tag_count'])
    return result


# lib/memory/exr2 lends each body's spare DRAM ranges (memory_spare_start/end_0..2, unused slots
# zero). Each range stayed unwritten in a whole-DRAM emulator write watch through the strict cold
# boot to REC and the menu path, and lies outside every memory-reservations allocation and the SD
# image's located regions (183afe22217). The per-body access counts and unobserved modes are in
# the lib/spare-memory/<id>/spare_memory.c files that 64954d76019 replaced with these fields.
# X-E2S 1.11: the tail of H above the stock image and E.
# X-T1 5.52: the second range starts at 0x3ff78000, not 0x3ff0d000: 0x01248990 DMAs about
# 0x6ad40 bytes to 0x7ff0c420 (the uncached alias of 0x3ff0c420) in REC and on S1, and a camera
# lending 0x3ff0d000..0x3ff78000 froze on capture. Its first range ends at
# 0x01ec8000 (firmware buffers start at 0x01ed5800), and the second at 0x3ffcf000: a spill reaching
# 0x3ffeff62 made the camera drop USB while the region was written, the same mods below it ran.
SPARE_MEMORY_EXR2 = {
    'x100s-121': (('0x02890800', '0x02990800'), ('0x1ffe2000', '0x20000000')),
    'x100t-111': (('0x02488000', '0x02568000'), ('0x1ff8c000', '0x20000000')),
    'x20-103': (('0x027ac000', '0x02830000'), ('0x1ff00000', '0x20000000')),
    'x30-103': (('0x03647000', '0x03747000'), ('0x1ff8c000', '0x20000000')),
    'xa1-150': (('0x021e2000', '0x0228c000'), ('0x1fff0000', '0x20000000')),
    'xa2-130': (('0x021a5000', '0x0228c000'), ('0x1fff0000', '0x20000000')),
    'xe2-411': (('0x02488000', '0x02568000'), ('0x1ff26000', '0x20000000')),
    'xe2s-111': (('0x01f60000', '0x02000000'), ('0x02488000', '0x02568000')),
    'xm1-150': (('0x021e4000', '0x0228c000'), ('0x1fff0000', '0x20000000')),
    'xq1-121': (('0x0295c800', '0x02a5c800'), ('0x1ff00000', '0x20000000')),
    'xq2-101': (('0x0295c800', '0x02a5c800'), ('0x1ff00000', '0x20000000')),
    'xt1-552': (('0x01d40000', '0x01ec8000'), ('0x3ff78000', '0x3ffcf000')),
    'xt10-131': (('0x02488000', '0x02568000'), ('0x1ff26000', '0x20000000')),
}
MEMORY_SPARE_SLOTS = 3
# lib/log's ring holds 960 records; the X30 1.03 target selects 256 (decomp/mods/lib/log/README.md).
LOG_RING_CAPACITY_EXR2 = {'x30-103': 256}


def exr2_runtime_fields(fid):
    """The EXR II memory and log fields every generated EXR II target carries."""
    ranges = SPARE_MEMORY_EXR2.get(fid, ())
    spare = {}
    if ranges:
        padded = list(ranges) + [('0x00000000', '0x00000000')] * (MEMORY_SPARE_SLOTS - len(ranges))
        for i, (start, end) in enumerate(padded):
            spare[f'memory_spare_start_{i}'], spare[f'memory_spare_end_{i}'] = start, end
    return dict(spare, log_ring_capacity=LOG_RING_CAPACITY_EXR2.get(fid, 960))


def font_guard(entry):
    """A body whose regions use a guarded font row's extent carries its guard in every image."""
    from .locators.memory_map import GUARDED_FONT_ROWS
    guard = GUARDED_FONT_ROWS.get(entry['id'])
    if guard is None:
        return {}
    return dict(required_libs=[guard['library']])


def custom_slot_fields(entry, values):
    """The profile numbers of the body's custom setting banks (lib/custom-slots/exr2,
    lib/stock-settings/exr2). A body without a located copy routine gets none, and the
    build refuses those libraries there for the missing fields."""
    from .locators.custom_slot_profiles import COPY, locate
    symbols = values['mod_symbols']['value']['symbols']
    return locate(entry['id'], symbols) if COPY in symbols else {}


def flash_update(entry):
    """The reference stock-updater packaging policy, if this body's DAT binds the same bytes."""
    from tools.firmware_update import locate_policy
    if not (entry['_dir'] / 'update-load-map.json').is_file():
        return dict(flash_update_refusal='No SD-boot load map')
    reference = json.loads((TARGETS / 'x70-110.json').read_text())['flash_update']
    try:
        return dict(flash_update=locate_policy(entry['id'], reference))
    except ValueError as error:
        return dict(flash_update_refusal=str(error))


# Checked declarations a body's target carries outside the located maps: the
# adapter selections, the placement notes that explain the region policy, and
# the persistent-write audit (the UI mode word and the settings banks a mod's
# stock writes are checked against; tools/sd_boot/xpp_mods.py), and the spill
# policy (`full`: the build spills without sizing the region to the image's need). GRAIN EFFECT's LARGE taps
# (grain_large_taps) are fitted to a body's own film grain, not located.
TARGET_DECLARATIONS = ('af_meter_bucket_adapter', 'notes', 'audit', 'library_wiring', 'spill_policy',
                       'stock_addresses', 'grain_large_taps')

# X-T4 2.12: stock zeroes its four log buffers when the xlog task starts, after lib/bulk-zero has cleared the mods'
# buffers in the last two (DECLARED_CARD_REGIONS, located-1). The two calls go.
XT4_CARD_WORDS = [
    dict(address='0x012aefe0', old='0xebff4a96', new='0xe320f000',
         name='xlog_buffer2_clear: nop (was the clear of 1 MiB at 0x0949e000)',
         evidence='The xlog task start routine (0x012aef7c) clears log buffer 2 with this call and uses nothing it '
                  'returns; no stock code reads that buffer. The bulk region located-1 starts here.'),
    dict(address='0x012aeff4', old='0xebff4a91', new='0xe320f000',
         name='xlog_buffer3_clear: nop (was the clear of 1 MiB at 0x0959e000)',
         evidence='The same routine clears log buffer 3 with this call and then returns; no stock code reads that '
                  'buffer.')]
# X-T4 2.12: what internal-data-backup leaves out of the 64 MiB window. The reader is the X-S10 3.11's
# but for the addresses.
XT4_UNREAD_TAIL_BASIS = (
    'FM_INTERNAL_STORAGE_UNREAD_TAIL_BYTES, the bytes at the end of the 64 MiB window that internal-data-backup must not '
    'request. The stock reader refuses a request that ends at the end of the window or past it before it touches the '
    'hardware, so no request can reach the last byte. The whole last 64 KiB block stays unread, as on the X-S10 3.11, '
    'whose reader is the same: there a shortened request inside that block left the buffer unchanged and was followed '
    'by a shutdown hang. On an X-T4 the reader has taken everything below that block; no request inside it was tried.')

# Fixed register addresses a body's target declares from verified instruction
# evidence rather than from a located symbol.
# X-E2 4.11 and X-E2S 1.11 share the complete kernel0 image, including the
# kernel_timer_tick routine at 0x44e68 and its tick word at 0xfff004c4.
# X100T 1.11: its kernel0 image is byte-identical to X-E2S 1.11's (sha256 399c48c2...), so the
# tick word (kernel_timer_tick 0x44e68) is the same.
# The X-T10 1.31 kernel tick word is the one the X-T10 per-body port ran on the camera.
# lib/focus/exr2 asks whether the lens has no MF distance scale: configuration byte 1. The byte's key is the
# body's own, the first argument its depth-of-field routine (X70 configuration_export_adjacent_curve_buckets)
# passes to configuration_read_byte before `cmp r0, #1`. Each entry is that routine's two instructions that load
# r0, as (address, word); the field is decoded from the words, so a key cannot be entered without its evidence.
# X70 1.10 (0x9e6ec4) loads 0x19009 the same way (movw r0, #0x9009 0xe3090009; movt r0, #1 0xe3400001 at
# 0x9e6ef0): the key lib/focus/exr2 had for every body, wrong on the X-E2S.
LENS_NO_SCALE_KEY_LOADS = {
    # X-E2S 1.11, routine 0x9f6ee0: mov r0, #9; movt r0, #0x3e; bl 0x944a9c; cmp r0, #1.
    'xe2s-111': ((0x9f6f0c, 0xe3a00009), (0x9f6f10, 0xe340003e)),
}


def loaded_r0(loads):
    """The value two instructions leave in r0: `mov r0, #imm8` or `movw r0, #imm16`, then `movt r0, #imm16`."""
    (first_address, low), (second_address, high) = loads
    if second_address != first_address + 4:
        raise ValueError('the two instructions are not adjacent')
    if low & 0xfffff000 == 0xe3a00000 and not low & 0xf00:
        value = low & 0xff
    elif low & 0xfff0f000 == 0xe3000000:
        value = ((low >> 4) & 0xf000) | (low & 0xfff)
    else:
        raise ValueError(f'{low:#010x} is not mov or movw into r0')
    if high & 0xfff0f000 != 0xe3400000:
        raise ValueError(f'{high:#010x} is not movt into r0')
    return value | ((((high >> 4) & 0xf000) | (high & 0xfff)) << 16)


def lens_no_scale_key(fid):
    """The key, and in the target file beside it the stock evidence: each instruction's address and word."""
    loads = LENS_NO_SCALE_KEY_LOADS[fid]
    return dict(lens_no_scale_key=hex(loaded_r0(loads)),
                lens_no_scale_key_loads=[f'{number:#010x}' for load in loads for number in load])


# The settings stock's DRIVE screen reads (lib/drive-modes/exr2): DRIVE, AE BKT, ISO BKT, WB BKT
# and ADV. X-E2 4.11 and X-E2S 1.11 share ov48b_draw_descriptor_selection at overlay48 0x01b2db10
# (event 0xed) and its layout bank at 0x01c8e63c, byte-identical to X70 1.10's 0x01c6d1d4; their
# renderer reads 0x265, 0x1d0, 0x224, 0x22b and 0x272 where X70's reads 0x268, 0x1d2, 0x226,
# 0x22d and 0x275 (e.g. movw r2, #0x265 at 0x01b2ed50 for mov r2, #0x268 at 0x01b0d598).
DRIVE_SCREEN_E2 = dict(drive_setting='0x265', drive_ae_bkt_setting='0x1d0', drive_iso_bkt_setting='0x224',
                       drive_wb_bkt_setting='0x22b', drive_adv_setting='0x272', drive_menu_root='0x80')
# ui_timer_oneshot_id: the one id ui_sys_start_timer runs once; every other id repeats. It is the
# literal stock subtracts from the id (movw r2, #0x10f; subs r1, r1, r2; movne r1, #1), 0x10e on
# X-T1 5.52 (0x010d6868), X-Q1 1.21 and X-Q2 1.01.
# ui_timer_late_release_table: the stock timer table on bodies whose expiry loop calls a one-shot's callback
# before it releases the slot by index (lib/timer-clock/exr2 then leaves an expiring one-shot to that loop);
# 0 where the loop releases first. X-T1 5.52: 0x0086df88 reads the table at 0x00becd68 (movw/movt), calls
# the callback at 0x0086dfe8 and releases the slot at 0x0086e00c/0x0086e010. X70 1.10 (0x0093d354..0x0093d388),
# X-E2 4.11, X-E2S 1.11, X100T 1.11, X30 1.03 and X-T10 1.31 release before the call. X-Q1 1.21 (0x009af9a8)
# and X-Q2 1.01 (0x009b12cc) carry X-T1's order at 0x006d378c.
# X-T1 5.52: its kernel0 image is byte-identical to X70 1.10's, X-E2 4.11's and X-E2S 1.11's (sha256
# 399c48c2...), so the tick word and the 30000 reload are the same. Row 0x21 of its width table
# 0x00adb100 (read at 0x00919d24) is 0x780 in every column, and of its height table 0x00adb7a0 0x500, as on
# X70. Its metadata_start_compression (overlay48 0x01ab5428) takes semaphore 0x6a. Its ui_input_settings
# cont_mode is at 12 (ui_input_set_cont_mode 0x0082603c); ccd_raw at 228, like every field from X70's
# 0x54 on 0x78 further (ui_input_set_ccd_raw 0x00826ba0).
# lib/record-memory: the image-resource manager's group count (record_canonical_object_group's loop
# bound + 1), selectable resource sets (the set-selection routine's "cmp selected" bound + 1), canonical
# bitmap row bytes and shared-bucket reference row (record_release_group_slot's mla multiplier, indexed by
# the 1-based slot code). X70 1.10 0x1164970 cmp r4,#0x5d / 0x11649f0 cmp r3,#9 / 0x1164a94 mov r7,#26 /
# 0x11652c0 mov r1,#201; the X-E2 4.11, X-E2S 1.11 and X-T10 1.31 bodies carry the same four immediates.
# X-T1 5.52: 0x0115dd1c cmp r4,#0x5f, 0x0115dd70 cmp r3,#11, 0x0115de20 mov sl,#60 (bitmaps at state+8),
# 0x0115eb44 mov r1,#472 (reference counts at state+0x1686).
# record_dram_end bounds the addresses lib/record-memory accepts: 512 MiB of DRAM on the X70-class
# bodies, 1 GiB on the X-T1 (its spare-high range runs to 0x3fff0000).
RECORD_GROUPS_X70 = dict(record_group_count='0x5e', record_group_sets='10', record_group_reservation_bytes='26',
                         record_group_reference_row='201', record_dram_end='0x20000000')
# lib/camera-state/exr2 reads the mode word at frame_policy + camera_mode_offset and the record
# transition machine's halfword at record_transition_state + camera_record_transition_offset;
# ui_commit_pending_frame_mode keeps the previous mode in the next word, camera_previous_mode_offset;
# camera_mode_store_coverage 1 hooks every mode store, 0 only the mode commit. Evidence per body
# in decomp/mods/lib/camera-state/exr2/NOTES.md.
def camera_state_exr2(mode_offset, coverage, transition_offset='0x30', rec_mode=3, transition=1):
    return dict(camera_mode_offset=mode_offset, camera_previous_mode_offset=hex(int(mode_offset, 16) + 4),
                camera_mode_store_coverage=coverage,
                camera_record_transition_offset=transition_offset, camera_rec_mode=rec_mode,
                camera_record_transition=transition)
# lib/cardio/exr2/medium: the debounced level of the SD card contact (stock key_table, the
# record with key 0x10, +0x15) and the SD driver's 16-byte copy of the CMD2 answer. locators/sd_card_medium.py finds
# both in the stock instructions, and its test compares them with these values.
def sd_card_medium_exr2(detect_state, identity):
    return dict(sd_card_detect_state_address=detect_state, sd_card_identity_address=identity)
# Both kernels leave an IRQ (kernel0 0x40360, kernel1 0xd0360: msr spsr_cf, r1) and resume a
# preempted task from the dispatcher (0x438f4, 0xd38f4: msr spsr_cf, r0) without writing
# SPSR[15:10]; a target that names them compiles Thumb-2, and the build rewrites them to
# msr spsr_cxsf (decomp/tools/mod_thumb.py KERNEL_STATUS_WRITES). The same four words sit at
# these addresses on X-Q1 1.21, X-Q2 1.01, X-T10 1.31, X-T1 5.52, X-E2 4.11, X100T 1.11 and
# X30 1.03, whose Thumb-2 builds have not been walked through yet. X-M1 1.50, X-A1 1.50 and
# X-A2 1.30 share the IRQ return but not the dispatcher's; X100S 1.21 and X20 1.03 share neither.
# The MPU streaming abort resumes through movs pc, lr (prefetch 0x8a07ec, data 0x8a08a0) and
# cpu_finish_abort_load's msr cpsr_cxsf, r0 (0x8a08b4); the build sends all three through ARM
# routines in the region (mod_thumb.py ABORT_RESUME_SITES). X70 1.10 and X-E2S 1.11 hold the
# same words there; other bodies are not checked yet.
THUMB_INTERRUPTS_EXR2 = dict(kernel0_irq_return_spsr_write='0x00040360',
                             kernel0_dispatch_return_spsr_write='0x000438f4',
                             kernel1_irq_return_spsr_write='0x000d0360',
                             kernel1_dispatch_return_spsr_write='0x000d38f4',
                             cpu_prefetch_abort_resume_return='0x008a07ec',
                             cpu_data_abort_resume_return='0x008a08a0',
                             cpu_finish_abort_status_write='0x008a08b4')
# UI_SETP_INTERVAL_TIMES and UI_SETP_INTERVAL_COUNT in the X-E2 family's setting numbering
# (decomp/mods/interval-timer/NOTES.md); the X70 numbers them 0x17d and 0x180.
INTERVAL_SETTINGS_E2 = dict(interval_times_setting='0x17b', interval_count_setting='0x17e')
# The LCD's own pixels, which Focal scales its 720 x 480 layout to (lib/focal-host/xp4).
FOCAL_PANEL_720 = dict(focal_panel_width=720, focal_panel_height=480)
# X100T 1.11's DRIVE tree is menu_tree_roots[0x77] (0x00a9f944). Its drawer, overlay48 0x01c2cd64
# (event row word 0x01c819d8), builds its packets on the stack and reads 0x248, 0x1c8, 0x21b and
# 0x21e (UI_SETP_CONTINUOUS, BRACKET, ISO_BKT, WB_BKT); it has no ADV category. UI_SETP_ADV_MODE is 0x252.
# Its sidebar rows are centred on stock's nine (80..400, 40 px apart), not drawn from the top.
DRIVE_SCREEN_X100T = dict(drive_setting='0x248', drive_ae_bkt_setting='0x1c8', drive_iso_bkt_setting='0x21b',
                          drive_wb_bkt_setting='0x21e', drive_adv_setting='0x252', drive_menu_root='0x77',
                          drive_sidebar_centred=True)
DECLARED_TARGET_FIELDS = {
    'x100t-111': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10f', ui_timer_late_release_table='0x0',
                      **DRIVE_SCREEN_X100T, **camera_state_exr2('0xbd3c', 0, '0x34'),
                      # ONEPUSH_AF's UI machine: X70 0x83; the X100T's dispatcher at
                      # 0xf7eed8 passes 0x8c (snap-focus guides).
                      onepush_af_machine='0x8c',
                      # The word film-sims' RAW conversion route reads to see a save: the
                      # word the stock save path at 0x906350 increments (0xcc4898).
                      raw_conversion_save_counter='0xcc4898'),
    'x30-103': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10f', ui_timer_late_release_table='0x0', **camera_state_exr2('0xbd3c', 0, '0x34')),
    'xe2-411': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10f', ui_timer_late_release_table='0x0', **RECORD_GROUPS_X70,
                    **DRIVE_SCREEN_E2, **INTERVAL_SETTINGS_E2,
                    # configuration_lookup_cache + 0xc: the lens's zoom step (lib/lens/exr2)
                    lens_zoom_step_address='0x00c74954',
                    **sd_card_medium_exr2('0x00b847f1', '0x40d210a0'),
                    # The word film-sims' RAW conversion route reads to see a save: 0xc past
                    # the message registry 0xce304c the stock save path loads (0xce3058).
                    raw_conversion_save_counter='0xce3058',
                    **camera_state_exr2('0xbd3c', 1)),
    'xe2s-111': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10f', ui_timer_late_release_table='0x0', **RECORD_GROUPS_X70,
                     **DRIVE_SCREEN_E2, **THUMB_INTERRUPTS_EXR2, **INTERVAL_SETTINGS_E2,
                     # configuration_lookup_cache + 0xc: the lens's zoom step (lib/lens/exr2)
                     lens_zoom_step_address='0x00c79fb4',
                     **sd_card_medium_exr2('0x00b84a91', '0x40d2fd00'),
                     # The word film-sims' RAW conversion route reads to see a save: 0xc past
                     # the message registry 0xceca40 the stock save path loads (0xceca4c).
                     raw_conversion_save_counter='0xceca4c',
                     **camera_state_exr2('0xbd3c', 1)),
    # X-E4 2.01: glyph_callback_task is the font callback task lib/glyphs-xpp rasterizes on. No X-E4
    # font owner task is measured; 0x1 is the X-Processor 4 value the X-T3 5.11 and X-T4 2.12 declare
    # (#1965). The task the Focal UI frame step runs on is observed in the emulator, not here.
    # develop_profile_noise_level (lib/development/xp4/noise-floor): the NOISE REDUCTION byte of a develop profile, + 0x8c
    # as on the X-T3, X-T4 and X-S10.
    'xe4-201': dict(glyph_callback_task='0x1', develop_profile_noise_level='0x8c', **FOCAL_PANEL_720),
    # The static workspace and two-core log use the same budgets as the X-T30 and X-E4.
    # setp_effective_get at 0x20553f8 dispatches ids 0xe through 0xe + 0x77a inclusive.
    # develop_profile_noise_level: 0x2091640 and 0x20928d8 pass profile + 0x88 to the identity level setter; the halfword
    # at + 0x8c is a strength input, not the stock NR key.
    # ui_high_keys (lib/input/xpp): AF-LOCK, AF-ON, CMD2_PUSH, AEAF_LOCK and FUNCTION2 in stock's key-name table (AF-LOCK's row 0x25d5b3c).
    # pool_base, pool_semaphore (lib/memory/xp4/graphics): locators/xp4_graphics_pool, the X-E4's pool. pool_reservation: the default 3 MiB.
    # ui_message_size: the posting routine 0x129d1d0 behind ui_post_message builds the 0x38-byte entry (locator xp4_ui_message).
    'xt30ii-204': dict(library_wiring='xt30ii-204', log_ring_capacity=960, shared_session_bytes=49152,
                       setp_property_limit='0x789', develop_profile_noise_level='0x88', ui_message_size='0x38',
                       ui_high_keys=['0x2011', '0x2012', '0x201f', '0x2024', '0x203c'],
                       pool_base='0x05d5d000', pool_semaphore='0x5f', pool_reservation='0x300000',
                       stock_addresses='firmware/x-t30-ii/2.04/mod-stock-addresses.json', **FOCAL_PANEL_720),
    # X-T4 2.12 has no slot byte, bank journal or reset callers located: its custom-setting banks come from
    # the stock profile copy's own arguments (targets/wiring/xt4-212.json: lib/custom-slots/xp4/copy-slot),
    # the body's own profile, which keeps the custom-setting-extras xp4.json no longer lists.
    # glyph_callback_task: the font callback task lib/glyphs-xpp rasterizes on, 0x1 as on the X-T3 5.11.
    # custom_profile_copy_entry: the copy's entry word copy-slot checks, push {r4-r8,r11,lr}.
    # log_ring_capacity (lib/log) matches the other XP4 bodies; shared_session_bytes (lib/memory/xpp)
    # holds that log on two cores and the work state. image_region: release images carry Focal UI,
    # which needs located-2's room (decomp/tools/mod_sd_card_a7.py card_region), and Thumb
    # (release_arm_size_policy) to fit it.
    # card_compile_defines: its I.Q. list has the FILM EFFECTS page, as on the X-T3 and X-S10 (lib/film-effects/xp4),
    # and HALATION's page right after CLARITY.
    # icon_stock_bound (lib/xpp-icons/xp4): the last stock icon id, the bound its getters and callers test.
    # focal_panel_*: its LCD is 900 x 600. touch_panel_*: stock's enable and suspend of the touchPanel task
    # (0x01215d60) and its state record (lib/focal-host/xp4/panel-wake).
    # exif_fill_call_offset, exif_fill_stack_words, exif_pixel_x_offset (lib/encoder/xp4): still_header_build
    # 0x021ac144 calls exif_record_fill 0x022217d8 at 0x021ac2b8 (+0x174), after storing sp+0..+0xc; the fill stores
    # PixelXDimension and PixelYDimension to the record's + 0x2a0 and + 0x2a4 (0x02221ba4, 0x02221bc0).
    'xt4-212': dict(library_wiring='xt4-212', glyph_callback_task='0x1', icon_stock_bound='0xe84',
                    focal_panel_width=900, focal_panel_height=600, touch_event_turn='0x01e23210', touch_panel_enable='0x012151f4',
                    touch_panel_suspend='0x01215204', touch_panel_state='0x01792c28',
                    custom_profile_copy_entry='0xe92d49f0', develop_profile_noise_level='0x8c',
                    # The buttons stock's key-name table numbers from 0x300 up (decomp/mods/lib/menu/xpp/README.md).
                    ui_high_keys=['0x2011', '0x2012', '0x201f', '0x2025', '0x203d'],
                    log_ring_capacity=960, shared_session_bytes=40960, image_region='located-2',
                    release_arm_size_policy=True, card_words=XT4_CARD_WORDS,
                    card_compile_defines=['XPP_FILM_EFFECTS_PAGES', 'XPP_HALATION_AFTER_CLARITY'], ui_message_size='0x38',
                    exif_fill_call_offset='0x174', exif_fill_stack_words='4', exif_pixel_x_offset='0x2a0',
                    # setp_property_limit (lib/stock-settings/xp4) as on the X-S10 below. The X-T4's getter 0x0205db58
                    # dispatches with sub r3, r0, #0xe; cmp r3, #0x78d (0x0205db70..0x0205db78); ldrls, so it covers
                    # 0xe..0x79b.
                    setp_property_limit='0x79c',
                    # setp_apply_row copies the menu session flag into this bit of INPUT uwPowerSaveTimingInfo, and stock's
                    # menu close (0x02034df8, 0x01e6bab0) clears it (lib/stock-settings/xp4/apply.c).
                    setp_menu_open_bit='0x2',
                    internal_storage_unread_tail_basis=XT4_UNREAD_TAIL_BASIS),
    # X-S10 3.11: setp_property_limit (lib/stock-settings/xp4) is one past the last property id its checked
    # getter setp_effective_get (0x02107d54) dispatches: sub r3, r4, #0xe; cmp r3, #0x7b0 (0x02107d80) covers
    # 0xe..0x7be, past the X-T3 5.11's 0x600 bound. FOCUS MODE (0x63e) and FLASH FUNCTION SETTING (0x7bb) lie
    # in that range; at the X-T3 bound every Focal apply of them was refused before anything was written.
    # Its icon getters are the X-T4's with the last stock icon 0xf68 (lib/xpp-icons/xp4).
    # release_arm_size_policy: the mod set needs Thumb to fit the located code region (an earlier full set was
    # 776,872 B as ARM and 631,552 B with the policy; the region is 659,456 B and a release of 175 mods uses 528,240),
    # as on the X-T3 5.11, X-T4 2.12 and X-T20 2.11.
    # delete_control: its delete button is the DRIVE button (catalog drive_delete_button, manual p. 3:
    # drive menu in shooting, delete in playback), whose stock press is DRIVE, not DELETE; bug-report
    # holds it for the report shortcut.
    # ui_message_size (lib/menu/xpp/post.c): bytes of one `ui` queue entry. The posting routine 0x012b9bb0 that
    # ui_post_message reaches through [0x017ba450] sends length 0x38 (0x012b9be4, 0x012b9c68) and copies the two head
    # words and 0x30 bytes; the `ui` task's receive 0x0219a0a8 (channel 1) copies out the same two words and 0x30 bytes.
    # exif_fill_call_offset, exif_fill_stack_words, exif_pixel_x_offset (lib/encoder/xp4): still_header_build
    # 0x0223f43c calls exif_record_fill 0x022b4f90 once, at 0x0223f5b0 (+0x174), after storing sp+0..+0xc; the fill
    # stores PixelXDimension and PixelYDimension to its fourth argument + 0x2a0 and + 0x2a4 (0x022b5360, 0x022b537c).
    # The located defines XP4_EXIF_FILL_CALL and XP4_EXIF_FILL_STACK_WORDS give the same offset and count.
    'xs10-311': dict(setp_property_limit='0x7bf', icon_stock_bound='0xf68', release_arm_size_policy=True,
                     delete_control='drive_delete_button', **FOCAL_PANEL_720, ui_message_size='0x38',
                     exif_fill_call_offset='0x174', exif_fill_stack_words='4', exif_pixel_x_offset='0x2a0',
                     develop_profile_noise_level='0x8c'),
    # X-T3 5.11: setp_property_limit as on the X-S10. Its getter 0x01d55228 dispatches with sub r3, r0, #0xe;
    # cmp r3, #0x600 (0x01d55244); ldrls, so it covers 0xe..0x60e. FLASH FUNCTION SETTING (0x60b) lies in that range;
    # at the 0x600 template bound every Focal apply of it was refused before anything was written.
    # dual_display_property is UI_SETP_SPLIT_DISPLAY (0x1f6, DUAL DISPLAY SETTING), the one Focal row whose
    # setp_apply_row case (the default, 0x01d534dc) leaves the INPUT byte its REC getter reads (0x01d5b010) alone.
    'xt3-511': dict(setp_property_limit='0x60f', dual_display_property='0x1f6', develop_profile_noise_level='0x8c',
                    **FOCAL_PANEL_720),
    'xt10-131': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10f', ui_timer_late_release_table='0x0', **RECORD_GROUPS_X70,
                     **sd_card_medium_exr2('0x00b8423d', '0x40d2fbe0'),
                     **camera_state_exr2('0xbd3c', 1)),
    # X-T1 5.52: machine 26 sits at +0x34, so only the mode commit is hooked. Its kernel0
    # image is X-E2S 1.11's (sha256 399c48c2..., firmware/xt1/5.52/firmware.json), so the tick word too.
    'xt1-552': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10e', ui_timer_late_release_table='0x00becd68',
                    record_group_count='0x60', record_group_sets='12', record_group_reservation_bytes='60',
                    record_group_reference_row='472', record_dram_end='0x40000000',
                    **camera_state_exr2('0xbd6c', 0, '0x34')),
    # XQ1 1.21 and XQ2 1.01 share another kernel0 image (sha256 cbeaeb43...); their tick word is the
    # value the event-log interface (c3065f9c69c) gave their targets, not checked against that image.
    # X20 1.03 keeps the kernel's tick block in RAM, not at 0xfff004bc: its kernel_timer_tick
    # (kernel0 0x4505c) copies 0x40052e04 to 0x40052e00 and adds 10, as X70's 0x44fa8 does with
    # 0xfff004c4, and its tick init (0x44bd4) stores 10 there and exports it at +0x2c like 0x44b38.
    # Its REC idle state acts on MENU press only, so the locator cannot find it from the
    # press/release pair: the REC machine 0x4a (state 0x15c721c) reads 7 at REC idle in the
    # emulator, and state 7's MENU press acts (0xf7bbdc) while its release has none.
    # Its UI modes start at REC 2, and no machine holds a REC-init state during boot (emulator: every machine
    # halfword goes from 0xffff to 0, then only machines 0, 0x1a and 0x4a change before REC).
    # Its transfer engine copies overlays in 0x4000 chunks, one overlay-progress report each,
    # so boot patches split runs at 0x4000. Its one-shot id and late-release table keep what
    # lib/timer-clock/exr2 compiled before those fields (0x10f, none); not checked against its firmware.
    'x20-103': dict(kernel_tick_word_address='0x40052e04', ui_timer_oneshot_id='0x10f', ui_timer_late_release_table='0x0',
                    rec_idle_state='7', boot_patch_stream_block='0x4000',
                    **camera_state_exr2('0xbb38', 0, '0x0', rec_mode=2, transition=0)),
    'xq1-121': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10e', ui_timer_late_release_table='0x009af9a8'),
    'xq2-101': dict(kernel_tick_word_address='0xfff004c4', ui_timer_oneshot_id='0x10e', ui_timer_late_release_table='0x009b12cc'),
}


# lib/net-worker's stock task channel. A mod task needs a channel inside the
# body's dispatch_channel_interface_ids table that stock never creates. 0x62 is
# free on X70 1.10. X100T 1.11 stock creates its display task on 0x62
# (dispatch_create_task call at 0x972eb8) and posts EVF reconfiguration to it,
# so a net worker there hangs the camera on the LCD-to-EVF switch. Its table
# ends at 0x6f (0xaf6ab8); 0x63 owns no stack at REC (dispatch_task_stacks
# 0x40dbc300, emulator) and no create or send site passes it as a constant.
# X30 1.03 stock also owns 0x62: at REC its dispatch_create_task (0x009caab0)
# refuses 0x62 with -41 and creates 0x63 (emulator, strict REC).
# X-T10 1.31 stock creates its 'tracking' task on 0x62 (tracking_create_task
# 0x97e044, dispatch_create_task call at 0x97e10c), so dispatch_create_task
# refuses the worker there. 0x63 is inside its channel table (0xb14a4c, core
# 1) and no create, send, terminate or configure site passes it as a constant.
NET_WORKER_CHANNELS = {'x100t-111': '0x63', 'x30-103': '0x63', 'xt10-131': '0x63'}
NET_WORKER_CHANNEL = '0x62'

# lib/net-platform's two NuttX task channels (the NTP daemon runs on one),
# published by lib/net-worker.
# 0x64 and 0x65 are free on X70 1.10. X-T10 1.31 stock creates tasks on both
# (dispatch_create_task calls at 0x960a54 and 0x968a8c), so the NTP daemon's
# create failed and an update could not set the clock. 0x55 and 0x67 are in
# its channel table on core 1, no create, send, terminate or configure site
# passes either as a constant, and both own no stack at REC (emulator).
NUTTX_TASK_CHANNELS = {'xt10-131': ('0x55', '0x67')}
NUTTX_TASK_CHANNEL_PAIR = ('0x64', '0x65')


def declared_target_fields(fid):
    first, second = NUTTX_TASK_CHANNELS.get(fid, NUTTX_TASK_CHANNEL_PAIR)
    return dict(DECLARED_TARGET_FIELDS.get(fid, {}),
                **(lens_no_scale_key(fid) if fid in LENS_NO_SCALE_KEY_LOADS else {}),
                net_worker_channel=NET_WORKER_CHANNELS.get(fid, NET_WORKER_CHANNEL),
                nuttx_task_channel_first=first, nuttx_task_channel_second=second)


def retain_target_declarations(generated, previous):
    """Carry declared adapter selections and cache spill reservations forward.

    A body declares the cache BSS reservations its runtime allocator already
    skips outside the located regions (for example the spare-memory H and E
    ranges). Those survive regeneration; `located-<n>-spill` entries belong to
    this generator and are rebuilt from the located regions.
    """
    for key in TARGET_DECLARATIONS:
        if key in previous:
            generated[key]=previous[key]
    declared=[entry for entry in previous.get('spill_regions',[])
              if not generated_spill(entry)]
    if declared:
        generated['spill_regions']=[*declared,*generated.get('spill_regions',[])]
    return generated


def generated_spill(entry):
    """`located-<n>-spill` is derived from the located regions, not declared."""
    name = str(entry.get('name', ''))
    return name.startswith('located-') and name.endswith('-spill')


def collect(fid, index, needs):
    from tools.sd_boot import locate
    from emulator.boards.boot_profile import resolve_boot
    from .emulator_target import RECIPES
    from .locators.corpus import Corpus, CachedQueries
    from .locators import supplementary_resources, menu_layout, menu_theme, menu_data
    from .locators.symbol_resolution import require_reference_firmware
    index=CachedQueries(index)
    entry = registry.load(fid)
    require_exr2(entry)
    require_reference_firmware(index)
    old = json.loads((entry['_dir'] / 'facts.json').read_text())
    if old['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts firmware identity mismatch')
    recipe = RECIPES[fid]
    profile = resolve_boot(fid,configuration_id=recipe.configuration_id, overlays=recipe.overlays)
    mod, _, layout, _ = decomp_tools()
    # Layout field names and base symbols are defined on the decomp's own target,
    # whose symbol names every body's mod target maps.
    decomp_target = json.loads((TARGETS/'x70-110.json').read_text())
    _, fields = layout.load(decomp_target)
    names = set(needs['symbols']) | {fields[n]['base_symbol'] for n in needs['layouts']
                                    if n in fields and fields[n].get('base_symbol')}
    stock=mod.build.read_symbols('app')
    names |= confirmed_symbol_names(old['facts'],stock)
    names |= published_symbol_names(old['facts'],stock)
    names = applicable_reference_imports(entry, old['facts'], names)
    located, diagnostic, pairs, contexts = literal_data(fid,index,sorted(names))
    locator_corpus=Corpus(fid,families=index)
    supplemental,failures=supplementary_resources.collect(locator_corpus)
    semantic=supplementary_resources.semantic_data(locator_corpus,names)
    for name,value in semantic.items():
        previous=located['symbols'].get(name)
        if previous is not None and (previous['address'],previous['unit'])!=(value['address'],value['unit']):
            raise ValueError('Conflicting verified data symbol: '+name)
        located['symbols'][name]=value;located['unresolved'].pop(name,None)
    if 'ov48b_final_bitmap_resource' in semantic:
        supplemental['menu_resources']=fact({k:v for k,v in menu_layout.resources(locator_corpus).items()
            if k!='records'},'menu_layout.resources')
    diagnostic['semantic_data']=locator_corpus.diagnostics
    diagnostic['supplementary_failures']=failures
    resolved,attempts=locate_symbols(fid,index,names,located)
    merge_located_symbols(located,resolved)
    retain_published_symbols(located,published_symbols(old['facts']),names)
    drop_ambiguous_weak(located)
    diagnostic['symbol_resolution']=attempts
    menu_values=menu_data.collect(locator_corpus)
    if fid=='x70-110':
        menu_values=project_menu_facts(menu_values,[*reference_symbol_rows(),*located['symbols'].values()],
                                      reference=True,previous=old['facts'])
    else:menu_values=project_menu_facts(menu_values,located['symbols'].values())
    supplemental.update(menu_values)
    from .locators import stock_screen
    # Generator inputs are published layouts even before C consumers migrate
    # to requesting their generated field macros.
    bound = bound_layout_names(located['symbols'],names)
    layout_names = sorted(set(needs['layouts']) | set(stock_screen.FIELDS) | bound)
    structures, details = layouts(fid,layout_names,located,pairs,contexts,index=index,
                                  locator_corpus=locator_corpus)
    retain_bound_layouts(structures,old['facts'].get('mod_layouts',{}).get('value',{}).get('fields',{}),bound)
    merge_located_symbols(located,menu_theme.resolve_data(locator_corpus,names))
    diagnostic.update(details)
    memory,memory_plan=static_memory(locator_corpus,locate.locate(fid),profile.ram_size,
                                   old['facts'].get('mod_memory'))
    diagnostic['memory_candidates']=memory_plan
    values = dict(mod_units=fact(stock_units(entry),'mod_target.stock_units'),
        mod_symbols=fact(located,'mod_target.symbols'),
        mod_layouts=fact(structures,'mod_target.layouts'),mod_memory=memory,
        mod_requirements=fact(needs,'mod_target.requirements'),**supplemental)
    return entry, values, diagnostic


def stamp_requirements_digest(path):
    """Record the requirements digest of the facts this run just wrote.

    The digest keys the run that starts it, but a regeneration also locates and
    publishes the symbol facts that identity covers, so the starting digest
    describes the document it replaces. The recorded field is excluded from the
    hash, so stamping the post-write digest settles on one stable value."""
    tracked_inputs.cache_clear()
    current_input_digest.cache_clear()
    final = current_input_digest()
    document = json.loads(path.read_text())
    recorded = document['facts'].get('mod_requirements')
    if not isinstance(recorded, dict) or not isinstance(recorded.get('value'), dict):
        return final
    if recorded['value'].get('input_sha256') == final:
        return final
    recorded['value']['input_sha256'] = final
    with tempfile.NamedTemporaryFile(mode='w', dir=path.parent, prefix='facts.', delete=False) as stream:
        json.dump(document, stream, indent=2);stream.write('\n')
        pending = Path(stream.name)
    pending.replace(path)
    return final


def stamp_requirements(ids):
    """Settle the recorded digest once a run's publications are done.

    Publishing one body's facts and target moves the digest that every body
    records, so only the last publication in a run stamps a current value.
    Stamping each published body after the run leaves them all agreeing."""
    for fid in ids:
        stamp_requirements_digest(registry.load(fid)['_dir']/'facts.json')


def publish(entry, values, diagnostic):
    require_exr2(entry)
    path = entry['_dir']/'facts.json'
    document = json.loads(path.read_text())
    if document['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts changed firmware identity during location')
    previous=document['facts'].get('mod_memory',{})
    current=values.get('mod_memory',{})
    candidates=diagnostic.get('memory_candidates',{}).get('candidates')
    if (previous.get('emulator_confirmed') == 'strict' and current.get('emulator_confirmed') is False
            and previous['value']['bss_clears']==current['value']['bss_clears']
            and (candidates is None or within_candidates(previous['value']['regions'],candidates))):
        values=dict(values,mod_memory=previous)
    for name,current in values.items():
        old=document['facts'].get(name,{})
        if current['emulator_confirmed'] is False and old.get('value')==current['value']:
            current=dict(current,emulator_confirmed=old.get('emulator_confirmed',False))
        document['facts'][name]=current
    memory=document['facts'].get('mod_memory')
    if memory is not None:
        memory['value']={k:memory['value'][k] for k in ('regions','bss_clears')}
    directory = BUILD/entry['id'];directory.mkdir(parents=True,exist_ok=True)
    if diagnostic:
        (directory/'diagnostics.json').write_text(json.dumps(diagnostic,indent=2)+'\n')
    # Only fields owned by this stage are merged into the latest facts.
    with tempfile.NamedTemporaryFile(mode='w',dir=path.parent,prefix='facts.',delete=False) as stream:
        json.dump(document,stream,indent=2);stream.write('\n')
        pending=Path(stream.name)
    pending.replace(path)
    stamp_requirements_digest(path)
    target_path=TARGETS/(entry['id']+'.json')
    generated=target(entry,document['facts'])
    if target_path.exists():
        retain_target_declarations(generated,json.loads(target_path.read_text()))
    if entry['id']=='x70-110':
        # Retain the canonical source ABI map and required boot policy.
        reference=json.loads(target_path.read_text())
        if 'mod_memory' in values:
            for key in ('regions','region','bss_clears','region_status'):reference[key]=generated[key]
        generated=reference
    target_path.write_text(json.dumps(generated,indent=2)+'\n')



def collect_xp4(fid, index):
    """X-Processor 4 target inputs beside the body's published located symbols.

    The located-only stage (`--located-only`) publishes mod_symbols with the
    requirements they answer. This stage never relocates a symbol: it adds the
    stock units the application load map holds, the requested layout fields the
    semantic locators verify, the card memory of `locators.xp4_card_memory`,
    the menu_layout block of `locators.xp4_menu_layout` and the library defines
    of `locators.xp4_target_fields`.
    """
    from tools.sd_boot import locate
    from .locators.corpus import Corpus
    from .locators import xp4_card_memory, xp4_menu_layout, xp4_target_fields
    entry = registry.load(fid)
    if require_generated(entry) != XP4:
        raise ValueError(f'{fid}: not an X-Processor 4 image')
    document = json.loads(located_symbol_path(entry).read_text())
    if document['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts firmware identity mismatch')
    facts = document['facts']
    for name in ('mod_symbols', 'mod_requirements'):
        if not isinstance(facts.get(name, {}).get('value'), dict):
            raise ValueError(f'{fid}: {name} is not published; run --located-only first')
    needs = facts['mod_requirements']['value']
    if not isinstance(needs.get('layouts'), list):
        # Collection never reads historical Git objects: PR CI checks out only
        # the latest commit, so a shallow checkout must collect exactly like a
        # deep one once the published facts are complete. Completing a
        # projected borrowed value from its pinned source is an explicit
        # publication step (`--complete-requirements`, run where the pinned
        # commit is reachable); collection only refuses an incomplete value.
        raise ValueError(f'{fid}: the published requirements list no layouts; '
                         'complete them with --complete-requirements '
                         'or republish with --located-only')
    loading = locate.locate(fid)
    corpus = Corpus(fid, families=index)
    memory = xp4_card_memory.locate(entry, loading)
    try:
        menu = xp4_menu_layout.locate(corpus)
    except (ValueError, KeyError) as error:
        menu = dict(refused=str(error))
    values = dict(mod_units=fact(resident_units(entry, loading), 'mod_target.resident_units'),
                  mod_layouts=fact(located_layout_fields(corpus, needs['layouts']), 'mod_target.located_layouts'),
                  mod_memory=fact(dict(regions=memory['candidate_free_ranges'], bss_clears=[],
                                       evidenced=[{k: row[k] for k in ('address', 'end', 'kinds', 'free', 'census_values')}
                                                  for row in memory['evidenced']]),
                                  'mod_target.xp4_card_memory'),
                  mod_menu_layout=fact(menu, 'mod_target.xp4_menu_layout'),
                  mod_target_defines=fact(xp4_target_fields.locate(entry, corpus, xp4_target_fields.located_symbols(entry)),
                                          'mod_target.xp4_target_fields'))
    return entry, values, dict(card_memory=memory, located_layouts=corpus.diagnostics)


def hand_qualified(fid):
    """Whether the body's existing target is reviewed by hand rather than generated."""
    path = TARGETS/f'{fid}.json'
    return path.is_file() and json.loads(path.read_text()).get('generated_by') != GENERATOR


def publish_xp4(entry, values, diagnostic, *, symbol_map='located', card_sizing=None, card_evidence=None):
    """Merge the X-Processor 4 target facts into the symbol document, then write the target.

    The document is the one the located-only stage publishes to, so the target's
    symbol and layout maps are one file. A hand-qualified target is never replaced.
    When the card regions do not fit the located card memory, the facts are still
    published and no target is written; a target generated earlier is left for
    the scorecard to report as stale.
    """
    if require_generated(entry) != XP4:
        raise ValueError(f"{entry['id']}: not an X-Processor 4 image")
    if set(values) != set(XP4_TARGET_FACTS):
        raise ValueError('X-Processor 4 generation publishes only: ' + ', '.join(XP4_TARGET_FACTS))
    if hand_qualified(entry['id']):
        raise ValueError(f"{entry['id']}: decomp/mods/targets/{entry['id']}.json is hand-qualified; "
                         'generation never replaces a reviewed target')
    path = located_symbol_path(entry)
    expected = path.read_bytes()
    document = json.loads(expected)
    if document['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts changed firmware identity during location')
    for name, current in values.items():
        old = document['facts'].get(name, {})
        if current['emulator_confirmed'] is False and old.get('value') == current['value']:
            current = dict(current, emulator_confirmed=old.get('emulator_confirmed', False))
        document['facts'][name] = current
    target_path = TARGETS/(entry['id']+'.json')
    try:
        generated, refusal = target(entry, document['facts'], xp4_symbol_map=symbol_map,
                                    xp4_card_sizing=card_sizing, xp4_card_evidence=card_evidence), None
    except ValueError as error:
        generated, refusal = None, str(error)
    if generated is not None and target_path.exists():
        retain_target_declarations(generated, json.loads(target_path.read_text()))
    directory = BUILD/entry['id'];directory.mkdir(parents=True, exist_ok=True)
    if diagnostic:
        (directory/'diagnostics.json').write_text(json.dumps(diagnostic, indent=2)+'\n')
    if not _replace_if_unchanged(path, expected, (json.dumps(document, indent=2)+'\n').encode()):
        raise ValueError(f'{path.name} changed during X-Processor 4 publication; rerun')
    if generated is None:
        raise TargetRefused(f"{entry['id']}: target facts published, no target written: {refusal}")
    target_path.write_text(json.dumps(generated, indent=2)+'\n')
    return generated


class TargetRefused(ValueError):
    """The facts were published but the template's card regions do not fit them."""


LOCATED_ONLY_FACTS = ('mod_symbols', 'mod_requirements')


LOCATED_ONLY_PROCESSORS = ('EXR Processor Pro', 'X-Processor Pro', 'X-Processor 4')


def require_located_only(entry):
    """The located-only symbol stage: the whole symbol pipeline for EXR Processor Pro and
    X-Processor Pro, whose targets are hand-qualified, and the symbol stage before
    X-Processor 4 target generation (`collect_xp4`)."""
    processor = entry.get('generation', {}).get('processor')
    if processor not in LOCATED_ONLY_PROCESSORS:
        raise ValueError(f"{entry['id']}: located-only symbol publication supports only "
                         f"{', '.join(LOCATED_ONLY_PROCESSORS)}; {processor!r} uses the full mod-target generation")


def requirements_commit(path, input_sha256):
    """(commit, ISO date) that introduced this requirements input hash into a facts file."""
    result=subprocess.run(['git','-C',str(ROOT),'log','-1','--format=%H %cI',
        '-G','"input_sha256": "'+input_sha256+'"','--',str(path.relative_to(ROOT))],
        capture_output=True,text=True,check=True)
    fields=result.stdout.split()
    if len(fields)!=2:
        raise ValueError(f'{path}: requirements {input_sha256} are not committed')
    return fields[0],fields[1]


def published_requirements(fid):
    """Another body's published, compiled requirements, recorded as such.

    For hosts without the X70 camera-native toolchain. The value keeps the
    source's input_sha256, so the scorecard still reports it stale against the
    current sources; a later compiled run (`requirements()`) replaces it.
    """
    entry=registry.load(fid)
    path=entry['_dir']/'facts.json'
    document=json.loads(path.read_text())
    if (document.get('firmware_id')!=fid or document.get('firmware_sha256')!=entry['source']['sha256']):
        raise ValueError(f'{fid}: facts firmware identity mismatch')
    item=document['facts'].get('mod_requirements')
    if (not isinstance(item,dict) or item.get('locator')!='mod_target.requirements'
            or not isinstance(item.get('value'),dict)):
        raise ValueError(f'{fid}: no published compiled mod requirements')
    value=copy.deepcopy(item['value'])
    if 'provenance' in value:
        raise ValueError(f'{fid}: its requirements are themselves borrowed; use compiled requirements')
    if (not isinstance(value.get('input_sha256'),str) or not isinstance(value.get('symbols'),list)
            or not isinstance(value.get('layouts'),list)):
        raise ValueError(f'{fid}: mod requirements lack input identity, symbols or layouts')
    commit,date=requirements_commit(path,value['input_sha256'])
    value['provenance']=dict(kind='published-requirements',firmware=fid,
        facts=str(path.relative_to(ROOT)),input_sha256=value['input_sha256'],commit=commit,committed=date)
    return value


def pinned_requirements(value):
    """The compiled requirements a borrowed value's provenance pins, at that commit.

    `published_requirements` records the commit that introduced the source's
    input hash; reading that commit's facts document (not the current one)
    keeps a completion answerable to the digests the borrower already carries,
    so a later X70 recompilation cannot silently change a borrowed body's
    layout list.

    This is the one historical-Git lookup in the completion path, and it is
    for the explicit publication step only (`complete_requirements_file`,
    behind `--complete-requirements`, run where the pinned commit is
    reachable). Collection and tests must not depend on it: they pass the
    pinned source they already hold, or need no completion at all.
    """
    provenance = value.get('provenance') if isinstance(value, dict) else None
    if (not isinstance(provenance, dict) or provenance.get('kind') != 'published-requirements'
            or not isinstance(provenance.get('commit'), str) or not provenance['commit']
            or not isinstance(provenance.get('facts'), str) or not provenance['facts']):
        raise ValueError('borrowed requirements name no pinned published source')
    result = subprocess.run(['git', '-C', str(ROOT), 'show',
                             f"{provenance['commit']}:{provenance['facts']}"],
                            capture_output=True, text=True, check=True)
    document = json.loads(result.stdout)
    source = document['facts']['mod_requirements']['value']
    if not isinstance(source, dict) or 'provenance' in source:
        raise ValueError('pinned source is not a compiled requirements value')
    return source


# Keys a projected borrowed value may drop (the xt30-201/xe4-201 projections
# kept only input_sha256, snapshot_sha256, symbols, provenance and basis).
# Only the layout keys are restored: the pinned symbol/mods maps are large,
# nothing on an XP4 body reads them, and the borrower's symbol list (kept
# above) is the identity its located decisions were made against.
BORROWED_COMPLETION_KEYS = ('layouts_by_owner', 'layouts')


def complete_borrowed_requirements(value, source=None):
    """Fill a projected borrowed requirements value from its pinned source.

    The borrower's input/snapshot digests and symbol list are its identity:
    they must match the pinned source exactly, and they are kept. Only the
    dropped keys are restored, so the located symbol decisions made against
    the pinned list stay valid. A complete value is returned unchanged,
    without consulting `source` (or Git) at all.

    `source` is the pinned compiled requirements value. Callers that already
    hold it (tests, and any fixture checked into the tree) pass it explicitly,
    so completion works in a shallow checkout with no deep Git history. When
    it is omitted, the historical lookup in `pinned_requirements` runs; that
    is reserved for the explicit publication step (`complete_requirements_file`).
    """
    if not isinstance(value, dict):
        raise ValueError('borrowed requirements are not an object')
    if all(key in value for key in BORROWED_COMPLETION_KEYS):
        return copy.deepcopy(value)
    if source is None:
        source = pinned_requirements(value)
    if not isinstance(source, dict) or 'provenance' in source:
        raise ValueError('pinned source is not a compiled requirements value')
    if (source.get('input_sha256') != value.get('input_sha256')
            or source.get('snapshot_sha256') != value.get('snapshot_sha256')
            or source.get('symbols') != value.get('symbols')):
        raise ValueError('pinned requirements do not match the borrowed digests and symbols')
    if not isinstance(source.get('layouts'), list):
        raise ValueError('pinned requirements list no layouts')
    completed = copy.deepcopy(value)
    for key in BORROWED_COMPLETION_KEYS:
        if key in source:
            completed[key] = copy.deepcopy(source[key])
    if not isinstance(completed.get('layouts'), list):
        raise ValueError('pinned requirements list no layouts')
    if isinstance(completed.get('basis'), str):
        completed['basis'] += (' Layouts completed from the pinned source '
                               'by mod_target.complete_borrowed_requirements.')
    return completed


def complete_requirements_file(path):
    """Publish a completed borrowed mod_requirements into the document at `path`.

    Writes nothing when the value is already complete. The document is
    replaced compare-before-replace, like the other publications here.
    """
    expected = path.read_bytes()
    document = json.loads(expected)
    item = document.get('facts', {}).get('mod_requirements')
    if not isinstance(item, dict) or not isinstance(item.get('value'), dict):
        raise ValueError(f'{path}: no mod_requirements value to complete')
    completed = complete_borrowed_requirements(item['value'])
    if completed == item['value']:
        return completed
    item['value'] = completed
    replacement = (json.dumps(document, indent=2) + '\n').encode()
    if not _replace_if_unchanged(path, expected, replacement):
        raise ValueError(f'{path.name} changed during requirements completion; rerun')
    return completed


def collect_located(fid, index, needs, *, jobs=1, index_path=None):
    """Locate X70-named symbols for an EXR Processor Pro, X-Processor Pro or X-Processor 4 body, and nothing else.

    No target, layout or memory fact is generated here. EXR Processor Pro and
    X-Processor Pro targets stay hand-qualified; an X-Processor 4 target is then
    generated from these symbols by `collect_xp4` (`mod_target FIRMWARE`). Menu facts that
    semantic rows bind to (menu_resources, menu_supplementary_resources, menu_tree,
    menu_symbol_tables) come from `python -m tools.bringup facts`; this stage only
    reads them.
    """
    from .locators.corpus import Corpus
    from .locators import supplementary_resources
    from .locators.symbol_resolution import require_reference_firmware
    entry = registry.load(fid)
    require_located_only(entry)
    require_reference_firmware(index)
    old = json.loads((entry['_dir'] / 'facts.json').read_text())
    if old['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts firmware identity mismatch')
    mod, _, layout, _ = decomp_tools()
    decomp_target = json.loads((TARGETS/'x70-110.json').read_text())
    _, fields = layout.load(decomp_target)
    names = set(needs['symbols']) | {fields[n]['base_symbol'] for n in needs['layouts']
                                    if n in fields and fields[n].get('base_symbol')}
    stock = mod.build.read_symbols('app')
    names |= confirmed_symbol_names(old['facts'], stock)
    names |= published_symbol_names(old['facts'], stock)
    names = applicable_reference_imports(entry, old['facts'], names)
    located, diagnostic, _, _ = literal_data(fid, index, sorted(names))
    locator_corpus = Corpus(fid, families=index)
    semantic = supplementary_resources.semantic_data(locator_corpus, names)
    for name, value in list(semantic.items()):
        if value['fact'] not in old['facts']:
            # A semantic row is admitted only beside the published table fact it binds to.
            locator_corpus.diagnostics.append(dict(locator='mod_target.semantic_data', symbol=name,
                rejected=f"{value['fact']} is not a published fact of {fid}"))
            del semantic[name]
            continue
        previous = located['symbols'].get(name)
        if previous is not None and (previous['address'], previous['unit']) != (value['address'], value['unit']):
            raise ValueError('Conflicting verified data symbol: '+name)
        located['symbols'][name] = value;located['unresolved'].pop(name, None)
    diagnostic['semantic_data'] = locator_corpus.diagnostics
    resolved, attempts = locate_symbols(fid, index, names, located, jobs=jobs, index_path=index_path)
    merge_located_symbols(located, resolved)
    retain_published_symbols(located, published_symbols(old['facts']), names)
    retain_sibling_symbols(located, old['facts'])
    drop_ambiguous_weak(located)
    unbounded_functions(entry, located)
    diagnostic['symbol_resolution'] = attempts
    values = dict(mod_symbols=fact(located, 'mod_target.symbols'),
                  mod_requirements=fact(needs, 'mod_target.requirements'))
    return entry, values, diagnostic


def unbounded_functions(entry, value):
    """Report located functions that the committed function bounds cannot publish.

    A symbol map row carries both function bodies from the committed function
    bounds (mod_symbols.load_facts). The X-T4 2.12 bounds omit small
    pointer-only forwarders, such as the three-instruction
    vglib_gradient_release_forward at 0x124a448. Each such row stays unresolved
    with its located address, so one row cannot refuse the whole publication.
    """
    _, maps, _, _ = decomp_tools()
    references = {}
    bounds, moved = {}, []
    for name, row in list(value['symbols'].items()):
        if row.get('kind') != 'function' or row.get('other_ranges'):
            continue
        unit = row['unit']
        if unit not in bounds:
            bounds[unit] = maps.corpus_functions(entry, unit)
        # A sibling row (locators/xp4_sibling_symbols) names its reviewed XP4 reference.
        source = row.get('reference_firmware') or 'x70-110'
        reference_unit = row.get('reference_unit', 'main')
        key = source, reference_unit
        if key not in references:
            references[key] = maps.corpus_functions(registry.load(source), reference_unit)
        if not bounds[unit].get(row['address']):
            side = f"{entry['id']} {unit}"
        elif not references[key].get(row['reference_address']):
            side = f'{source} {reference_unit}'
        else:
            continue
        del value['symbols'][name]
        value['unresolved'][name] = (f"located {row['grade']} function {row['address']:#x} "
                                     f'is not an entry of the {side} function bounds')
        moved.append(name)
    return sorted(moved)


def publish_located(entry, values, diagnostic):
    """Merge located symbols into the declared symbol document; never write the mod target or memory facts.

    The declared document is the body's `mod-target-facts.json` when its target
    names one, matching a named refresh, and `facts.json` otherwise. The
    candidate must load as the body's symbol map (load_facts) before it
    replaces the document, so a published map is always one the mod tools accept.
    """
    require_located_only(entry)
    if not values or set(values) - set(LOCATED_ONLY_FACTS):
        raise ValueError('Located-only publication owns only: ' + ', '.join(LOCATED_ONLY_FACTS))
    _, maps, _, _ = decomp_tools()
    path = located_symbol_path(entry)
    expected = path.read_bytes()
    document = json.loads(expected)
    if document['firmware_sha256'] != entry['source']['sha256']:
        raise ValueError('Facts changed firmware identity during location')
    for name, current in values.items():
        old = document['facts'].get(name, {})
        if current['emulator_confirmed'] is False and old.get('value') == current['value']:
            current = dict(current, emulator_confirmed=old.get('emulator_confirmed', False))
        document['facts'][name] = current
    replacement = (json.dumps(document, indent=2)+'\n').encode()
    directory = BUILD/entry['id'];directory.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory) as temporary:
        candidate = Path(temporary)/'facts.json'
        candidate.write_bytes(replacement)
        try:
            rows, _ = maps.load_facts(candidate, entry)
        except stock_code.SymbolError as error:
            raise ValueError(f'Located symbols do not load as a symbol map: {error}') from error
    if diagnostic:
        (directory/'diagnostics.json').write_text(json.dumps(diagnostic, indent=2)+'\n')
    if not _replace_if_unchanged(path, expected, replacement):
        raise ValueError(f'{path.name} changed during located-only publication; rerun')
    return rows


def main(argv=None):
    from tools import corpus
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firmware',nargs='*')
    parser.add_argument('--all-exr2',action='store_true')
    parser.add_argument('--index',type=Path,default=corpus.INDEX)
    parser.add_argument('--resume-batch',type=Path,help='Import identity-checked completed results from a pre-cache batch')
    parser.add_argument('--cache',type=Path,default=BUILD/'cache',help='Incremental static result cache')
    parser.add_argument('--refresh-symbol',action='append',default=[],metavar='NAME',
                        help='Resolve only this symbol and merge it into the current mod-symbol fact; repeat as needed')
    parser.add_argument('--layout-only',action='append',metavar='FIELD',help='Recheck named layout fields without regenerating symbol or memory maps')
    parser.add_argument('--located-only',action='store_true',
                        help='EXR Processor Pro, X-Processor Pro and 4: publish located mod symbols only; no target is written (an X-Processor 4 target is then generated from them without this flag)')
    parser.add_argument('--jobs',type=int,default=1,metavar='N',
                        help='With --located-only: resolve symbol names in N worker processes (default 1, same result; each worker holds its own index, 2 to 3 GB)')
    parser.add_argument('--xp4-symbol-map',choices=XP4_SYMBOL_MAPS,default='located',
                        help="X-Processor 4: 'located' (default) names the located symbol document, so X70-located "
                             "rows feed the target; 'none' names no symbol map until reviewed XP4 rows exist")
    parser.add_argument('--xp4-card-sizing-from',type=Path,metavar='MANIFEST',
                        help='X-Processor 4: size the card regions from this XP4 build manifest.json plus '
                             '--xp4-card-margin instead of the template sizes; the target records the sizing')
    parser.add_argument('--xp4-card-evidence',metavar='KIND[,KIND]',
                        help='X-Processor 4: place both card regions, at 4 KiB pages, only in ranges whose recorded '
                             'evidence of unused memory includes every listed kind (camera-used, emulator-untouched); '
                             'evidence of use, not proof of free. Without it, generation never admits that evidence')
    parser.add_argument('--xp4-card-margin',type=int,metavar='PERCENT',
                        help='With --xp4-card-sizing-from: the stated margin over the measured use')
    parser.add_argument('--requirements-from',metavar='FIRMWARE',
                        help='With --located-only: reuse this body\'s published compiled requirements, with their provenance, instead of compiling (no X70 toolchain)')
    parser.add_argument('--complete-requirements',action='store_true',
                        help='Complete a projected borrowed mod_requirements value (layouts and owner maps) '
                             'from its pinned published source in the located symbol document; no target or symbol is written')
    parser.add_argument('--qualify',action='store_true',help='Observe a strict cold boot after static location')
    parser.add_argument('--camera-memory', action='store_true',
                        help='Refresh XP5 late-load memory from a reviewed camera declaration')
    parser.add_argument('--audit-placement',type=Path,metavar='CAPTURE',
                        help='Inspect a retained AArch64 capture using reviewed placement facts; never write a target')
    parser.add_argument('--instruction-limit',type=int,default=300_000_000)
    parser.add_argument('--snapshot-requirements',type=Path,help=argparse.SUPPRESS)
    parser.add_argument('--requirements-output',type=Path,help=argparse.SUPPRESS)
    args=parser.parse_args(argv)
    if args.complete_requirements:
        if (len(args.firmware) != 1 or args.all_exr2 or args.qualify or args.resume_batch
                or args.layout_only or args.located_only or args.refresh_symbol or args.audit_placement
                or args.camera_memory or args.requirements_from or args.snapshot_requirements
                or args.requirements_output):
            parser.error('--complete-requirements requires one firmware and cannot be combined with other modes')
        try:
            entry = registry.load(args.firmware[0])
            value = complete_requirements_file(located_symbol_path(entry))
        except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError,
                registry.RegistryError) as error:
            parser.exit(1, f'complete requirements: {error}\n')
        print(json.dumps(dict(firmware=entry['id'], layouts=len(value['layouts']),
                              required=[name for name in ('MENU_SETUP_NODE', 'MENU_SETUP_CHILDREN',
                                                           'MENU_SETUP_RECORDS', 'MENU_CALLBACK_ICONS',
                                                           'MENU_RESOURCE_0002F0')
                                        if name in value['layouts']])), flush=True)
        return 0
    if args.camera_memory:
        if (len(args.firmware) != 1 or args.all_exr2 or args.qualify or args.resume_batch
                or args.layout_only or args.located_only or args.refresh_symbol or args.audit_placement
                or args.requirements_from or args.snapshot_requirements or args.requirements_output):
            parser.error('--camera-memory requires one firmware and cannot be combined with other modes')
        try:
            entry = registry.load(args.firmware[0])
            memory = publish_camera_memory(entry)
        except (OSError, ValueError, KeyError, TypeError, registry.RegistryError) as error:
            parser.exit(1, f'camera memory: {error}\n')
        print(json.dumps(dict(firmware=entry['id'], mod_memory=memory)), flush=True)
        return 0
    if args.audit_placement:
        if (len(args.firmware)!=1 or args.all_exr2 or args.qualify or args.resume_batch
                or args.layout_only or args.located_only or args.refresh_symbol
                or args.requirements_from or args.snapshot_requirements
                or args.requirements_output):
            parser.error('--audit-placement requires one firmware and cannot be combined with generation or execution modes')
        from .locators.mod_placement64 import audit
        try:
            result=audit(registry.load(args.firmware[0]),args.audit_placement)
        except (OSError, ValueError, KeyError, TypeError, registry.RegistryError) as error:
            # Do not publish host paths from missing/invalid private inputs.
            print(json.dumps(dict(target_generated=False, error=type(error).__name__,
                                  reason='Placement audit input unavailable or invalid')),flush=True)
            return 2
        print(json.dumps(result,indent=2),flush=True)
        return 1  # Historical occupancy cannot qualify mod placement.
    if args.refresh_symbol:
        if (args.all_exr2 or args.qualify or args.resume_batch or args.layout_only
                or args.snapshot_requirements or args.located_only):
            parser.error('--refresh-symbol is a named static refresh and cannot be combined with batch, qualification, layout, or snapshot modes')
        if len(args.firmware)!=1:
            parser.error('--refresh-symbol requires exactly one firmware ID')
        firmware=args.firmware[0]
        entry=registry.load(firmware)
        index=corpus.open_index(args.index)
        located,diagnostics=locate_symbols(
            firmware,index,args.refresh_symbol,dict(symbols={},unresolved={}))
        result=publish_named_symbols(entry,args.refresh_symbol,located,index=index)
        projected=(publish_reference_menu_projection(index,located.get('symbols',{}).values())
                   if firmware!='x70-110' else [])
        print(json.dumps(dict(firmware=firmware,requested=sorted(set(args.refresh_symbol)),
                              symbols=result['symbols'],unresolved=result['unresolved'],
                              changed=result['changed'],attempts=result['attempts'],
                              reference_projection=projected,
                              diagnostics=diagnostics)),flush=True)
        return int(bool(result['unresolved']))
    if args.requirements_from and not args.located_only:
        parser.error('--requirements-from applies only to --located-only')
    if args.jobs<1:
        parser.error('--jobs must be at least 1')
    if args.jobs>1 and not args.located_only:
        parser.error('--jobs applies only to --located-only')
    if args.located_only:
        if (args.all_exr2 or args.qualify or args.resume_batch or args.layout_only
                or args.snapshot_requirements):
            parser.error('--located-only is a static symbol stage and cannot be combined with batch, qualification, layout, or snapshot modes')
        if not args.firmware:parser.error('--located-only requires firmware IDs')
        for fid in args.firmware:
            try:
                require_located_only(registry.load(fid))
            except ValueError as error:
                parser.error(str(error))
        needs=published_requirements(args.requirements_from) if args.requirements_from else requirements()
        index=corpus.open_index(args.index)
        incomplete=False
        for fid in args.firmware:
            entry,values,diagnostic=collect_located(fid,index,needs,jobs=args.jobs,index_path=args.index)
            rows=publish_located(entry,values,diagnostic)
            located=values['mod_symbols']['value']
            print(json.dumps(dict(firmware=fid,symbols=len(located['symbols']),
                unresolved=len(located['unresolved']),map_rows=len(rows))),flush=True)
            incomplete|=bool(located['unresolved'])
        return int(incomplete)
    if args.snapshot_requirements:
        if not args.requirements_output:parser.error('Snapshot worker requires an output path')
        needs=compile_requirements(json.loads(args.snapshot_requirements.read_text()))
        args.requirements_output.write_text(json.dumps(needs,indent=2)+'\n')
        return 0
    from .firmware_batches import latest_exr2
    ids=latest_exr2() if args.all_exr2 else args.firmware
    if not ids:parser.error('Specify firmware or --all-exr2')
    processors={}
    for fid in ids:
        try:
            processors[fid]=require_generated(registry.load(fid))
        except ValueError as error:
            parser.error(str(error))
    xp4=[fid for fid in ids if processors[fid]==XP4]
    if (args.xp4_card_sizing_from is None)!=(args.xp4_card_margin is None):
        parser.error('--xp4-card-sizing-from and --xp4-card-margin go together')
    if args.xp4_card_sizing_from and not xp4:
        parser.error('--xp4-card-sizing-from applies to X-Processor 4 firmware')
    card_sizing=None
    if args.xp4_card_sizing_from:
        try:
            card_sizing=measured_card_sizing(json.loads(args.xp4_card_sizing_from.read_text()),args.xp4_card_margin)
        except (OSError,ValueError,KeyError) as error:
            parser.error(f'--xp4-card-sizing-from: {error}')
    card_evidence=args.xp4_card_evidence.split(',') if args.xp4_card_evidence else None
    if card_evidence and not xp4:
        parser.error('--xp4-card-evidence applies to X-Processor 4 firmware')
    if card_evidence:
        from .locators.xp4_card_memory import EVIDENCE_KINDS
        if not set(card_evidence) <= set(EVIDENCE_KINDS):
            parser.error('--xp4-card-evidence kinds are ' + ', '.join(EVIDENCE_KINDS))
    if xp4 and (args.layout_only or args.qualify or args.resume_batch):
        parser.error('X-Processor 4 generation is static and reads the published located symbols; '
                     '--layout-only, --qualify and --resume-batch apply to EXR Processor II')
    for fid in xp4:
        if hand_qualified(fid):
            parser.error(f'{fid}: decomp/mods/targets/{fid}.json is hand-qualified; '
                         'generation never replaces a reviewed target')
    if xp4:
        index=corpus.open_index(args.index) if args.index.is_file() else None
        refused=False
        for fid in xp4:
            entry,values,diagnostic=collect_xp4(fid,index)
            fields=values['mod_layouts']['value']['fields'].values()
            summary=dict(firmware=fid,units=values['mod_units']['value']['selected'],
                layouts=sum(f['status']=='reviewed' for f in fields),
                card_memory=[[hex(r['address']),hex(r['size'])] for r in values['mod_memory']['value']['regions']])
            try:
                generated=publish_xp4(entry,values,diagnostic,symbol_map=args.xp4_symbol_map,
                                      card_sizing=card_sizing,card_evidence=card_evidence)
            except TargetRefused as error:
                print(json.dumps(dict(summary,refused=str(error))),flush=True)
                refused=True
                continue
            print(json.dumps(dict(summary,
                regions={r['name']:[r['address'],r['size']] for r in generated['card_regions']})),flush=True)
        ids=[fid for fid in ids if fid not in xp4]
        if not ids:return int(refused)
    if args.layout_only:
        if args.qualify or args.resume_batch:parser.error('--layout-only is a static field refresh')
        from .locators.corpus import Corpus
        index=corpus.open_index(args.index)
        incomplete=False
        for fid in ids:
            entry=registry.load(fid)
            document=json.loads((entry['_dir']/'facts.json').read_text())
            view=Corpus(fid,families=index,index_path=args.index)
            structures=refresh_layout_fields(view,document['facts']['mod_layouts']['value'],args.layout_only,
                                             index=index)
            path=BUILD/fid/'diagnostics.json'
            diagnostic=json.loads(path.read_text()) if path.is_file() else {}
            diagnostic['layout_refresh']=view.diagnostics
            current=dict(document['facts']['mod_layouts'],value=structures,
                         locator='mod_target.layouts',emulator_confirmed=False)
            publish(entry,dict(mod_layouts=current),diagnostic)
            fields={name:structures['fields'][name]['status'] for name in args.layout_only}
            print(json.dumps(dict(firmware=fid,fields=fields)),flush=True)
            incomplete |= any(status!='reviewed' for status in fields.values())
        stamp_requirements(ids)
        return int(incomplete)
    # Source projections must include semantic bindings discovered on every target.
    if 'x70-110' in ids:ids=[fid for fid in ids if fid!='x70-110']+['x70-110']
    needs=requirements()
    from . import mod_target_cache
    generation=mod_target_cache.index_generation(args.index)
    hashes=mod_target_cache.source_hashes(ROOT)
    if args.resume_batch:mod_target_cache.import_batch(args.resume_batch,args.cache,args.index)
    index=mod_target_cache.LazyIndex(lambda:corpus.open_index(args.index))
    located=[]
    for fid in ids:
        inputs=mod_target_cache.inputs_for(fid,generation,hashes=hashes)
        cache=mod_target_cache.ResultCache(args.cache,inputs,
            validate=mod_target_cache.InputGuard(ROOT,inputs,args.index))
        entry,values,diagnostic=mod_target_cache.collect(fid,index,needs,cache)
        publish(entry,values,diagnostic)
        if args.qualify:located.append((entry,values,diagnostic))
        print(json.dumps(dict(firmware=fid,symbols=len(values['mod_symbols']['value']['symbols']),
            unresolved=len(values['mod_symbols']['value']['unresolved']),
            layouts=sum(f['status']=='reviewed' for f in values['mod_layouts']['value']['fields'].values()),
            ram=values['mod_memory']['emulator_confirmed'])),flush=True)
    stamp_requirements(ids)
    del index
    if args.qualify:
        import asyncio
        from .mod_memory import qualify
        for entry,values,diagnostic in located:
            if values['mod_memory']['emulator_confirmed']=='strict':continue
            output=Path(tempfile.mkdtemp(prefix='memory-',dir=BUILD/entry['id']))
            run=asyncio.run(qualify(entry['id'],values,output,args.index,args.instruction_limit))
            publish(entry,{'mod_memory':values['mod_memory']},{})
            print(json.dumps(dict(firmware=entry['id'],failure=run['failure'],output=str(output))),flush=True)
            if run['failure']:return 1
    return 0


if __name__=='__main__':raise SystemExit(main())
