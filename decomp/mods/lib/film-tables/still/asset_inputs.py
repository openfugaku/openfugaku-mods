"""Declare the film tables generator's outputs, the files its tables come from and the list naming them."""
from decomp.mods.lib.film_tables.still import generate
from decomp.tools import ninja_python_inputs
from decomp.tools.mod_ninja_assets import GeneratorPlan


def plan(target, _selection) -> GeneratorPlan:
    body = target['firmware']
    files = [f for p in generate.sources(body).values() for f in (p, generate.sidecar(p))]
    # A computed table runs this module and lib/films' generator: declare them and everything they import.
    scripts = [generate.ROOT / 'decomp/mods/lib/films/generate.py', generate.HERE / 'xt20_tables.py']
    modules = [generate.ROOT / name for name in ninja_python_inputs.script_inputs(
        scripts, directory=generate.ROOT)] if generate.computed(body) else []
    return GeneratorPlan(('film_tables.generated.h', 'film_tables.generated.c'),
                         (generate.TABLES, *files, *generate.update_files(body), *modules),
                         configuration_inputs=(generate.TABLES,))
