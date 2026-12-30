"""The actions library links no persistence stack on its own, and every mod with a settings-backed
action still links one."""
import json
import re

import pytest

from decomp.tools import mod, mod_layers

SETTINGS_BACKED = re.compile(r"\.settings\s*=\s*&")
BODIES = {"arm32": ("x70-110", "xt3-511", "xe2s-111"), "aarch64": ("xe5-112", "xs20-330")}


@pytest.mark.parametrize("architecture", ["arm32", "aarch64"])
def test_actions_do_not_link_settings(architecture):
    """Declaring an action costs the JSON, SD card and memory libraries only when its mod asks for saved
    settings: the settings-changed event is its own header, so actions need no more than the event library
    (X-S20 false-color-setting: 208,200 bytes with settings linked through actions, 50,960 without)."""
    libs = mod_layers.Tree().components["lib/actions"].layout_libs(architecture)
    assert "settings" not in libs
    assert "event" in libs


def _settings_backed_mods():
    return sorted({path.relative_to(mod.MODS).parts[0] for path in mod.MODS.rglob("*.c")
                   if SETTINGS_BACKED.search(path.read_text(errors="ignore"))
                   and path.relative_to(mod.MODS).parts[0] != "lib"
                   and "tests" not in path.parts})


@pytest.mark.parametrize("name", _settings_backed_mods())
def test_settings_backed_actions_link_settings(name):
    """An action saves through a weak call, so a mod that sets `.settings` without linking lib/settings
    would build and silently save nothing. Each architecture is checked on the first of its bodies that
    resolves the mod, and only when the sources it compiles there set `.settings`."""
    checked = []
    for architecture, bodies in BODIES.items():
        for body in bodies:
            target = json.loads((mod.MODS / f"targets/{body}.json").read_text())
            try:
                item = mod.select_architecture(mod.load_mod(name), architecture)
                libs = mod.resolve_libs([item], target=target, compiler_runtime=None,
                                        architecture=architecture)
            except mod.ModError:
                continue
            if any(SETTINGS_BACKED.search(path.read_text()) for path in item["sources"]):
                assert "lib-settings" in {lib["name"] for lib in libs}, body
                checked.append(body)
            break
    if not checked:
        pytest.skip("no checked body compiles a settings-backed action from this mod")
