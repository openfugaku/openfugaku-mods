"""Declare the Color Chrome law header and the files it is computed from."""
from decomp.mods.lib.color_chrome import firmware_tables, generate
from decomp.tools import ninja_python_inputs
from decomp.tools.mod_ninja_assets import GeneratorPlan


def plan(_target, _selection) -> GeneratorPlan:
    modules = [generate.ROOT / name for name in ninja_python_inputs.script_inputs(
        [generate.ROOT / 'decomp/mods/lib/color-chrome/generate.py'], directory=generate.ROOT)]
    return GeneratorPlan((generate.HEADER,), (generate.model.LAW, firmware_tables.update_file(), *modules))
