"""Run and grade the complete shipped mod set for one checked firmware build."""
from tools.walkthroughs.card_json import card_json
import argparse
import copy
import json
import os
from pathlib import Path
import tempfile
import traceback
from functools import partial
from types import SimpleNamespace

from tools.compute import cpu

from . import grading, sharding
from .heroes import release_recording_guides


def worker_cpu_share():
    """Reserve half a shared host by default; dedicated jobs can use all of it."""
    share = float(os.environ.get('FUJIMOD_WALKTHROUGH_CPU_SHARE', '0.5'))
    if not 0 < share <= 1:
        raise ValueError('FUJIMOD_WALKTHROUGH_CPU_SHARE must be above zero and at most one')
    return share


def worker_limit():
    return max(1, int(cpu.available() * worker_cpu_share()))


def jobs_count(value):
    count = int(value)
    if count < 1:
        raise argparse.ArgumentTypeError('worker count must be at least 1')
    return count


def shard_argument(value):
    try:
        return sharding.parse(value)
    except ValueError as error:
        raise argparse.ArgumentTypeError(str(error)) from None


def open_guide_camera(catalog, inventory, output, **options):
    """Open one guide's camera on its own copy of the run's catalog.

    A run process loads one catalog and opens every guide's camera from it, and an adapter may
    replace the board of the catalog it receives for its board profile (a still develop, a fitted
    lens, a card present). Each camera therefore gets a shallow copy: one guide's board never
    reaches the next guide's camera, as a still-capture guide's still develop once reached a
    movie guide's RECC."""
    return catalog.implementation('camera')(inventory, output, catalog=copy.copy(catalog), **options)


def image_card(target, build, loader='full'):
    """The SD card directory a build's walkthroughs start from, made beside the build the first time. With the `full`
    loader its ffboot.bin is the whole firmware with the build's mods; with `flash` it loads the firmware from the
    camera's flash, for a camera whose runs start at the boot ROM (`SD_CARD_LOADER` of its camera class)."""
    from tools.sd_boot import xp4_mods
    card = build.parent / 'walkthrough-sd-card'
    if not card.is_dir():
        with tempfile.TemporaryDirectory(dir=build.parent, prefix='.walkthrough-sd-card-') as made:
            xp4_mods.build_sd_card(target, build, Path(made) / 'card', packing='packed', variant='production',
                                   loader=loader)
            (Path(made) / 'card').replace(card)
    return card


def inventory_loader(catalog):
    """The mod inventory a body's builds are read with: the `inventory` implementation its catalog
    names, else the one its camera adapter declares for every body it serves (`mod_inventory`, as
    the X-Processor 5 adapter does: its builds start from the REC keyframe or the SD card their
    mode needs, emulator/viewer/xp5/mod_build.py, although an AArch64 build now writes a menu
    manifest too), else None for the shared menu-manifest inventory."""
    if 'inventory' in catalog.data['implementations']:
        return catalog.implementation('inventory')
    return getattr(catalog.implementation('camera'), 'mod_inventory', None)


def catalog_inventory(args, manifest):
    """(inventory, camera factory) of a body with its own inventory (`inventory_loader`: an SD card
    image on a board without keyframes, such as the X-T3, or an X-Processor 5 build), or None for
    the shared menu-manifest inventory. The card directory is --card, the one a release build has beside
    it (`release_card`), or one made from the build's mods."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from tools import firmware_registry
    target = manifest['target']
    if not firmware_registry.load(target).get('walkthrough'):
        return None
    catalog = CameraCatalog.load(target)
    loader = inventory_loader(catalog)
    if loader is None:
        return None
    if getattr(args, 'card', None) is None and hasattr(loader, 'release_card'):
        args.card = loader.release_card(args.build)
    if getattr(loader, 'needs_card', True) and getattr(args, 'card', None) is None:
        sd_card_loader = getattr(catalog.implementation('camera'), 'SD_CARD_LOADER', 'full')
        args.card = image_card(target, Path(args.build).resolve(), sd_card_loader)      # the workers of this run share it
    inventory = loader.load(
        getattr(args, 'card', None), args.build, firmware_id=catalog.firmware_id,
        firmware_sha256=catalog.data['firmware_sha256'])

    def open_camera(inventory, output, **options):
        from fujimod import perf
        if getattr(args, 'settings_reference', None) is not None:
            options.setdefault('settings_watch_reference', args.settings_reference)
        camera = open_guide_camera(catalog, inventory, output, **options)
        perf.attach_board(camera.board)
        return camera
    return inventory, open_camera


def run(args, spec):
    from . import __main__ as runner
    with runner._run_detail_span('imports', scope='walkthrough-worker-runtime'):
        from emulator.viewer.camera import Camera
        from .inventory import Inventory
    manifest = card_json((args.build/'manifest.json').read_bytes())
    runner.require_end_user_build(manifest, spec)
    grading.availability(manifest)
    from .reports import output_allowed
    if not output_allowed(args.out, runner.ROOT):
        raise ValueError('Walkthrough output must be in an ignored build directory')
    runner.check_build_mode(args.build)
    video = getattr(args, "video", False)
    from .modes import DEFAULT, checked as checked_mode
    mode = checked_mode(getattr(args, 'mode', DEFAULT))
    failures, coverage, failure = [], None, None
    shard = getattr(args, 'shard', None)
    all_items, items, dropped = [], [], []
    try:
        components = runner.components(manifest)
        built = runner.compiled(manifest)
        all_items = runner.selected_walkthroughs(components, built, manifest, args.build, args.only, dropped)
        if getattr(args, 'heroes', False):
            recordings = set(release_recording_guides())
            args.only = [name for name, item in all_items if item.role == 'hero' or name in recordings]
            args.exact = True
            if not args.only:
                print('This build offers no hero walkthrough', flush=True)
                return
        for name, reason in sorted(dropped):
            print(f'Not offered by this build: {name}: {reason}', flush=True)
        # A mod the build left out has no guide to run; the scorecard still
        # grades it unavailable with the build's reasons. Prerequisites of a
        # built mod's guide are still planned, so its failure stays visible.
        decisions = grading.availability(manifest)
        skipped = {owner for owner, row in decisions.items() if not row['available']}
        requested = [name for name, _ in all_items if args.only is None or any(
            name == prefix or name.startswith(prefix.rstrip('/') + '/') for prefix in args.only)]
        if not requested:
            # A body may offer none of the release hero guides: `check --heroes` reports each as not
            # applicable. Any other name, and a hero guide that is simply missing, still fails.
            heroes = set(release_recording_guides())
            if not all(name in heroes and runner.not_offered(name, manifest, dropped) for name in args.only):
                raise ValueError('No matching walkthrough: ' + ' '.join(args.only))
            print(f'Not applicable to this build: all {len(args.only)} hero guides', flush=True)
        runnable = [name for name in requested if name.split('/')[0] not in skipped]
        if left_out := skipped & {name.split('/')[0] for name in requested}:
            print(f'Not run: guides of unavailable mods {", ".join(sorted(left_out))}', flush=True)
        items, chains = runner.execution_plan(all_items, runnable) if runnable else ([], {})
        if shard:
            runnable = sharding.select(runnable, chains, *shard)
            print(f'Shard {shard[0]}/{shard[1]}: {len(runnable)} of {len(requested)} guides', flush=True)
            items, chains = runner.execution_plan(all_items, runnable) if runnable else ([], {})
        if args.exact:
            if not args.only:
                raise ValueError('--exact needs --only')
            items = [(name, item) for name, item in items if name in set(args.only)]
        # A support library can remain linked when every mod is unavailable.
        # Only runnable guides or an available mod need a camera inventory.
        active = any(row['available'] for row in grading.availability(manifest).values()) or any(
            not grading.unavailable(manifest, name.split('/')[0]) for name, _ in items)
        own = catalog_inventory(args, manifest) if active else None
        if own is not None:
            inventory, open_camera = own
        else:
            open_camera = Camera.open
            inventory = Inventory(args.build) if active else SimpleNamespace(build=args.build, manifest=manifest)
        from .fork_pool import ForkPool
        fork = getattr(args, 'fork', 0) or 0
        if fork and not ForkPool.available():
            # Without forked children one process would run every preboot state: --jobs' workers part them instead.
            print(f'--fork {fork}: forked workers need Linux; using --jobs {args.jobs} worker processes', flush=True)
            fork = 0
        cost = None
        if getattr(args, 'balance_by_duration', False):
            from .site_costs import estimated_seconds
            cost = estimated_seconds
        # --fork already gives each preboot key its own forked child (fork_chunks), so its plan stays one bucket.
        jobs = 1 if fork else min(args.jobs, worker_limit())
        buckets = runner.partition(items, chains, jobs, mode=mode, cost=cost, still_path_apart=not fork)
        if len(buckets) > 1:
            print(f'Running {len(items)} walkthroughs in {len(buckets)} workers, at most {jobs} at once', flush=True)
            failures = runner.run_parallel(args, buckets, jobs=jobs)
        elif items or not shard:
            if own is None and getattr(args, 'direct_boot', False):
                open_camera = partial(open_camera, shared_boot=False)
            catalog_path = getattr(args, 'site_catalog', None)
            site_catalog = card_json(catalog_path.read_bytes()) if catalog_path is not None else None
            if site_catalog is not None and site_catalog.get('media') != 'heroes-assigned':
                raise ValueError('The prepared site catalog must have resolved hero assignments')
            with cpu.slots(fork or 1, label='walkthrough workers', share=worker_cpu_share()):
                failures = runner.run_plan(inventory, items, chains, args.out, open_camera,
                                           video=video, mode=mode,
                                           trace=getattr(args, 'trace', None),
                                           require_focalized_menu=getattr(args, 'require_focalized_menu', False),
                                           site_media=getattr(args, 'site_media', False), fork=fork,
                                           video_for=getattr(args, 'video_for', None),
                                           completion_dir=getattr(args, 'completion_dir', None),
                                           site_catalog=site_catalog)
        if not args.worker and not args.only and not shard:
            if active:
                coverage = runner.coverage_report(args.build, args.out, spec)
            else:
                # No available component exists. These are unavailable failures,
                # with no native execution or compiled-UI coverage claim.
                coverage = dict(passed=False,missing=[],missing_options=[],missing_screens=[],
                    missing_guides=[name for name,_ in items],availability_only=True)
    except Exception as error:
        failure = f'{type(error).__name__}: {error}'
        traceback.print_exc()
    if shard and not args.worker:
        sharding.write(args.out, sharding.result(args.target, mode, shard, items, failures, failure))
    if not args.worker and (args.only or shard):
        # --only can never qualify unexecuted branches, so a targeted run is
        # not graded; it passes or fails by its selected guides alone.
        write_performance(args.out, items, failure=failure, mode=mode)
        print('Targeted run: only a run without --only grades the release scorecard', flush=True)
    elif not args.worker:
        # Include every authored guide in each mod's grade.
        record = grading.scorecard(manifest, all_items, args.out, coverage=coverage, failure=failure)
        write_scorecard(args.out, record)
        write_performance(args.out, items, failure=failure, mode=mode)
        for mod, cell in record['mods'].items():
            print(f"{mod}: {cell['grade']}" + (': '+cell['reason'] if cell['reason'] else ''), flush=True)
        if not record['passed']:
            failures.append('FujiMod walkthrough scorecard has failing cells: '+str(args.out/'scorecard.json'))
    if failure:
        failures.append(failure)
    if failures:
        raise RuntimeError('\n'.join(failures))


def write_scorecard(output, record):
    output.mkdir(parents=True, exist_ok=True)
    temporary = output/'.scorecard.json.tmp'
    temporary.write_text(json.dumps(record, separators=(',', ':'))+'\n')
    temporary.replace(output/'scorecard.json')


def guide_cost(name, performance):
    """One guide's total cost from its always-on performance summary."""
    spans = performance.get('spans') or []
    guide = next((row for row in spans if row.get('kind') == 'guide'), {})
    memory = performance.get('memory') or {}
    devices = sorted((performance.get('devices') or []),
                     key=lambda row: row.get('elapsed_ns', 0), reverse=True)
    return dict(guide=name, elapsed_ns=performance.get('elapsed_ns', 0),
        process_cpu_seconds=performance.get('process_cpu_seconds'),
        thread_cpu_seconds=performance.get('thread_cpu_seconds'),
        instructions=guide.get('instructions', 0), ticks=guide.get('ticks', 0),
        peak_footprint_bytes=memory.get('sampled_run_peak_footprint_bytes')
            or memory.get('footprint_bytes'),
        peak_rss_bytes=memory.get('sampled_run_peak_rss_bytes')
            or memory.get('process_peak_rss_bytes'),
        spans=spans, waits=performance.get('waits') or [], devices=devices[:10],
        bytes=performance.get('bytes') or {})


def performance_record(output, items, failure=None, *, mode='integration'):
    from . import __main__ as runner
    from .modes import checked as checked_mode
    mode = checked_mode(mode)
    executed = []
    for name, _ in items:
        try:
            report = card_json((output / name / 'guide.json').read_bytes())
        except (OSError, ValueError):
            continue
        summary = report.get('performance')
        if isinstance(summary, dict):
            executed.append(guide_cost(name, summary))
    def total(key):
        values = [row[key] for row in executed if row[key] is not None]
        return round(sum(values), 3) if values else None
    def top(key):
        rows = [row for row in executed if row[key] is not None]
        return [dict(guide=row['guide'], value=row[key])
                for row in sorted(rows, key=lambda row: row[key], reverse=True)[:10]]
    workers = runner.run_performance_records()
    run_spans = [dict(worker=worker['worker'], **span)
                 for worker in workers for span in worker['spans']]
    worker_cpu = sum(worker['process_cpu_seconds'] for worker in workers)
    run_span_cpu = sum(span['process_cpu_seconds'] for span in run_spans if span['accounted'])
    guide_cpu = sum(row['process_cpu_seconds'] or 0 for row in executed)
    accounted_cpu = guide_cpu + run_span_cpu
    cpu_error_percent = abs(accounted_cpu-worker_cpu)/worker_cpu*100 if worker_cpu else None
    return dict(schema=3, mode=mode, guides=executed,
        workers=[{key: worker[key] for key in (
            'worker', 'process_cpu_seconds', 'guide_process_cpu_seconds',
            'run_span_process_cpu_seconds', 'accounted_process_cpu_seconds',
            'cpu_accounting_error_percent') if key in worker}
            for worker in workers],
        run_spans=run_spans,
        cpu_accounting=dict(process_cpu_seconds=worker_cpu,
            guide_process_cpu_seconds=guide_cpu,
            run_span_process_cpu_seconds=run_span_cpu,
            accounted_process_cpu_seconds=accounted_cpu,
            error_percent=cpu_error_percent,
            within_five_percent=cpu_error_percent is not None and cpu_error_percent <= 5),
        totals=dict(guides=len(executed),
            elapsed_ns=sum(row['elapsed_ns'] for row in executed),
            process_cpu_seconds=total('process_cpu_seconds'),
            thread_cpu_seconds=total('thread_cpu_seconds'),
            instructions=sum(row['instructions'] for row in executed),
            ticks=sum(row['ticks'] for row in executed),
            peak_footprint_bytes=max((row['peak_footprint_bytes'] for row in executed
                                      if row['peak_footprint_bytes'] is not None), default=None),
            peak_rss_bytes=max((row['peak_rss_bytes'] for row in executed
                                if row['peak_rss_bytes'] is not None), default=None)),
        top_cpu=top('process_cpu_seconds'),
        top_instructions=top('instructions'),
        top_peak_footprint=top('peak_footprint_bytes'),
        failure=failure)


def write_performance(output, items, failure=None, *, mode='integration'):
    from . import evidence
    record = performance_record(output, items, failure, mode=mode)
    if not evidence.lean_run():
        output.mkdir(parents=True, exist_ok=True)
        temporary = output/'.performance.json.tmp'
        temporary.write_text(json.dumps(record, separators=(',', ':'))+'\n')
        temporary.replace(output/'performance.json')
    if record['top_cpu']:
        print('Top guide CPU seconds:', flush=True)
        for row in record['top_cpu']:
            print(f"  {row['value']:9.3f}  {row['guide']}", flush=True)
    return record


def record_progress(manifest, scorecard, all_items, reports):
    """Record a mod once every authored guide has accumulated report evidence."""
    from tools import firmware_registry as registry
    from tools.bringup import progress
    entry = registry.load(manifest['target'])
    if entry['source']['sha256'] != manifest['firmware_sha256']:
        raise ValueError('Walkthrough build firmware differs from its registry entry')
    cells = {}
    for mod, cell in scorecard['mods'].items():
        guides = [name for name, _ in all_items if name.startswith(mod + '/')]
        if guides and all((reports/name/'guide.json').is_file() for name in guides):
            cells[mod] = cell
    progress.record_walkthroughs(entry, cells, source='tools.walkthroughs.check')
