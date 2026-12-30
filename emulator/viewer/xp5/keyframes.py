"""Named stock keyframes at the walkthrough branch points that guides start from.

Several guides share their first steps (Movie standby, a log recording setting, a picture in
playback, a menu page), and each step through the stock menu costs minutes on the exact policy. A
body's walkthrough catalog declares these branch points under `keyframes`: each names the keyframe it
continues (`from`, none for the walkthrough start) and its `steps`, in the step kinds below, with
the body's own controls and catalog menu routes:

- `capture_mode` {kind}: still or movie through the body's `inputs.routes.capture_mode` (a mode
  dial position, a STILL/MOVIE lever or a popup list); the control holds the route's position and REC
  shows a drawn shooting screen.
- `position` {control, position}: move a latched control; the scanner holds the position and REC
  shows a drawn shooting screen.
- `menu_value` {route, value}: set a catalog menu route value through the stock menu; the stock
  store holds the value and REC shows a drawn shooting screen.
- `photo_playback` {}: one full press saves a JPEG and PLAY shows it; the UI is in playback, the SD
  card holds that one picture and the stock JPEG decoder's stream lies inside its file.
- `menu_open` {route}: open the stock menu on a catalog menu location (`inputs.routes.NAME.shows`);
  the menu is open with its cursor on the declared node and row.

Each step's check is the check of the screen it leaves. A keyframe is produced from the strict
boot snapshot (never from a state with a mod installed) by driving the steps with native input on
the walkthrough's exact policy, checked, saved under the build directory and restored; every restore
checks it again. Its key covers the boot snapshot, the catalog, the adapter code and the declared
steps from the walkthrough start.

A guide starts from one with `camera.start_at(name)`, which installs the run's mod build again. Like
the boot keyframe, a named keyframe is a strict checkpoint origin: its steps ran on the exact policy
through native input and passed their checks, and the guide's report names the keyframe, its steps,
its snapshot digest and the checks as a fixture. The development step cache (step_cache.py) differs:
it keeps whatever a guide left, unchecked, so its runs are not evidence.

Produce and check every declared keyframe of a firmware:
    python -m emulator.viewer.xp5.keyframes xs20-330 [NAME ...]
"""
from collections.abc import Mapping
from copy import deepcopy
import hashlib
import json
import os
from pathlib import Path
import time

from . import boot

SNAPSHOT, STATE, FRAME = 'keyframe.emusnap', 'keyframe.json', 'frame.rgba'
# The LCD publishes a frame only when what it scans out changes, also after a restore (a static
# live view of the declared bars publishes none for seconds). The newest published frame is
# what the display shows; a check first runs this long so that a changed screen is published.
SETTLE_SECONDS = 0.3
STEP_KINDS = {'capture_mode': {'kind'}, 'position': {'control', 'position'}, 'menu_value': {'route', 'value'},
              'photo_playback': set(), 'menu_open': {'route'}}


def declared(catalog):
    """The catalog's keyframe declarations, checked against its controls and routes."""
    data = catalog.data
    rows = data.get('keyframes') or {}
    routes = data['inputs'].get('routes', {})
    for name, row in rows.items():
        if set(row) - {'from', 'steps', 'basis'} or not isinstance(row.get('steps'), (list, tuple)):
            raise ValueError(f'Keyframe {name} declares `from`, `steps` and `basis` only')
        if row.get('from') is not None and row['from'] not in rows:
            raise ValueError(f'Keyframe {name} continues the undeclared keyframe {row["from"]}')
        for step in row['steps']:
            if not isinstance(step, Mapping) or len(step) != 1 or next(iter(step)) not in STEP_KINDS:
                raise ValueError(f'Keyframe {name} step {dict(step)} is not one of ' + ', '.join(STEP_KINDS))
            kind, value = next(iter(step.items()))
            if set(value) != STEP_KINDS[kind]:
                raise ValueError(f'Keyframe {name} {kind} step takes ' + (', '.join(sorted(STEP_KINDS[kind])) or 'nothing'))
            if kind == 'capture_mode':
                modes = routes.get('capture_mode', {})
                if value['kind'] not in modes.get('popup', {}).get('modes', modes):
                    raise ValueError(f'Keyframe {name}: no capture mode route for {value["kind"]}')
            if kind == 'position' and value['position'] not in data['inputs']['positions'].get(
                    value['control'], {}).get('positions', {}):
                raise ValueError(f'Keyframe {name}: no position {value["position"]} of {value["control"]}')
            if kind == 'menu_value' and value['value'] not in routes.get(value['route'], {}).get('values', {}):
                raise ValueError(f'Keyframe {name}: no value {value["value"]} of menu route {value["route"]}')
            if kind == 'menu_open' and 'shows' not in routes.get(value['route'], {}):
                raise ValueError(f'Keyframe {name}: menu route {value["route"]} declares no `shows` location')
    for name in rows:
        chain(catalog, name)
    return rows


def chain(catalog, name):
    """(name, declaration) from the walkthrough start to `name`."""
    rows = catalog.data.get('keyframes') or {}
    result = []
    while name is not None:
        if name not in rows:
            raise ValueError(f'{catalog.data["body_id"]} declares no walkthrough keyframe {name}')
        if any(name == seen for seen, _ in result):
            raise ValueError(f'Keyframe {name} continues itself')
        result.append((name, rows[name]))
        name = rows[name].get('from')
    return result[::-1]


def _plain(value):
    return json.loads(json.dumps(value, default=lambda item: dict(item) if isinstance(item, Mapping) else list(item)))


def identity(camera, name):
    """What a keyframe depends on: the start snapshot, the catalog, this code and its steps."""
    here = Path(__file__).resolve()
    return dict(start=camera.start_snapshot,
                catalog=hashlib.sha256(json.dumps(_plain(camera.catalog.data), sort_keys=True).encode()).hexdigest(),
                code=boot._tree_digest([here, here.with_name('walkthrough.py')]),
                chain=_plain(chain(camera.catalog, name)))


def directory(camera, name):
    from decomp.tools import build
    key = hashlib.sha256(json.dumps(identity(camera, name), sort_keys=True).encode()).hexdigest()[:24]
    return (Path(build.build_root()).resolve() / f'walkthrough-keyframes-{camera.document["soc_id"]}'
            / f'{camera.catalog.firmware_id}-{name}-{key}')


# Steps and their checks

def _perform(camera, step):
    kind, value = next(iter(step.items()))
    if kind == 'capture_mode':
        camera.select_capture_mode(value['kind'])
    elif kind == 'position':
        camera._set_input(value['control'], 'position', position=value['position'])
    elif kind == 'menu_value':
        camera._select_menu_value(value['route'], value['value'])
    elif kind == 'photo_playback':
        camera.enter_playback(camera.take_photo())
    else:
        camera.open_menu_route(value['route'])


def _check_shooting(camera):
    camera._run_for(SETTLE_SECONDS)
    camera.wait_until(lambda: camera._shooting() and camera._drawn(), 'a drawn shooting screen', seconds=5)
    return dict(shooting=True, ui_mode=camera.mode(), frame=camera._frame['sequence'])


def check(camera, step):
    """The stock check of the screen a step leaves; raises when it does not hold."""
    if step is None:
        return _check_shooting(camera)
    kind, value = next(iter(step.items()))
    if kind == 'capture_mode':
        route = (camera._routes('capture_mode') or {}).get(value['kind'])
        if route is not None and 'control' in route and camera._held(route['control']) != route['position']:
            raise RuntimeError(f'The session holds {route["control"]} at {camera._held(route["control"])}, '
                               f'not {route["position"]}')
        return dict(_check_shooting(camera), capture_mode=value['kind'])
    if kind == 'position':
        control, position = value['control'], value['position']
        if camera._held(control) != position:
            raise RuntimeError(f'The session holds {control} at {camera._held(control)}, not {position}')
        _, key, pressed, row = camera._position_input(control, position)
        if key is not None:
            camera._held_position(row, key, pressed, f'{control} at {position}')
        return dict(_check_shooting(camera), position=[control, position])
    if kind == 'menu_value':
        stored = camera.menu_route_value(value['route'])
        if stored != value['value']:
            raise RuntimeError(f'The stock store holds {value["route"]} {stored}, not {value["value"]}')
        return dict(_check_shooting(camera), menu_value=[value['route'], stored])
    camera._run_for(SETTLE_SECONDS)
    if kind == 'photo_playback':
        play = camera.catalog.modes['play']
        if camera.mode() != play:
            raise RuntimeError(f'The UI mode is {camera.mode()}, not playback ({play})')
        photos = sorted(camera._photos())
        if len(photos) != 1:
            raise RuntimeError(f'The SD card holds {len(photos)} pictures, not one: {photos}')
        decoded = camera._decoded_photo(camera.card_file(photos[0]))
        if decoded is None:
            raise RuntimeError(f'The stock JPEG decoder holds no stream of {photos[0]}')
        if not camera._drawn():
            raise RuntimeError('The playback screen is not drawn')
        return dict(playback=photos[0], decoder=decoded)
    shown = camera.menu_location()
    expected = dict(camera._routes(value['route'])['shows'])
    if shown != expected:
        raise RuntimeError(f'The stock menu shows {shown}, not {value["route"]} {expected}')
    if not camera._drawn():
        raise RuntimeError('The menu screen is not drawn')
    return dict(menu=shown)


# Production, save and restore

def _state(camera):
    return dict(positions=dict(camera._positions), menu_row=camera._menu_row, menu_tab=camera._menu_tab,
                menu_rows=deepcopy(camera._menu_rows), last_photo=_plain(camera._last_photo))


def _restore_state(camera, state):
    camera._positions = dict(state['positions'])
    camera._menu_row, camera._menu_tab = state['menu_row'], state['menu_tab']
    camera._menu_rows = deepcopy(state['menu_rows'])
    photo = deepcopy(state['last_photo'])
    if photo is not None:
        photo['dimensions'] = tuple(photo['dimensions'])
    camera._last_photo = photo


def _save(camera, folder, record):
    folder.mkdir(parents=True, exist_ok=True)
    archive = camera.board.checkpoint().to_bytes()
    frame = camera._frame
    (folder / FRAME).write_bytes(bytes(frame['rgba']))
    staged = folder / (SNAPSHOT + '.tmp')
    staged.write_bytes(archive)
    staged.rename(folder / SNAPSHOT)
    record = dict(record, snapshot_sha256=hashlib.sha256(archive).hexdigest(), state=_state(camera),
                  frame={key: frame[key] for key in frame if key != 'rgba'},
                  execution=_plain(camera.execution_provenance()))
    # The record is written last: a reader needs all three files.
    staged = folder / (STATE + '.tmp')
    staged.write_text(json.dumps(record, indent=1, sort_keys=True) + '\n')
    staged.rename(folder / STATE)
    return record


def _load(folder):
    if not (folder / STATE).is_file():
        return None
    return json.loads((folder / STATE).read_text())


def _restore(camera, folder, record):
    from fujimod._native.emulator import Checkpoint
    camera.board.restore_checkpoint(Checkpoint.from_bytes((folder / SNAPSHOT).read_bytes()))
    _restore_state(camera, record['state'])
    camera._frame = dict(record['frame'], rgba=(folder / FRAME).read_bytes())
    camera._frame_tick = camera.board.virtual_ticks
    camera._open_slots()


def _boot_start(camera):
    """The stock walkthrough start: the boot snapshot, no mod, power-on menu and positions."""
    boot.restore(camera.board, camera.workspace)
    data = camera.catalog.data
    camera._positions = dict(data['boot']['run_defaults'])
    camera._positions.update(data['boot']['positions'])
    camera._menu_row = camera._menu_tab = camera._menu_rows = None
    # The frame held stays what the display shows until the restored screen publishes another.
    camera._last_photo = None
    camera._open_slots()
    camera._run(camera._execution['step_instructions'])


def _produce(camera, name, log):
    """Produce `name` and every keyframe before it that is not saved yet; return its record."""
    steps = chain(camera.catalog, name)
    # Start from the newest saved keyframe of the chain, or from the boot snapshot.
    start = 0
    for index in range(len(steps) - 1, -1, -1):
        folder = directory(camera, steps[index][0])
        if steps[index][1]['steps'] and (record := _load(folder)) is not None:
            _restore(camera, folder, record)
            check(camera, record['steps'][-1])
            start = index + 1
            break
    else:
        _boot_start(camera)
    record = None
    for keyframe, row in steps[start:]:
        started = time.time()
        checks = []
        for step in row['steps']:
            _perform(camera, step)
            checks.append(check(camera, step))
        if not row['steps']:
            checks.append(check(camera, None))
        record = dict(name=keyframe, steps=_plain(row['steps']), chain=[item for item, _ in steps],
                      checks=checks, host_seconds=round(time.time() - started, 1),
                      instructions=camera.board.instructions, virtual_ticks=camera.board.virtual_ticks)
        if row['steps']:
            record = _save(camera, directory(camera, keyframe), record)
        log(f'keyframe {keyframe}: produced in {record["host_seconds"]} s')
    return record


def restore(camera, name, *, log=print):
    """Bring the camera to keyframe `name`, producing it when absent, and check its screen.

    The camera runs stock code throughout: the caller installs a mod build afterwards. Returns the
    keyframe record with the restore check."""
    row = dict(declared(camera.catalog))[name]
    guide, camera.guide = camera.guide, None
    try:
        if not row['steps']:
            _boot_start(camera)
            record = dict(name=name, steps=[], chain=[name], snapshot_sha256=camera.start_snapshot['snapshot_sha256'],
                          execution=_plain(camera.execution_provenance()))
            record['restore_check'] = check(camera, None)
            return record
        folder = directory(camera, name)
        from decomp.tools.build_gc import directory_lock
        folder.mkdir(parents=True, exist_ok=True)
        with directory_lock(folder, name='.keyframe.lock'):
            (folder / boot.USED).touch()
            if _load(folder) is None:
                _produce(camera, name, log)
            record = _load(folder)
            boot._prune(folder)
        _restore(camera, folder, record)
        record['restore_check'] = check(camera, record['steps'][-1])
        return record
    finally:
        camera.guide = guide


def fixture(record):
    """The guide-report fixture of a restored keyframe."""
    return dict(description=f'Walkthrough keyframe {record["name"]}', keyframe=record['name'],
                chain=record['chain'], steps=record['steps'], snapshot_sha256=record['snapshot_sha256'],
                checks=record.get('checks', []), restore_check=record['restore_check'],
                limits='Stock state saved after the declared steps ran from the strict boot snapshot on the '
                       'exact policy through native input and passed the check of their screen; the check '
                       'ran again after this restore')


def main(argv=None):
    import argparse
    import tempfile
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('firmware_id')
    parser.add_argument('names', nargs='*', help='keyframes to produce and check (default: every declared one)')
    parser.add_argument('--frames', type=Path, help='write each restored screen as NAME.png into this directory')
    arguments = parser.parse_args(argv)
    from tools.walkthroughs.stock.inventory import StockInventory
    inventory = StockInventory(arguments.firmware_id)
    catalog = inventory.camera_catalog
    names = arguments.names or list(declared(catalog))
    from decomp.tools import build
    output = Path(tempfile.mkdtemp(prefix='keyframes-', dir=Path(build.build_root()).resolve()))
    camera = catalog.implementation('camera')(inventory, output, catalog=catalog)
    failures = 0
    for name in names:
        started = time.time()
        try:
            record = restore(camera, name)
        except Exception as error:
            failures += 1
            print(f'FAILED {name}: {type(error).__name__}: {error}', flush=True)
            continue
        if arguments.frames is not None:
            arguments.frames.mkdir(parents=True, exist_ok=True)
            (arguments.frames / f'{name}.png').write_bytes(camera._frame_image().png())
        print(f'PASSED {name} ({time.time() - started:.1f} s): '
              + json.dumps(dict(restore_check=record['restore_check'], snapshot_sha256=record['snapshot_sha256'])),
              flush=True)
    return 1 if failures else 0


if __name__ == '__main__':
    raise SystemExit(main())
