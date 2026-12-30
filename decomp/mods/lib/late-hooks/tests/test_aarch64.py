"""Check the actual compiled publication primitives, not C source spelling.

The 2026-11-18 matched SD/USB camera runs diverged after ACK7 despite equal
data snapshots. These checks establish
the instruction contract only; they do not simulate a physical cache.
"""
from capstone import CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN, Cs
import pytest

from decomp.mods.lib.tests import modtest
from decomp.tools import mod


@pytest.fixture(scope="module")
def linked():
    build = modtest.request_build([mod.MODS / "xh2-card-loader"], "card", target="xh2-530")
    return mod.read_elf((build / "mods.elf").read_bytes())


def instructions(linked, name):
    symbol = linked["symbols"][name]
    section = linked["sections"][symbol["section"]]
    offset = symbol["value"] - section["address"]
    code = section["data"][offset:offset + symbol["size"]]
    assert symbol["size"] and len(code) == symbol["size"], name
    return [(i.mnemonic, i.op_str) for i in
            Cs(CS_ARCH_ARM64, CS_MODE_LITTLE_ENDIAN).disasm(code, symbol["value"])]


def test_producer_publishes_to_poc_with_system_completion(linked):
    ops = instructions(linked, "FM_Caches_syncCode")
    maintenance = [(op, arg.split(",")[0]) for op, arg in ops
                   if op in ("dc", "ic", "dsb", "isb")]
    assert maintenance == [("dc", "cvac"), ("dsb", "sy"), ("ic", "ivau"),
                           ("dsb", "sy"), ("isb", "")]


def test_receiver_invalidates_its_domain_before_context_sync(linked):
    assert instructions(linked, "FM_Caches_acquireCode") == [
        ("ic", "ialluis"), ("dsb", "sy"), ("isb", ""), ("ret", "")]
