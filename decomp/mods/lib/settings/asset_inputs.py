"""Declare the schema codec producer's checked outputs and source inputs."""
from pathlib import Path
from decomp.mods.lib.settings.output_names import output_names
from decomp.tools.mod_ninja_assets import GeneratorPlan

HERE = Path(__file__).resolve().parent


def plan(_target, _selection):
    mods = HERE.parents[1]
    # The asset bundle owns the top-level files. Persistence libraries compile
    # the checked-in stock-choice codecs.
    outputs = tuple(name for name in output_names() if '/' not in name)
    schemas = sorted((HERE / 'schemas').glob('*.json'))
    declarations = sorted(mods.glob('*/actions.def'))
    inputs = [HERE / 'generate.py', HERE / 'output_names.py', HERE / 'action-identities.json',
              HERE / 'action_identities.py', *schemas,
              *sorted((HERE.parents[3] / 'repos/json-schema-to-c').glob('*.py')),
              *sorted((HERE.parents[3] / 'repos/json-schema-to-c/js2c').rglob('*.py')),
              *declarations,
              HERE.parent / 'resources/stock_choices.py',
              HERE.parent / 'bindings/curated_actions.def',
              HERE.parent / 'bindings/key_bindings.def',
              HERE.parent / 'bindings/gen_catalog.py',
              HERE.parent / 'bindings/stock_actions.def']
    # A new declaration in any mod package needs a new recipe. The mods root
    # invalidates for a new sibling, and a package directory for a new member;
    # bytecode and build output directories are not members, and one checkout
    # may have them while another does not.
    packages = {path.parent for path in mods.glob('*/mod.json')}
    # A schema names its codec, so editing one can rename outputs.
    return GeneratorPlan(outputs, tuple(inputs),
        configuration_inputs=(HERE / 'output_names.py', *schemas),
        member_directories=(HERE / 'schemas', mods,
                            *sorted(packages | {path.parent for path in declarations})))
