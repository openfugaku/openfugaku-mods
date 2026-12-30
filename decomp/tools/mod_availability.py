"""Resolve complete mods against target symbols, hooks, layouts and libraries.

A library owns each shared hook once; every dependent mod receives its failures.
Availability never projects a mod's sources or selects behavior by body name.
"""
from collections import defaultdict
import copy
from pathlib import Path
import shlex

from decomp.tools import mod_entry
from decomp.tools import stock_code
from tools import stock_facts


def retained_undefined(path, discarded):
    """Undefined relocations in input sections retained by the diagnostic link."""
    from decomp.tools.mod_elf import load_elf
    return retained_names(path, undefined_by_section(load_elf(path.read_bytes())), discarded)


def linked_decisions(inputs, diagnostic_objects, diagnostic_bytes, discarded, *,
                     target, stocks, symbols, rows, aliases, defined, linker_names,
                     compiler_symbols, framework_paths, consumers, resolved, checked,
                     api, object_summary, native_reader=None, native_rows=None, retained_references=None,
                     resource_generated=None):
    """Qualify retained references and hooks using the actual diagnostic link.

    Both builders supply the per-phase runner facts for ownership and the
    combined runner's linked objects for reachability and resource proofs.
    This step never compiles, links, or decides whether an output is current.
    """
    from decomp.tools import mod_port

    if native_reader is None:
        native_reader = stock_code.reader([(stock["base"], stock["data"]) for stock in stocks])
    hook_symbols = dict(symbols)
    hook_symbols.update({name: symbols[stock] for name, stock in aliases.items() if stock in symbols})
    hook_rows = with_aliases(rows, aliases) if rows is not None else None
    failures=defaultdict(list);sites=defaultdict(set)
    bitmap_variant_proof=None
    bitmap_admission_proof=None
    bitmap_variant_error=None
    has_resources=any(owner == 'lib-resources' for owner,_ in diagnostic_objects)
    policies=[stock_facts.registered_ledger_file(mod_port.maps.registry.load(target['firmware']), name)
              for name in ('bitmap-variant-admission.policy.json','bitmap-admission-sites.policy.json')
              if has_resources]
    variant_hooks=any(hook.get('mod')=='lib-resources' and
                      hook['name'].startswith('x70_bitmap_variants_admit_')
                      for _,_,_,hooks in inputs for hook in hooks)
    if has_resources and (any(policy.is_file() for policy in policies) or variant_hooks):
        try:
            diagnostic_elf=api.read_elf(diagnostic_bytes)
            section=diagnostic_elf['sections'].get('.x70mod.hooks',dict(address=api.HOOKS_BASE,data=b''))
            strings=diagnostic_elf['sections'].get('.x70mod.strings',dict(address=api.HOOKS_BASE,data=b''))
            owners=[(owner,object_summary(path)['sizes'].get('.x70mod.hooks',0))
                    for owner,path in diagnostic_objects]
            diagnostic_records=api.parse_records((section['address'],section['data']),
                                                 (strings['address'],strings['data']),owners)
            bitmap_variant_proof=mod_port.verify_bitmap_variant_records(
                diagnostic_records,diagnostic_objects,target,diagnostic_elf,generated=resource_generated)
            bitmap_admission_proof=mod_port.verify_bitmap_admission_records(
                diagnostic_records,diagnostic_objects,target,diagnostic_elf,generated=resource_generated)
        except (api.ModError,stock_code.SymbolError,ValueError) as error:
            bitmap_variant_error=str(error)
            for uid in consumers.get('lib-resources',set()):
                failures[uid].append(dict(kind='hook',owner='lib-resources',message=bitmap_variant_error))
    lr=rr=None;native_hook_rows=None
    catalog_policy=None
    film_policy=None
    image_size_policy=None
    hdmi_policy=None
    menu_return_policy=None
    photometry_policy=None
    af_bl_policy=None
    if rows is not None:
        lr=stock_code.reader(mod_port.maps.registry.regions(mod_port.maps.registry.load('x70-110')))
        rr=stock_code.reader([(s['base'],s['data']) for s in stocks])
        from decomp.tools import mod_catalog
        catalog_policy=mod_catalog.bound_policy(target,rows)
        from decomp.tools import mod_menu_read_return
        menu_return_policy=mod_menu_read_return.site_policy(target,rows)
        from decomp.tools import mod_film
        film_policy=mod_film.site_policy(target,rows)
        from decomp.tools import mod_image_size
        image_size_policy=mod_image_size.site_policy(target,rows)
        from decomp.tools import mod_hdmi
        hdmi_policy=mod_hdmi.site_policy(target,rows)
        from decomp.tools import mod_drive
        drive_policy=mod_drive.site_policy(target,rows)
        from decomp.tools import mod_photometry
        photometry_policy=mod_photometry.site_policy(target,rows)
        from decomp.tools import mod_af_bl
        af_bl_policy=mod_af_bl.site_policy(target,rows)
    retained_references = retained_references or retained_undefined
    for object_id,uids,needs,hooks in inputs:
        if object_id not in framework_paths:needs=retained_references(Path(object_id),discarded)
        evidence,missing=stock_references(needs,hooks,defined,linker_names,compiler_symbols,
                                          aliases,symbols,rows)
        for uid in uids:resolved[uid].update(evidence)
        for uid in uids:
            failures[uid] += [dict(kind='symbol',owner=Path(object_id).parent.name,symbol=n,message='Stock or library symbol unavailable: '+n) for n in missing]
        for ordinal,hook in enumerate(hooks):
            try:
                from decomp.tools import mod_bitmap_admission
                admission_hook = (hook.get('mod') == 'lib-resources' and
                                  hook['name'] in mod_bitmap_admission.ADMISSION_HOOKS and
                                  hook['name'] != 'x70_bitmap_variants_admit')
                if admission_hook and (bitmap_admission_proof is not None or
                                       bitmap_variant_error is not None):
                    if bitmap_variant_error is not None:
                        continue
                    selected=next((item for item in bitmap_admission_proof['hooks']
                                   if item['name']==hook['name']),None)
                    if selected is None:
                        raise stock_code.SymbolError('Bitmap admission hook absent from linked proof')
                    for uid in uids:checked.setdefault(uid,[]).append(hook['name'])
                    sites[selected['address']].add((object_id,ordinal,tuple(sorted(uids))))
                    continue
                if (hook.get('mod') == 'lib-resources' and
                        hook['name'].startswith('x70_bitmap_variants_admit_') and
                        (bitmap_variant_proof is not None or bitmap_variant_error is not None)):
                    if bitmap_variant_error is not None:
                        continue
                    selected=next((item for item in bitmap_variant_proof['variants']
                                   if item['name']==hook['name']),None)
                    if selected is None:
                        raise stock_code.SymbolError('Bitmap variant hook absent from linked proof')
                    for uid in uids:checked.setdefault(uid,[]).append(hook['name'])
                    sites[selected['address']].add((object_id,ordinal,tuple(sorted(uids))))
                    continue
                if rows is None and hook['kind']==8:
                    if native_rows is None:
                        _,_,native_rows,_=mod_port.load_target(target['name'])
                    if native_hook_rows is None:native_hook_rows=with_aliases(native_rows,aliases)
                    check=mod_port.verify_hook(hook,native_hook_rows,native_reader,native_reader,
                                               target_firmware=target['firmware'])
                elif rows is None:
                    check=native_hook(hook,hook_symbols,stocks,api)
                else:
                    site_policy=(film_policy if hook.get('mod')=='lib-films/picker' else
                                 image_size_policy if hook.get('mod')=='lib-menu-stock-choices/image-size-xt3'
                                 and hook.get('name')=='shape_image_size_current' else
                                 hdmi_policy if hook.get('mod')=='lib-screen/exr2/panel-mirror' else
                                 drive_policy if str(hook.get('mod')).startswith('lib-drive-modes') else
                                 menu_return_policy if hook.get('mod')=='lib-menu' else
                                 photometry_policy if hook.get('mod')=='lib-exposure/exr2/added-photometry' else
                                 af_bl_policy if str(hook.get('mod')).startswith('lib-focus/exr2/') else None)
                    check=mod_port.verify_hook(hook,hook_rows,lr,rr,target_firmware=target['firmware'],word_policy=(
                        catalog_policy if hook.get('mod')=='lib-resources/catalog' else None),
                        site_policy=site_policy)
                for uid in uids:checked.setdefault(uid,[]).append(hook['name'])
                if check is not None:sites[check['address']].add((object_id,ordinal,tuple(sorted(uids))))
            except (api.ModError,stock_code.SymbolError,ValueError) as error:
                for uid in uids:failures[uid].append(dict(kind='hook',hook=hook['name'],message=str(error)))
    for address,entries in sites.items():
        if len(entries)>1:
            uids={uid for _,_,consumers in entries for uid in consumers}
            for uid in uids:failures[uid].append(dict(kind='hook',message=f'Multiple mods write stock word {address:#x}',mods=sorted(uids)))
    return failures, native_rows


def availability_report(items, disabled, resolved, checked, api):
    """Record why each requested mod is available or refused in request order."""
    return [dict(name=name, available=name not in disabled,
                 status="unavailable" if name in disabled else "available",
                 reasons=disabled.get(name, []), description=item["meta"].get("description", ""),
                 sources={str(p.relative_to(item["directory"])): api.sha256(p.read_bytes())
                          for p in item["sources"]},
                 stock_symbols=dict(sorted(resolved[name].items())),
                 hooks=sorted(set(checked.get(name, []))))
            for item in items for name in (item["name"],)]


def _library_closures(items, libraries):
    """resolve_libs records each mod's ordered transitive closure, including the compiler runtime."""
    by_name = {library["name"]: library for library in libraries}
    for item in items:
        yield item, [by_name[name] for name in item["lib_includes"]]


def _declaration_groups(items, target, api):
    """Resolve one selection together. Split failures to attribute incomplete graphs per mod."""
    if not items:
        return
    probes = [copy.deepcopy(item) for item in items]
    try:
        libraries = api.resolve_libs(probes, target=target)
    except api.TargetLibraryError as error:
        if len(items) == 1:
            yield probes[0], error.libraries, error.reasons
        else:
            middle = len(items) // 2
            yield from _declaration_groups(items[:middle], target, api)
            yield from _declaration_groups(items[middle:], target, api)
        return
    for probe, dependencies in _library_closures(probes, libraries):
        yield probe, dependencies, []


def declared_requirements(items, target, symbols, rows, fields, api, *, library_target=None):
    """Check declared inputs without compiling incomplete library graphs.

    The driver may request diagnostic objects for the returned incomplete
    closures. The requirements and recorded symbol evidence are the same
    whether the driver schedules them directly or through Ninja.
    """
    from decomp.tools import mod_layout

    library_target = target if library_target is None else library_target
    disabled, resolved, incomplete = {}, {}, {}
    for probe, libraries, selection_reasons in _declaration_groups(items, library_target, api):
        uid = probe["name"]
        dependencies = [probe, *libraries]
        declared = {name for dep in dependencies for name in dep["meta"].get("symbols", [])}
        declared.update(stock for lib in libraries for stock in lib["aliases"].values())
        declared.update(fields[field]["base_symbol"] for dep in dependencies
                        for field in dep["meta"].get("layout_fields", [])
                        if field in fields and fields[field].get("base_symbol"))
        resolved[uid] = symbol_evidence(declared, symbols, rows)
        _, errors = mod_layout.requirements(dependencies, fields)
        reasons = selection_reasons + [reason for dep in dependencies
                                       for reason in api.target_incompatibilities(dep, target)]
        reasons += [dict(kind="layout", message=error) for error in errors]
        reasons += [dict(kind="symbol", owner=dep["name"], symbol=name,
                         message=f"{dep['name']}: required stock symbol unavailable: {name}")
                    for dep in dependencies for name in dep["meta"].get("symbols", [])
                    if name not in symbols]
        reasons += [dict(kind="symbol", owner=lib["name"], symbol=stock,
                         message=f"{lib['name']}: alias {name} requires stock symbol {stock}")
                    for lib in libraries for name, stock in lib["aliases"].items() if stock not in symbols]
        if selection_reasons:
            incomplete[uid] = libraries
        if reasons:
            disabled[uid] = reasons
    return disabled, resolved, incomplete


def prune_required_mods(items, disabled, target, api):
    """Propagate refusals through the dependency-ordered requested mods."""
    names = {item["name"] for item in items}
    for item in items:
        uid = item["name"]
        missing = set(api.mod_dependencies(item["meta"], uid, target.get("name"))) - (names - disabled.keys())
        if uid not in disabled and missing:
            disabled[uid] = [dict(kind="mod", message="Required mod unavailable: " + name)
                             for name in sorted(missing)]
    return [item for item in items if item["name"] not in disabled]


def stock_references(needs, hooks, defined, linker_names, compiler_symbols, aliases, symbols, rows):
    """Report the stock symbols a retained object needs and those it cannot resolve."""
    referenced = needs - defined - linker_names
    stock_needs = {aliases.get(name, name) for name in referenced}
    stock_needs.update(hook["name"] for hook in hooks if hook["kind"] == 4)
    missing = sorted(name for name in referenced
                     if aliases.get(name, name) not in symbols and name not in compiler_symbols)
    return symbol_evidence(stock_needs, symbols, rows), missing


def drop_defined_symbol_reasons(disabled, defined):
    """A symbol any selected object defines cannot be unavailable from stock.

    An incomplete library's diagnostic link sees only library objects, so it
    cannot tell a mod-owned definition from a missing stock symbol.
    """
    for uid, reasons in disabled.items():
        kept = [reason for reason in reasons
                if reason.get('kind') != 'symbol' or reason.get('symbol') not in defined]
        if len(kept) != len(reasons):
            disabled[uid] = kept
    return disabled


def undefined_by_section(elf):
    """Required names by input section, before the linker garbage collects it."""
    needs=defaultdict(set)
    for relocations in elf.iter_sections():
        if relocations['sh_type'] not in ('SHT_REL','SHT_RELA'):continue
        section=elf.get_section(relocations['sh_info'])
        if not section['sh_flags']&2 and not section.name.startswith('.x70mod.'):continue
        for relocation in relocations.iter_relocations():
            symbol=elf.get_symbol(relocation['r_info_sym'])
            if symbol['st_shndx']=='SHN_UNDEF' and symbol.name and symbol['st_info']['bind']!='STB_WEAK':
                needs[section.name].add(symbol.name)
    return {section: sorted(names) for section, names in needs.items()}


def gc_retained_undefined(paths, roots, keep):
    """Undefined names each object's input sections need once a --gc-sections
    link keeps only what `roots` (symbol names) and sections matching `keep`
    (fnmatch patterns) reach, following local and global references."""
    from fnmatch import fnmatchcase
    from decomp.tools.mod_elf import load_elf
    edges, globals_, nodes = {}, {}, []
    for path in paths:
        elf = load_elf(Path(path).read_bytes())
        symbols = elf.get_section_by_name('.symtab')
        for index, section in enumerate(elf.iter_sections()):
            node = (str(path), index)
            if section['sh_flags'] & 2 or section.name.startswith('.x70mod.'):
                nodes.append((node, section.name))
        for symbol in symbols.iter_symbols() if symbols else ():
            if (symbol.name and symbol['st_shndx'] != 'SHN_UNDEF'
                    and symbol['st_info']['bind'] in ('STB_GLOBAL', 'STB_WEAK')):
                index = symbol['st_shndx']
                globals_.setdefault(symbol.name, (str(path), index) if isinstance(index, int) else None)
        for relocations in elf.iter_sections():
            if relocations['sh_type'] not in ('SHT_REL', 'SHT_RELA'):
                continue
            targets = edges.setdefault((str(path), relocations['sh_info']), [set(), set()])
            table = elf.get_section(relocations['sh_link'])
            for relocation in relocations.iter_relocations():
                symbol = table.get_symbol(relocation['r_info_sym'])
                if symbol['st_shndx'] == 'SHN_UNDEF':
                    if symbol.name and symbol['st_info']['bind'] != 'STB_WEAK':
                        targets[1].add(symbol.name)
                elif isinstance(symbol['st_shndx'], int):
                    if symbol['st_info']['bind'] == 'STB_LOCAL':
                        targets[0].add((str(path), symbol['st_shndx']))
                    else:
                        targets[1].add(symbol.name)
    pending = [node for node, name in nodes if any(fnmatchcase(name, pattern) for pattern in keep)]
    pending += [globals_[name] for name in roots if globals_.get(name) is not None]
    seen, needs = set(), defaultdict(set)
    while pending:
        node = pending.pop()
        if node in seen:
            continue
        seen.add(node)
        local, names = edges.get(node, (set(), set()))
        pending.extend(local)
        for name in names:
            if name in globals_:
                if globals_[name] is not None:
                    pending.append(globals_[name])
            else:
                needs[node[0]].add(name)
    return {str(path): needs.get(str(path), set()) for path in paths}


def retained_names(path, sections, discarded):
    object_path = str(path.resolve())
    return {name for section, names in sections.items()
            if (object_path, section) not in discarded for name in names}


    return reasons


def symbol_evidence(names,symbols,rows):
    """Record resolved grades without making a grade an acceptance gate."""
    return {name:dict(address=f'0x{symbols[name]:08x}',
                      unit=rows[name]['other_unit'] if rows is not None else 'main',
                      grade=rows[name]['tier'] if rows is not None else 'identical')
            for name in names if name in symbols}

def with_aliases(rows,aliases):
    from decomp.tools.mod_symbols import SymbolRows
    return SymbolRows(rows, aliases)


def toolchain_archive(api):
    root=str(Path(__file__).resolve().parents[2])
    from decomp.tools.build_toolchain import arm_runtime_archive
    try:return arm_runtime_archive()
    except RuntimeError as error:raise api.ModError(str(error)) from error


def toolchain_symbols(api):
    """The verified mod runtime supplies arithmetic helpers on every body."""
    archive=toolchain_archive(api)
    if archive is None:return set()
    nm=api.build.LD[:-2]+'nm'
    output=api.build.in_toolchain([shlex.join([nm,'-g','--defined-only',str(archive)])]).decode()
    return {parts[-1] for line in output.splitlines() if len(parts:=line.split())>=3}


def ownership(mods, libraries):
    """Attribute one physical library object to every consuming mod."""
    result=defaultdict(set);consumers=defaultdict(set)
    for item, dependencies in _library_closures(mods, libraries):
        for dependency in [item, *dependencies]:
            owner=dependency['name'];consumers[owner].add(item['name'])
            for source in dependency['sources']:
                result[(owner,str(source.relative_to(dependency['directory'])))].add(item['name'])
            for source in dependency.get('assets',{}).get('outputs',{}):
                if str(source).endswith(('.c','.S')):
                    result[(owner,'gen/'+str(source))].add(item['name'])
    return result,consumers


def native_hook(hook,symbols,stocks,api):
    kind=hook['kind']
    if kind in api.TABLE_KINDS:return None
    if kind==4:
        if hook['name'] not in symbols:raise api.ModError('Override symbol unavailable: '+hook['name'])
        return dict(address=symbols[hook['name']])
    if hook['site']:
        name,offset=hook['site']
        if name not in symbols:raise api.ModError('Hook symbol unavailable: '+name)
        address=symbols[name]+offset
    else:address=hook['address']
    if kind == mod_entry.ENTRY_KIND:
        return mod_entry.arm32_site(hook, address, api.word_reader(stocks))
    old=api.word_reader(stocks)(address)
    expected=hook['expected']
    if hook['expected_symbol']:
        name,offset=hook['expected_symbol']
        if name not in symbols:raise api.ModError('Hook expectation symbol unavailable: '+name)
        expected=symbols[name]+offset
    if kind in (3,5) or kind in (1,2) and expected:
        if old!=expected:raise api.ModError(f'Hook stock word differs at {address:#x}: {old:#x} != {expected:#x}')
    if kind in (1,2):
        branch=api.decode_branch(old,address)
        if not branch or branch['link']!=(kind==1):raise api.ModError(f'Hook branch kind differs at {address:#x}')
    return dict(address=address)
