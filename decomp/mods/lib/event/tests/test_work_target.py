"""Work and poll require their services and the lifetime wiring for every target."""
import json
from pathlib import Path
import sys

import pytest

ROOT = Path(__file__).resolve().parents[5]
from decomp.tools import mod
from decomp.tools import mod_ninja


@pytest.mark.parametrize('library', ['work', 'poll'])
@pytest.mark.parametrize('target_name', ['x70-110', 'xe2-411', 'xe2s-111', 'x30-103'])
def test_work_target_selection(library, target_name):
    probe = {'name': 'work-probe', 'libs': [library]}
    target = json.loads((ROOT / f'decomp/mods/targets/{target_name}.json').read_text())
    libraries = mod.resolve_libs([probe], target=target, compiler_runtime=None)
    names = [item['library'] for item in libraries]
    assert 'work' in names
    assert not any(name.startswith('work/') for name in names)
    assert 'timer-clock' in names and 'critical-sections' in names and 'memory' in names


@pytest.mark.parametrize('target_name', ['x70-110', 'xe2-411', 'xe2s-111', 'x30-103'])
def test_lifetime_binding_resolves_with_work(target_name):
    probe = {'name': 'work-probe', 'libs': ['work', 'lifetime/work']}
    target = json.loads((ROOT / f'decomp/mods/targets/{target_name}.json').read_text())
    libraries = mod.resolve_libs([probe], target=target, compiler_runtime=None)
    names = [item['library'] for item in libraries]
    assert 'work' in names and 'lifetime/work' in names and 'lifetime' in names


def test_x30_build_keeps_independent_mod_available(tmp_path):
    specs = []
    for name, libraries in (('work-user', ['work', 'lifetime/work']), ('poll-user', ['poll']),
                            ('independent', [])):
        source = tmp_path / name
        source.mkdir()
        (source / 'mod.json').write_text(json.dumps({
            'name': name, 'sources': ['probe.c'], 'libs': libraries,
        }))
        (source / 'probe.c').write_text('void probe(void) {}\n')
        specs.append(str(source))
    generation = mod_ninja.build(mod_ninja.Request(tuple(specs), target='x30-103', mode='image',
                                                   in_place=False, bare_image=True))
    report = mod_ninja.read(generation / 'manifest.json')
    decisions = {item['name']: item for item in report['availability']}
    for name in ('work-user', 'poll-user'):
        assert not any(reason.get('owner') == 'lib-work' and
                       'no target-selected libraries for x30-103' in reason['message']
                       for reason in decisions[name]['reasons'])
    assert decisions['independent']['available']
    assert [item['name'] for item in report['mods']] == ['independent']
