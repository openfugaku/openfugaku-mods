"""Declare the stock inputs and outputs of the photometry generator."""

from collections.abc import Mapping
from importlib import import_module
from pathlib import Path

from decomp.tools import stock_symbols
from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry as registry
from tools import function_bounds
from tools import stock_facts

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[5]
TOOLS = ROOT / "decomp/tools"

photometry = import_module("decomp.mods.lib.exposure.exr2.added-photometry.photometry_target")
playback_target = import_module("decomp.mods.lib.exposure.exr2.added-photometry.playback_target")
jpeg_source_target = import_module("decomp.mods.lib.exposure.exr2.added-photometry.jpeg_source_target")


def plan(target: Mapping[str, object] | None, selection: tuple[str, ...]) -> GeneratorPlan:
    """The shipped photometry generator's checked facts and reference stock."""
    if target is None:
        raise ValueError("The photometry asset plan needs a target")
    selected = registry.load(target["firmware"])
    reference = registry.load("x70-110")
    mapped = registry.mapped_manifest(reference)
    stock_source = reference["source"]
    stored_source = stock_source.get("storage", stock_source)
    inputs = [
        selected["_dir"] / "firmware.json", stock_facts.firmware_file(selected, "facts.json"),
        reference["_dir"] / "firmware.json",
        registry.relative_registry_path(stored_source["path"]),
        registry.path(reference, "mapped") / f'{reference["id"]}.elf',
        registry.unit_path(reference, "mapped") / "manifest.json",
        *(ROOT / section["file"] for section in mapped["sections"]),
        function_bounds.slice_path(reference),
        *stock_symbols.input_files(reference),
        ROOT / "tools/firmware_registry.py",
        ROOT / "tools/prepared_inputs.py",
        ROOT / "tools/bringup/control_mod.py",
        ROOT / "tools/film_sim_recipes.py",
        ROOT / "tools/fdl.py",
        ROOT / "tools/gvff.py",
        ROOT / "tools/corpus.py",
        DIRECTORY / "highlight_icons.py",
        ROOT / "tools/gvff_from_svg.py",
        ROOT / "tools/fdl_from_svg.py",
        *sorted((ROOT / "decomp/mods/highlight-meter/icons").glob("highlight-*.svg")),
        ROOT / "decomp/mods/lib/native_ui.py",
        ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py",
        *([] if stock_facts.selected() else [ROOT / "decomp/firmwares" / reference["id"] / "bootrom/rom.json"]),
        TOOLS / "mod_port.py", TOOLS / "mod_symbols.py", TOOLS / "mod.py", TOOLS / "mod_elf.py",
        TOOLS / "build.py", TOOLS / "build_symbols.py", TOOLS / "build_target.py", TOOLS / "build_cpu.py",
        TOOLS / "build_toolchain.py", TOOLS / "build_runtime.py", TOOLS / "build_timing.py",
        TOOLS / "content_hash_cache.py",
    ]
    inputs.extend(jpeg_source_target.input_paths(target['firmware']))
    inputs.append(DIRECTORY/'photometry_target.py')
    inputs.extend(photometry.input_paths(target["firmware"]))
    inputs.append(DIRECTORY/'playback_target.py')
    if target['firmware'] in photometry.TARGETS:
        inputs.extend(playback_target.input_paths(playback_target.selected_stock(target['firmware'])))
    if target["firmware"] in photometry.TARGETS and target.get("symbol_map"):
        # The ordinary shared proof closure follows every map unit and helper.
        from decomp.tools.mod_ninja import port_inputs
        inputs.extend(port_inputs(target, registry))
    if "raw-exposure" in selection:
        inputs += [DIRECTORY / "raw_highlight_icons.py",
                   *sorted((ROOT / "decomp/mods/raw-exposure/icons").glob("raw-highlight-*.svg"))]
    return GeneratorPlan(
        ("highlight_gen.h", "highlight_tables.c", "highlight_pointers.S",
         "highlight-provenance.json", "native-catalog.json"),
        tuple(dict.fromkeys(inputs)),
    )
