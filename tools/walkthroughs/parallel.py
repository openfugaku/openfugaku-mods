"""Run walkthroughs in parallel worker processes on a board that has no keyframe.

Some boards cannot capture a checkpoint (the XP4 backend refuses `Board.checkpoint()`), so
each guide starts from its own state. By default every worker process cold-boots the
catalog's camera and runs exactly one `Guide`. `--share-boot` boots once and forks the
booted process per guide instead; a fork copies only the calling thread, so it is refused
while the booted process runs any other thread (a GL rasterizer pool or a native worker
would deadlock the child the first time it is needed). Prerequisites (`start_from`) are
replayed with their assertions in the worker, as the Guide API specifies.

The summary records each result and its named checks. Only failed guides stay on disk.

The camera adapter and the image description (`inventory`) are the catalog's
implementations (firmware/<body>/<version>/walkthrough.json); nothing here is specific
to a body. Usage:

    python -m tools.walkthroughs.parallel --target xt3-511 --card CARD_DIR --build MODS_DIR \
        --out FRESH_DIR [--jobs N] [--share-boot] WALKTHROUGH_FILE ... [--only NAME ...]
"""
from tools.walkthroughs.card_json import card_json
import argparse
import json
import os
from pathlib import Path
import sys
import time
import traceback


def identity_of(source, name, target):
    """mod/file/function from decomp/mods/<mod>/walkthroughs/<file>.py."""
    source = Path(source).resolve()
    parts = source.parts
    if 'walkthroughs' not in parts:
        raise ValueError(f'{source} is not inside a mod walkthroughs directory')
    mod = parts[parts.index('walkthroughs') - 1]
    return dict(target=target, mod=mod, file=source.stem, function=name,
                name=f'{mod}/{source.stem}/{name}')


def chain(item, by_function):
    """Prerequisites root-first, as (name, function) pairs; cycles and unknown parents refuse."""
    seen, rows, parent = {item.function}, [], item.start_from
    while parent is not None:
        if parent in seen:
            raise ValueError(f'Walkthrough prerequisite cycle at {item.name}')
        if parent not in by_function:
            raise ValueError(f'{item.name} starts from a walkthrough that is not selected or exported')
        seen.add(parent)
        rows.append((by_function[parent].name, parent))
        parent = by_function[parent].start_from
    return list(reversed(rows))


def discover_all(files, target, components):
    from fujimod.walkthroughs import discover
    from tools.walkthroughs.target import selected
    items = []
    with selected(target, components):
        for path in files:
            items.extend(discover(path))
    return items


def run_child(camera, item, prerequisites, out, target):
    from .media_policy import MediaGuide
    identity = identity_of(item.source, item.name, target)
    directory = out / identity['mod'] / identity['file'] / identity['function']
    directory.parent.mkdir(parents=True, exist_ok=True)
    camera.rebind(directory / 'camera')
    guide = MediaGuide(camera, directory, identity=identity, title=item.title,
                       role=item.role, feature=item.feature)
    report = guide.run(item.function, prerequisites=prerequisites)
    return bool(report.get('passed'))


def threads():
    """Threads of this process (Linux); a fork keeps only the calling one."""
    return len(os.listdir('/proc/self/task'))


def card_files_of(item, prerequisites):
    """The SD card files the guide and its prerequisite chain declare (`@card_files`)."""
    from .fixtures import merged_files
    return merged_files([function for _, function in prerequisites] + [item.function])


def open_camera(catalog, inventory, output, *, settings_reference=None, card_files=None):
    started = time.time()
    options = dict(catalog=catalog)
    if settings_reference is not None:
        options['settings_watch_reference'] = settings_reference
    if card_files:
        options['card_files'] = card_files
    camera = catalog.implementation('camera')(inventory, output, **options)
    print(f'Booted in {time.time() - started:.0f}s: {camera.state()}', flush=True)
    return camera


def worker(log, body):
    """Fork a worker whose output goes to `log`; its exit status is body()'s pass/fail."""
    sys.stdout.flush()
    sys.stderr.flush()
    pid = os.fork()
    if pid:
        return pid
    fd = os.open(log, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)
    os.dup2(fd, 1)
    os.dup2(fd, 2)
    sys.stdout = open(1, 'w', buffering=1, closefd=False)
    sys.stderr = open(2, 'w', buffering=1, closefd=False)
    status = 1
    try:
        status = 0 if body() else 1
    except BaseException:
        traceback.print_exc()
    finally:
        sys.stdout.flush()
        sys.stderr.flush()
        os._exit(status)


def run(args):
    from emulator.viewer.camera_catalog import CameraCatalog
    catalog = CameraCatalog.load(args.target)
    from .stage import inventory_loader
    inventory = inventory_loader(catalog).load(
        args.card, args.build, firmware_id=catalog.firmware_id,
        firmware_sha256=catalog.data['firmware_sha256'])
    items = discover_all(args.walkthroughs, args.target, inventory.components)
    by_function = {item.function: item for item in items}
    selected_items = [item for item in items
                      if not args.only or any(identity_of(item.source, item.name, args.target)['name'].endswith(o)
                                              or item.name == o for o in args.only)]
    if not selected_items:
        raise SystemExit('No walkthroughs selected')
    plans = [(item, chain(item, by_function)) for item in selected_items]
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=False)
    settings_reference = getattr(args, 'settings_reference', None)
    shared = None
    if args.share_boot:
        shared = open_camera(catalog, inventory, out / 'boot', settings_reference=settings_reference)
        if threads() != 1:
            raise SystemExit(f'--share-boot refused: the booted process runs {threads()} threads, '
                             'which a forked guide would not have')
    if shared and any(card_files_of(item, prerequisites) for item, prerequisites in plans):
        raise SystemExit('--share-boot refused: a selected guide declares SD card files, which need their own boot')
    running, results, pending = {}, {}, list(plans)
    while pending or running:
        while pending and len(running) < args.jobs:
            item, prerequisites = pending.pop(0)
            name = identity_of(item.source, item.name, args.target)['name']
            def body(item=item, prerequisites=prerequisites, name=name):
                camera = shared or open_camera(catalog, inventory, out / 'boot' / name.replace('/', '__'),
                                                settings_reference=settings_reference,
                                                card_files=card_files_of(item, prerequisites))
                return run_child(camera, item, prerequisites, out, args.target)
            pid = worker(out / (name.replace('/', '__') + '.log'), body)
            running[pid] = (name, time.time())
            print(f'STARTED {name} (pid {pid})', flush=True)
        pid, status = os.wait()
        name, began = running.pop(pid)
        results[name] = dict(passed=os.waitstatus_to_exitcode(status) == 0, seconds=round(time.time() - began))
        print(('PASSED ' if results[name]['passed'] else 'FAILED ') + name, flush=True)
    write_summary(out, args.target, inventory.identity(), results)
    return all(row['passed'] for row in results.values())


def write_summary(out, target, card, results):
    summary = dict(target=target, card=card, results=results,
                   checks={name: guide_checks(out, name) for name in results})
    (out / 'summary.json').write_text(json.dumps(summary, separators=(',', ':')) + '\n')
    for name, row in results.items():
        if row['passed']:
            (out / name / 'guide.json').unlink(missing_ok=True)


def guide_checks(out, name):
    path = out / name / 'guide.json'
    if not path.is_file():
        return None
    report = card_json(path.read_text())
    row = dict(passed=report.get('passed'), error=report.get('error'),
               checks={row['name']: row['passed'] for row in report.get('checks', [])})
    if (watch := report.get('settings_store_watch')) is not None:
        evidence = watch.get('evidence') or {}
        row['settings_store_watch'] = dict(
            result=watch.get('result'),
            reason=watch.get('reason'),
            cpu_stores=evidence.get('cpu_stores'),
            raw_records=evidence.get('raw_records'),
            windows=evidence.get('windows'),
        )
    return row


def main(argv=None):
    if not __debug__:
        raise SystemExit('Walkthroughs require Python assertions (do not run with -O)')
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--target', required=True, help='registered firmware id with a walkthrough catalog')
    parser.add_argument('--card', required=True, type=Path, help='SD card image directory')
    parser.add_argument('--build', required=True, type=Path, help='mods build directory of that image')
    parser.add_argument('--out', required=True, type=Path, help='fresh ignored output directory')
    parser.add_argument('--jobs', type=int, default=1, help='worker processes at once')
    parser.add_argument('--share-boot', action='store_true',
                        help='boot once and fork the booted process per guide (single-threaded boards only)')
    parser.add_argument('--only', nargs='+', help='walkthrough names (function or mod/file/function)')
    parser.add_argument('--settings-reference', type=Path, help='stock settings-watch reference JSON')
    parser.add_argument('walkthroughs', nargs='+', type=Path, help='walkthrough files or directories')
    args = parser.parse_args(argv)
    if args.jobs < 1:
        parser.error('--jobs must be at least 1')
    raise SystemExit(0 if run(args) else 1)


if __name__ == '__main__':
    main()
