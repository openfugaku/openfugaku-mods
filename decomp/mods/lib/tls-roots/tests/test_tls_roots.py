"""The shared trust-bundle reader over a fake store and allocator."""
from decomp.mods.lib.settings.host_inputs import request as settings_generated
import json
from pathlib import Path
import re
import subprocess

from tools.ctest.ninja import HostBuilder, HostLink, HostObject
import pytest
from tools.sd_v2_build import SettingsCodecsRequest

pytestmark = pytest.mark.ninja_build(SettingsCodecsRequest())

LIBRARY = Path(__file__).resolve().parents[1]
LIBRARIES = LIBRARY.parent
HOST_INCLUDE = LIBRARY / "tests/host_include"
STORE = LIBRARIES / "sd-boot-v2-store"
SETTINGS = LIBRARIES / "settings"
DOCUMENTS = LIBRARIES / "sd-boot-v2-documents"
ROOT = LIBRARIES.parents[2]


def test_trust_bundle_reader():
    # A card-target define keeps lib/lifetime's header from pulling the stock
    # firmware headers, which do not compile on the host; the check driver
    # supplies the allocator.
    settings_output = settings_generated()
    flags = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-misleading-indentation",
             "-Wno-unused-function", "-Wno-format-truncation", "-O1",
             "-DA7_CARD_TARGET=1", "-fsanitize=address,undefined")
    include = (HOST_INCLUDE, LIBRARY / "include", STORE / "include", LIBRARIES / "boot-message/include",
               LIBRARIES / "lifetime/include", LIBRARIES / "event/include",
               LIBRARIES.parent / "include", settings_output, SETTINGS / "include", SETTINGS.parent / "json/include",
               DOCUMENTS / "include", DOCUMENTS / "generated")
    sources = (
        LIBRARY / "tls_roots.c",
        STORE / "ota_store.c",
        LIBRARIES / "boot-message/boot_message.c",
        SETTINGS / "json.c", SETTINGS.parent / "json/json.c",
        settings_output / 'actions.c',
        settings_output / 'bindings.c',
        *sorted((DOCUMENTS / "generated").glob("*.generated.c")),
        LIBRARY / "tests/tls_roots_check.c",
    )
    objects = tuple(HostObject(source, flags, include) for source in sources)
    binary = HostBuilder(ROOT, cc="cc").build_check(
        HostLink("tls-roots-check", objects, flags=("-fsanitize=address,undefined",)))
    result = subprocess.run([str(binary)], text=True, capture_output=True)
    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stdout.strip() == "PASS tls-roots"


def test_pinned_paths_agree():
    """The library's declared file, its constant and both readers' constants
    name the same release path."""
    library = LIBRARY / "include/fm_tls_roots.h"
    pattern = r'#define FM_TLS_ROOTS_PATH "([^"]*)"'
    declared = re.search(pattern, library.read_text()).group(1)
    assert json.loads((LIBRARY / "lib.json").read_text())["release_files"] == [declared]
    for mod, constant in (("ota-update", "X70_OTA_UPDATE_ROOT_BUNDLE"),
                          ("google-photos", "X70_GOOGLE_PHOTOS_ROOT_BUNDLE")):
        header = LIBRARIES.parents[0] / mod / f"x70_{mod.replace('-', '_')}.h"
        text = header.read_text()
        assert re.search(rf'#define {constant} "([^"]*)"', text).group(1) == declared
