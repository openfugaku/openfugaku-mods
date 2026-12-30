"""Check the stock picker selection and exercise its saved settings on the host."""
import json
from pathlib import Path
import subprocess
import sys

from decomp.mods.lib.settings import ctest_generators
from decomp.tools import mod, mod_aarch64
from tools.ctest.ninja import HostBuilder, HostGeneratedSource, HostGenerator, HostLink, HostObject

FEATURE = Path(__file__).resolve().parents[1]
LIBS = FEATURE.parent / "lib"
ROOT = FEATURE.parents[2]


def test_stock_picker_dependencies():
    body = 'xe5-112'
    target = json.loads((mod.MODS / 'targets' / f'{body}.json').read_text())
    items = mod.resolve_mods(['hide-films'], body)
    assert [item['name'] for item in items] == ['hide-films']
    admitted, rows = mod_aarch64.admit(items, target, body, 'runtime', mod)
    assert admitted == items, rows
    _, libraries = mod_aarch64.load_items(['hide-films'], target, body, mod)
    names = {library['name'] for library in libraries}
    assert {'lib-stock-settings/xp5', 'lib-stock-settings/xp5/film-rows',
            'lib-stock-settings/xp5/film-picker', 'lib-menu/xp5-registry'} <= names
    assert 'lib-films/picker' not in names


def test_saved_set_and_gate():
    settings = LIBS / "settings"
    script = settings / "generate.py"
    catalog = settings / "tests/host/action-catalog.json"
    outputs, inputs = ctest_generators.plan(script, None)
    codec = HostGenerator(script, None, outputs, (Path(ctest_generators.__file__), *inputs, catalog),
                          ("--action-catalog", str(catalog)))
    includes = (
        codec, settings / "include", LIBS / "json/include", LIBS / "stock-settings/include",
        LIBS / "features/include", LIBS / "event/include",
        LIBS / "stock-settings/xp5/include", LIBS / "film-lists/include",
    )
    sanitize = ("-fsanitize=undefined",) if sys.platform == "darwin" else ("-fsanitize=address,undefined",)
    flags = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-misleading-indentation",
             "-DFM_FEATURE_KEY=140", "-DFM_FEATURE_HIDDEN_DEFAULT=0", *sanitize)
    sources = (
        settings / "json.c", LIBS / "json/json.c", LIBS.parent / "hide-films/saved_set.c",
        *(HostGeneratedSource(codec, name) for name in
          ("hide_films.generated.c", "actions.c", "bindings.c")),
    )
    objects = tuple(HostObject(source, flags, includes, optional_warnings=False) for source in sources)
    check = HostObject(FEATURE / "tests/saved_set.c", (*flags, "-D__aarch64__"), includes,
                         optional_warnings=False)
    executable = HostBuilder(ROOT).build_check(HostLink("hide-films-saved-set", (*objects, check), sanitize))
    subprocess.run([str(executable)], check=True)
