"""Declared generated headers shared by the XT1 native menu harnesses."""

from pathlib import Path

from decomp.mods.lib.settings import ctest_generators
from tools.ctest.ninja import HostBuilder, HostGenerator


def settings_headers(root: Path, target: str) -> Path:
    """Build the settings generator's declared header bundle for one target."""
    component = root / "decomp/mods/lib/settings"
    script = component / "generate.py"
    catalog = component / "tests/host/action-catalog.json"
    target_file = root / "decomp/mods/targets" / f"{target}.json"
    outputs, inputs = ctest_generators.plan(script, None)
    generator = HostGenerator(
        script,
        None,
        outputs,
        (Path(ctest_generators.__file__), *inputs, catalog, target_file),
        ("--action-catalog", str(catalog), "--target", str(target_file)),
    )
    return HostBuilder(root).generate(generator)


def library_include_dirs(root: Path, mod_name: str, target: dict) -> tuple[Path, ...]:
    """Resolve a mod's declared library include closure for a harness compile."""
    from decomp.tools import mod

    libraries = mod.resolve_libs([mod.load_mod(mod_name)], target=target)
    return tuple(dict.fromkeys(
        item["directory"] / "include" for item in libraries
        if (item["directory"] / "include").is_dir()
    ))


def library_sources(root: Path, mod_name: str, target: dict,
                    names: tuple[str, ...]) -> tuple[tuple[str, Path], ...]:
    """Select source files from named dependencies in a mod's checked closure."""
    from decomp.tools import mod

    selected = {"lib-" + name for name in names}
    libraries = mod.resolve_libs([mod.load_mod(mod_name)], target=target)
    return tuple(
        (item["name"], source)
        for item in libraries if item["name"] in selected
        for source in item["sources"] if source.suffix == ".c"
    )
