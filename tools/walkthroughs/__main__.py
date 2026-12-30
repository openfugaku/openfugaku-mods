"""Run executable guides, or check observed release or hero coverage for an end-user set."""
import atexit
import argparse
from collections.abc import Mapping
from contextlib import contextmanager
import fcntl
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import os
import re
import shutil
import tempfile
import time
import traceback

_PROCESS_STARTED = (time.perf_counter_ns(), time.process_time_ns(), time.thread_time_ns())
_IMPORTS_STARTED = _PROCESS_STARTED
# Mesa's software Vulkan driver (lavapipe) otherwise starts a thread pool sized for the whole
# machine at a camera's first GPU use, and those threads' CPU counts against the walkthrough
# limit below. Mesa reads this once per process, so it is set before anything can create a
# device; workers and isolated runs inherit it, and an explicit value is kept.
os.environ.setdefault('LP_NUM_THREADS', '1')
from .errors import WalkthroughTimeLimit
from tools import stock_facts

ROOT = Path(__file__).resolve().parents[2]
WALKTHROUGH_TIMEOUT_SECONDS = 60


def walkthrough_timeout_notice(seconds=WALKTHROUGH_TIMEOUT_SECONDS):
    return ('Dear agent, if you see this notice, there is either a bug, or a bug in the form of a '
            f'performance problem causing this walkthrough to take greater than {seconds:g} seconds. '
            'Fix it now. Do not ignore this problem.')


WALKTHROUGH_TIMEOUT_NOTICE = walkthrough_timeout_notice()


def catalog_execution(target):
    """The body catalog's `execution` block, or None for a run without a target or catalog."""
    from tools import firmware_registry
    if target is None:
        return None
    from emulator.viewer.camera_catalog import CameraCatalog
    # A body with a walkthrough file names it in the registry; one whose catalog is its facts
    # (the X-E2 family) has none there, and its facts' `execution` block counts the same.
    if not firmware_registry.load(target).get('walkthrough'):
        try:
            catalog = CameraCatalog.load(target)
        except ValueError:
            return None
    else:
        catalog = CameraCatalog.load(target)
    return catalog.data['execution']


def catalog_time_limit(target):
    """CPU seconds one walkthrough may take: the body catalog's `execution.walkthrough_cpu_seconds` (a
    body that cold-boots every guide declares a larger budget), else the shared default. A body that
    also declares a guest instruction budget sets this as a backstop (tools/walkthroughs/instruction_budget.py)."""
    execution = catalog_execution(target)
    if execution is None:
        return WALKTHROUGH_TIMEOUT_SECONDS
    return execution.get('walkthrough_cpu_seconds', WALKTHROUGH_TIMEOUT_SECONDS)


def catalog_instruction_budget(target):
    """Guest instructions one walkthrough may run: `execution.walkthrough_guest_instructions`, else None."""
    from .instruction_budget import declared
    execution = catalog_execution(target)
    return None if execution is None else declared(execution)


@contextmanager
def walkthrough_time_limit(seconds=WALKTHROUGH_TIMEOUT_SECONDS):
    """Limit one walkthrough to `seconds` of this process's CPU time.

    CPU time (user and system, every thread) measures the walkthrough's own cost, not time spent
    waiting behind other work on a shared machine. Load still inflates it: on a busy hybrid
    host the same work can land on efficiency cores and take more CPU time. A watchdog thread
    polls it and signals the main thread; an armed ITIMER_PROF is not used because it stalls the
    hypervisor engine's vCPU threads for the whole run (an X-H2 boot made no progress with it
    armed).
    """
    import signal
    import threading
    if not hasattr(signal, 'SIGPROF') or not hasattr(signal, 'pthread_kill'):
        yield
        return
    previous_handler = signal.getsignal(signal.SIGPROF)
    notice = walkthrough_timeout_notice(seconds)

    def expired(signum, frame):
        print(notice, flush=True)
        raise WalkthroughTimeLimit(f'Exceeded the {seconds:g}-CPU-second walkthrough limit. ' + notice)

    main = threading.get_ident()
    deadline = time.process_time() + seconds
    done = threading.Event()

    def watch():
        while not done.wait(min(0.05, max(deadline - time.process_time(), 0) / 2 + 0.001)):
            if time.process_time() >= deadline:
                signal.pthread_kill(main, signal.SIGPROF)
                return

    signal.signal(signal.SIGPROF, expired)
    watchdog = threading.Thread(target=watch, name='walkthrough-cpu-limit', daemon=True)
    watchdog.start()
    try:
        yield
    finally:
        done.set()
        watchdog.join()
        signal.signal(signal.SIGPROF, previous_handler)
from fujimod.walkthroughs import SCHEMA, Guide, discover
from fujimod.walkthroughs.text import icons, plain
from .inventory import Inventory
from .modes import DEFAULT as DEFAULT_MODE, INTEGRATION, MODES, checked as checked_mode
from .options import checked_options
from .screens import checked_screens
from .execution import checked as strict_execution
_IMPORTS_FINISHED = (time.perf_counter_ns(), time.process_time_ns(), time.thread_time_ns())

_RUN_PERFORMANCE = None
_WORKER_RUN_PERFORMANCES = []
_PENDING_RUN_SPANS = []


def _clock_sample():
    return (time.perf_counter_ns(), time.process_time_ns(), time.thread_time_ns())


def _span_record(kind, started, ended, *, accounted=False, **details):
    elapsed_ns = max(0, ended[0] - started[0])
    process_cpu_ns = max(0, ended[1] - started[1])
    return dict(kind=kind, elapsed_ns=elapsed_ns, process_cpu_ns=process_cpu_ns,
                process_cpu_seconds=process_cpu_ns / 1_000_000_000,
                thread_cpu_ns=max(0, ended[2] - started[2]), accounted=accounted,
                **details)


@contextmanager
def _run_detail_span(kind, **details):
    started = _clock_sample()
    try:
        yield
    finally:
        row = _span_record(kind, started, _clock_sample(), **details)
        if _RUN_PERFORMANCE is None:
            _PENDING_RUN_SPANS.append(row)
        else:
            _RUN_PERFORMANCE['spans'].append(row)


def _append_run_gap(kind, started, ended, **details):
    if _RUN_PERFORMANCE is None:
        return
    _RUN_PERFORMANCE['spans'].append(
        _span_record(kind, started, ended, accounted=True, **details))


def _install_run_performance_capture(perf):
    """Keep host-process spans separate while native guide ledgers reset."""
    if getattr(perf.begin_guide, '_walkthrough_run_capture', False):
        return
    begin_guide, end_guide = perf.begin_guide, perf.end_guide

    def tracked_begin_guide(name):
        started = _clock_sample()
        if _RUN_PERFORMANCE is not None:
            previous = _RUN_PERFORMANCE['last_guide_end']
            gap_start = previous or _RUN_PERFORMANCE['process_started']
            _append_run_gap('worker-startup' if previous is None else 'inter-guide',
                            gap_start, started,
                            from_guide=_RUN_PERFORMANCE['last_guide_name'], to_guide=name)
        begin_guide(name)
        if _RUN_PERFORMANCE is not None:
            _RUN_PERFORMANCE['current_guide'] = name

    def tracked_end_guide(*args, **kwargs):
        summary = end_guide(*args, **kwargs)
        if _RUN_PERFORMANCE is not None and summary.get('elapsed_ns', 0):
            _RUN_PERFORMANCE['guides'].append(dict(
                guide=_RUN_PERFORMANCE['current_guide'],
                process_cpu_seconds=summary.get('process_cpu_seconds')))
            _RUN_PERFORMANCE['last_guide_end'] = _clock_sample()
            _RUN_PERFORMANCE['last_guide_name'] = _RUN_PERFORMANCE['current_guide']
            _RUN_PERFORMANCE['current_guide'] = None
        return summary

    tracked_begin_guide._walkthrough_run_capture = True
    perf.begin_guide = tracked_begin_guide
    perf.end_guide = tracked_end_guide


def run_performance_records():
    """Finish the current worker and return its host-process measurements."""
    if _RUN_PERFORMANCE is not None:
        report = _RUN_PERFORMANCE
        if report.get('finished') is None:
            ended = _clock_sample()
            previous = report['last_guide_end']
            started = previous or report['process_started']
            _append_run_gap('worker-finalization', started, ended,
                            after_guide=report['last_guide_name'])
            report['process_cpu_seconds'] = max(
                0, ended[1] - report['process_started'][1]) / 1_000_000_000
            report['guide_process_cpu_seconds'] = sum(
                row['process_cpu_seconds'] or 0 for row in report['guides'])
            report['run_span_process_cpu_seconds'] = sum(
                row['process_cpu_seconds'] for row in report['spans'] if row['accounted'])
            accounted = (report['guide_process_cpu_seconds'] +
                         report['run_span_process_cpu_seconds'])
            total = report['process_cpu_seconds']
            report['accounted_process_cpu_seconds'] = accounted
            report['cpu_accounting_error_percent'] = (
                abs(accounted - total) / total * 100 if total else 0.0)
            report['finished'] = ended
            report['worker'] = os.environ.get('FUJIMOD_WALKTHROUGH_RUN_LABEL',
                                              f'pid-{os.getpid()}')
        return [_public_run_performance(report)]
    return list(_WORKER_RUN_PERFORMANCES)


def _public_run_performance(report):
    return {key: value for key, value in report.items()
            if key not in ('process_started', 'last_guide_end', 'finished',
                           'last_guide_name', 'current_guide', 'guides')}


def _write_worker_run_performance():
    destination = os.environ.get('FUJIMOD_WALKTHROUGH_RUN_PERFORMANCE')
    if not destination or _RUN_PERFORMANCE is None:
        return
    report = run_performance_records()[0]
    path = Path(destination)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(report, separators=(',', ':')) + '\n')
    temporary.replace(path)


atexit.register(_write_worker_run_performance)


def check_build_mode(build):
    """Both compiler modes require strict recording against the built manifest."""
    mode=json.loads((Path(build)/'manifest.json').read_bytes()).get('build_mode')
    if mode not in ('release','debug'):raise ValueError('Rebuild mods with an explicit release/debug build mode')



def discovered(source, stems):
    """The guides of one component's directory, or of the named file stems."""
    if source.is_file():
        return discover(source) if stems is None or source.stem in stems else ()
    return (discover(source) if stems is None else
            [item for stem in sorted(stems) if (source/f'{stem}.py').is_file()
             for item in discover(source/f'{stem}.py')])


def walkthrough_catalog(target, entry):
    """The walkthrough catalog data of a firmware (`entry` is its registry entry)."""
    if entry.get('walkthrough'):
        from emulator.viewer.camera_catalog import CameraCatalog
        return CameraCatalog.load(target).data
    facts=json.loads((stock_facts.firmware_file(entry, 'facts.json')).read_bytes())['facts']
    return facts.get('walkthrough',{}).get('value') or {}


def own_guide_reasons(target):
    """(component, reason) for each component whose guides the body's catalog selects by path:
    the component's other guides drive another body's UI and do not apply on this body."""
    from tools import firmware_registry
    try:
        entry=firmware_registry.load(target)
    except firmware_registry.RegistryError:
        return []  # a target outside the registry has no catalog to select guides
    overrides=walkthrough_catalog(target, entry).get('guides',{})
    return [(mod, f'{target} runs only its own guides of {mod}: '
             + ', '.join([selection] if isinstance(selection, str) else selection))
            for mod, selection in overrides.items() if not isinstance(selection, Mapping)]


def walkthroughs(mods, *, target, built=None, build=None, manifest=None, dropped=None, files=None):
    """Each mod's guides; built names the components the build contains
    (default: mods), which factories read through target.built(). A build
    directory and manifest also select menu items and symbols from that image,
    and leave out guides needing a menu choice the image does not link
    (applicability.needs), appending (identity, reason) to `dropped`. The body
    catalog's `guides` maps a component to one or more guide directories or Python files, or to
    {"none": REASON} when the component's guides drive a UI the body does not
    have; such a component is appended to `dropped` with that reason.
    files maps a mod to the file stems to import (default: every file of the mod),
    so a targeted run does not import another file's fixtures."""
    from .applicability import body_of, unoffered
    from .target import manifest_symbols, selected
    from tools import firmware_registry
    entry=firmware_registry.load(target)
    body=body_of(entry)
    catalog_data=walkthrough_catalog(target, entry)
    overrides=catalog_data.get('guides',{})
    from .grading import availability
    decisions={} if manifest is None else availability(manifest)
    # A body without a decoded stock menu model (every X-Processor 4 catalog today)
    # cannot import a guide that looks a stock row up by name; such a component's
    # guides are reported with the error instead of aborting the whole plan.
    # A partial model (no menu names yet) answers what it can; a guide module
    # whose lookup it cannot answer is reported, as on a body without a model.
    stock_model=(('menus' in catalog_data
                  or 'stock_menus' in catalog_data.get('implementations',{}))
                 and not catalog_data.get('partial_stock_menus'))
    stock=frozenset(catalog_data.get('addresses',{}))
    try:
        from emulator.viewer.camera_catalog import CameraCatalog
        stock|=frozenset(getattr(CameraCatalog.load(target),'paired_symbols',()))
    except (KeyError, ValueError, OSError):
        pass  # a body without a walkthrough catalog pairs no stock names
    menu_items=menu_rows=menu_manifest=None
    bundle=None if build is None else json.loads((Path(build)/'manifest.json').read_bytes())
    if bundle is not None and bundle.get('menu_manifest'):
        # Inventory validates these same installed declarations before execution
        # or grading. Discovery uses their names to select the authored cases,
        # and leaves out guides for choices the image does not link.
        menu_manifest=json.loads((Path(build)/bundle['menu_manifest']['file']).read_bytes())
        menu_rows={item['name']: item for item in menu_manifest['items']}
        linked=frozenset(manifest_symbols(bundle))
        build_components=frozenset(compiled(bundle))
        if 'lib-menu' in mods:
            owners={item['address'] for item in menu_manifest['items']}
            menu_items=frozenset(name for name,row in menu_manifest['symbols'].items() if row['address'] in owners)
    with selected(target,mods if built is None else built,menu_items=menu_items,manifest=manifest,
                  menu_manifest=menu_manifest):
        for mod in mods:
            component = 'lib/' + mod[4:] if mod.startswith('lib-') else mod
            source = ROOT/'decomp/mods'/component/'walkthroughs'
            selection=overrides.get(mod)
            if isinstance(selection,Mapping):
                # The body runs none of this component's guides: they drive another body's UI.
                # The component still grades, failing with no authored walkthroughs.
                why=selection.get('none')
                if set(selection)!={'none'} or not isinstance(why,str) or not why:
                    raise ValueError(f'{target} guide selection for {mod} must be a directory, Python file, or {{"none": REASON}}')
                if dropped is not None:
                    dropped.append((mod,f'{target} runs no guides of {mod}: {why}'))
                continue
            sources = [source]
            if selection is not None:
                paths = [selection] if isinstance(selection, str) else selection
                if not isinstance(paths, (list, tuple)) or not paths or not all(isinstance(path, str) for path in paths):
                    raise ValueError('Walkthrough guide selection requires one or more source paths')
                sources = [(ROOT/path).resolve() for path in paths]
                for source in sources:
                    if not source.is_relative_to(ROOT/'decomp/mods'):
                        raise ValueError('Walkthrough guide selection escapes the mod source tree')
                    if not source.is_dir() and not (source.suffix == '.py' and source.is_file()):
                        raise ValueError('Selected native walkthrough source is absent: '+str(source))
            stems = None if files is None else files.get(mod)
            for source in sources:
                if not source.exists():
                    continue
                try:
                    found = discovered(source, stems)
                except Exception as error:
                    # A mod the build leaves out has no guide to run: its cell is
                    # graded unavailable from the build's reasons. A body without a
                    # stock menu model cannot offer guides that import stock rows.
                    # Either way this is not a planning failure. A module or file missing from
                    # the checkout is one.
                    if decisions.get(mod, {}).get('available', True) and (
                            stock_model or isinstance(error, (ImportError, FileNotFoundError))):
                        raise
                    if dropped is not None:
                        why = (f'the build leaves {mod} out: {error}' if not
                               decisions.get(mod, {}).get('available', True) else
                               f'{mod} needs stock data this body has no model of: {error}')
                        dropped.append((mod, why))
                    break
                for item in found:
                    identity=f'{mod}/{item.source.stem}/{item.name}'
                    reason=None
                    if menu_rows is not None:
                        # A guide whose prerequisite is not offered is not offered either.
                        chain,function=[],item.function
                        while function is not None:
                            chain.append(function)
                            function=getattr(function,'walkthrough_start_from',None)
                        reason=next((why for function in chain
                                     if (why:=unoffered(function,menu_rows,build_components,linked,body,stock,frozenset(entry['paths'])))),None)
                    if reason is None:
                        yield identity, item
                    elif dropped is not None:
                        dropped.append((identity,reason))


def listed(mods, target, manifest, *, named):
    """The guides `list` prints. Unless the mods were `named`, a mod whose guides this body cannot
    import (they look up a stock row it lacks) is reported on stderr and the listing goes on: only a
    build's manifest says which mods the body offers, and an offered mod's error still raises."""
    from .grading import availability
    offered = {name for name, row in ({} if manifest is None else availability(manifest)).items()
               if row.get('available', True)}
    for mod in mods:
        try:
            yield from walkthroughs([mod], target=target, built=mods, manifest=manifest)
        except Exception as error:
            if named or mod in offered:
                raise
            print(f'{mod}: guides not listed for {target}: {error}', file=sys.stderr)


def selected_walkthroughs(components, built, manifest, build, only, dropped):
    """The guides a run with `only` (MOD[/FILE[/FUNCTION]] names, or None) plans from.

    Start with the named files. Same-component prerequisites may need the component's
    directory imported as one package. A prerequisite owned by another component, or
    a selection that names nothing, falls back to the full set."""
    if only:
        named = {name.split('/')[0] for name in only}
        files = {}
        for name in only:
            parts = name.split('/')
            if len(parts) == 1:
                files[parts[0]] = None
            elif files.get(parts[0], set()) is not None:
                files.setdefault(parts[0], set()).add(parts[1])
        named_components = [component for component in components if component in named]
        for source_files in (files, None):
            dropped.clear()
            items = list(walkthroughs(named_components, target=manifest['target'], built=built,
                                      build=build, manifest=manifest, dropped=dropped, files=source_files))
            exported = {item.function for _, item in items}
            if items and all(item.start_from is None or item.start_from in exported for _, item in items):
                return items
    dropped.clear()
    return list(walkthroughs(components, target=manifest['target'], built=built,
                             build=build, manifest=manifest, dropped=dropped))


def components(manifest):
    """UI libraries own guides and requirements just as selected mods do."""
    from .grading import availability
    return list(availability(manifest)) + ['lib-' + lib['name'] for lib in manifest.get('libs', [])]


def compiled(manifest):
    """The mods and libraries a build contains."""
    return [mod['name'] for mod in manifest['mods']] + ['lib-' + lib['name'] for lib in manifest.get('libs', [])]


def owned_by(identity, selected):
    return any(identity.startswith(component + '/') for component in selected)


def execution_plan(items, only=None):
    """Resolve prerequisites by object reference, rejecting missing nodes/cycles."""
    by_name = dict(items)
    by_function = {item.function: name for name, item in items}
    if len(by_function) != len(items) or len(by_name) != len(items):
        raise ValueError('Walkthrough identities must be unique')
    selected = list(by_name)
    if only is not None:
        prefixes = [only] if isinstance(only, str) else list(only)
        selected = [name for name in by_name
                    if any(name == prefix or name.startswith(prefix.rstrip('/')+'/') for prefix in prefixes)]
        if not selected:
            raise ValueError('No matching walkthrough: '+' '.join(prefixes))
    ordered, chains, visiting = [], {}, set()
    def visit(name):
        if name in visiting:
            raise ValueError('Walkthrough dependency cycle: '+name)
        if name in chains:
            return
        visiting.add(name)
        item = by_name[name]
        parent = item.start_from
        chain = []
        if parent is not None:
            if parent not in by_function:
                raise ValueError('Walkthrough prerequisite is not exported: '+name)
            parent_name = by_function[parent]
            visit(parent_name)
            chain = chains[parent_name] + [(parent_name, by_name[parent_name])]
        chains[name] = chain
        visiting.remove(name)
        ordered.append((name, item))
    for name in selected:
        visit(name)
    return ordered, chains


def library_units(manifest):
    """The linked library units an image build lists among its `mods`.

    An X-Processor Pro build records each compiled library unit as `lib-<path>`
    beside the app mods (including units it compiles from a library's target
    section, like `lib-event-boot`); an arm32 build lists its libraries
    separately in `libs`."""
    return {row['name'] for row in manifest['mods']
            if isinstance(row.get('name'), str) and row['name'].startswith('lib-')}


def card_build_digest(card):
    """The SHA-256 of the build manifest an SD card image was composed from, as its manifest.json records it
    (`bundle` on an X-Processor 5 SD boot v2 card, whose `mods` is the resident loader's build; `ram_mods` on
    X-Processor 4 and X-Processor Pro cards; `mods` on the others), or None when it records none."""
    path = Path(card) / 'manifest.json'
    if not path.is_file():
        return None
    record = json.loads(path.read_bytes())
    for key in ('bundle', 'ram_mods', 'mods'):
        value = record.get(key) if isinstance(record, dict) else None
        if isinstance(value, dict) and isinstance(value.get('manifest_sha256'), str):
            return value['manifest_sha256']
    return None


def require_card_for_build(card, build):
    """Refuse an SD card composed from another build: a guide reads the build's symbols, so on a stale card it reads
    and writes the wrong addresses."""
    recorded = card_build_digest(card)
    if recorded is None:
        return
    actual = hashlib.sha256((Path(build) / 'manifest.json').read_bytes()).hexdigest()
    if recorded != actual:
        raise ValueError(f'SD card {card} was composed from build manifest {recorded[:12]}, not {Path(build)} '
                         f'({actual[:12]}); compose the card from this build')


def require_end_user_build(manifest, spec):
    """Require an image build to match the requested mod selection."""
    from tools.build_fujimod import built_mod_names, target_arch, target_backend
    from .grading import availability
    decisions = availability(manifest)
    names = set(decisions) - library_units(manifest)
    compiled = [row['name'] for row in manifest['mods']]
    target = spec['target']
    requested = tuple(spec['mods'])
    expected = allowed = set(requested)
    if target_backend(target) in ('xpp', 'xp4'):
        from decomp.tools.mod_ninja_xpp import Request, with_mod_dependencies
        expected = set(built_mod_names(target, requested))
        projected = with_mod_dependencies(Request(requested, target=target))
        # Optional owners reached only through an unavailable root may be
        # absent. An explicit root must always have an availability decision.
        allowed = set(built_mod_names(target, projected.specs))
    missing = sorted(expected - names)
    # A bundle also records that a mod of another boot path is unavailable here; only a built or
    # buildable mod outside the selection changes what the image is.
    extra = sorted(name for name in names - allowed if decisions[name]['available'])
    # An AArch64 body also runs emulator builds (loader install) and runtime builds: the camera trial
    # install, or the runtime build of its release bundle started from the bundle's SD card.
    image_modes = ('image', 'emulator', 'runtime') if target_arch(target) == 'aarch64' else ('image',)
    if (manifest['target'] != target or manifest.get('mode') not in image_modes
            or len(compiled) != len(set(compiled)) or missing or extra):
        raise ValueError(f"Walkthrough build must contain exactly the requested image set {spec['name']}"
                         f" (mode={manifest.get('mode')}, missing={missing}, extra={extra})")


def shipped_selection(target, build):
    """The release selection of the image a build directory holds. A bundle records its image mode
    beside its mods; a manual SD card ships without the autostart installer."""
    from tools.build_fujimod import image_selection, read_selection
    bundle = Path(build).parent/'fujimod.json'
    image_mode = json.loads(bundle.read_bytes())['image_mode'] if bundle.is_file() else None
    return image_selection(read_selection(target), image_mode)


def recording_selection(target, mods, build):
    """Use the shipped set by default, or validate an explicit local set."""
    selection = shipped_selection(target, build)
    if mods is None:
        return selection
    names = list(mods)
    if not names or len(names) != len(set(names)):
        raise ValueError('--mods needs unique mod names')
    for name in names:
        if not isinstance(name, str) or Path(name).name != name:
            raise ValueError('Invalid mod name in --mods: '+str(name))
        exists = (ROOT/'decomp/mods'/name/'mod.json').is_file() or any(
            json.loads(path.read_bytes()).get('name') == name
            for path in (ROOT/'decomp/mods').glob('*/xp4/mod.json'))
        if not exists:
            raise ValueError('Unknown FujiMod mod in --mods: '+name)
    # The image is packaged as the body's release SD card: an SD boot v2 card needs its confirming mod.
    if 'sd-boot-v2-runtime' in selection['required'].get(target, ()) and 'sd-boot-v2-runtime' not in names:
        names.append('sd-boot-v2-runtime')
    return dict(selection, name='explicit local mods', mods=names)


def validated_reports(reports, inventory, eligible, *, video=False):
    """Validate each eligible passing report and yield its observed coverage.

    Applies the release rules: strict provenance, complete verified evidence
    and non-fixture native inputs. eligible(walkthrough_id) selects the guides
    that count; video=True also requires the verified video pair. Yields
    (walkthrough_id, None) for an eligible non-integration report, otherwise
    (walkthrough_id, dict of covered surfaces, options and screens)."""
    from .reports import reports as recording_reports
    singletons = {item['identity'] for item in getattr(inventory, 'items', {}).values()
                  if item.get('choice_count') == 1}
    for path in recording_reports(reports):
        report = json.loads(path.read_bytes())
        if not isinstance(report, dict):
            raise ValueError('Invalid walkthrough report: '+str(path))
        if report.get('passed') is not True:
            continue
        report_identity = report.get('identity')
        if not isinstance(report_identity, dict):
            raise ValueError('Invalid walkthrough identity: '+str(path))
        if report.get('schema') != SCHEMA:
            continue
        walkthrough_id = report_identity.get('walkthrough')
        if not isinstance(walkthrough_id, str):
            raise ValueError('Invalid walkthrough identity: '+str(path))
        if not eligible(walkthrough_id):
            continue
        if report.get('mode') != INTEGRATION:
            yield walkthrough_id, None
            continue
        strict_execution(report.get('execution'))
        if not report.get('steps') or not report.get('poster'):
            raise ValueError('Incomplete walkthrough evidence: '+str(path))
        try:
            def recorded_file(name):
                if not isinstance(name, str) or not name:
                    raise ValueError('Walkthrough evidence lacks a recorded file')
                file = path.parent/name
                if not file.resolve().is_relative_to(path.parent.resolve()) or not file.is_file():
                    raise ValueError('Walkthrough evidence file is missing: '+str(file))
                return file
            for step in report['steps']:
                recorded_file(step.get('screenshot'))
                for icon in (*icons(step['title']), *icons(step['text'])):
                    recorded_file(icon['asset'])
                if not plain(step['title']).strip():
                    raise ValueError('Walkthrough step title is empty')
            if report.get('media') not in ('screenshots', 'video'):
                raise ValueError('Walkthrough media mode is missing or invalid')
            if report['media'] == 'screenshots' and any(field in report for field in ('video', 'video_clean')):
                raise ValueError('Screenshot walkthrough declares video')
            if video and report['media'] != 'video':
                raise ValueError('Hero walkthroughs need the verified video pair: '+walkthrough_id)
            for field in ('video', 'video_clean'):
                if field in report:
                    recorded_file(report[field])
            if report.get('media') == 'video' and not all(report.get(k) for k in ('video', 'video_clean')):
                raise ValueError('Walkthrough video pair is incomplete')
            recorded_file(report['poster'])
            if any(parent.get('passed') is not True for parent in report['prerequisites']):
                raise ValueError('Walkthrough prerequisite did not pass')
            covered = set()
            for event in report['interactions']:
                index = event.get('input_index')
                if type(index) is not int or not 0 <= index < len(report['inputs']):
                    raise ValueError('Coverage event lacks observed input evidence')
                edge = report['inputs'][index]
                if edge.get('pressed') is not True or edge.get('fixture') is not False:
                    raise ValueError('Coverage event lacks non-fixture observed input evidence')
                pair = event['surface'], event['item']
                if pair not in inventory.requirements:
                    raise ValueError('Unknown observed UI surface: '+str(pair))
                covered.add(pair)
            options = checked_options(report, inventory.option_requirements, singletons)
            screens = checked_screens(report, inventory.screen_requirements)
        except (KeyError, TypeError, AttributeError, OSError) as error:
            raise ValueError(f'Invalid walkthrough evidence in {path}: {error}') from error
        yield walkthrough_id, dict(covered=covered, options=options, screens=screens, report=report)


def coverage_report(build, reports, spec):
    inventory = Inventory(build)
    from .grading import availability
    disabled = [f for f in availability(inventory.manifest).values() if not f['available']]
    selected = set(components(inventory.manifest))
    require_end_user_build(inventory.manifest, spec)
    required = {(surface, name) for surface, name in inventory.requirements if owned_by(name, selected)}
    covered = set()
    required_options = {(name, index) for name, index in inventory.option_requirements
                        if owned_by(name, selected)}
    covered_options = set()
    required_screens = {key for key in inventory.screen_requirements if owned_by(key[1], selected)}
    covered_screens = set()
    dropped = []
    authored = list(walkthroughs(sorted(selected),target=inventory.manifest['target'],
                                 built=compiled(inventory.manifest),build=build,manifest=inventory.manifest,
                                 dropped=dropped))
    required_guides = {name for name, _ in authored}
    accepted, non_integration = [], set()
    for walkthrough_id, outcome in validated_reports(
            reports, inventory, lambda name: owned_by(name, selected)):
        if outcome is None:
            non_integration.add(walkthrough_id)
            continue
        covered.update(outcome['covered'])
        covered_options.update(outcome['options'])
        covered_screens.update(outcome['screens'])
        accepted.append(walkthrough_id)
    from . import choice_sets
    # Validate evidence against each actual row first, then count its declared
    # shared catalog once and require one exercised choice in every row.
    covered_options = choice_sets.covered_options(covered_options, required_options, inventory.choice_sets)
    required_options = choice_sets.options(required_options, inventory.choice_sets)
    covered_screens = choice_sets.covered_screens(covered_screens, required_screens,
                                                inventory.choice_sets, inventory.choice_rows)
    required_screens = choice_sets.screens(required_screens, inventory.choice_sets, inventory.choice_rows)
    missing = sorted(required-covered)
    missing_options = sorted(required_options-covered_options)
    missing_screens = sorted(required_screens-covered_screens)
    missing_guides = sorted(required_guides-set(accepted))
    non_integration = sorted(non_integration)
    result = dict(schema=3, selection=spec['name'],
                  passed=not (disabled or missing or missing_options or missing_screens or missing_guides or non_integration),
                  unavailable_mods=disabled,
                  accepted=accepted, required=sorted(required), covered=sorted(covered & required), missing=missing,
                  required_options=sorted(required_options), covered_options=sorted(covered_options & required_options),
                  missing_options=missing_options, required_screens=sorted(required_screens),
                  covered_screens=sorted(covered_screens & required_screens), missing_screens=missing_screens,
                  required_guides=sorted(required_guides), missing_guides=missing_guides,
                  dropped_guides=[dict(guide=name, reason=why) for name, why in sorted(dropped)],
                  non_integration=non_integration)
    return result


def check_release(build, reports, spec):
    from .grading import availability, reason
    manifest = json.loads((Path(build)/'manifest.json').read_bytes())
    require_end_user_build(manifest,spec)
    disabled = [f for f in availability(manifest).values() if not f['available']]
    result = coverage_report(build, reports, spec)
    if result['non_integration']:
        raise ValueError('Release walkthroughs must use integration mode: '
                         + ', '.join(result['non_integration']))
    from .grading import scorecard
    from .stage import record_progress
    items = list(walkthroughs(components(manifest), target=manifest['target'],
                              built=compiled(manifest), build=build, manifest=manifest))
    card = scorecard(manifest, items, reports, coverage=result)
    record_progress(manifest, card, items, Path(reports))
    if disabled:
        raise ValueError('Unavailable build mods remain failing: '+reason(disabled))
    if not result['passed']:
        raise ValueError('Walkthrough coverage missing for end-user release:\n' +
                         '\n'.join([f'  {surface}: {name}' for surface, name in result['missing']] +
                                   [f'  {"one option" if index == -1 else "option " + str(index)}: {name} (commit and postconditions required)'
                                    for name, index in result['missing_options']] +
                                   [f'  {surface} screen {index}: {name} (illustrated publication required)'
                                    for surface, name, index in result['missing_screens']] +
                                   [f'  guide {name} (successful matching recording required)' for name in result['missing_guides']]))
    return result


from .heroes import RELEASE_HERO_FLOWS


def release_hero_flows(path=RELEASE_HERO_FLOWS):
    """The contracted tier-2 flow list, without expanding the selected guides."""
    from .heroes import contracts
    return contracts(path)[0]


def not_offered(guide, manifest, dropped):
    """Why a build does not offer a guide (`dropped` holds discovery's (identity, reason) pairs), or None:
    a guide that is simply missing has no reason."""
    from .grading import availability, reason
    mod, reasons = guide.split('/')[0], dict(dropped)
    row = availability(manifest).get(mod)
    # The release ships a body's available selected mods (release_validation.shipped), so a
    # flow owned by a mod this build left unavailable is not applicable on this body.
    if row is not None and not row['available']:
        return 'unavailable: ' + reason([row])
    if guide in reasons or mod in reasons:
        return reasons.get(guide, reasons.get(mod))
    if mod not in compiled(manifest):
        return 'the build has no ' + mod
    return None


def check_heroes(build, reports, spec, flows=None, *, coverage=None, video=True):
    """Require each selected guide's contracted settings and scenario results.

    Documentation hero= declarations cannot remove or expand release scope.
    Options must have native commits and illustrated postconditions in the
    owning guide or its explicitly named recording parts, never an unrelated
    guide or a recording of a different flow.
    """
    from .grading import availability
    from .heroes import (contracts, validate_contract, required_options,
                         setting_item, checked_catalogs, checked_scenarios, unlisted_options)
    inventory = Inventory(build)
    require_end_user_build(inventory.manifest, spec)
    disabled = [f for f in availability(inventory.manifest).values() if not f['available']]
    built, dropped = compiled(inventory.manifest), []
    items = dict(walkthroughs(components(inventory.manifest), target=inventory.manifest['target'],
                              built=built, build=build, manifest=inventory.manifest, dropped=dropped))
    # A hero guide of a component whose guides this body's catalog selects is not
    # applicable when the selection leaves it out; a guide missing otherwise still fails.
    dropped += own_guide_reasons(inventory.manifest['target'])
    default_flows, default_coverage = contracts(RELEASE_HERO_FLOWS)
    flows = default_flows if flows is None else list(flows)
    coverage = default_coverage if coverage is None else coverage
    flow_of = {guide: name for name, guides in flows for guide in guides}
    if set(coverage) != set(flow_of):
        raise ValueError('Every selected hero guide needs an explicit coverage contract')
    for guide, contract in coverage.items():
        validate_contract(guide, contract)
    # Every body runs the same flows. A guide this body's build does not offer
    # (hardware it lacks, a feature it does not ship) is not applicable, with
    # the runner's reason; a guide that is simply missing still fails. The guides
    # of a mod this build left unavailable are authored, but do not apply either.
    unavailable = {row['name'] for row in disabled}
    not_applicable = {guide: why for guide in flow_of
                      if (guide not in items or guide.split('/')[0] in unavailable)
                      and (why := not_offered(guide, inventory.manifest, dropped))}
    coverage = {guide: contract for guide, contract in coverage.items() if guide not in not_applicable}
    flows = [(name, tuple(g for g in guides if g not in not_applicable)) for name, guides in flows]
    flows = [(name, guides) for name, guides in flows if guides]
    flow_of = {guide: name for name, guides in flows for guide in guides}
    # An applicable part is mandatory and shares only its own contract's proof.
    contract_of = {guide: guide for guide in flow_of}
    contracted = set(contract_of)
    for guide, contract in coverage.items():
        for part in contract.get('parts', []):
            if part in contracted:
                raise ValueError('Hero recording part belongs to multiple contracts: ' + part)
            contracted.add(part)
            if part not in items and (why := not_offered(part, inventory.manifest, dropped)):
                not_applicable[part] = why
                continue
            contract_of[part] = guide
            flow_of[part] = flow_of[guide]
    unauthored = sorted(set(flow_of) - set(items))
    if unauthored:
        raise ValueError('Release hero flows name guides this build does not author: '
                         + ', '.join(unauthored))
    settings = {guide: [(setting_item(inventory, setting)['identity'],
                         setting.get('options', 'linked'), required_options(inventory, setting))
                        for setting in contract['settings']]
                for guide, contract in coverage.items()}
    accepted, non_integration, unlisted = [], set(), set()
    required, covered, required_scenarios, covered_scenarios, missing_catalogs = set(), set(), set(), set(), set()
    for guide, rows in settings.items():
        for identity, source, pairs in rows:
            if source == 'native-offered':
                missing_catalogs.add((guide, identity))
            else:
                required.update((guide, item, index) for item, index in pairs)
        required_scenarios.update((guide, name) for name in coverage[guide]['scenarios'])
    for walkthrough_id, outcome in validated_reports(
            reports, inventory, flow_of.__contains__, video=video):
        if outcome is None:
            non_integration.add(walkthrough_id)
            continue
        report = outcome['report']
        catalogs = checked_catalogs(report, inventory)
        owner = contract_of[walkthrough_id]
        unlisted.update((owner, item, index) for item, index in unlisted_options(report, inventory))
        for identity, source, pairs in settings[owner]:
            if source == 'native-offered' and identity in catalogs:
                missing_catalogs.discard((owner, identity))
                pairs = catalogs[identity]
                required.update((owner, item, index) for item, index in pairs)
            covered.update((owner, item, index) for item, index in outcome['options'] & pairs)
        covered_scenarios.update((owner, name) for name in checked_scenarios(report))
        accepted.append(walkthrough_id)
    missing_guides = sorted(set(flow_of) - set(accepted))
    unlisted &= required - covered
    required -= unlisted
    missing_by_guide = sorted(required - covered)
    missing_options = sorted({(item, index) for _, item, index in missing_by_guide})
    missing_scenarios = sorted(required_scenarios - covered_scenarios)
    result = dict(schema=2, selection=spec['name'],
                  passed=not (missing_guides or missing_options or non_integration
                              or missing_scenarios or missing_catalogs),
                  unavailable_mods=disabled, flows=[dict(name=name, guides=list(guides))
                                                    for name, guides in flows],
                  heroes=sorted(flow_of), accepted=accepted, not_applicable=not_applicable,
                  missing_guides=missing_guides,
                  required_options=sorted({(item, index) for _, item, index in required}),
                  covered_options=sorted({(item, index) for _, item, index in covered & required}),
                  unlisted_options=sorted({(item, index) for _, item, index in unlisted}),
                  missing_options=missing_options, missing_options_by_guide=missing_by_guide,
                  required_scenarios=sorted(required_scenarios),
                  covered_scenarios=sorted(covered_scenarios & required_scenarios),
                  missing_scenarios=missing_scenarios, missing_catalogs=sorted(missing_catalogs),
                  non_integration=sorted(non_integration))
    if result['non_integration']:
        raise ValueError('Release hero walkthroughs must use integration mode: '
                         + ', '.join(result['non_integration']))
    if not result['passed']:
        raise ValueError('Hero coverage missing for end-user release:\n' +
                         '\n'.join([f'  guide {name} ({flow_of[name]}: successful video recording required)'
                                    for name in missing_guides] +
                                   [f'  option {index}: {name} ({guide}: commit and postconditions required)'
                                    for guide, name, index in missing_by_guide] +
                                   [f'  scenario {name}: {guide} (native action and illustrated postconditions required)'
                                    for guide, name in missing_scenarios] +
                                   [f'  offered options: {item} ({guide}: illustrated native picker evidence required)'
                                    for guide, item in sorted(missing_catalogs)]))
    return result


def failure_reason(error):
    """Keep message-less assertions useful in reports and worker summaries."""
    reason = f'{type(error).__name__}: {error}'
    if not str(error):
        frames = traceback.extract_tb(error.__traceback__)
        if frames:
            frame = frames[-1]
            # Reports are published: name a checkout file by its repository path.
            path = Path(frame.filename).resolve()
            root = Path(__file__).resolve().parents[2]
            filename = path.relative_to(root).as_posix() if path.is_relative_to(root) else frame.filename
            reason = f'{type(error).__name__} at {filename}:{frame.lineno}'
            if frame.line:
                reason += ': ' + frame.line
    return reason


def save_at_end(guide):
    """Lean evidence: write guide.json when the guide ends, not after every step.

    Failures still save their complete report (steps, error and traceback)."""
    save = getattr(guide, 'save', None)
    if save is None:
        return guide

    def final_save():
        if getattr(guide, '_inside_step', False):
            return
        save()
    guide.save = final_save
    return guide


def guide_source(item):
    """The file a guide was imported from (repository path) and its SHA-256, or None for a guide
    without a source file."""
    source = getattr(item, 'source', None)
    if source is None:
        return None
    path = Path(source).resolve()
    return dict(file=path.relative_to(ROOT).as_posix() if path.is_relative_to(ROOT) else path.name,
                sha256=hashlib.sha256(path.read_bytes()).hexdigest())


def run_walkthrough(inventory, item, name, output, camera_factory, *, prerequisites=(), blocked_by=None,
                    restored=(), video=False, mode='integration', trace=None,
                    camera_construction=True, require_focalized_menu=False,
                    cpu_seconds=WALKTHROUGH_TIMEOUT_SECONDS, progress_source='tools.walkthroughs.run',
                    seeds_card_files=True):
    """One isolated run; even boot/tool setup failures leave a failed report.

    Every compiler build mode requires strict execution. `cpu_seconds` is the
    host-CPU limit; only a body that declares a guest-time budget raises it.
    `seeds_card_files=False` is a physical camera's own SD card: the card files
    of guides that observe their precondition there are not requested."""
    camera = guide = None
    ran = False
    if output.exists():
        return f'{name}: Use a fresh walkthrough output directory: {output}', camera
    from fujimod import perf
    from .grading import unavailable, write_unavailable
    mode = checked_mode(mode)
    perf.begin_guide(name)
    disabled = unavailable(inventory.manifest, name.split('/')[0])
    if disabled:
        return write_unavailable(output, name, item, disabled,
                                 performance=perf.end_guide(), mode=mode), camera
    limit = cpu_seconds if cpu_seconds != WALKTHROUGH_TIMEOUT_SECONDS else catalog_time_limit(inventory.manifest.get('target'))
    instructions = catalog_instruction_budget(inventory.manifest.get('target'))
    # The build decides which runs check the cores' data caches (tools/walkthroughs/data_cache.py).
    from .data_cache import build_storage
    try:
        checked, checked_error = build_storage(inventory), None
    except (OSError, ValueError) as error:
        checked, checked_error = (), error
    # The build decides which runs fail on a refused cache-maintenance range (tools/walkthroughs/cache_refusal.py).
    from .cache_refusal import ROUNDED, build_site, checker, lister
    try:
        refusals, refusals_error = build_site(inventory), None
        rounded = build_site(inventory, ROUNDED)
    except (OSError, ValueError) as error:
        refusals, refusals_error, rounded = None, error, None
    if checked or getattr(item.function, 'walkthrough_data_cache_timing', False):
        # Every RAM access of a modeled data cache takes the slow path (about 4x).
        limit *= 4
    with walkthrough_time_limit(limit):
        try:
            # Reserve the fresh destination and check media tools before booting.
            from .media_policy import MediaGuide
            from .reels import assignments
            require_focalized_menu |= video and mode == INTEGRATION and name in assignments().values()
            guide = MediaGuide(None, output, identity=dict(walkthrough=name),
                          title=item.title, role=getattr(item, 'role', None), feature=getattr(item, 'feature', None),
                          hero=getattr(item, 'hero', ()), video=video,
                          require_focalized_menu=require_focalized_menu)
            guide.report['mode'] = mode
            if (source := guide_source(item)) is not None:
                guide.report['source'] = source
            from . import evidence
            if evidence.lean_run():
                save_at_end(guide)
            chain = [key for key, _ in prerequisites] or list(restored)
            guide.report['start_from'] = chain[-1] if chain else None
            guide.report['stage'] = 'setup'
            if blocked_by:
                guide.report['stage'] = 'prerequisite'
                raise RuntimeError('Prerequisite walkthrough failed: '+blocked_by)
            from .fixtures import boot_options, placed_phone
            if checked_error is not None:
                raise checked_error
            if refusals_error is not None:
                raise refusals_error
            functions = [parent.function for _, parent in prerequisites] + [item.function]
            with perf.span('setup'):
                options = boot_options(functions, mode=mode, seeded=seeds_card_files)
                if checked:
                    # From the build, not the guide: every camera of a run gets
                    # the same value, so it is not part of `boot_identity`.
                    options['data_cache_checked'] = checked
                if phone := options.get('phone'):
                    # Each run's own port, so not part of `boot_identity` either.
                    options['phone'] = phone = placed_phone(phone)
                if camera_construction:
                    with _run_detail_span('camera-board-construction', guide=name):
                        camera = camera_factory(inventory, output, **options)
                else:
                    camera = camera_factory(inventory, output, **options)
                if phone:
                    camera.phone = phone
            guide.camera = camera
            guide.report['stage'] = 'qualification'
            guide.report['execution'] = camera.execution_provenance()
            strict_execution(guide.report['execution'])
            if refused := checker(refusals, camera):
                refused('by the time the guide starts')
                guide.step_check = refused
            guide.report['stage'] = 'execution'
            ran = True
            from .instruction_budget import InstructionBudget
            budget = InstructionBudget(instructions) if instructions is not None else None
            # A physical camera has no guest instruction counter: its runs keep the CPU limit only.
            if budget is not None and not budget.arm(getattr(camera, 'board', None)):
                budget = None
            try:
                guide.run(item.function, prerequisites=[(key, parent.function) for key, parent in prerequisites],
                          restored=restored)
            finally:
                if budget is not None:
                    budget.disarm()
                    guide.report['guest_instruction_budget'] = budget.record()
                    # Guide.run saved its report already; a failure saves it again below.
                    guide.save()
                record_residency(camera, guide)
            strict_execution(camera.execution_provenance())
            focal_work_failure(camera)
            lifetime_full(guide.report)
            if refused:
                refused('by the end of the guide')
            if listed := lister(rounded, camera):
                # The call sites a rounding body still relies on (decomp/mods/lib/caches/include/fm_caches.h).
                guide.report['cache_rounded'] = listed()
            if require_focalized_menu:
                from .media_receipt import require_receipt
                require_receipt(guide.report, output, required=True)
        except BaseException as error:
            reason = failure_reason(error)
            if guide is not None:
                guide.report.update(passed=False, error=reason,
                                    traceback=traceback.format_exc())
                if isinstance(error, Exception) and guide.report['stage'] == 'execution':
                    record_failure_frame(camera, guide, reason, assertion=isinstance(error, AssertionError))
                guide.report.setdefault('performance', perf.end_guide())
                guide.save()
            else:
                performance = perf.end_guide()
                if output.exists():
                    return f'{name}: {reason}', camera
                output.mkdir(parents=True, exist_ok=False)
                record = dict(schema=SCHEMA, passed=False, title=item.title,
                    role=getattr(item, 'role', None), feature=getattr(item, 'feature', None),
                    steps=[], inputs=[], interactions=[],
                    fixtures=[], prerequisites=[],
                    identity=dict(walkthrough=name), mode=mode,
                    stage='setup', error=reason, traceback=traceback.format_exc(),
                    performance=performance)
                temporary = output/'.guide.json.tmp'
                temporary.write_text(json.dumps(record, separators=(',', ':'))+'\n')
                os.replace(temporary, output/'guide.json')
            if not isinstance(error, (Exception, WalkthroughTimeLimit)):
                raise
            return f'{name}: {reason}', camera
        finally:
            # Guide.run owns cleanup once execution starts, including failure.
            if not ran and camera is not None:
                camera.stop_recording()
            if trace is not None:
                perf.write_chrome_trace(
                    Path(trace) / (name.replace('/', '__') + '.json'))
    if evidence.full() and importlib.util.find_spec('tools.bringup.progress'):
        from tools.bringup import progress      # a source release keeps no milestone ledger
        progress.record_mod_effect(inventory.manifest, guide.report, source=progress_source)
    return None, camera


# FM_FocalError codes for posted work that was refused or never started,
# or for a run that overflowed a runtime stack
# (lib/focal-host/include/fm_focal_host.h): any guide fails on them.
FOCAL_WORK_FAILURES = {-100: 'ASSET_POST', -125: 'STEP_POST', -126: 'STEP_NOT_RUN',
                       -127: 'GLYPH_JOB_NOT_RUN', -128: 'STACK_OVERFLOW'}


def focal_work_failure(camera):
    """Fail when FM_FocalDisplayStatus.failure (offset 20, signed) holds one of
    FOCAL_WORK_FAILURES."""
    base = getattr(camera, 'symbols', {}).get('FM_FocalDisplayStatus')
    if base is None:
        return
    failure = (camera.word(base + 20) ^ 1 << 31) - (1 << 31)
    if failure in FOCAL_WORK_FAILURES:
        raise AssertionError(f'Focal runtime failed: {FOCAL_WORK_FAILURES[failure]} ({failure})')


def record_residency(camera, guide):
    """Record, after a guide passed or failed, the evidence that fixed-size mod
    tables are sized from: the lifetime registry's high-water mark and refused
    claims (lib/lifetime FM_lifetime_peak, FM_lifetime_refused) and the
    MakerNote rule count (lib/makernote FM_makernote_rule_count)."""
    symbols = getattr(camera, 'symbols', {})
    words = {key: symbols.get(name) for key, name in (
        ('peak', 'FM_lifetime_peak'), ('refused', 'FM_lifetime_refused'), ('rules', 'FM_makernote_rule_count'))}
    if all(address is None for address in words.values()):
        return
    try:
        values = {key: camera.word(address) for key, address in words.items() if address is not None}
    except Exception as error:
        guide.report['residency_error'] = failure_reason(error)
    else:
        if 'peak' in values and 'refused' in values:
            guide.report['lifetime'] = dict(peak=values['peak'], refused=values['refused'])
        if 'rules' in values:
            guide.report['makernote_rules'] = (values['rules'] ^ 1 << 31) - (1 << 31)
    guide.save()


def lifetime_full(report):
    """Fail a guide whose run filled the lifetime registry."""
    refused = report.get('lifetime', {}).get('refused')
    if refused:
        raise AssertionError(f'lifetime registry full: {refused} claims refused')


def record_failure_frame(camera, guide, reason, *, assertion):
    """Preserve available scanout without changing the failed assertion."""
    field = 'assertion_failure' if assertion else 'execution_failure'
    failure = guide.report[field] = dict(error=reason)
    read_frame = getattr(camera, 'failure_frame', None)
    if read_frame is not None:
        try:
            frame = read_frame()
            if frame is not None:
                name = field.replace('_', '-') + '.png'
                frame.save(guide.output / name)
                failure['screenshot'] = name
        except Exception as error:
            failure['screenshot_error'] = failure_reason(error)


def forest(items, chains, *, mode='integration'):
    """Walkthroughs as trees that share one camera: (roots, children, preboot).

    A recorded prerequisite and its child share a tree when their preboot
    inputs agree. An unrecorded prerequisite is replayed from a root. Roots
    with the same preboot inputs are consecutive, in first-declared order, so
    run_plan holds one booted camera at a time rather than one per
    interleaved preboot (each about 1.2 GB on X-E2S)."""
    with _run_detail_span('imports', scope='walkthrough-fixtures'):
        from .fixtures import boot_identity, merged_cold_boot, merged_phone
    mode = checked_mode(mode)
    by_name = dict(items)

    def preboot(name):
        functions = [parent.function for _, parent in chains[name]] + [by_name[name].function]
        # A cold-boot guide never resumes another guide's boot, and a resumed camera would still
        # hold the port of the first one's phone.
        return (boot_identity(functions, mode=mode),
                name if merged_cold_boot(functions) or merged_phone(functions) else None)

    children, roots = {}, []
    for name, _ in items:
        parent = chains[name][-1][0] if chains[name] else None
        if parent in by_name and preboot(parent) == preboot(name):
            children.setdefault(parent, []).append(name)
        else:
            roots.append(name)
    keys = {name: preboot(name) for name in roots}
    first = {}
    for name in roots:
        first.setdefault(keys[name], len(first))
    return sorted(roots, key=lambda name: first[keys[name]]), children, preboot


def still_path_guide(functions):
    """Whether a guide, with its prerequisites, boots on the modelled still path.

    That is the board profile `fixtures.still_capture_inputs` selects (the stock runner's still_path_feature).
    The XP4 adapters' request_still_path turns it into XT5_STILL_PATH=real for the rest of the process, and the
    native module reads that variable once, at its first board: one process runs one still path."""
    from .fixtures import merged_profile
    profile = merged_profile(functions)
    return isinstance(profile, dict) and profile.get('inputs') == 'still-capture'


def partition(items, chains, jobs, *, mode='integration', cost=None, still_path_apart=True):
    """Balance guide trees and keep compatible boots together where they fit.

    With still_path_apart, a bucket never holds both still-path trees (still_path_guide) and other trees, as
    each bucket runs in one process. Each kind gets its share of the jobs, at least one each; with one job the
    two kinds are two buckets, which run_parallel runs one after the other."""
    roots, children, preboot = forest(items, chains, mode=mode)

    def tree(name):
        return [name] + [n for kid in children.get(name, []) for n in tree(kid)]
    by_name = dict(items)
    still = [name for name in roots if still_path_apart and still_path_guide(
        [parent.function for _, parent in chains[name]] + [by_name[name].function])]
    if not still or len(still) == len(roots):
        return _balance(roots, tree, preboot, jobs, cost)
    plain = [name for name in roots if name not in still]

    def weight(names):
        return sum(cost(n) if cost is not None else 1 for name in names for n in tree(name))
    share = min(max(round(jobs * weight(still) / (weight(still) + weight(plain))), 1), max(jobs - 1, 1))
    return _balance(plain, tree, preboot, max(jobs - share, 1), cost) + _balance(still, tree, preboot, share, cost)


def _balance(roots, tree, preboot, jobs, cost):
    """Balance these guide trees over at most jobs buckets (partition)."""
    buckets = [[] for _ in range(max(1, min(jobs, len(roots))))]
    if cost is not None:
        work = [(sum(cost(name) for name in names), names) for names in map(tree, roots)]
        loads = [0] * len(buckets)
        boots = [set() for _ in buckets]
        for duration, names in sorted(work, key=lambda job: job[0], reverse=True):
            key = preboot(names[0])
            selected = min(range(len(buckets)), key=lambda index: (loads[index], key not in boots[index]))
            buckets[selected].extend(names)
            loads[selected] += duration
            boots[selected].add(key)
        return [bucket for bucket in buckets if bucket]

    trees = sorted(map(tree, roots), key=len, reverse=True)
    for names in trees:
        min(buckets, key=len).extend(names)
    if len(buckets) == 1:
        return [bucket for bucket in buckets if bucket]
    limit = max(map(len, buckets))
    grouped = [[] for _ in buckets]
    boots = [set() for _ in buckets]
    for names in trees:
        key = preboot(names[0])
        available = [index for index, bucket in enumerate(grouped)
                     if len(bucket) + len(names) <= limit]
        if not available:
            return buckets
        selected = min(available, key=lambda index: (key not in boots[index], len(grouped[index])))
        grouped[selected].extend(names)
        boots[selected].add(key)
    return grouped if all(grouped) else buckets


def run_parallel(args, buckets, *, jobs=None):
    """Run each bucket in its own worker process, at most jobs at once (all when None); returns failure lines."""
    import threading
    global _RUN_PERFORMANCE, _WORKER_RUN_PERFORMANCES
    _RUN_PERFORMANCE = None
    _WORKER_RUN_PERFORMANCES = []
    failures, workers, reports = [], [], []
    with tempfile.TemporaryDirectory(prefix='walkthrough-run-spans-') as temporary:
        finished = []

        def finish(process, thread, lines, report_path):
            nonlocal failures
            process.wait()
            thread.join()
            failures += [line[len('FAILED '):].rstrip() for line in lines if line.startswith('FAILED ')]
            if process.returncode and not any(line.startswith('FAILED ') for line in lines):
                failures.append('worker exited %d: %s' % (process.returncode, (lines[-1] if lines else '').rstrip()))
            if report_path.is_file():
                try:
                    _WORKER_RUN_PERFORMANCES.append(json.loads(report_path.read_bytes()))
                except (OSError, ValueError) as error:
                    print(f'Unable to read worker performance spans: {error}', flush=True)
            finished.append(process)
        for index, names in enumerate(buckets):
            if jobs is not None and index - len(finished) >= jobs:
                finish(*workers[len(finished)], reports[len(finished)])
            command = [sys.executable, '-m', 'tools.walkthroughs', 'run', '--target', args.target,
                       '--build', str(args.build), '--out', str(args.out), '--jobs', '1', '--worker', '--exact', '--only', *names]
            command += ['--mode', args.mode]
            if getattr(args, 'card', None) is not None: command += ['--card', str(args.card)]
            if getattr(args, 'video', False): command += ['--video']
            if getattr(args, 'video_for', None) is not None:
                command += ['--video-for', *args.video_for]
            if getattr(args, 'site_media', False): command += ['--site-media']
            if getattr(args, 'site_catalog', None) is not None:
                command += ['--site-catalog', str(args.site_catalog)]
            if getattr(args, 'direct_boot', False): command += ['--direct-boot']
            if getattr(args, 'completion_dir', None) is not None:
                command += ['--completion-dir', str(args.completion_dir)]
            if getattr(args, 'require_focalized_menu', False): command += ['--require-focalized-menu']
            if getattr(args, 'mods', None): command += ['--mods', *args.mods]
            if getattr(args, 'trace', None): command += ['--trace', str(Path(args.trace).resolve())]
            if getattr(args, 'settings_reference', None) is not None:
                command += ['--settings-reference', str(Path(args.settings_reference).resolve())]
            report_path = Path(temporary)/f'worker-{index+1}.json'
            worker_env = dict(os.environ,
                              FUJIMOD_WALKTHROUGH_RUN_PERFORMANCE=str(report_path),
                              FUJIMOD_WALKTHROUGH_RUN_LABEL=f'{index+1}/{len(buckets)}')
            output_lock = getattr(args, 'output_lock', None)
            process = subprocess.Popen(command, cwd=ROOT, env=worker_env,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                       pass_fds=() if output_lock is None else (output_lock,))
            lines = []

            def relay(process=process, lines=lines, label=f'[{index+1}/{len(buckets)}] '):
                for line in process.stdout:
                    lines.append(line)
                    print(label + line, end='', flush=True)
            thread = threading.Thread(target=relay, daemon=True)
            thread.start()
            workers.append((process, thread, lines))
            reports.append(report_path)
        for (process, thread, lines), report_path in zip(workers[len(finished):], reports[len(finished):]):
            finish(process, thread, lines, report_path)
    return failures


FORK_CHUNK = int(os.environ.get('FUJIMOD_WALKTHROUGH_CHUNK') or 8)


def fork_chunks(roots, children, preboot, size=FORK_CHUNK):
    """Whole trees grouped by preboot key, packed into lists of at most size guides.

    A tree (a root and every guide that resumes it) never splits. Trees with
    the same preboot key share a chunk while it has room, so one boot serves
    them all, exactly as in one serial worker."""
    def tree(name):
        return [name] + [n for kid in children.get(name, []) for n in tree(kid)]
    groups = {}
    for name in roots:
        groups.setdefault(preboot(name), []).append(tree(name))
    chunks = []
    for trees in groups.values():
        chunk = []
        for names in trees:
            if chunk and len(chunk) + len(names) > size:
                chunks.append(chunk)
                chunk = []
            chunk.extend(names)
        if chunk:
            chunks.append(chunk)
    # Longest first, so the pool's tail is short.
    return sorted(chunks, key=len, reverse=True)


def _run_forked(inventory, items, chains, out, open_camera, roots, children, preboot, fork, *,
                mode, **options):
    """Run the plan in at most fork forked workers of this (warm, not yet booted) process.

    This process has imported the harness, loaded the inventory and planned
    the run, but has never booted an emulator: the native GPU context and its
    threads do not exist yet, so a fork is safe (fork_pool.py). Each worker
    takes one chunk (fork_chunks) and runs the ordinary serial plan on it,
    booting once per preboot key, then exits and returns its memory. Compared
    with separate --only invocations of the same size, imports, inventory and
    planning happen once, and workers run in parallel."""
    from .fork_pool import ForkPool
    by_name = dict(items)
    chunks = fork_chunks(roots, children, preboot)
    print(f'Forking {len(chunks)} workers (at most {fork} at once) for {len(items)} walkthroughs', flush=True)
    failures = []
    labels = {}

    def job(names):
        chosen = set(names)
        records = []
        result = run_plan(inventory, [row for row in items if row[0] in chosen], chains, out, open_camera,
                          mode=mode, fork=0, history_sink=records, **options)
        return dict(failures=result, history=records)

    def finished(label, result, error):
        from .history import append, entry, history_path
        path = history_path(out)
        if error is None:
            failures.extend(result.get('failures') or [])
            for record in result.get('history') or ():
                append(path, record)
            return
        # The worker died without reporting (crash or kill): every guide it
        # had not finished gets a failed record, so evidence and gates see it.
        for name in labels[label]:
            destination = out/name
            if (destination/'guide.json').exists():
                # Finished before the worker died: record its actual result.
                try:
                    report = json.loads((destination/'guide.json').read_bytes())
                except (OSError, ValueError):
                    report = None
                if isinstance(report, dict):
                    append(path, entry(name, mode, report.get('passed') is True,
                                       report.get('performance')))
                    continue
            failures.append(f'{name}: {error}')
            print(f'FAILED {name}: {error}', flush=True)
            destination.mkdir(parents=True, exist_ok=True)
            (destination/'guide.json').write_text(json.dumps(dict(
                schema=SCHEMA, passed=False, title=by_name[name].title, identity=dict(walkthrough=name),
                mode=mode, stage='forked-worker', error=error, steps=[], inputs=[], interactions=[],
                fixtures=[], prerequisites=[]), indent=2)+'\n')
            append(path, entry(name, mode, False, None))

    # Later workers start with the modules earlier workers imported (fork_pool warm_imports).
    with ForkPool(fork, on_result=finished, warm_imports=True) as pool:
        for index, names in enumerate(chunks):
            label = f'worker {index+1}/{len(chunks)}'
            labels[label] = names
            pool.submit(label, job, names)
    return failures


def replace_result(destination):
    """Delete a replaced guide result; only the current run's files may remain."""
    destination = Path(destination)
    if destination.exists():
        shutil.rmtree(destination)
    return destination


def clear_output(directory):
    """Remove a run directory's contents while keeping its locked inode."""
    for child in Path(directory).iterdir():
        if child.is_dir() and not child.is_symlink():
            shutil.rmtree(child)
        else:
            child.unlink()


def run_plan(inventory, items, chains, out, open_camera, *, video=False,
             mode='integration', trace=None, require_focalized_menu=False, site_media=False, fork=0,
             video_for=None, completion_dir=None, site_catalog=None, history_sink=None):
    """Run every walkthrough once, resuming checkpoints instead of replaying.

    Walkthroughs that ask for the same boot (`fixtures.boot_identity`) share one
    booted camera: a top-level walkthrough resumes the checkpoint taken after
    boot and shared preparation, and a walkthrough with start_from resumes the
    checkpoint taken at the end of its prerequisite's own recording. A root
    replays its chain, including when it resumes a shared boot checkpoint.

    fork=N runs the plan in forked workers (see _run_forked). Returns the
    failure messages."""
    global _RUN_PERFORMANCE, _WORKER_RUN_PERFORMANCES
    _WORKER_RUN_PERFORMANCES = []
    _RUN_PERFORMANCE = dict(process_started=_PROCESS_STARTED, spans=[
        _span_record('imports', _IMPORTS_STARTED, _IMPORTS_FINISHED,
                     scope='walkthrough-runner-module'), *_PENDING_RUN_SPANS],
        guides=[], last_guide_end=None, last_guide_name=None, current_guide=None,
        finished=None)
    _PENDING_RUN_SPANS.clear()
    perf_import_started = _clock_sample()
    from fujimod import perf
    _RUN_PERFORMANCE['spans'].append(
        _span_record('imports', perf_import_started, _clock_sample(),
                     scope='fujimod.perf'))
    _install_run_performance_capture(perf)

    by_name = dict(items)
    video_for = None if video_for is None else frozenset(video_for)
    mode = checked_mode(mode)
    roots, children, preboot = forest(items, chains, mode=mode)
    if fork:
        from .fork_pool import ForkPool
        if ForkPool.available():
            return _run_forked(inventory, items, chains, out, open_camera, roots, children, preboot, fork,
                               video=video, mode=mode, trace=trace,
                               require_focalized_menu=require_focalized_menu, site_media=site_media,
                               video_for=video_for, completion_dir=completion_dir, site_catalog=site_catalog)
        print(f'--fork {fork}: forked workers need Linux; running serially', flush=True)
    with _run_detail_span('imports', scope='run-plan'):
        from collections import Counter
        import gc
        from .progress import Progress
        from . import evidence
    remaining = Counter(preboot(name) for name in roots)
    failures, failed, cameras = [], set(), {}
    progress = Progress(len(items))
    FAILED = object()
    lean = evidence.lean_run()
    published, prerequisites_passed = [], []

    def resume(camera, snapshot, name, *, source='parent'):
        if camera is None or snapshot is None:
            return None
        try:
            with _run_detail_span('restore', guide=name, source=source):
                return camera.resume(snapshot, out/name)
        except Exception as error:
            print(f'Resume failed, booting {name} fresh: {error}', flush=True)
            return None

    def from_base(key, name):
        camera = cameras.get(key)
        return resume(camera, getattr(camera, 'base', None), name, source='base')

    def run(name, start, *, from_parent=False):
        """start() supplies a resumed camera or None to boot. Returns the
        camera left reusable, None, or FAILED when a failure ran on a camera
        that later guides must not reuse."""
        item = by_name[name]
        destination = out/name
        camera = start()
        if camera is None:
            # A camera that no guide resumes any more is still in reference
            # cycles. Free its board (about 1 GB on X70) before booting another.
            gc.collect()
        print(f'Running {name}: {item.title}' + (' (resumed)' if camera else ''), flush=True)
        blocked = next((key for key, _ in chains[name] if key in failed), None)
        restored = [key for key, _ in chains[name]] if from_parent and camera is not None else []
        replace_result(destination)
        camera_construction = camera is None
        resumed = camera
        factory = open_camera if camera is None else lambda *_, **__: resumed
        record_video = video and (video_for is None or name in video_for)
        failure, camera = run_walkthrough(inventory, item, name, out/name, factory,
            prerequisites=() if restored else chains[name], blocked_by=blocked, restored=restored,
            video=record_video, mode=mode, trace=trace, camera_construction=camera_construction,
            require_focalized_menu=require_focalized_menu and record_video)
        try:
            saved = json.loads((destination/'guide.json').read_bytes())
        except (OSError, ValueError):
            saved = {}
        performance = saved.get('performance')
        from .history import entry, record
        if history_sink is None:
            record(out, name, mode, not failure, performance)
        else:
            history_sink.append(entry(name, mode, not failure, performance))
        if failure:
            failed.add(name)
            failures.append(failure)
            print('FAILED '+failure, flush=True)
        else:
            if site_media and record_video and mode == INTEGRATION:
                from .media_store import publish
                prepared = {} if site_catalog is None else dict(site_catalog=site_catalog, hero=item.hero)
                if not publish(destination, inventory, **prepared):
                    raise ValueError(f'Cannot publish walkthrough {name}: {destination}')
            if completion_dir is not None:
                if record_video:
                    completed = completion_dir/name
                    completed.parent.mkdir(parents=True, exist_ok=True)
                    completed.touch(exist_ok=False)
                    if site_media and mode == INTEGRATION:
                        # Published above; otherwise the caller ingests
                        # this run directory after the completion mark.
                        published.append(destination)
                else:
                    prerequisites_passed.append(destination)
            print('PASSED '+name, flush=True)
        for reason in saved.get('not_checked', ()):
            print(f'NOT CHECKED {name}: {reason}', flush=True)
        print(progress.finished(performance), flush=True)
        kids = children.get(name, [])
        if kids and not failure and camera is not None:
            with _run_detail_span('checkpoint', guide=name, children=len(kids)):
                snapshot = camera.checkpoint()
        else:
            snapshot = None
        clean = not failure
        for kid in kids:
            if run(kid, lambda kid=kid: resume(camera, snapshot, kid), from_parent=True) is FAILED:
                # Resuming restores guest state, not the camera's Python
                # state; later siblings boot fresh and replay their chain.
                clean = False
                camera = snapshot = None
        if lean and not failure and completion_dir is None:
            # Children that resumed from this guide may read its files, so a
            # pass shrinks only after its subtree has finished.
            evidence.shrink_pass(destination)
        return camera if clean else FAILED

    for name in roots:
        key = preboot(name)
        camera = run(name, lambda: from_base(key, name))
        if completion_dir is not None:
            # A later child may read any ancestor's output. Release the
            # published copies only once the entire tree has finished.
            for destination in published:
                shutil.rmtree(destination)
            if camera is FAILED:
                # Retain the failed tree and stop taking on new work in this
                # worker, bounding diagnostics to one tree per worker.
                break
            for destination in prerequisites_passed:
                shutil.rmtree(destination)
            published.clear()
            prerequisites_passed.clear()
        remaining[key] -= 1
        if remaining[key] and camera is not None and getattr(camera, 'base', None) is not None:
            cameras[key] = camera
        if camera is None or camera is FAILED:
            cameras.pop(key, None)
        if not remaining[key]:
            cameras.pop(key, None)
            camera = None
            # Boards, devices and checkpoints contain cycles. Release native
            # engines once no later root can reuse their preboot state.
            gc.collect()
    return failures


def labels_path(out, target):
    """Where a docs run writes the labels it resolved when no --labels-out is named."""
    return Path(out).parent/f'menu-labels-{target}.json'


def write_docs(out, build=None, preview=None, site_data=None, *, labels=None, labels_out=None, text_only=False,
               check_site_data=False, site_assets=True, shared_boot=True, menu_labels=True):
    """docs.json from each selected mod's docs.toml. `labels` names a labels
    file (a release's validation/menu-labels-<firmware>.json) to resolve menu
    references with; without one, boot `build` to resolve them and write them
    to `labels_out` (default: beside `out`). Return the rendered catalog and
    the guides used to validate its heroes.

    Without menu_labels, check the documents against the build's compiled menu
    inventory and stop: a body whose walkthrough catalog has no stock menu model
    (an XP4 body's) cannot boot for the label pass. Nothing is written."""
    import tempfile
    from . import docs
    from .reports import output_allowed
    if not output_allowed(out, ROOT):
        raise ValueError('docs.json must be in an ignored build directory')
    if build is None and labels is None:
        raise ValueError('docs needs --build to resolve menu labels or --labels FILE to read them')
    if labels is not None and labels_out is not None:
        raise ValueError('--labels-out names where resolved labels go; --labels reads them instead')
    out.parent.mkdir(parents=True, exist_ok=True)
    stored = json.loads(Path(labels).read_text()) if labels is not None else None
    if build is None:
        target, mods, menus = stored['target'], stored['mods'], stored['menus']
    else:
        inventory = Inventory(build)
        target = inventory.manifest['target']
        mods = [m['name'] for m in inventory.manifest['mods']]
        menus = docs.menu_facts(inventory)
        if stored is not None and stored['target'] != target:
            raise ValueError(f'{labels} holds {stored["target"]} labels, not the {target} build\'s')
    documents = docs.body_documents(docs.read(mods), menus, target)
    features, cards = docs.check(documents, menus, target=target)
    declared = []
    if not text_only:
        found = walkthroughs(mods, target=target) if build is None else walkthroughs(
            components(inventory.manifest), target=target, built=compiled(inventory.manifest),
            build=build, manifest=inventory.manifest)
        declared = list(found)
        docs.check_heroes(cards, {name: item.hero for name, item in declared if item.hero})
    sprite = (ROOT/'fujimod/apps/web/src/ui/assets/feature-icons.svg').read_text()
    docs.check_icons(features, re.findall(r'<symbol id="([^"]+)"', sprite))
    outline = docs.outline_entries(documents, menus, target=target)
    if not menu_labels:
        if build is None:
            raise ValueError('Checking docs without the label pass needs a build')
        return None

    def render_catalog(stored):
        return docs.render(features, cards, docs.stored_resolver(stored), menus, outline)

    if stored is None:
        from emulator.viewer.camera import Camera
        with tempfile.TemporaryDirectory(dir=out.parent) as scratch:
            camera = Camera.open(inventory, Path(scratch)/'camera', shared_boot=shared_boot)
            try:
                docs.prepare_catalog_camera(camera, Path(scratch)/'setup')
                with docs.camera_resolver(camera) as resolve:
                    stored = docs.labels_from_build(target, mods, menus, docs.stock_references(features, cards), resolve)
                result = render_catalog(stored)
                if 'FM_Menu_getRootId' in camera.symbols:
                    stored['menu_order'] = docs.observe_outline_order(camera, result)
            finally:
                try:
                    camera.stop_recording()
                finally:
                    camera.board.close()
        written = Path(labels_out) if labels_out is not None else labels_path(out, target)
        written.parent.mkdir(parents=True, exist_ok=True)
        written.write_text(docs.labels_text(stored))
        print(written)
    else:
        result = render_catalog(stored)
    if 'menu_order' in stored:
        result['menu_order'] = stored['menu_order']
    result['media'] = 'unresolved' if text_only else 'heroes-assigned'
    if target == 'x70-110' and not text_only:
        from .reels import assignments
        result['reels'] = assignments()
    out.write_text(json.dumps(result, separators=(',', ':'), ensure_ascii=False)+'\n')
    print(f'{out}: {len(result["features"])} features, {len(result["cards"])} cards')
    if site_data:
        from . import docs_site
        elf = build/'mods.elf' if build is not None else None
        docs_site.write(docs.website(result, elf), site_data, ROOT/'fujimod/apps/web/node_modules/.bin/vp',
                        result if site_assets else None, elf)
        print(site_data)
    if check_site_data:
        if build is None:
            raise ValueError('--check-site-data needs --build')
        from . import docs_site
        elf = build/'mods.elf'
        formatter = ROOT/'fujimod/apps/web/node_modules/.bin/vp'
        if found := docs_site.stale(docs.website(result, elf), formatter, result, elf):
            raise docs.DocsError('stale generated web files in fujimod/apps/web: '
                                 + ', '.join(map(str, found)) + '; regenerate them with docs --site-data '
                                 + str(ROOT/'fujimod/apps/web'/docs_site.SITE_DATA))
    if preview:
        from .docs_preview import render
        preview.write_text(render(result))
        print(preview)
    return result, declared


def require_native_emulator():
    """Refuse when the shared extension cannot boot a board."""
    try:
        import fujimod._native.emulator  # noqa: F401
    except ImportError as error:
        raise RuntimeError(f'FujiMod native extension has no emulator ({error}); rebuild it with '
                           'mise exec -- .venv/bin/python tools/build_fujimod_python.py') from error


@contextmanager
def lock_run_output(args):
    """Single writer per run directory, shared with its parallel workers."""
    from .reports import output_allowed
    if not output_allowed(args.out, ROOT):
        raise ValueError('Walkthrough output must be in an ignored build directory')
    if getattr(args, 'worker', False) and 'FUJIMOD_WALKTHROUGH_RUN_LABEL' in os.environ:
        yield
        return
    args.out.mkdir(parents=True, exist_ok=True)
    descriptor = os.open(args.out, os.O_RDONLY)
    try:
        try:
            fcntl.flock(descriptor, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise ValueError(f'--out {args.out} is already in use') from error
        args.output_lock = descriptor
        yield
    finally:
        os.close(descriptor)


OUTPUT_ROOT = ROOT/'out/walkthroughs'
PARITY_ROOT = ROOT/'tools/bringup/build/menu-parity'


def default_run_output(target, mode):
    return OUTPUT_ROOT/target/mode


def default_stock_output(target, device_selector=None):
    output = OUTPUT_ROOT/target/'stock'
    if device_selector is not None:
        output /= f'device-{device_selector}'
    return output


def default_check_reports(target, *, heroes):
    return OUTPUT_ROOT/target/('integration' if heroes else 'quick')


def default_parity_output(target):
    return PARITY_ROOT/target


def resolve_output_defaults(args):
    """Give each command its own ignored output directory when none was named."""
    if args.command == 'run':
        if args.out is None:
            args.out = default_run_output(args.target, args.mode)
    elif args.command == 'physical':
        if args.out is None:
            args.out = OUTPUT_ROOT/args.target/'camera'
    elif args.command == 'stock':
        if args.out is None:
            args.out = default_stock_output(args.target, args.device_selector)
    elif args.command == 'check':
        if args.reports is None:
            args.reports = default_check_reports(args.target, heroes=args.heroes)
    elif args.command == 'parity':
        args.clear_output = args.out is None
        if args.out is None:
            args.out = default_parity_output(args.target)
    return args


def build_parser():
    from .stage import jobs_count, shard_argument

    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    parity = sub.add_parser('parity', help='compare stock/GL menu behavior through native inputs')
    parity.add_argument('--target', required=True, help='registered firmware with a menu parity map')
    parity.add_argument('--build', type=Path, help='verified menu image; omitted: build the registered release selection')
    parity.add_argument('--out', type=Path,
                        help='ignored report directory; default: tools/bringup/build/menu-parity/TARGET/, cleared each run')
    parity.add_argument('--root', action='append', help='focused root; reports incomplete qualification')
    parity.add_argument('--screen', action='append', type=lambda value: int(value, 0),
                        help='stock descriptor address or menu ID; reports incomplete qualification')
    parity.add_argument('--max-intents', type=int, help='diagnostic bound; reports incomplete qualification')
    stock = sub.add_parser('stock', help='run universal stock features without mods')
    stock.add_argument('--target', required=True)
    stock.add_argument('--out', type=Path,
                       help='ignored report directory; defaults below out/walkthroughs/TARGET/stock')
    stock.add_argument('--only', nargs='+', help='stock feature IDs; default: all applicable features')
    stock.add_argument('--no-resume', action='store_true',
                       help='cold-boot every feature instead of resuming the previous boot checkpoint')
    stock.add_argument('--device-selector', type=int, choices=(1, 2),
                       help='stock SD update payload selector; requires --card')
    stock.add_argument('--card', type=Path, help='stock SD startup directory; requires --device-selector')
    listing = sub.add_parser('list')
    listing.add_argument('mods', nargs='*')
    listing.add_argument('--target',default='x70-110')
    listing.add_argument('--build', type=Path, help='image build whose menu items library factories enumerate')
    run = sub.add_parser('run')
    run.add_argument('--target', default='x70-110', help='registered body firmware for the image build')
    run.add_argument('--build', required=True, type=Path, help='complete image build directory')
    run.add_argument('--card', type=Path, help='SD card image directory, for a body whose catalog runs an SD card image '
                                               '(X-T3); --build is the mods build it was composed from')
    run.add_argument('--mods', nargs='+', help='explicit mod names for a local image build; defaults to the shipped selection')
    run.add_argument('--out', type=Path,
                     help='incremental ignored report directory; default: out/walkthroughs/TARGET/MODE')
    run.add_argument('--video', action='store_true', help='also encode annotated and clean video for docs/site media')
    run.add_argument('--video-for', nargs='+', metavar='GUIDE',
                     help='encode videos for these exact guide IDs and capture screenshots for other guides')
    run.add_argument('--site-media', action='store_true', help='send passing integration video to the website media store')
    run.add_argument('--site-catalog', type=Path, help=argparse.SUPPRESS)
    run.add_argument('--require-focalized-menu', action='store_true',
                     help='require positive capture-time Focalized UI menu ownership for video publication')
    run.add_argument('--mode', choices=MODES, default=DEFAULT_MODE,
                     help='quick test with animations disabled, or integration with declared settings')
    run.add_argument('--only', nargs='+', help='MOD[/FILENAME[/FUNCTION]] names from list')
    run.add_argument('--heroes', action='store_true',
                     help='every hero guide and release recording the build offers, as --exact --only would name them')
    run.add_argument('--jobs', type=jobs_count, default=1,
                     help='worker processes; walkthroughs that resume each other stay together')
    run.add_argument('--exact', action='store_true',
                     help='record only the --only names; other prerequisites are replayed, not recorded')
    run.add_argument('--fork', type=int, default=int(os.environ.get('FUJIMOD_WALKTHROUGH_FORK') or 0), metavar='N',
                     help='run the plan in forked workers, at most N at once (Linux): one import and plan for the '
                          'whole run, chunks of at most FUJIMOD_WALKTHROUGH_CHUNK (8) guides grouped by preboot '
                          'state (tools/walkthroughs/fork_pool.py; also FUJIMOD_WALKTHROUGH_FORK=N); implies one worker')
    run.add_argument('--shard', type=shard_argument, metavar='I/N',
                     help='run only shard I of N: each guide chain belongs to one shard by a stable hash of its root '
                          'guide name (tools/walkthroughs/sharding.py). A sharded run is targeted (not graded) and '
                          'writes shard-IofN.json; merge with python -m tools.dev.merge_walkthrough_results')
    run.add_argument('--worker', action='store_true', help=argparse.SUPPRESS)
    run.add_argument('--balance-by-duration', action='store_true', help=argparse.SUPPRESS)
    run.add_argument('--direct-boot', action='store_true', help=argparse.SUPPRESS)
    run.add_argument('--completion-dir', type=Path, help=argparse.SUPPRESS)
    run.add_argument('--evidence', choices=('lean', 'full'),
                     help='lean (default for quick --only): keep only failed guides\' evidence and delete a passing '
                          'run\'s output; full: keep every file (also FUJIMOD_EVIDENCE=full)')
    run.add_argument('--trace', type=Path,
                     help='write one Chrome trace per executed guide into DIR')
    run.add_argument('--settings-reference', type=Path,
                     help='stock settings-watch reference JSON for targets with settings store watch')
    physical = sub.add_parser('physical', help='run guides on a physical camera over USB and grade them')
    physical.add_argument('--target', required=True, help='registered firmware whose catalog names physical_camera')
    physical.add_argument('--map', required=True, type=Path, dest='build',
                          help='build directory (manifest.json and symbol map) of the image installed on the camera')
    physical.add_argument('--card', type=Path, help='SD card image directory for a body whose catalog declares an inventory')
    physical.add_argument('--out', type=Path, help='ignored report directory; default: out/walkthroughs/TARGET/camera')
    physical.add_argument('--only', nargs='+', help='MOD[/FILENAME[/FUNCTION]] names from list')
    physical.add_argument('--skip', nargs='+', metavar='NAME',
                          help='MOD[/FILENAME[/FUNCTION]] guides not to execute on the camera; they grade as not run')
    physical.add_argument('--mods', nargs='+', help='explicit mod names for a local image build; defaults to the shipped selection')
    physical.add_argument('--mode', choices=MODES, default=INTEGRATION)
    docs = sub.add_parser('docs', help="owner documentation (each mod's docs.toml) as docs.json")
    docs.add_argument('--build', type=Path, help='complete end-user image build directory; boots it to resolve '
                      'menu labels unless --labels names them')
    labels_source = docs.add_mutually_exclusive_group()
    labels_source.add_argument('--labels', type=Path,
                               help="labels file to resolve menu references with, e.g. a release's "
                                    'validation/menu-labels-<firmware>.json (required without --build)')
    labels_source.add_argument('--labels-out', type=Path,
                               help='where --build writes the labels it resolved '
                                    "(default: menu-labels-<firmware>.json beside --out)")
    docs.add_argument('--out', required=True, type=Path, help='docs.json in an ignored build directory')
    docs.add_argument('--preview', type=Path, help='also write the catalog preview HTML here')
    docs.add_argument('--check-site-data', action='store_true',
                      help='fail when the committed website data or mod icon sprite differs from this build')
    site_output = docs.add_mutually_exclusive_group()
    site_output.add_argument('--site-data', type=Path,
                             help='write the homepage catalog data and regenerate its icon assets')
    site_output.add_argument('--site-data-only', type=Path,
                             help='write only the formatted homepage catalog data')
    docs.add_argument('--text-only', action='store_true',
                      help='export catalog text without assigning hero media; does not qualify walkthroughs; '
                           'needs --labels')
    manual = sub.add_parser('manual', help="generate the website manual from a release body's menu labels")
    manual.add_argument('--labels', required=True, type=Path,
                        help="a release's validation/menu-labels-<firmware>.json")
    manual.add_argument('--check', action='store_true', help='fail when the committed manual data is stale')
    notes = sub.add_parser('manual-notes', help='validate release notes and resolve their feature metadata')
    notes.add_argument('source', type=Path, help='release-notes/<version>.md')
    notes.add_argument('--previous', type=Path, required=True, help='manual.generated.json from the previous release')
    check = sub.add_parser('check', help='check observed coverage of release walkthrough or hero recordings')
    check.add_argument('--target', default='x70-110', help='registered body firmware for the same shipped mod set')
    check.add_argument('--build', required=True, type=Path)
    check.add_argument('--reports', type=Path,
                       help='guide report directory; default: out/walkthroughs/TARGET/'
                            'integration with --heroes, otherwise out/walkthroughs/TARGET/quick')
    check.add_argument('--heroes', action='store_true',
                       help='check the hero recordings only: each passes in integration mode with its video '
                            'pair and exercises every option of the setting it demonstrates')
    check.add_argument('--no-video', action='store_true',
                       help='with --heroes, accept integration passes recorded without video (release gate)')
    matrix = sub.add_parser('option-matrix', help='every option of every mod in a build against its guide assertions; '
                                                  'unsupported options are failing rows')
    matrix.add_argument('--target', default='xs20-330')
    matrix.add_argument('--build', required=True, type=Path)
    matrix.add_argument('--reports', type=Path, help='integration report directory; passing reports turn asserted rows into observed')
    matrix.add_argument('--also', nargs='*', default=[], help='mods to list as failing rows when the build lacks them')
    matrix.add_argument('--require-observed', action='store_true', help='asserted rows fail until a passing report observed them')
    matrix.add_argument('--json', type=Path, help='also write the matrix as JSON')
    return parser


def uses_hypervisor(catalog_data):
    """Whether a walkthrough catalog asks for the hypervisor engine; a body that names none uses the default."""
    return catalog_data['execution'].get('engine') == 'hypervisor'


def main():
    parser = build_parser()
    args = parser.parse_args()
    if args.command == 'stock' and (args.device_selector is None) != (args.card is None):
        parser.error('stock requires --device-selector and --card together')
    resolve_output_defaults(args)
    if not __debug__:
        parser.error('Walkthroughs require assertions; do not use python -O')
    try:
        if args.command == 'parity':
            require_native_emulator()
            from .parity import load_map, run
            load_map(args.target)
            args.out = args.out.resolve()
            with lock_run_output(args):
                if args.clear_output:
                    clear_output(args.out)
                if args.build is None:
                    from tools.build_fujimod import build
                    bundle = build(args.target, args.out / '.build')
                    args.build = bundle / 'mods'
                raise SystemExit(run(args))
        if args.command == 'stock':
            from .stock.runner import StockSdStart, run
            from tools.bringup.progress import applicable
            from tools.bringup.reference_inputs import _physical_controls
            from tools import firmware_registry as registry
            entry = registry.load(args.target)
            ref = entry.get('walkthrough')
            if ref is not None and uses_hypervisor(json.loads((ROOT / ref['path']).read_bytes())):
                # The hypervisor needs an entitled interpreter, chosen before the native extension loads.
                from tools.bringup import hvf_python
                hvf_python.reexec('tools.walkthroughs', sys.argv[1:])
            body = _physical_controls(entry, root=ROOT)['body_id']
            start = {} if args.card is None else dict(
                stock_start=StockSdStart(args.device_selector, args.card.resolve()))
            raise SystemExit(run(args.target, args.only or applicable(body), args.out,
                                 resume=not args.no_resume, **start))
        if args.command == 'physical':
            from .physical import run as run_physical
            raise SystemExit(run_physical(args))
        run_spec = None
        if args.command == 'run':
            args.build, args.out = args.build.resolve(), args.out.resolve()
            if args.completion_dir is not None:
                args.completion_dir = args.completion_dir.resolve()
                if (args.completion_dir.parent != args.out or not args.completion_dir.is_dir()
                        or not args.require_focalized_menu or not args.site_media):
                    raise ValueError('Recording completion markers need a directory inside the run and media ownership checks')
            if args.site_catalog is not None:
                if not args.site_media or not args.require_focalized_menu:
                    raise ValueError('The prepared site catalog needs site media and menu ownership checks')
                args.site_catalog = args.site_catalog.resolve()
            if args.video_for is not None and not args.video:
                raise ValueError('--video-for needs --video')
            if args.card is not None:
                args.card = args.card.resolve()
            if getattr(args, 'settings_reference', None) is not None:
                args.settings_reference = args.settings_reference.resolve()
            if args.require_focalized_menu and (not args.video or args.mode != 'integration'):
                raise ValueError('--require-focalized-menu needs --video --mode integration')
            if not (args.worker and 'FUJIMOD_WALKTHROUGH_RUN_LABEL' in os.environ):
                from tools.workspace import preflight
                preflight.require([args.target])
                require_native_emulator()
            with _run_detail_span('imports', scope='walkthrough-evidence'):
                from . import evidence
            chosen, forced = evidence.resolve(args.evidence, only=args.only, video=args.video,
                                              mode=args.mode)
            if forced and not args.worker:
                print(f'Evidence: full ({forced})', flush=True)
            with _run_detail_span('imports', scope='recording-selection'):
                run_spec = recording_selection(args.target, args.mods, args.build)
            manifest = json.loads((args.build/'manifest.json').read_bytes())
            require_end_user_build(manifest, run_spec)
            if args.card is not None:
                require_card_for_build(args.card, args.build)
        if args.command == 'check':
            spec = shipped_selection(args.target, args.build)
            if args.no_video and not args.heroes:
                parser.error('--no-video applies only to --heroes')
            result = (check_heroes(args.build, args.reports, spec, video=not args.no_video) if args.heroes
                      else check_release(args.build, args.reports, spec))
            print(json.dumps(result, indent=2))
        elif args.command == 'option-matrix':
            from . import option_matrix
            result = option_matrix.matrix(args.build, reports=args.reports, also=args.also)
            if args.json:
                args.json.parent.mkdir(parents=True, exist_ok=True)
                args.json.write_text(json.dumps(result, indent=2) + '\n')
            print(option_matrix.format_table(result['rows']))
            print(json.dumps(result['summary'], indent=2))
            if not option_matrix.passed(result['rows'], args.require_observed):
                raise SystemExit(1)
        elif args.command == 'docs':
            if args.text_only and args.labels is None:
                raise SystemExit('docs --text-only reads its menu labels from --labels FILE')
            if args.build is None and args.labels is None:
                raise SystemExit('docs needs --build to resolve menu labels or --labels FILE to read them')
            write_docs(args.out, args.build, args.preview, args.site_data or args.site_data_only,
                       labels=args.labels, labels_out=args.labels_out, text_only=args.text_only,
                       check_site_data=args.check_site_data, site_assets=args.site_data_only is None)
        elif args.command == 'manual':
            from . import docs, docs_site
            stored = json.loads(args.labels.read_text())
            required = json.loads((docs.MODS/'fujimod.json').read_text())['required']
            text = docs.generate_manual(stored, required, walkthroughs(stored['mods'], target=stored['target']))
            text = docs_site.format_manual(text, docs.MANUAL_DATA)
            if args.check:
                if not docs.MANUAL_DATA.is_file() or docs.MANUAL_DATA.read_text() != text:
                    raise docs.DocsError('manual.generated.json is stale; run python -m tools.walkthroughs manual')
            else:
                docs.MANUAL_DATA.write_text(text)
                print(docs.MANUAL_DATA.relative_to(ROOT))
        elif args.command == 'manual-notes':
            from tools.firmware_registry import entries
            from . import docs
            result = docs.manual_release_notes(
                args.source.read_text(), json.loads(docs.MANUAL_DATA.read_text()),
                json.loads(args.previous.read_text()), sorted({entry['model'] for entry in entries().values()}))
            print(docs.labels_text(result), end='')
        elif args.command == 'list':
            mods = args.mods or [p.parent.name for p in (ROOT/'decomp/mods').glob('*/mod.json')]
            built = json.loads((args.build/'manifest.json').read_bytes()) if args.build else None
            for name, item in listed(mods, args.target, built, named=bool(args.mods)):
                print(f'{name}\t{item.role or "-"}\t{item.feature or "-"}\t{item.title}')
        else:
            with _run_detail_span('imports', scope='walkthrough-stage'):
                from .stage import run
            from . import evidence
            with lock_run_output(args):
                try:
                    run(args, run_spec)
                finally:
                    if not args.worker and evidence.lean_run():
                        kept = evidence.finish(args.out)
                        print(('Lean evidence: kept ' + ', '.join(kept)) if kept else
                              'Lean evidence: passing reports removed', flush=True)
    except (OSError, ValueError, RuntimeError, AssertionError) as error:
        parser.exit(1, str(error)+'\n')


if __name__ == '__main__':
    sys.modules['tools.walkthroughs.__main__'] = sys.modules[__name__]
    main()
