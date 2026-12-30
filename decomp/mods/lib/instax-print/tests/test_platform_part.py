"""A body links lib/instax-print only with its platform part; every other body refuses the mods that use it.

INSTAX SP-3 answers the library's event and never calls it, so a build cannot
see from the mod that the platform part is missing. Resolves libraries only;
nothing is compiled.
"""
import json

import pytest

from decomp.tools import mod, mod_availability, mod_sd_card_a7
from tools import build_fujimod

PLATFORM_PART = "instax-print/exr2"
TARGETS = {path.stem: target for path in sorted((mod.MODS / "targets").glob("*.json"))
           if "firmware" in (target := json.loads(path.read_text())) and target.get("name") == path.stem}


def linked(target):
    """The libraries a user of lib/instax-print links on the body, or None when the body refuses it."""
    if target.get("backend") in mod_sd_card_a7.BACKENDS:
        body = mod_sd_card_a7.body_for_target(target["name"])
        try:
            return set(mod_sd_card_a7.resolve_libraries(body, [{"libs": ["instax-print"]}], target["name"]))
        except mod_sd_card_a7.LibraryTargetBlocked:
            return None
    try:
        libraries = mod.resolve_libs([dict(name="user", libs=["instax-print"])], target=target,
                                     architecture=target.get("arch", "arm32"), compiler_runtime=None)
    except mod.TargetLibraryError:
        return None
    return {library["library"] for library in libraries}


@pytest.mark.parametrize("name", TARGETS)
def test_a_body_links_the_platform_part_or_refuses_the_library(name):
    libraries = linked(TARGETS[name])
    assert libraries is None or PLATFORM_PART in libraries


def test_only_the_xe2s_builds_instax_sp3():
    offered = {name for name, target in TARGETS.items() if linked(target) is not None
               and "instax-sp3" in build_fujimod.read_selection(target["firmware"])["mods"]}
    assert offered == {"xe2s-111"}


def test_the_build_reports_the_mod_as_unavailable():
    # The X20 selects every shipped mod it has no decision for.
    assert "instax-sp3" in build_fujimod.read_selection("x20-103")["mods"]
    for name, refused in (("x20-103", True), ("xe2s-111", False)):
        disabled, _, _ = mod_availability.declared_requirements(
            [mod.load_mod("instax-sp3")], TARGETS[name], {}, None, {}, mod)
        messages = [reason["message"] for reason in disabled.get("instax-sp3", ())]
        assert (f"lib-instax-print: no platform part is selected for {name}" in messages) is refused
