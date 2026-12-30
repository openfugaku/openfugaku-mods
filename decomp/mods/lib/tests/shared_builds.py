"""The fixed set of mod builds that Python tests run against.

Tests do not build mods. `python -m decomp.mods.lib.tests.shared_builds build`
(run by `mise run test-changed` and `mise run test` before pytest starts)
builds every entry of BUILDS once, at the top level, and records where each
finished build is. A test asks for one by name:

    build = shared_builds.path('x70-release')

and fails at once, without building, if it is missing. Keep this list short:
at most about ten builds per processor platform. A test that needs a build
this list does not have is rewritten to use one of these or removed.

    x70-release, x70-debug   every shipped mod, as the camera image ships
    <firmware>-tests         one build per other body of the mods its tests read
    x70-runtime-N            runtime builds (USB install) of the mods, test
                             fixtures and probes that tests install at run
                             time, combined into as few builds as link without
                             conflicts and fit the runtime region
                             (shared_runtime.json lists each build's specs)

PR CI builds no mods for its tests, so `shared_builds check` compiles these builds
without placing them: every source compiles and every mod keeps the symbols it
needs once unused code is dropped, as the real build decides. It does not check
that an image fits its region. The nightly run checks them all; a pull request
checks the ones whose own test fixtures it changes (`affected`).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
import time
from dataclasses import replace
from pathlib import Path

from . import build_mode

ROOT = Path(__file__).resolve().parents[4]
LISTS = ('decomp/mods/lib/tests/shared_builds.py', 'decomp/mods/lib/tests/shared_runtime.json')
RECORD = Path(os.environ.get('X70_SHARED_BUILDS', ROOT / 'out' / 'test-builds.json'))
RUNTIME = Path(__file__).with_name('shared_runtime.json')


class Missing(RuntimeError):
    pass


def _shipped():
    """The mods the X70 image ships: the selection minus the ones it omits."""
    selection = json.loads((ROOT / 'decomp/mods/fujimod.json').read_text())
    left_out = set(selection.get('omitted', {}).get('x70-110', {}).get('mods', ()))

    def targets_x70(name):
        """A mod whose mod.json names its targets and leaves out the X70 (sd-autostart: X-T3, X-T4)
        is never in the X70 image."""
        targets = json.loads((ROOT / 'decomp/mods' / name / 'mod.json').read_text()).get('targets')
        return targets is None or 'x70-110' in targets
    return tuple(name for name in selection['mods'] if name not in left_out and targets_x70(name))


def _x70_options():
    """The X70's firmware_options from the selection, as the camera image builds them
    (FM_MENU_SHOOTING_EXTRA_ROWS budgets the full mod set's SHOOTING MENU rows)."""
    selection = json.loads((ROOT / 'decomp/mods/fujimod.json').read_text())
    values = selection.get('firmware_options', {}).get('x70-110', {})
    return tuple((owner, tuple(sorted(options.items()))) for owner, options in sorted(values.items()))


def builds():
    """Name -> mod_ninja.Request, for every shared build."""
    from decomp.tools import mod_ninja

    shipped = _shipped()
    x70 = _x70_options()
    table = {
        'x70-release': mod_ninja.Request(shipped, mode='image', build_mode='release', in_place=False,
                                         require_all=True, options=x70),
        'x70-debug': mod_ninja.Request(shipped, mode='image', build_mode='debug', in_place=False,
                                       require_all=True, options=x70),
    }
    for index, specs in enumerate(_runtime_groups()):
        table[f'x70-runtime-{index}'] = mod_ninja.Request(tuple(specs), mode='runtime', require_all=True,
                                                          options=x70)
    # Other bodies: one build each of the mods and probes their tests read.
    for target, (specs, mode) in OTHER_BODIES.items():
        table[f'{target}-tests'] = mod_ninja.Request(specs, mode=mode, target=target, require_all=mode != 'emulator')
    # As the X-T20 release compiles: ARM state calls stock with short branches, and stock's functions
    # are out of their reach from code placed in the data region. Thumb calls stock through a register.
    table['xt20-211-tests'] = replace(table['xt20-211-tests'], xpp_thumb=True, xpp_arm_size_policy=True)
    # The Focalized UI trial rehearsal runs only its declared mods; a runtime
    # group carries other mods that change the trial's stock behavior.
    table['x70-focalized-trial'] = mod_ninja.Request(('focalized-ui',), mode='runtime', require_all=True)
    # This startup harness runs before main-phase services exist.
    table['xt1-552-early-tests'] = mod_ninja.Request(
        ('decomp/mods/region-probe/tests/xt1-startup',), target='xt1-552', mode='image', require_all=True)
    # The overlay leaves MENU with stock; focalized-ui owns MENU in the general image.
    table['xt20-211-overlay-tests'] = mod_ninja.Request(
        ('decomp/mods/focal-backend-probe/xpp/tests/overlay-probe',),
        target='xt20-211', mode='image', require_all=True)
    # hue-stage-probe and monochromatic-color write the same stock word: one build each.
    table['xe2s-111-hue'] = mod_ninja.Request(('hue-stage-probe',), mode='image', target='xe2s-111', require_all=True)
    return table


OTHER_BODIES = {
    'xt1-552': (('debug-overlay', 'region-probe'), 'image'),
    'xt20-211': (('decomp/mods/focus-peaking/xpp', 'highlight-meter',
                  'focalized-ui', *(f'decomp/mods/focal-backend-probe/xpp/tests/{probe}-probe'
                                    for probe in ('modpage', 'overlay'))), 'image'),
    'xe2s-111': (('monochromatic-color',), 'image'),
    'xe2-411': (('decomp/mods/lib/menu/tests/page-roots',), 'image'),
    'xm5-130': (('cpu-context-probe',), 'emulator'),
}


# The X70 images every other mod build step already links: rec/exr2/x70-110 and debug-fit/x70-110.
IMAGES = ('x70-release', 'x70-debug')
# Builds the ARM32 check cannot read (X-Processor Pro and X-Processor 5), built whole.
WHOLE = ('xt20-211-tests', 'xt20-211-overlay-tests', 'xm5-130-tests')


def checked():
    """The builds `check` covers, in build order."""
    return tuple(name for name in builds() if name not in IMAGES)


def affected(changed):
    """The checked builds that contain a test fixture among the `changed` repository paths.

    A mod or library reaches most builds, so its changes wait for the nightly run."""
    table = builds()
    if any(name in LISTS for name in changed):
        return checked()
    changed = [name for name in changed if Path(name).suffix not in ('.md', '.txt')]
    return tuple(build for build in checked() if any(
        name.startswith(spec.rstrip('/') + '/') for spec in table[build].specs if '/' in spec for name in changed))


def _runtime_groups():
    return json.loads(RUNTIME.read_text())['x70-110'] if RUNTIME.is_file() else []


def runtime_build(spec):
    """The name of the shared runtime build that contains `spec`: a mod name or a path under decomp/mods."""
    build_mode.skip_or_fail()
    spec = os.fspath(spec)
    relative = os.path.relpath(spec, ROOT) if os.path.isabs(spec) else spec
    _audit('spec', relative)
    for index, specs in enumerate(_runtime_groups()):
        if relative in specs:
            return f'x70-runtime-{index}'
    raise Missing(f'{relative} is in no shared runtime build; add it to a group in {RUNTIME.relative_to(ROOT)}')


def _audit(kind, value):
    """With X70_SHARED_AUDIT set, log each lookup and fail at once: lists what a test run reads."""
    log = os.environ.get('X70_SHARED_AUDIT')
    if log:
        with open(log, 'a') as stream:
            stream.write(f'{kind}\t{value}\t{os.environ.get("PYTEST_CURRENT_TEST", "").split(" ")[0]}\n')
        raise Missing(f'audit: {kind} {value}')


def path(name):
    """The finished build directory of shared build `name`."""
    build_mode.skip_or_fail()
    _audit('build', name)
    record = json.loads(RECORD.read_text()) if RECORD.is_file() else {}
    entry = record.get(name)
    if entry is None or not Path(entry['path']).is_dir():
        raise Missing(f'shared build {name!r} is not built; run '
                      '`python -m decomp.mods.lib.tests.shared_builds build` first')
    if 'error' in entry:
        raise Missing(f'shared build {name!r} failed:\n{entry["error"]}')
    return Path(entry['path'])


def _dropped(build):
    """Every mod the build left out, with why; a shared build must contain every mod it lists."""
    manifest = Path(build) / 'manifest.json'
    return _unavailable(json.loads(manifest.read_text()).get('availability', []) if manifest.is_file() else [])


def _unavailable(availability):
    return [f"{entry['name']}: " + ', '.join(reason.get('message', '') for reason in entry.get('reasons', []))
            for entry in availability if entry.get('available') is False]


def _text(error):
    return '\n'.join(str(part) for part in (error, getattr(error, 'stdout', ''), getattr(error, 'stderr', ''))
                     if part)


def _reason(text):
    """The line of a build's error that says what broke: the first compiler, linker or Python error, else the
    line a failed Ninja step printed last, else the first line."""
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    broken = [line for line in lines if re.search(r'\berror:|undefined reference|cannot find|Error: ', line)]
    stopped = [before for before, line in zip(lines, lines[1:]) if line.startswith('ninja: build stopped')]
    return (broken + stopped + lines[:1] + ['no message'])[0][:300]


def summary(errors):
    """The last line of a failed run. CI's log keeps only the end, so it names each failed build and its error."""
    return f'{len(errors)} shared build(s) failed: ' + '; '.join(
        f'{name}: {_reason(text)}' for name, text in errors.items())


def forget_unrefreshed(names=None):
    """Drop recorded builds a disabled run did not refresh: they may be of another revision."""
    if RECORD.is_file():
        record = json.loads(RECORD.read_text())
        kept = {name: entry for name, entry in record.items() if names and name not in names}
        RECORD.write_text(json.dumps(kept, indent=1) + '\n')


def build_all(names=None, out=sys.stdout):
    """Build the shared builds (all, or `names`) and record them; return each failed build's error."""
    if build_mode.disabled():
        forget_unrefreshed(names)
        print(f'shared test builds are disabled; {build_mode.REASON}', file=out)
        return {}

    from decomp.tools import mod_ninja

    table = builds()
    record = json.loads(RECORD.read_text()) if RECORD.is_file() else {}
    errors = {}
    for name in names or table:
        started = time.monotonic()
        try:
            build = mod_ninja.build(table[name])
            dropped = _dropped(build)
            if dropped:
                raise mod_ninja.mod.ModError('shared build dropped mods it was asked for: ' + '; '.join(dropped))
            record[name] = {'path': str(build)}
            print(f'shared build {name}: {time.monotonic() - started:.0f} s', file=out, flush=True)
        except Exception as error:  # noqa: BLE001 - the record names every failure for the tests that need it
            text = errors[name] = _text(error)
            record[name] = {'path': '', 'error': text[-4000:]}
            print(f'shared build {name}: FAILED after {time.monotonic() - started:.0f} s\n{text[-2000:]}',
                  file=out, flush=True)
        RECORD.parent.mkdir(parents=True, exist_ok=True)
        RECORD.write_text(json.dumps(record, indent=1) + '\n')
    return errors


def _check(name, request):
    """Raise when shared build `name` would not compile or would leave out a mod it lists."""
    from decomp.tools import mod_ninja, mod_ninja_check

    if name in WHOLE:
        unavailable = _dropped(mod_ninja.build(request))
    else:
        report = mod_ninja_check.build(mod_ninja_check.Request(
            tuple(request.specs), target=request.target, mode=request.mode, build_mode=request.build_mode,
            select_available=True, compile_context=mod_ninja_check.CompileContext(
                mode=request.mode, word_relocations=request.mode == 'runtime', menu_item_count=1)))
        unavailable = _unavailable(json.loads((report / 'check.json').read_text())['availability'])
    if unavailable:
        raise mod_ninja.mod.ModError('shared build dropped mods it was asked for: ' + '; '.join(unavailable))


def check_all(names=None):
    """Check the shared builds (all checked ones, or `names`); return each failed build's error."""
    table = builds()
    errors = {}
    for name in names or checked():
        started = time.monotonic()
        try:
            _check(name, table[name])
            print(f'shared build {name}: OK, {time.monotonic() - started:.0f} s', flush=True)
        except Exception as error:  # noqa: BLE001 - one broken build must not hide the next
            errors[name] = _text(error)
            print(f'shared build {name}: FAILED after {time.monotonic() - started:.0f} s\n{errors[name][-2000:]}',
                  flush=True)
    return errors


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('build', 'check', 'list'),
                        help='check: compile them without placing them, whatever X70_TEST_BUILDS says')
    parser.add_argument('names', nargs='*')
    args = parser.parse_args(argv)
    if args.command == 'list':
        for name, request in builds().items():
            print(name, len(request.specs), 'specs', request.mode, request.build_mode)
        return 0
    errors = (check_all if args.command == 'check' else build_all)(args.names)
    if errors:
        print(summary(errors), flush=True)
    return int(bool(errors))


if __name__ == '__main__':
    raise SystemExit(main())
