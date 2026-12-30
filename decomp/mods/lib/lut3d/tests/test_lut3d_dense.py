"""Dense live-plane expansion and row parity on an isolated Cortex-A7."""
import ctypes
import struct
import unittest

import numpy as np
import pytest

from decomp.mods.lib.lut3d.tests import test_lut3d_delta as reference
from decomp.mods.lib.lut3d.tests.test_lut3d_neon import load_kernel, rows
from decomp.mods.lib.tests import arm_routine
from decomp.tools import build_toolchain, mod_ninja_compile, mod_ninja_link
from decomp.tools.ninja_toolchain import ensure_compiler
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

# Default geometry (64 x 64 x 32); explicit here to test the public default.
STEPS = (4, 4, 8)
ENTRIES = 64 * 64 * 32
NAMES = ("FM_Lut3dDenseExpand", "FM_Lut3dDenseMean", "FM_Lut3dDensePair")


class A7(arm_routine.ArmRoutine, unittest.TestCase):
    symbols = {"kernel": arm_routine.BASE}


@pytest.fixture(scope="module")
def linked(tmp_path_factory):
    target = "arm-gnu-13.2-armv7a"
    try:
        toolchain = build_toolchain.resolve(target, reference.ROOT, None)
    except FileNotFoundError as error:
        pytest.skip(str(error))
    if not toolchain.cc.is_file():
        pytest.skip("install the pinned ARMv7-A toolchain")
    ensure_compiler(target, reference.ROOT)
    root = tmp_path_factory.mktemp("lut3d-dense")
    lib = reference.LIB
    flags = ("-O3", "-mthumb", "-mcpu=cortex-a7", "-mgeneral-regs-only", "-ffreestanding",
             "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror", "-I", str(lib / "include"))
    objects = tuple(mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(toolchain.cc, lib / name, flags), root=root)
        for name in ("lut3d_dense.c", "lut3d_dense_arm.S", "lut3d_delta.S"))
    script = root / "probe.ld"
    script.write_text("SECTIONS { . = 0x200000; .text : { *(.text*) *(.rodata*) } }\n")
    return mod_ninja_link.build(mod_ninja_link.LinkEdge(toolchain.ld, script, objects, flags=()), root=root).elf


@pytest.fixture(scope="module")
def host():
    lib = reference.LIB
    objects = tuple(HostObject(lib / name, flags=("-std=c99", "-O3", "-Wall", "-Wextra", "-Werror", "-fPIC"),
                               includes=(lib / "include",), optional_warnings=False)
                    for name in ("lut3d.c", "lut3d_dense.c"))
    path = HostBuilder(reference.ROOT, cc="cc").build_library(HostLink("lut3d-dense", objects))
    library = ctypes.CDLL(str(path))
    for name in (*NAMES, "lut3d_rgb_delta"):
        getattr(library, name).restype = None
    return library


def call_host_row(kernel, table, row):
    out = row.copy()
    kernel(ctypes.c_void_p(table.ctypes.data), ctypes.c_void_p(out.ctypes.data),
           ctypes.c_void_p(out.ctypes.data + out.nbytes))
    return out


def test_dense_sample_and_rows(host, linked):
    rng = np.random.default_rng(42)
    knots = list(range(0, 256, 16)) + [255]
    axes = reference.rgb_axes(17, [knots] * 3)
    nodes = reference.rgb_nodes(rng.uniform(-128, 127, (17**3, 3)))
    source = (ctypes.c_uint32 * (3 * 256 + 4))()
    assert host.lut3d_rgb_init(source, ctypes.c_void_p(nodes.ctypes.data), 17, bytes(knots * 3), 0, 0) == 0
    table = np.empty(ENTRIES, dtype="<u4")
    host.FM_Lut3dDenseExpand(ctypes.c_void_p(table.ctypes.data), source)

    # Independently derive every sample with the scalar 17³ lookup and confirm
    # a spread of sample outputs through the public scalar 17³ span entry.
    cr, cb, y = [axis.ravel() for axis in np.meshgrid(
        *(np.arange(step // 2, 256, step) for step in reversed(STEPS)), indexing="ij")]
    samples = np.stack((y, y, cb, cr), axis=-1)
    expected = reference.lookup_bytes_rgb(axes, nodes, samples, words=1)
    np.testing.assert_array_equal(table.view(np.uint8).reshape(-1, 4), expected.astype(np.uint8) ^ 128)
    for i in np.linspace(0, ENTRIES - 1, 129, dtype=int):
        row = np.tile(samples[i], (8, 1)).astype(np.uint8)
        row[1::2] ^= 128
        pointer = row.ctypes.data
        host.lut3d_rgb_delta(source, ctypes.c_void_p(pointer), ctypes.c_void_p(pointer + row.nbytes), 0x00800080)
        np.testing.assert_array_equal(row[0], np.clip(samples[i] + expected[i] - 128, 0, 255))

    case = A7()
    case.code = load_kernel(linked, NAMES[0])
    case.setUp()
    try:
        out = case.h.alloc(table.nbytes)
        nodes_addr = case.h.alloc(nodes.nbytes)
        source_addr = case.h.alloc(3084)
        case.h.write(nodes_addr, nodes.tobytes())
        case.h.write(source_addr, axes.astype("<u4").tobytes() + struct.pack("<3I", nodes_addr, 0, 0))
        count = case.call("kernel", (out, source_addr), ENTRIES * 150)
        assert case.h.read(out, table.nbytes) == table.tobytes()
        print(f"expansion {count:,} instructions, {count / ENTRIES:.2f} per entry")
    finally:
        case.tearDown()

    for name in NAMES[1:]:
        case = A7()
        case.code = load_kernel(linked, name)
        case.setUp()
        try:
            address = case.h.alloc(table.nbytes)
            case.h.write(address, table.tobytes())
            for key, row in rows(rng).items():
                output = case.plane(row)
                count = case.call("kernel", (address, output, output + row.nbytes), 10_000)
                np.testing.assert_array_equal(case.read_plane(output, row), call_host_row(getattr(host, name), table, row))
                print(f"{name} {key}: {count - 2:,}/row, {(count - 2) * 480:,}/frame")
            output = case.plane(np.empty((0, 4), np.uint8))
            case.call("kernel", (0, output, output), 100)
            assert case.h.read(output, 8) == b"\xa5" * 8
        finally:
            case.tearDown()
