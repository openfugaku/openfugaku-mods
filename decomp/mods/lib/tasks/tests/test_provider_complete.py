"""Every tasks provider defines each provider function that tasks.c calls.

A missing function only shows when a mod for one of the provider's bodies links."""

import re

import pytest

from decomp.tools import mod

TASKS = mod.MODS / "lib/tasks"
# Wiring pairs EXR II's provider with a priority part.
PROVIDERS = (
    ("exr2", "exr2/fixed-priority"),
    ("exr2", "exr2/priority"),
    ("xpp",),
    ("xp5",),
    ("xp5/stock",),
)
CALL = r"\bFM_Tasks_provider\w+(?=\()"
DEFINITION = r"^[A-Za-z][\w \*]*?\b(FM_Tasks_provider\w+)\([^;{]*\)\s*\{"


def code(path):
    return re.sub(r"/\*.*?\*/", "", path.read_text(), flags=re.S)


@pytest.mark.parametrize("parts", PROVIDERS, ids="+".join)
def test_provider_defines_every_function_the_interface_calls(parts):
    called = set(re.findall(CALL, code(TASKS / "tasks.c")))
    assert "FM_Tasks_providerCore" in called
    defined = {name for part in parts for path in (TASKS / part).glob("*.c")
               for name in re.findall(DEFINITION, code(path), flags=re.M)}
    assert called - defined == set()
