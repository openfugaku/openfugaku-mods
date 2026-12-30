"""The library compiles for ARM32 and names every stock binding."""

import shlex
from pathlib import Path
import subprocess
import sys
import unittest

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest  # noqa: E402
from decomp.tools import mod  # noqa: E402
from decomp.tools import mod_port  # noqa: E402


STOCK_SYMBOLS = {
    "netx_create_socket": "0x1ef4dcc",
    "x70_socket_bind_address": "0x1ef21dc",
    "netx_connect_socket": "0x1ef2450",
    "netx_listen_socket": "0x1ef2a38",
    "netx_accept_socket": "0x1ef1e1c",
    "send_network_socket_data": "0x1ef4104",
    "receive_network_connection_bytes": "0x1ef2ffc",
    "netx_send_datagram_bytes": "0x1ef46ec",
    "netx_receive_datagram_bytes": "0x1ef342c",
    "select_network_socket_sets": "0x1ef3a98",
    "netx_close_socket": "0x1ef22bc",
    "set_network_socket_option": "0x1ef51a8",
    "get_network_socket_peer_address": "0x1ef273c",
    "get_network_socket_local_address": "0x1ef27a4",
    "get_network_socket_error": "0x1ef2700",
    "set_network_socket_wait_mode": "0x1ef21f0",
    "read_network_connection_clock": "0x1e7128c",
}


class Arm32Compile(unittest.TestCase):
    def test_library_and_fixture_compile_with_stock_names(self):
        modtest.require_toolchain()
        output = LIB / "out/tests/arm32-objects"
        output.mkdir(parents=True, exist_ok=True)
        flags = (shlex.split(mod.build.COMMON_FLAGS) +
                 shlex.split(mod.build.DEFAULT_FLAGS) +
                 ["-std=gnu99",
                  "-I", str(LIB / "include"),
                  "-I", str(LIB / "private"),
                  "-I", str(LIB.parent / "libc/include"),
                  "-I", str(Path(__file__).parent / "fixture"),
                  "-I", str(LIB.parents[1] / "include")])
        objects = []
        for source in (LIB / "bsd_socket.c", LIB / "stock_backend.c",
                       Path(__file__).parent / "fixture/fixture.c"):
            target = output / (source.stem + ".o")
            subprocess.run([str(mod.build.CC), *flags, "-c", str(source),
                            "-o", str(target)], check=True, timeout=60)
            objects.append(target)
        names, _ = mod_port.object_inputs(objects[1])
        symbols = mod.build.read_symbols("app")
        for name, address in STOCK_SYMBOLS.items():
            with self.subTest(symbol=name):
                self.assertIn(name, names)
                self.assertEqual(hex(symbols[name]), address)
