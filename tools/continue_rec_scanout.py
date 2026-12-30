#!/usr/bin/env python3
"""Keep a native REC board warm and sample its stock-selected display RAM.

Example (the profile explicitly selects unmeasured peripheral/render laws):
  PYTHONPATH=fujimod/bindings/python/python:. .venv/bin/python tools/continue_rec_scanout.py \
      --profile fujimod/configurations/emulator/x70-110-rec/overlays/rec-ui.json --firmware x70-110 --serve
X30 1.03 has no make_board REC profile: omit --profile and it cold boots its
strict REC recipe (tools.bringup.strict_rec), e.g. --firmware x30-103 --serve --menus.

Only explicit sample/run operations capture frames. GET requests serve the last
sample; frame counters count host samples, not panel refreshes. PNG and raw plane
concatenations overwrite bounded latest artifacts in a fresh local .tools folder.
No guest memory edits, camera I/O or automatic input are used.
With --menus, key presses change the declared ADC input and execute the stock
scanner. The viewer exposes MENU/OK, DISP/BACK and the four selector buttons.
"""
import argparse
from datetime import datetime, timezone
import inspect
import json
from pathlib import Path
import sys
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]



def load_profile(path, factory, *, firmware_profile=None):
    """Resolve one run configuration or overlay into checked factory inputs."""
    from tools.emulator.prepare.run_configuration import document, resolve, INPUT_ROOT
    from tools.emulator.prepare.firmware_profile import resolve as resolve_profile
    from emulator.viewer_support import for_profile
    path = Path(path).resolve()
    value = document(path)
    overlays, private_overlays = [], []
    if value['$schema'].endswith('/emulator-run-overlay.schema.json'):
        configuration_id = value['configuration_id']
        private = path.is_relative_to(ROOT / INPUT_ROOT)
        (private_overlays if private else overlays).append(value['id'])
        selected = resolve(configuration_id, overlays=overlays, private_overlays=private_overlays)
    elif value['$schema'].endswith('/emulator-run-configuration.schema.json'):
        configuration_id = value['id']
        selected = resolve(configuration_id)
    else:
        raise ValueError('Factory inputs require a run configuration or overlay')
    if firmware_profile is None:
        firmware_profile = resolve_profile(selected.firmware_id, configuration_id=configuration_id,
                                           overlays=overlays, private_overlays=private_overlays)
    elif for_profile(firmware_profile).firmware_id != selected.firmware_id:
        raise ValueError('Prepared firmware differs from the selected run')
    options = selected.factory_options
    unknown = set(options) - set(inspect.signature(factory).parameters)
    if unknown:
        raise ValueError('Unknown board options: ' + ', '.join(sorted(unknown)))
    return dict(options, firmware_profile=firmware_profile)


def profile_record(options):
    """load_profile's options for a JSON report: the firmware profile by identity."""
    profile = options['firmware_profile']
    return dict(options, firmware_profile=dict(firmware_id=profile.firmware_id,
                                               configuration_id=getattr(getattr(profile, 'run_selection', None), 'id', None)))


def console_summary(state):
    """Keep ordinary execution output small; detailed state stays in the API."""
    display = state.get('display') or {}
    frame = display.get('last_frame') or {}
    ui = state.get('ui') or {}
    return {key: value for key, value in {
        'instructions': state.get('instructions'),
        'virtual_ticks': state.get('virtual_ticks'),
        'failure': state.get('failure'),
        'execution_error': state.get('execution_error'),
        'ui': {key: ui[key] for key in ('mode', 'pending', 'busy') if key in ui},
        'rec_initialization_idle': state.get('rec_initialization_idle'),
        'frame': {key: frame[key] for key in ('width', 'height', 'png_sha256') if key in frame},
        'artifact_directory': state.get('artifact_directory'),
        'performance': state.get('performance'),
    }.items() if value is not None}



def main():
    from emulator.browser_factory import make_board
    from emulator.viewer.scanout_session import WarmScanoutSession
    from emulator.server import make_menu_server as make_server
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', type=Path, help='Cold boot using a run configuration or overlay; '
                        'omit for a strict-recipe body (x30-103)')
    budget = parser.add_mutually_exclusive_group()
    budget.add_argument('--pause-after', type=int, help='Absolute instruction threshold; default60M for cold boot, zero for restore')
    budget.add_argument('--instructions', type=int, help='Instructions to run from the selected starting state')
    parser.add_argument('--firmware', choices=('x70-110', 'xm1-150', 'x30-103', 'xa3-222'),
                        help='Required when the selected board profile does not declare a viewer ABI')
    parser.add_argument('--settings', choices=('default', 'owner'), help='Owner persistent inputs for cold boot; verify restored selection')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--image-build', type=Path,
                        help='Verified mod image for a strict-recipe cold boot')
    parser.add_argument('--serve', action='store_true')
    parser.add_argument('--menus', action='store_true',
                        help='Enable declared ADC button input and stock menu navigation')
    parser.add_argument('--port', type=int, default=0)
    parser.add_argument('--bind', default='127.0.0.1')
    parser.add_argument('--hostname')
    args = parser.parse_args()
    if args.image_build is not None and args.profile is not None:
        parser.error('--image-build requires a strict-recipe boot without --profile')
    for value in (args.pause_after, args.instructions):
        if value is not None and not 0 <= value <= 100_000_000:
            parser.error('Instruction threshold/budget must be 0..100000000')
    from emulator.viewer_support import for_firmware, for_profile
    if args.profile is None:
        if args.firmware == 'xa3-222':
            from tools.emulator.prepare.camera_run import resolve as resolve_camera, make_board as make_camera_board
            camera_prof = resolve_camera('xa3-222')
            board = make_camera_board(camera_prof)
            options = dict(camera_prof.recipe['factory_options'])
            threshold = board.instructions + (2_000_000 if args.instructions is None else args.instructions)
            viewer = for_firmware('xa3-222')
        elif args.firmware is None or for_firmware(args.firmware).strict_boot is None:
            parser.error('--profile is required unless --firmware selects a strict-recipe body')
        else:
            if args.settings is not None or args.pause_after is not None:
                parser.error('Strict-recipe boots take neither --settings nor --pause-after')
            viewer = for_firmware(args.firmware)
            print('Strict cold boot to REC', flush=True)
            board = (viewer.strict_boot({}, image_build=args.image_build)
                     if args.image_build is not None else viewer.strict_boot({}))
            options = {}
            # As tools/verify_sd_boot_v1_emulator.py: 10M instructions past REC readiness draw the REC frame.
            threshold = board.instructions + (10_000_000 if args.instructions is None else args.instructions)
            threshold = threshold if threshold > board.instructions else 0
    else:
        options = load_profile(args.profile, make_board)
        if args.settings is not None:
            options['settings'] = args.settings
        board = make_board(**options)
        if args.instructions is not None:
            threshold = board.instructions + args.instructions if args.instructions else 0
        else:
            threshold = args.pause_after if args.pause_after is not None else 60_000_000
        if threshold and threshold < board.instructions:
            parser.error('Absolute threshold precedes the saved machine; use --instructions for continuation')
        selected = options.get('firmware_profile')
        if selected is not None:
            viewer = for_profile(selected)
        elif args.firmware is not None:
            viewer = for_firmware(args.firmware)
        else:
            parser.error('Unbound board options require an explicit --firmware viewer ABI')
    output = args.output or ROOT / '.tools/rec-scanout' / (
        datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ') + '-' + uuid4().hex[:8])
    if args.menus:
        session = viewer.session(board, output, options=options)
    else:
        session = WarmScanoutSession(board, output, viewer=viewer, options=options)
    if threshold:
        print('Execute selected native profile to a natural boundary', flush=True)
        try:
            board.run(threshold - board.instructions + 2 * board.quantum, pause_after=threshold)
        except Exception as error:
            session.execution_error = {'type': type(error).__name__, 'error': str(error)}
    if options.get('settings') == 'owner':
        from emulator.owner_settings import rehearse_owner_q
        report = rehearse_owner_q(board)
        (output / 'owner-settings-verification.json').write_text(json.dumps(report, indent=2) + '\n')
        print(json.dumps({'owner_settings_verified': report}), flush=True)
    print(json.dumps(console_summary(session.sample()), separators=(',', ':')), flush=True)
    if args.serve:
        from emulator.server import make_menu_server
        factory = make_menu_server if args.menus else make_server
        server = factory(session, args.port, page='boot.html', bind=args.bind, hostname=args.hostname)
        print(f'Warm scanout viewer: http://{args.hostname or args.bind}:{server.server_port}/', flush=True)
        server.serve_forever()
        return
    print('Commands: sample, status, run COUNT, checkpoint, restore, quit. No guest writes.', flush=True)
    if args.menus:
        print('Menu input: key menu|ok|back|up|down|left|right. Stock ADC scanning/debounce.', flush=True)
    for line in sys.stdin:
        fields = line.split()
        if not fields:
            continue
        try:
            if fields == ['quit']:
                break
            if fields == ['sample']:
                value = session.sample()
            elif fields == ['status']:
                value = session.viewer.compact_board_state(board)
            elif fields == ['checkpoint']:
                value = session.save_checkpoint()
            elif fields == ['restore']:
                value = session.run({'restore': True})
            elif len(fields) == 2 and fields[0] == 'run':
                value = session.run({'limit': int(fields[1], 0)})
            elif args.menus and len(fields) == 2 and fields[0] == 'key':
                value = session.press(fields[1])
            else:
                raise ValueError('Unknown command')
            if fields != ['status'] and isinstance(value, dict) and 'instructions' in value and 'display' in value:
                value = console_summary(value)
            print(json.dumps(value, separators=(',', ':')), flush=True)
        except Exception as error:
            print(json.dumps({'error': type(error).__name__, 'message': str(error)}), flush=True)


if __name__ == '__main__':
    main()
