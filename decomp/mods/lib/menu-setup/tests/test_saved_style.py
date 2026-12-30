"""A build without the saved MENU STYLE shows STOCK and keeps the saved one on the SD card."""
import json
from pathlib import Path
import subprocess

import pytest

from decomp.mods.lib.settings import ctest_generators
from tools.ctest.ninja import HostBuilder, HostGeneratedSource, HostGenerator, HostLink, HostObject

LIB = Path(__file__).resolve().parents[1]
ROOT = LIB.parents[3]
SETTINGS, JSON = LIB.parent / 'settings', LIB.parent / 'json'
STOCK = 0


@pytest.fixture(scope='module')
def builds():
    script, catalog = SETTINGS / 'generate.py', SETTINGS / 'tests/host/action-catalog.json'
    outputs, inputs = ctest_generators.plan(script, None)
    generated = HostGenerator(script, None, outputs, (Path(ctest_generators.__file__), *inputs, catalog),
                              ('--action-catalog', str(catalog)))
    includes = (LIB / 'tests/host', generated, LIB / 'include', JSON / 'include', SETTINGS / 'include')
    sources = (LIB / 'tests/saved_style.c', SETTINGS / 'json.c', JSON / 'json.c',
               *(HostGeneratedSource(generated, name) for name in ('actions.c', 'bindings.c', 'menu.generated.c')))

    def build(name, *defines):
        flags = ('-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-unused', *defines)
        objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in sources)
        return HostBuilder(ROOT, cc='cc').build_check(HostLink(name, objects))

    return {'focalized': build('menu-style-focalized', '-DHOST_FOCALIZED_UI=1'),
            'focalized_only': build('menu-style-focalized-only', '-DHOST_FOCALIZED_UI=1',
                                    '-DHOST_FOCALIZED_ONLY=1'),
            'plain': build('menu-style-plain', '-DHOST_FOCALIZED_UI=0')}


def run(build, saved, *choice):
    """The style in use and the menu section the next save writes."""
    output = subprocess.run([str(build), json.dumps(saved), *map(str, choice)],
                            check=True, capture_output=True, text=True).stdout
    style, section = output.split(' ', 1)
    return style, json.loads(section)


@pytest.mark.parametrize('saved', [{}, {'style': 'cupertino'}])
def test_a_style_this_build_lacks_stays_saved(builds, saved):
    assert run(builds['plain'], saved) == ('stock', saved)


def test_fujimod_survives_a_save_by_a_build_without_focalized_ui(builds):
    _, section = run(builds['plain'], {})
    assert run(builds['focalized'], section) == ('fujimod', {})


@pytest.mark.parametrize('build', ['focalized', 'plain'])
def test_choosing_stock_is_saved(builds, build):
    assert run(builds[build], {}, STOCK) == ('stock', {'style': 'stock'})


def test_focalized_only_ignores_and_preserves_saved_stock_style(builds):
    saved = {'style': 'stock', 'quick_start': 10}
    assert run(builds['focalized_only'], saved) == ('fujimod', saved)
    assert run(builds['focalized_only'], {}, STOCK) == ('fujimod', {})
