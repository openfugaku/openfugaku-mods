"""FujiMod mod/body cells: unavailable mods remain unavailable failures."""
from tools.walkthroughs.card_json import card_json
from copy import deepcopy
import json
from .execution import QUALIFYING, checked as strict_execution


def library_names(manifest):
    """The manifest's linked libraries: its `libs` rows, and on an A7 card image (XP4, XPP) the `lib-` rows its
    `mods` list carries in their place."""
    names = {item['name'] for item in manifest.get('libs', [])}
    names.update(item['name'].removeprefix('lib-') for item in manifest['mods'] if item['name'].startswith('lib-'))
    return names


def availability(manifest):
    compiled = {m['name'] for m in manifest['mods']}
    libraries = library_names(manifest)
    for mod in manifest['mods']:
        if 'library_closure' in mod:
            closure = mod['library_closure']
            if (not isinstance(closure, list) or any(not isinstance(name, str) for name in closure)
                    or len(closure) != len(set(closure)) or not set(closure) <= libraries
                    or mod.get('libs') and not closure):
                raise ValueError('Invalid resolved mod library closure')
    result = {}
    for row in manifest['availability']:
        if (not isinstance(row, dict) or not isinstance(row.get('name'), str) or not row['name']
                or row['name'] in result or type(row.get('available')) is not bool
                or row.get('status') != ('available' if row['available'] else 'unavailable')
                or not isinstance(row.get('reasons'), list)):
            raise ValueError('Invalid builder mod availability decision')
        if (row['available'] and row['reasons'] or not row['available'] and not row['reasons']
                or any(not isinstance(r, dict) or not isinstance(r.get('message'), str)
                       or not r['message'] for r in row['reasons'])):
            raise ValueError('Unavailable mods require the build reasons')
        result[row['name']] = deepcopy(row)
    if {name for name,row in result.items() if row['available']} != compiled:
        raise ValueError('Compiled mods differ from availability decisions')
    return result


def unavailable(manifest, component):
    row = availability(manifest).get(component)
    return [row] if row and not row['available'] else []


def reason(decisions):
    return '; '.join(f['name']+': '+r['message'] for f in decisions for r in f['reasons'])


def write_unavailable(output, name, item, decisions, *, performance=None, mode='integration'):
    return _write_unexecuted(output, name, item, reason(decisions), grade='unavailable', stage='availability',
                             availability=deepcopy(decisions), performance=performance, mode=mode)


def write_not_run(output, name, item, why, *, mode='integration'):
    """A failed report for a guide the run selected but did not execute (`why`, such as a
    physical run's --skip). Like every failed report, it earns no coverage and fails its mod."""
    return _write_unexecuted(output, name, item, why, grade='fail', stage='selection',
                             availability=None, performance=None, mode=mode)


def _write_unexecuted(output, name, item, error, *, grade, stage, availability, performance, mode):
    from fujimod.walkthroughs import SCHEMA
    from .modes import checked as checked_mode
    mode = checked_mode(mode)
    output.mkdir(parents=True, exist_ok=False)
    record = dict(schema=SCHEMA, passed=False, grade=grade, stage=stage,
        title=item.title, role=getattr(item,'role',None), feature=getattr(item,'feature',None),
        identity=dict(walkthrough=name), mode=mode,
        availability=availability, error=error,
        execution=None, performance=performance,
        steps=[],inputs=[],interactions=[],fixtures=[],prerequisites=[])
    temporary = output/'.guide.json.tmp'
    temporary.write_text(json.dumps(record, separators=(',', ':'))+'\n')
    temporary.replace(output/'guide.json')
    return name+': '+record['error']


def scorecard(manifest, items, output, *, coverage=None, failure=None, execution_mode='strict'):
    """`execution_mode` is the one mode every report must carry: 'strict' (emulator) or 'camera' (USB)."""
    if execution_mode not in QUALIFYING:
        raise ValueError('Unknown scorecard execution mode: '+str(execution_mode))
    decisions = availability(manifest)
    names = [name for name, _ in items]
    library_missing = None
    if coverage is not None:
        library_missing = {key:[row for row in coverage[key]
            if (row[0] if key == 'missing_options' else row[1]).startswith('lib-')]
            for key in ('missing','missing_options','missing_screens')}
        library_missing['guides'] = [name for name in coverage.get('missing_guides',[]) if name.startswith('lib-')]
    cells = {}
    mod_inputs = {mod['name']: mod for mod in manifest['mods']}
    linked_libraries = sorted(library_names(manifest), key=len, reverse=True)
    for component, decision in decisions.items():
        disabled = [decision] if not decision['available'] else []
        guides = [name for name in names if name.startswith(component+'/')]
        failures, origins, not_run = [], {}, set()
        for name in guides:
            path = output/name/'guide.json'
            try:
                report = card_json(path.read_bytes())
                if report.get('stage') == 'selection' and report.get('passed') is False:
                    not_run.add(report.get('error'))
                if report.get('execution') is not None:
                    origins[name] = deepcopy(report['execution'])
                if (report.get('passed') is not True
                        or report.get('identity', {}).get('walkthrough') != name):
                    raise ValueError(report.get('error') or 'No successful matching recording')
                strict_execution(report.get('execution'), execution_mode)
            except (OSError, ValueError, TypeError, AttributeError) as error:
                failures.append(dict(walkthrough=name, reason=str(error)))
        missing = {}
        if coverage is not None:
            for key in ('missing', 'missing_options', 'missing_screens'):
                # Surfaces/screens use index 1; option pairs use index 0.
                index = 0 if key == 'missing_options' else 1
                missing[key] = [row for row in coverage[key] if row[index].startswith(component+'/')]
            missing['guides'] = [name for name in coverage.get('missing_guides',[]) if name.startswith(component+'/')]
        closure = mod_inputs.get(component, {}).get('library_closure')
        required_library_missing = library_missing
        if closure is not None and library_missing is not None:
            def required(identity):
                # Library names can contain slashes. Prefer the most specific
                # compiled owner: resources is not the owner of qfn-stock-menu.
                owner = next((name for name in linked_libraries
                              if identity.startswith('lib-' + name + '/')), None)
                return owner is None or owner in closure
            required_library_missing = {
                key: [row for row in rows if required(
                    row if key == 'guides' else row[0] if key == 'missing_options' else row[1])]
                for key, rows in library_missing.items()}
        errors = bool(failures or failure or any(missing.values()) or coverage is None
                      or required_library_missing and any(required_library_missing.values()))
        grade = 'unavailable' if disabled else 'fail' if errors or not guides else 'pass'
        if disabled:
            message = reason(disabled)
        elif failure:
            message = failure
        elif not guides:
            message = 'No authored walkthroughs'
        elif len(failures) == len(guides) and len(not_run) == 1 and {row['reason'] for row in failures} == not_run:
            # The run executed none of the mod's guides, for one reason (write_not_run): name it.
            message = failures[0]['reason']
        else:
            message = 'Walkthrough or illustrated coverage incomplete' if errors else None
        cells[component] = dict(grade=grade, reason=message, guides=guides,
            failures=failures, missing=missing, execution=origins,
            availability=[decision], libraries=closure,
            library_missing=required_library_missing)
    # Each mod requires its resolved libraries; the complete installed bundle
    # still requires every compiled library and every selected mod to pass.
    return dict(schema=1, firmware_id=manifest['target'], firmware_sha256=manifest['firmware_sha256'],
        execution_mode=execution_mode,
        execution_scope=execution_mode + '-required', counts_as_boot=False,
        passed=all(c['grade']=='pass' for c in cells.values()) and bool(coverage and coverage['passed']),
        mods=cells, library_missing=library_missing, failure=failure)
