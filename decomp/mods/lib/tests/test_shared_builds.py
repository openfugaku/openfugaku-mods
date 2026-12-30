"""Shared build failures are reported to the caller and recorded for tests."""
import json

import pytest

from decomp.mods.lib.tests import shared_builds
from decomp.tools import mod_ninja


@pytest.mark.parametrize(('failed', 'status'), [({}, 0), ({'one': 'x'}, 1), ({'one': 'x', 'two': 'y'}, 1)])
def test_main_reports_build_status(monkeypatch, failed, status):
    monkeypatch.setattr(shared_builds, 'build_all', lambda names: failed)

    assert shared_builds.main(['build']) == status


def test_dropped_mod_fails_build_and_keeps_other_results(tmp_path, monkeypatch):
    incomplete = tmp_path / 'incomplete'
    incomplete.mkdir()
    (incomplete / 'manifest.json').write_text(json.dumps({'availability': [
        {'name': 'missing-mod', 'available': False, 'reasons': [{'message': 'missing import'}]},
    ]}))
    complete = tmp_path / 'complete'
    complete.mkdir()
    monkeypatch.setattr(shared_builds, 'RECORD', tmp_path / 'test-builds.json')
    monkeypatch.setattr(shared_builds, 'builds', lambda: {'incomplete': incomplete, 'complete': complete})
    monkeypatch.setattr(mod_ninja, 'build', lambda request: request)
    monkeypatch.setattr(shared_builds.build_mode, 'disabled', lambda env=None: False)

    assert shared_builds.main(['build']) == 1

    record = json.loads(shared_builds.RECORD.read_text())
    assert 'shared build dropped mods it was asked for: missing-mod: missing import' in record['incomplete']['error']
    assert shared_builds.path('complete') == complete


def _table(monkeypatch, **specs):
    monkeypatch.setattr(shared_builds, 'builds', lambda: {
        name: mod_ninja.Request(tuple(value)) for name, value in specs.items()})


def test_check_reports_every_broken_build_without_building_an_image(tmp_path, monkeypatch, capsys):
    from decomp.tools import mod_ninja_check
    _table(monkeypatch, good=['good'], dropped=['dropped'], broken=['broken'])
    monkeypatch.setattr(mod_ninja, 'build', lambda request: pytest.fail('check placed an image'))
    monkeypatch.setattr(shared_builds.build_mode, 'disabled', lambda env=None: True)

    def check(request):
        assert request.select_available
        name, = request.specs
        if name == 'broken':
            raise mod_ninja.mod.ModError('probe.c does not compile')
        (tmp_path / name).mkdir()
        (tmp_path / name / 'check.json').write_text(json.dumps({'availability': [
            {'name': name, 'available': name == 'good', 'reasons': [{'message': 'missing import'}]}]}))
        return tmp_path / name
    monkeypatch.setattr(mod_ninja_check, 'build', check)

    assert shared_builds.main(['check']) == 1
    output = capsys.readouterr().out
    assert 'good: OK' in output and 'dropped: missing import' in output and 'probe.c does not compile' in output
    assert output.splitlines()[-1] == (
        '2 shared build(s) failed: dropped: shared build dropped mods it was asked for: dropped: missing import; '
        'broken: probe.c does not compile')


def test_summary_quotes_the_error_line_of_a_long_build_log():
    log = "Command '['ninja']' returned non-zero exit status 1.\n[1/2] compile a.c\na.c:3:1: error: unknown type\nFAILED: a.o\n"

    assert shared_builds.summary({'x70-runtime-3': log}) == (
        '1 shared build(s) failed: x70-runtime-3: a.c:3:1: error: unknown type')


def test_only_a_changed_fixture_affects_a_checked_build(monkeypatch):
    _table(monkeypatch, one=['controls', 'decomp/mods/lib/event/tests/mod-a'],
           two=['tools/focalized_ui/tests/camera_render'], **{'x70-release': ['controls']})

    assert shared_builds.affected(['decomp/mods/lib/event/tests/mod-a/a.c']) == ('one',)
    assert shared_builds.affected(['tools/focalized_ui/tests/camera_render/probe.c']) == ('two',)
    assert shared_builds.affected(['decomp/mods/controls/controls.c', 'decomp/mods/lib/event/event.c',
                                   'decomp/mods/lib/event/tests/mod-a/README.md',
                                   'decomp/mods/lib/event/tests/mod-ab/a.c']) == ()
    assert shared_builds.affected(['decomp/mods/lib/tests/shared_runtime.json']) == ('one', 'two')


def test_summary_quotes_what_a_failed_ninja_step_said():
    text = ("Command '['ninja', '-f', 'build.ninja']' returned non-zero exit status 1.\n"
            '[656/659] link\nFAILED: linked.elf\n(cd checkout && python -m steps link linked.elf)\n'
            'XPP Ninja link: The linker inserted branch stubs, which mod regions do not allow: __ui_busy_check_veneer\n'
            'ninja: build stopped: subcommand failed.\n\nninja: Jobserver mode detected\n')
    assert shared_builds.summary({'xt20-211-tests': text}) == (
        '1 shared build(s) failed: xt20-211-tests: XPP Ninja link: The linker inserted branch stubs, '
        'which mod regions do not allow: __ui_busy_check_veneer')
