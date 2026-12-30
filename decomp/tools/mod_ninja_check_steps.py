"""Bounded metadata and proof actions for noninstallable ARM32 checks."""
from pathlib import Path
import sys
import tempfile

from decomp.tools import mod, mod_availability, mod_layout, mod_ninja, mod_ninja_steps, mod_port
from decomp.tools import stock_code
from decomp.tools.mod_ninja_check import Request, requested_items, selection
from decomp.tools.mod_ninja_link import write_link_symbols
from decomp.tools.ninja_artifacts import replace_verified_tree
from decomp.tools.ninja_graph import write_if_changed


def inputs(recipe, checked):
    data = mod_ninja.read(recipe)
    request = Request.from_record(data['request'])
    selected = mod_ninja.read(data['selection']) if data['selection'] is not None else None
    items, libraries = selection(request, checked['target'], active=selected['active'] if selected else None)
    mod_ninja_steps.attach_asset_metadata(data['assets'], [*libraries, *items])
    return data, request, items, libraries


def compile_report(out, recipe, checked_file, object_plan):
    checked = mod_ninja.read(checked_file)
    _, _, items, libraries = inputs(recipe, checked)
    required, errors = mod_layout.requirements([*libraries, *items], checked['fields'])
    layout = dict(checked['layout'], required_fields=required, errors=errors)
    objects = mod_ninja.read(object_plan)
    failed, diagnostics = [], []
    for obj in objects:
        if 'status' not in obj:
            # Availability's native object and fact edges already succeeded.
            continue
        status = Path(obj['status']).read_text()
        if status not in ('ok\n', 'error\n'):
            raise mod.ModError('Invalid native compiler status: ' + obj['status'])
        text = Path(obj['diagnostics']).read_text(errors='replace')
        diagnostics.append(text)
        if status == 'error\n':
            failed.append(obj['owner'])
        if removed := obj.get('inspection_removed'):
            from decomp.tools.mod_ninja_inspection import omitted_calls

            if names := omitted_calls(text, Path(removed)):
                failed.append('inspection omitted required API declarations: ' + ', '.join(names))
    mod_ninja.write(out, dict(compile_ok=not failed, target_layout=layout,
        compile_error='compile failed; see Ninja diagnostics' if failed else None,
        compile_diagnostics='\n'.join(diagnostics), failures=failed))


def rows_for(checked):
    if 'rows' in checked:
        return checked['rows'], checked['all_rows']
    firmware = mod_port.maps.registry.load(checked['target']['firmware'])
    rows = mod_port.maps.MatchingSymbolRows(firmware, checked['symbols'])
    return rows, rows


def analyze(out, recipe, checked_file, state_file, object_plan, script, assignments):
    checked, state = map(mod_ninja.read, (checked_file, state_file))
    data, request, items, libraries = inputs(recipe, checked)
    target, layout = checked['target'], state['target_layout']
    report = dict(schema=1, mode='check', check_build_mode=request.mode, target=request.target,
                  firmware_sha256=target['firmware_sha256'], target_layout=layout)
    provides = {}
    if not state['compile_ok']:
        report.update(compile_error=state['compile_error'], symbol_coverage_available=False,
            compile_diagnostics=state['compile_diagnostics'], required_symbols=[], resolved_symbols=[],
            hooks=[], hook_failures=[], unresolved={}, region=None, ok=False,
            limits='No objects: symbol/hook coverage unavailable; compilation requirements failed.')
        text = ''
    else:
        objects = mod_ninja_steps.entries(object_plan)
        object_paths = mod_ninja_steps.paths(objects)
        defined = mod.defined_symbols(mod_ninja_steps.summaries(objects))
        undefined = {name for obj in objects for name in obj['needs']}
        hooks = [dict(hook, mod=obj['owner']) for obj in objects for hook in obj['hooks']]
        aliases = {name: symbol for library in libraries for name, symbol in library['aliases'].items()}
        rows, all_rows = rows_for(checked)
        rows = mod_availability.with_aliases(rows, aliases)
        compiler = set(checked['compiler_symbols'])
        events = [library['meta'] for library in libraries]
        required = (undefined - defined.keys() - mod_ninja_steps.linker_symbols(events)) | {
            hook['name'] for hook in hooks if hook['kind'] == 4}
        needs = {aliases.get(name, name) for name in required}
        deferred = needs & compiler
        missing = {name: mod_port.unresolved_reason(name, all_rows) for name in sorted(needs - deferred)
                   if name not in rows or name.startswith('__aeabi_')}
        stocks = mod_ninja_steps.target_stocks(checked)
        left = stock_code.reader(mod_port.maps.registry.regions(mod_port.maps.registry.load('x70-110')))
        right = stock_code.reader([(stock['base'], stock['data']) for stock in stocks])
        from decomp.tools import mod_catalog
        from decomp.tools import mod_film
        from decomp.tools import mod_hdmi
        from decomp.tools import mod_image_size
        from decomp.tools import mod_menu_read_return
        from decomp.tools import mod_af_bl
        from decomp.tools import mod_photometry

        policies = dict(catalog=mod_catalog.bound_policy(target, rows), film=mod_film.site_policy(target, rows),
            image_size=mod_image_size.site_policy(target, rows), hdmi=mod_hdmi.site_policy(target, rows),
            menu=mod_menu_read_return.site_policy(target, rows),
            af_bl=mod_af_bl.site_policy(target, rows),
            photometry=mod_photometry.site_policy(target, rows))
        generated = Path(data['resources']) if data['resources'] else None
        variants = mod_port._bitmap_variant_inputs(object_paths, target, generated)
        admission = mod_port._bitmap_admission_inputs(object_paths, target, generated)
        delayed = set(variants['names'] if variants else ()) | set(admission['names'] if admission else ())
        verified, failures = [], []
        for hook in hooks:
            try:
                if hook['name'] in delayed:
                    continue
                policy = (policies['film'] if hook['mod'] == 'lib-films/picker' else
                    policies['image_size'] if hook['mod'] == 'lib-menu-stock-choices/image-size-xt3'
                    and hook['name'] == 'shape_image_size_current' else
                    policies['hdmi'] if hook['mod'] == 'lib-screen/exr2/panel-mirror' else
                    policies['menu'] if hook['mod'] == 'lib-menu' else
                    policies['af_bl'] if str(hook['mod']).startswith('lib-focus/exr2/') else
                    policies['photometry'] if hook['mod'] == 'lib-exposure/exr2/added-photometry' else None)
                result = mod_port.verify_hook(hook, rows, left, right, target_firmware=target['firmware'],
                    word_policy=policies['catalog'] if hook['mod'] == 'lib-resources/catalog' else None,
                    site_policy=policy)
                if result:
                    verified.append(dict(result, mod=hook['mod']))
            except (stock_code.SymbolError, mod.ModError, ValueError) as error:
                failures.append(dict(mod=hook['mod'], name=hook['name'], error=str(error)))
        report.update(symbol_map_sha256=checked.get('stock_symbol_map', {}).get('sha256'),
            mods=[item['name'] for item in requested_items(request.specs, request.target)],
            unresolved=missing, hook_failures=failures, hooks=verified,
            required_symbols=sorted(needs - deferred), resolved_symbols=sorted((needs - deferred) & rows.keys()),
            libgcc_symbols=sorted(deferred), diagnostic_link_address='0x02000000', region=None,
            stock_units=target.get('stock_units', ['main']),
            limits='Static link/stock-word checks only. No region/BSS, ABI, object layout, '
                   'camera behavior, runtime or SD-boot validation.')
        symbols = {name: int(row['other_address'], 0) for name, row in rows.items()}
        provides = {name: address for name, address in symbols.items() if name not in defined
                    and name not in compiler and not name.startswith('__aeabi_')}
        for name in required & aliases.keys():
            if aliases[name] in symbols:
                provides[name] = symbols[aliases[name]]
        text = mod.linker_script(0x02000000, 0x200000, object_paths, provides,
            runtime=request.mode == 'runtime', events=events,
            facts=[obj['facts'] for obj in objects])
        referenced = {name for obj in objects for name in obj['facts']['undefined']}
        provides = {name: address for name, address in provides.items() if name in referenced}
    report['build_mode'] = request.build_mode
    if data['selection'] is not None:
        available = mod_ninja.read(data['selection'])
        report['availability'] = mod_availability.availability_report(requested_items(request.specs, request.target),
            available['disabled'], available['evidence'], available['hooks'], mod)
    can_link = state['compile_ok'] and not report['unresolved'] and not report['hook_failures'] and not layout['errors']
    write_if_changed(script, text)
    write_link_symbols(assignments, provides)
    mod_ninja.write(out, dict(report=report, can_link=can_link))


def report(out, recipe, checked_file, state_file, object_plan, analysis_file, script, linked, verified_tree):
    checked, analysis = map(mod_ninja.read, (checked_file, analysis_file))
    data, request, items, libraries = inputs(recipe, checked)
    result = analysis['report']
    payload = None
    if analysis['can_link']:
        status, _, diagnostics = (linked / 'diagnostics.txt').read_text(errors='replace').partition('\n')
        if status == 'error':
            result['link_error'] = 'link failed:\n' + diagnostics
        elif status != 'ok':
            raise mod.ModError('Invalid check linker status')
        else:
            try:
                objects = mod_ninja_steps.entries(object_plan)
                mod_ninja_steps.verify_packages(items, libraries, objects, checked)
                object_paths = mod_ninja_steps.paths(objects)
                summaries = mod_ninja_steps.summaries(objects)
                defined = mod.defined_symbols(summaries)
                aliases = {name: symbol for library in libraries for name, symbol in library['aliases'].items()}
                target, stocks = checked['target'], mod_ninja_steps.target_stocks(checked)
                rows, _ = rows_for(checked)
                rows = mod_availability.with_aliases(rows, aliases)
                symbols = {name: int(row['other_address'], 0) for name, row in rows.items()}
                payload = (linked / 'mods.elf').read_bytes()
                elf = mod.read_elf(payload)
                records = mod_ninja_steps.linked_records(elf, objects)
                generated = Path(data['resources']) if data['resources'] else None
                variant_proof = mod_port.verify_records(records, object_paths, target, stocks,
                    aliases=aliases, elf=elf, resource_generated=generated)
                if variant_proof is not None:
                    result['hooks'].extend(dict(mod='lib-resources', **row) for row in variant_proof['variants'])
                if admission := mod_port._bitmap_admission_inputs(object_paths, target, generated):
                    result['hooks'].extend(dict(mod='lib-resources', name=row['name'], address=row['address'],
                        expected_word=row['expected']) for row in admission['plan']['hooks'])
                sizes = {name: summary['sizes']['.text.' + name] for _, _, summary in summaries
                         for name in summary['defined'] if '.text.' + name in summary['sizes']}
                overrides = mod.plan_overrides(records, defined, symbols, {}, sizes, 'check', False)
                mod.check_stock_names(defined, symbols, {record['name'] for record in records if record['kind'] == 4},
                                      mod.local_definitions([*libraries, *items]))
                mod.plan_words(records, overrides, mod.word_reader(stocks), mod.symbolizer(symbols, stocks))
                payload = mod.canonical_call_records(payload, records)
                result['link_ok'] = True
            except (ValueError, mod.ModError, stock_code.SymbolError) as error:
                result['link_error'] = str(error)
                payload = None
    result['ok'] = not result['unresolved'] and not result['hook_failures'] and result.get('link_ok', False)
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        stage = Path(temporary)
        if payload is not None:
            (stage / 'check.elf').write_bytes(payload)
            (stage / 'check.ld').write_text(script.read_text())
        mod_ninja.write(stage / 'check.json', result)
        names = sorted(path.name for path in stage.iterdir())
        replace_verified_tree(stage, verified_tree)
        mod_ninja.write(out, names)


if __name__ == '__main__':
    try:
        actions = dict(compile=compile_report, analyze=analyze, report=report)
        actions[sys.argv[1]](*map(Path, sys.argv[2:]))
    except (OSError, ValueError, mod.ModError) as error:
        sys.exit('ARM32 Ninja check: ' + str(error))
