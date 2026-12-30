"""Whether every shipped mod can build for the X-Processor Pro (X-T20) SD card backend.

A report tool, not a behaviour change. For each mod in `decomp/mods/fujimod.json` (the
shipped set `tools/bringup/mod_scorecard.py` and `decomp/tools/mod.py` build) it finds the
XPP build directory (a shared XPP section, a matching port, then the shared
mod), resolves the library closure the backend will compile, and
tries a build through `decomp/tools/mod_xpp.py` (mod.py's XPP backend) in its own temporary
directory. Builds run one at a time in a
child process under `nice` (`--nice`), with a per-mod timeout (`--timeout`); each build
tree is deleted once its result is recorded.

A failure is classified once, by the first blocking reason:

- `port` or `architecture`: the selected mod declares why the body or compiler is unsupported;
- `missing-xpp-library`: the compiler stopped in a library of the closure whose `lib.json`
  has no `xpp` object (no X-T20 implementation of that library);
- `compile`: the first compiler error that is not a library without an X-T20 implementation
  (an X70-only header or API the mod or a library needs);
- `undefined-stock-symbol`: every name the link cannot resolve (all of them, not just the
  linker's first), with the mod or library that imports each;
- `layout`: a declared layout field the target has no reviewed evidence for (the backend's
  `LayoutBlocked`, detected before compiling);
- `library-target`: a library's target-aware asset generator has no checked evidence for
  this target (the backend's `LibraryTargetBlocked`, detected before compiling);
- `record-kind`: a hook record kind the backend refuses (override, init table, runtime stub);
- `other`: anything else, with its first line.

Each mod's record keeps the first reason and adds `all_blockers` (the further names a
single compile cannot reach: all undefined stock names, all missing layout fields), so
OUT.json can be read as a work list rather than one error at a time. The summary counts
undefined stock names per import library and over all mods, and can cross-reference the
names with reviewed X-T20 candidate tables (`--candidates DIR`, `NAME`/`verdict`/
`xt20_address` columns). A build that stops in the compiler never reaches a link, so for
those the summary also counts the first header or API each build names.

Library status, per closure:

- `xpp`: `lib.json` has an `xpp` object: the sources and dependencies the body compiles;
- `target-local`: no `xpp` object, and the library explicitly selects the requested
  target or does not appear in any shipped mod's X70 closure;
- `x70-shared`: no `xpp` object and part of X70 builds;
- `absent`: no `lib.json` in the checkout.

    python -m tools.sd_boot.xpp_availability xt20-211 OUT.json
    python -m tools.sd_boot.xpp_availability xt20-211 OUT.json --mods af jpeg-max --report OUT.md

No camera I/O and no emulator.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from decomp.tools import mod_library_dependencies, mod_package_layout
from decomp.tools.mod_pinned_firmware import firmware_scope

ROOT = Path(__file__).resolve().parents[2]
MODS = ROOT / 'decomp/mods'
LIB = MODS / 'lib'
DEFAULT_FIRMWARE = 'xt20-211'
DEFAULT_NICE = 10
DEFAULT_TIMEOUT = 900
CLASSES = ('port', 'architecture', 'missing-xpp-library', 'compile', 'undefined-stock-symbol', 'layout',
           'library-target', 'record-kind', 'other')
ERROR_MARKERS = ('fatal error:', 'error:')
# The header or API a compile stops at: a missing include, or the name the compiler says it
# cannot declare or find.
API_PATTERNS = (
    re.compile(r'fatal error: ([^:]+): No such file or directory'),
    re.compile(r"implicit declaration of function '([^']+)'"),
    re.compile(r"'([^']+)' undeclared"),
    re.compile(r"unknown type name '([^']+)'"),
    re.compile(r"invalid use of undefined type '([^']+)'"),
)


def read_json(path):
    return json.loads(Path(path).read_text())


def shipped_mods():
    """The shipped set that tools/bringup/mod_scorecard.py and decomp/tools/mod.py build."""
    return read_json(MODS / 'fujimod.json')['mods']


def specification(directory):
    return read_json(Path(directory) / 'mod.json')


def build_directory(mod, firmware_id):
    """Resolve a mod as the release build does (decomp/tools/mod_ninja_xpp.mod_directory).

    A shared mod with an `xpp` section wins; otherwise the dedicated XPP port is
    used for the targets it declares."""
    shared = MODS / mod
    if (shared / 'mod.json').is_file() and 'xpp' in read_json(shared / 'mod.json'):
        return shared
    xpp = shared / 'xpp'
    manifest = xpp / 'mod.json'
    if manifest.is_file():
        specification = read_json(manifest)
        if 'targets' not in specification or firmware_id in specification['targets']:
            return xpp
    return shared


def compiled_mod_directories(firmware_id):
    """Map compiled owner names to their selected mod directories."""
    catalog = {}

    def add(directory):
        compiled = specification(directory)['name']
        if compiled in catalog and catalog[compiled] != directory:
            raise ValueError(f'ambiguous compiled mod name: {compiled}')
        catalog[compiled] = directory

    for name in shipped_mods():
        add(build_directory(name, firmware_id))
    # Explicit card selections can include source mods outside the shipped set.
    roots = {path.parent for path in MODS.glob('*/mod.json')}
    roots.update(path.parent.parent for path in MODS.glob('*/xpp/mod.json'))
    for root in sorted(roots):
        directory = build_directory(root.name, firmware_id)
        if not (directory / 'mod.json').is_file():
            continue
        document = specification(directory)
        scope = firmware_scope(document)
        if scope is None or firmware_id in scope:
            add(directory)
    # A shipped or explicit mod may name a dependency in another directory.
    for directory in tuple(catalog.values()):
        for spec in {directory, directory.parent if directory.name == 'xpp' else directory}:
            document = specification(spec) if (spec / 'mod.json').is_file() else {}
            required = list(document.get('requires_mods', ()))
            required += document.get('target_requires_mods', {}).get(firmware_id, ())
            for name in required:
                add(build_directory(name, firmware_id))
    return catalog


def library_metadata():
    """{name: lib.json} for every library below decomp/mods/lib, nested names included."""
    return {path.parent.relative_to(LIB).as_posix(): read_json(path)
            for path in LIB.rglob('lib.json')}


def closure(directory, spec, libraries, *, target=None, overrides=True):
    """Library names the backend compiles, dependencies first. Keep absent names."""
    order, seen = [], set()
    headers = mod_package_layout.PublicHeaders(LIB)
    wiring = mod_library_dependencies.wiring_for_target(MODS, target if overrides else None)

    def package_dependencies(path, meta):
        name = path.relative_to(LIB).as_posix() if path.is_relative_to(LIB) else None
        if name in wiring.libs:
            return wiring.libs[name]
        section = mod_library_dependencies.section_for_target(meta, "xpp", target) if overrides else {}
        declared = section.get("libs", meta.get("libs"))
        if declared is not None:
            return declared
        sources = mod_package_layout.selected_sources(path, "arm32", meta, section)
        extras = section if overrides else meta
        sources.extend(path / name for name in extras.get("target_sources", {}).get(target, ()))
        if name in wiring.sources:
            sources = [path / source for source in wiring.sources[name]]
        return headers.dependencies(path, sources, "arm32")

    def visit(name):
        if name in seen:
            return
        seen.add(name)
        if name in libraries:
            for dependency in package_dependencies(LIB / name, libraries[name]):
                visit(dependency)
        order.append(name)

    for name in package_dependencies(directory, spec):
        visit(name)
    return order


def x70_libraries(libraries):
    """Every library the shipped mods' shared (X70) builds resolve."""
    used = set()
    for mod in shipped_mods():
        try:
            directory = MODS / mod
            used.update(closure(directory, specification(directory), libraries, overrides=False))
        except (OSError, ValueError):
            continue
    return used


def status_of(name, libraries, x70, target):
    meta = libraries.get(name)
    if meta is None:
        return 'absent'
    if 'xpp' in meta:
        return 'xpp'
    targets = meta.get('targets') or []
    if set(targets) == {target} or name not in x70:
        return 'target-local'
    return 'x70-shared'


def first_missing(names, libraries, x70, target):
    """The first library in the closure without a selected-target implementation."""
    for name in names:
        if status_of(name, libraries, x70, target) in ('x70-shared', 'absent'):
            return name
    return None


COMPILER_ERROR = re.compile(r'(\S+\.(?:c|S|h)):\d+:\d+: (?:fatal )?error:')


def first_error_line(text):
    """The first real diagnostic line: an error line when there is one, else the first
    stderr line below the backend's `... failed:` header."""
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    for line in lines:
        if any(marker in line for marker in ERROR_MARKERS):
            return line
    return lines[1] if len(lines) > 1 and lines[0].endswith('failed:') else \
        (lines[0] if lines else '')


def source_of(line):
    """The file an error line names, if it starts with one."""
    head = line.split(':', 1)[0]
    return head if head.endswith(('.c', '.S', '.h')) else None


def library_of(source, names):
    """The closure library a failing source belongs to (the longest matching name)."""
    if not source:
        return None
    path = Path(source)
    matches = [name for name in names if path.parent == LIB / name or LIB / name in path.parents]
    return max(matches, key=len) if matches else None


def first_dependency(line):
    """The header or API the first compiler error names, if it names one."""
    for pattern in API_PATTERNS:
        match = pattern.search(line or '')
        if match:
            return match.group(1)
    return None


def classify(result, names, libraries, x70, target):
    """(class, first reason) of one failed build: the backend's structured refusal when it
    has one, else the first real diagnostic in its message."""
    text = str(result.get('error') or '')
    if result.get('kind') in ('port', 'architecture'):
        return result['kind'], result['reasons'][0]
    if result.get('kind') == 'layout':
        fields = result.get('fields') or []
        return 'layout', ', '.join(fields) if fields else first_error_line(text)
    if result.get('kind') == 'library-target':
        return 'library-target', f"{result['library']}: {result['reason']}"
    if result.get('kind') == 'undefined-stock-symbol':
        undefined = result.get('undefined') or []
        return 'undefined-stock-symbol', ', '.join(undefined) if undefined else first_error_line(text)
    if 'does not list' in text:
        return 'other', first_error_line(text)
    if 'is not supported on X-Processor Pro' in text:
        return 'record-kind', first_error_line(text)
    line = first_error_line(text)
    # A unit's refusal names its owner before the compiler diagnostic ("owner: file:line:col: error: ...").
    diagnostic = COMPILER_ERROR.search(line)
    if 'gcc failed' in text or 'g++ failed' in text or diagnostic:
        library = library_of(diagnostic.group(1) if diagnostic else source_of(line), names)
        if library and status_of(library, libraries, x70, target) != 'xpp':
            return 'missing-xpp-library', f'{library}: {line}'
        return 'compile', line
    if 'ld failed' in text:
        undefined = [line.split('undefined reference to', 1)[1].strip().strip('`\'",')
                     for line in text.splitlines() if 'undefined reference to' in line]
        undefined = [name.split('`')[0].strip('\'"') for name in undefined]
        if undefined:
            return 'undefined-stock-symbol', ', '.join(undefined)
        return 'other', first_error_line(text)
    return 'other', first_error_line(text)


def all_blockers(kind, reason, result):
    """Every blocker of one mod this run could see: all undefined names or layout fields,
    else the single first reason a compile stops at."""
    if kind in ('port', 'architecture'):
        return result['reasons']
    if kind == 'undefined-stock-symbol' and result.get('undefined'):
        return [f'undefined stock name: {name}' for name in result['undefined']]
    if kind == 'layout' and result.get('fields'):
        return [f'layout field: {field}' for field in result['fields']]
    return [reason] if reason else []


def attempt(firmware_id, directory):
    """Build one mod through the XPP backend in this process.

    A structured refusal keeps its machine-readable shape: `kind` names the class the
    backend detected, `fields` the missing layout fields, `undefined`/`undefined_owners`
    every unresolved name and its importing units."""
    from decomp.tools import mod, mod_sd_card_a7, mod_ninja_xpp
    try:
        # A release can omit an incompatible mod. In a one-mod probe that
        # can leave Ninja with no targets and hide the declared reason.
        meta = specification(directory)
        requested = meta.get('name') or Path(directory).name
        blocked = mod.target_incompatibilities(dict(name=requested, meta=meta), firmware_id)
        if blocked:
            reasons = [row['message'] for row in blocked]
            return dict(ok=False, kind=blocked[0]['kind'], reasons=reasons, error='; '.join(reasons))
        # This single-mod diagnostic needs the backend's structured refusal types
        # to classify missing libraries, layout facts, and stock symbols.
        build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
            (Path(directory),), target=firmware_id, require_all=False))
        manifest = read_json(build / 'manifest.json')
    except mod_sd_card_a7.LayoutBlocked as error:
        return dict(ok=False, kind='layout', error=str(error), fields=error.fields)
    except mod_sd_card_a7.LibraryTargetBlocked as error:
        return dict(ok=False, kind='library-target', error=str(error), library=error.library,
                    reason=error.reason)
    except mod_sd_card_a7.UndefinedSymbols as error:
        return dict(ok=False, kind='undefined-stock-symbol', error=str(error),
                    undefined=error.names, undefined_owners=error.owners)
    except subprocess.CalledProcessError as error:
        return dict(ok=False, error=(error.stdout or '') + (error.stderr or ''))
    except (ValueError, mod.ModError) as error:
        return dict(ok=False, error=str(error))
    refused = [row for row in manifest.get('availability', ()) if not row['available']]
    if refused or not any(row['name'] == requested for row in manifest['mods']):
        detail = '; '.join(row['name'] + ': ' + '; '.join(
            reason['message'] for reason in row['reasons']) for row in refused)
        return dict(ok=False, error=f'Requested mod {requested} is unavailable' +
                    (': ' + detail if detail else ': absent from the built mod list'))
    region = manifest['regions'][0]
    return dict(ok=True, region=region['size'], region_sha256=region['sha256'], error=None)


def build_child(firmware_id, directory, result, nice, timeout):
    """Run the backend for one mod in a child process under nice; read its result file."""
    command = ['nice', '-n', str(nice), sys.executable, '-m',
               'tools.sd_boot.xpp_availability', '--one', firmware_id, str(directory),
               str(result)]
    try:
        done = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return dict(ok=False, error=f'build timed out after {timeout:g}s')
    if Path(result).is_file():
        return read_json(result)
    tail = (done.stderr or done.stdout or '').strip().splitlines()
    return dict(ok=False, error=f'build child exited {done.returncode}: '
                                + (tail[-1] if tail else 'no output'))


def probe(firmware_id, mod, work, libraries, x70, nice=DEFAULT_NICE,
          timeout=DEFAULT_TIMEOUT, in_process=False):
    """Try one shipped mod; record whether it builds or its first blocking reason."""
    directory = build_directory(mod, firmware_id)
    spec = specification(directory)
    names = closure(directory, spec, libraries, target=firmware_id)
    record = dict(mod=mod, directory=str(directory.relative_to(ROOT)),
                  libraries=[dict(name=name, status=status_of(name, libraries, x70, firmware_id))
                             for name in names],
                  first_missing_library=first_missing(names, libraries, x70, firmware_id))
    result_file = Path(work) / f'result-{mod}.json'
    result_file.unlink(missing_ok=True)
    started = time.monotonic()
    try:
        if in_process:
            try:
                result = attempt(firmware_id, directory)
            except ValueError as error:
                result = dict(ok=False, error=str(error))
        else:
            result = build_child(firmware_id, directory, result_file,
                                 nice=nice, timeout=timeout)
    finally:
        result_file.unlink(missing_ok=True)
    record.update(built=bool(result.get('ok')), wall_seconds=round(time.monotonic() - started, 1),
                  region=result.get('region'), region_sha256=result.get('region_sha256'))
    if record['built']:
        record.update(classification=None, reason=None, blocking_library=None,
                      all_blockers=[], undefined_symbols=[], undefined_owners={},
                      layout_fields=[], first_dependency=None)
        compiled = names
    else:
        kind, reason = classify(result, names, libraries, x70, firmware_id)
        record.update(classification=kind, reason=reason, error=str(result.get('error') or ''),
                      blocking_library=blocking_library(kind, reason, names),
                      all_blockers=all_blockers(kind, reason, result),
                      undefined_symbols=list(result.get('undefined') or []),
                      undefined_owners=dict(result.get('undefined_owners') or {}),
                      layout_fields=list(result.get('fields') or []),
                      first_dependency=first_dependency(reason))
        compiled = compiled_libraries(kind, reason, names)
    for entry in record['libraries']:
        # True: compiled here; False: the build stopped in it; None: not reached.
        if record['blocking_library'] == entry['name']:
            entry['compiled'] = False
        elif compiled is not None and entry['name'] in compiled:
            entry['compiled'] = True
        else:
            entry['compiled'] = None
    return record


def blocking_library(kind, reason, names):
    """The closure library a build stopped in, when it stopped in one."""
    if kind == 'missing-xpp-library':
        name = reason.split(':', 1)[0]
        return name if name in names else None
    if kind == 'compile':
        return library_of(source_of(reason), names)
    if kind == 'library-target':
        name = reason.split(':', 1)[0]
        return name if name in names else None
    return None


def compiled_libraries(kind, reason, names):
    """The libraries a failed build compiled without error (None when unknown): units are
    compiled in closure order, libraries before the mod's own sources. A layout block is
    detected before any source compiles, so it compiles nothing, as is a library's asset
    generator refusing the target."""
    if kind in ('port', 'architecture', 'layout', 'library-target'):
        return []
    if kind in ('undefined-stock-symbol', 'record-kind'):
        return names
    if kind not in ('compile', 'missing-xpp-library'):
        return None
    library = reason.split(':', 1)[0] if kind == 'missing-xpp-library' else \
        library_of(source_of(reason), names)
    if library is None or library not in names:
        return names
    return names[:names.index(library)]


def library_table(records):
    """Per library: status, mods whose closure holds it, first-missing and blocked counts."""
    rows = {}
    for record in records:
        for entry in record['libraries']:
            row = rows.setdefault(entry['name'], dict(
                name=entry['name'], status=entry['status'], mods_in_closure=0,
                missing_in=0, compiled=0, first_missing=0, blocked_here=0))
            row['mods_in_closure'] += 1
            row['missing_in'] += entry['status'] in ('x70-shared', 'absent')
            row['compiled'] += 1 if entry.get('compiled') else 0
            if record['first_missing_library'] == entry['name']:
                row['first_missing'] += 1
        if record['built']:
            continue
        blocked = record['blocking_library']
        if record['classification'] == 'missing-xpp-library' and blocked in rows:
            rows[blocked]['blocked_here'] += 1
    return [rows[name] for name in sorted(rows)]


def summarise(firmware_id, records, candidates=None):
    built = [record for record in records if record['built']]
    counts = {kind: sum(1 for record in records if record['classification'] == kind)
              for kind in CLASSES}
    report = dict(firmware=firmware_id, shipped_set='decomp/mods/fujimod.json "mods"',
                  shipped=len(records), built=len(built), blocked=len(records) - len(built),
                  classes=counts, mods=records, libraries=library_table(records),
                  undefined_names=undefined_names(records),
                  library_undefined=library_undefined(records),
                  first_dependencies=first_dependencies(records),
                  library_status_rule={
                      'xpp': 'lib.json has an "xpp" object',
                      'target-local': 'no "xpp"; targets are exactly the target, or no shipped '
                                   "mod's X70 closure uses it",
                      'x70-shared': 'no "xpp" and part of X70 builds',
                      'absent': 'no lib.json'})
    if candidates is not None:
        rows = candidate_rows(candidates)
        for row in report['undefined_names']:
            match = rows.get(row['name'])
            row['candidate'] = (dict(verdict=match.get('verdict'),
                                     xt20_address=match.get('xt20_address'),
                                     source=match.get('source')) if match else None)
        for row in report['first_dependencies']:
            match = rows.get(row['name'])
            row['candidate'] = (dict(verdict=match.get('verdict'),
                                     xt20_address=match.get('xt20_address'),
                                     source=match.get('source')) if match else None)
        report['candidates'] = dict(directory=str(candidates), names=len(rows))
    return report


def undefined_names(records):
    """Every unresolved stock name over all mods: which mods hit it and which libraries
    import it, most mods first."""
    rows = {}
    for record in records:
        for name in record.get('undefined_symbols') or []:
            row = rows.setdefault(name, dict(name=name, mods=[], libraries=[]))
            row['mods'].append(record['mod'])
            for owner in (record.get('undefined_owners') or {}).get(name, []):
                library = owner[4:] if owner.startswith('lib-') else None
                if library and library not in row['libraries']:
                    row['libraries'].append(library)
    for row in rows.values():
        row['mods'].sort()
        row['libraries'].sort()
        row['mods_count'] = len(row['mods'])
    return [rows[name] for name in sorted(rows, key=lambda name: (-len(rows[name]['mods']), name))]


def first_dependencies(records):
    """The header or API each failure names first, per name: the useful proxy for link-time
    undefined names when a build stops in the compiler (as every shared mod does), with the
    blocking library when the stop was in one."""
    rows = {}
    for record in records:
        name = record.get('first_dependency')
        if not name or record['built']:
            continue
        row = rows.setdefault(name, dict(name=name, mods=[], libraries=[]))
        row['mods'].append(record['mod'])
        library = record.get('blocking_library')
        if library and library not in row['libraries']:
            row['libraries'].append(library)
    for row in rows.values():
        row['mods'].sort()
        row['libraries'].sort()
        row['mods_count'] = len(row['mods'])
    return [rows[name] for name in sorted(rows,
                                          key=lambda name: (-len(rows[name]['mods']), name))]


def library_undefined(records):
    """Per library, the unresolved stock names it imports (the units whose objects reference
    them), with the mods whose closure holds it."""
    rows = {}
    for record in records:
        for name, owners in (record.get('undefined_owners') or {}).items():
            for owner in owners:
                if not owner.startswith('lib-'):
                    continue
                row = rows.setdefault(owner[4:], dict(library=owner[4:], names=[], mods=set()))
                if name not in row['names']:
                    row['names'].append(name)
                row['mods'].add(record['mod'])
    out = []
    for name in sorted(rows):
        row = rows[name]
        out.append(dict(library=name, names=sorted(row['names']), name_count=len(row['names']),
                        mods=sorted(row['mods']), mods_count=len(row['mods'])))
    return out


def candidate_rows(directory):
    """{name: row} from reviewed X-T20 candidate tables (NAME/verdict/xt20_address columns)."""
    import csv
    rows = {}
    for path in sorted(Path(directory).glob('*.tsv')):
        with path.open(newline='', encoding='utf-8') as stream:
            for row in csv.DictReader(stream, delimiter='\t'):
                name = (row.get('name') or '').strip()
                if not name:
                    continue
                rows[name] = dict(verdict=(row.get('verdict') or '').strip(),
                                  xt20_address=(row.get('xt20_address') or '').strip(),
                                  source=path.name)
    return rows


def markdown(report):
    """The summary tables of one run."""
    lines = [f'# XPP availability: {report["firmware"]}', '',
             f'Shipped set: {report["shipped_set"]} ({report["shipped"]} mods). '
             f'Built {report["built"]}, blocked {report["blocked"]}.', '',
             '| class | mods |', '| --- | --- |']
    lines += [f'| {kind} | {count} |' for kind, count in report['classes'].items() if count]
    lines += ['', '| mod | build directory | result | class | first reason |',
              '| --- | --- | --- | --- | --- |']
    for record in report['mods']:
        outcome = 'builds' if record['built'] else 'blocked'
        reason = (record['reason'] or '').replace('|', '\\|')
        lines.append(f'| {record["mod"]} | {record["directory"]} | '
                     f'{outcome} | {record["classification"] or ""} | {reason} |')
    lines += ['', '| library | status | mods in closure | missing in | compiled ok | '
              'first missing | blocked here |',
              '| --- | --- | --- | --- | --- | --- | --- |']
    for row in report['libraries']:
        lines.append(f'| {row["name"]} | {row["status"]} | {row["mods_in_closure"]} | '
                     f'{row["missing_in"]} | {row["compiled"]} | {row["first_missing"]} | '
                     f'{row["blocked_here"]} |')
    if report.get('undefined_names'):
        lines += ['', '| undefined stock name | mods | importing libraries | candidate verdict | '
                  'candidate X-T20 address |', '| --- | --- | --- | --- | --- |']
        for row in report['undefined_names']:
            candidate = row.get('candidate') or {}
            lines.append(f'| {row["name"]} | {row["mods_count"]} | '
                         f'{", ".join(row["libraries"]) or ""} | {candidate.get("verdict") or "no candidate"} | '
                         f'{candidate.get("xt20_address") or ""} |')
    if report.get('first_dependencies'):
        lines += ['', '| first named dependency | mods | blocking libraries | candidate verdict | '
                  'candidate X-T20 address |', '| --- | --- | --- | --- | --- |']
        for row in report['first_dependencies']:
            candidate = row.get('candidate') or {}
            lines.append(f'| {row["name"]} | {row["mods_count"]} | '
                         f'{", ".join(row["libraries"]) or ""} | '
                         f'{candidate.get("verdict") or "no candidate"} | '
                         f'{candidate.get("xt20_address") or ""} |')
    if report.get('library_undefined'):
        lines += ['', '| library | undefined stock names | mods |',
                  '| --- | --- | --- |']
        for row in report['library_undefined']:
            lines.append(f'| {row["library"]} | {row["name_count"]} | {row["mods_count"]} |')
    return '\n'.join(lines) + '\n'


def one(args):
    """Child mode: one build, its result JSON."""
    try:
        result = attempt(args.one[0], Path(args.one[1]))
    except (ValueError, OSError) as error:
        result = dict(ok=False, error=str(error))
    Path(args.one[2]).write_text(json.dumps(result) + '\n')
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware', nargs='?', default=DEFAULT_FIRMWARE)
    parser.add_argument('out', nargs='?', type=Path, help='OUT.json')
    parser.add_argument('--mods', nargs='+', metavar='NAME', help='only these shipped mods')
    parser.add_argument('--nice', type=int, default=DEFAULT_NICE)
    parser.add_argument('--timeout', type=float, default=DEFAULT_TIMEOUT,
                        help='seconds per mod (default %(default)g)')
    parser.add_argument('--work', type=Path,
                        help='directory for per-mod result files (default: OUT.json directory)')
    parser.add_argument('--report', type=Path, help='write the markdown summary here')
    parser.add_argument('--candidates', type=Path,
                        help='directory of reviewed X-T20 candidate tables (TSV: name, verdict, '
                             'xt20_address) to cross-reference undefined stock names with')
    parser.add_argument('--one', nargs=3, metavar=('FIRMWARE', 'DIRECTORY', 'RESULT'),
                        help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    if args.one:
        return one(args)
    if args.out is None:
        parser.error('OUT.json is required')
    shipped = shipped_mods()
    selected = args.mods or shipped
    unknown = [mod for mod in selected if mod not in shipped]
    if unknown:
        parser.error('not a shipped mod: ' + ', '.join(unknown))
    work = args.work or args.out.resolve().parent
    work.mkdir(parents=True, exist_ok=True)
    libraries = library_metadata()
    x70 = x70_libraries(libraries)
    records = []
    for mod in selected:
        record = probe(args.firmware, mod, work, libraries, x70, nice=args.nice,
                       timeout=args.timeout)
        outcome = ('builds, region %#x' % record['region']) if record['built'] else \
            f'{record["classification"]}: {record["reason"]}'
        print(f'{mod}: {outcome}', flush=True)
        records.append(record)
    report = summarise(args.firmware, records, candidates=args.candidates)
    args.out.write_text(json.dumps(report, indent=2) + '\n')
    print(f'\n{report["built"]}/{report["shipped"]} build; wrote {args.out}', flush=True)
    if args.report:
        args.report.write_text(markdown(report))
        print(f'wrote {args.report}', flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
