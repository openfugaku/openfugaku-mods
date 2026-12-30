"""Assigned saved names flow from compiler declarations into settings headers."""
import hashlib
import json
from pathlib import Path
import re

import pytest
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[5]
FIXTURE = Path(__file__).with_name("assignment-catalog-fixture")
from decomp.mods.lib.tests import modtest


def generated_asset(build, library, filename):
    build = Path(build)
    manifest = json.loads((build / "manifest.json").read_text())
    entry = next(item for item in manifest["libs"] if item["name"] == library)
    expected = entry["assets"]["outputs"][filename]
    for path in (build.parents[2] / "generated").glob(f"*/gen/{filename}"):
        contents = path.read_bytes()
        if hashlib.sha256(contents).hexdigest() == expected:
            return contents.decode()
    raise AssertionError(f"the build-local {library}/{filename} is missing")


def enum_value(header, name):
    match = re.search(rf"^\s*{re.escape(name)}\s*=\s*(\d+)\s*,", header, re.M)
    assert match, f"{name} is absent from the generated settings header"
    return int(match.group(1))


def test_declared_assignment_admits_saved_name_in_build_headers_and_elf():
    build = modtest.runtime(FIXTURE)

    catalog = json.loads(generated_asset(
        build, "actions", "fm_assignment_catalog.generated.json"))
    assigned = [item for item in catalog["actions"]
                if item["identifier"] == "catalog_fixture_command"]
    assert assigned == [{
        "identifier": "catalog_fixture_command",
        "saved_name": "catalog_fixture_saved",
        "assign": 6,
        "owner": "lib-actions/tests/assignment-catalog-fixture",
    }]

    seed = json.loads((ROOT / "decomp/mods/lib/settings/action-identities.json").read_text())
    assert all(row["name"] != "catalog_fixture_saved"
               for namespace in ("actions", "bindings") for row in seed[namespace])
    action_header = generated_asset(build, "settings", "actions.generated.h")
    binding_header = generated_asset(build, "settings", "bindings.generated.h")
    action_id = enum_value(action_header, "X70_ACTION_CATALOG_FIXTURE_SAVED")
    binding_id = enum_value(binding_header, "FUJIMOD_BINDING_CATALOG_FIXTURE_SAVED")
    assert action_id == max(row["id"] for row in seed["actions"]) + 1
    assert binding_id == max(row["id"] for row in seed["bindings"]) + 1

    with (Path(build) / "mods.elf").open("rb") as stream:
        symbols = {symbol.name for symbol in ELFFile(stream).get_section_by_name(".symtab").iter_symbols()}
    assert {"catalog_fixture_action_id", "catalog_fixture_binding_id"} <= symbols
