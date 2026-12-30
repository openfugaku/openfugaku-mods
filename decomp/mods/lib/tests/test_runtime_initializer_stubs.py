"""Unit boundaries of isolated control tests, without building or booting."""
import pytest

from decomp.mods.lib.tests.test_runtime import initializer_stubs


def test_initializer_boundaries_are_explicit_and_ordered():
    manifest = dict(inits=[
        dict(mod="first", name="initialize", address="0x1004"),
        dict(mod="second", name="initialize", address="0x1000")])
    entries = initializer_stubs(manifest, 0x1000, 8)
    assert [entry["address"] for entry in entries] == ["0x1004", "0x1000"]
    assert [entry["symbol"] for entry in entries] == ["first:initialize", "second:initialize"]
    assert all(entry["kind"] == "initializer" and entry["calls"] == 0 for entry in entries)


@pytest.mark.parametrize("address", ["0xffc", "0x1002", "0x1008"])
def test_initializer_boundaries_refuse_unverified_targets(address):
    with pytest.raises(ValueError, match="outside the verified runtime code"):
        initializer_stubs(dict(inits=[dict(mod="unit", name="init", address=address)]), 0x1000, 8)
