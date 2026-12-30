"""Compare the ARMv7-A NEON kernel with the host scalar C implementation."""

import ctypes
import unittest
import struct

from elftools.elf.elffile import ELFFile
import numpy as np
import pytest

from decomp.mods.lib.lut3d.tests import test_lut3d_delta as reference
from decomp.mods.lib.tests import arm_routine
from decomp.tools import build_toolchain, mod_ninja_compile, mod_ninja_link
from decomp.tools.ninja_toolchain import ensure_compiler
from fujimod.emulator.registers import CPACR, FPEXC


def rows(rng):
    flat = np.full((360, 4), 128, np.uint8)
    halves = np.tile([48, 48, 128, 128], (360, 1)).astype(np.uint8)
    halves[np.arange(360) % 8 >= 4, :2] = 192
    edges = halves.copy()
    edges[::2] = (16, 16, 32, 224)
    extrema = np.array([[y, 255 - y, cb, cr] for y in (0, 255)
                        for cb in (0, 255) for cr in (0, 255)], dtype=np.uint8)
    smooth = np.clip(np.cumsum(rng.integers(-2, 3, (360, 4)), axis=0) + 128, 0, 255).astype(np.uint8)
    random = rng.integers(0, 256, (360, 4), dtype=np.uint8)
    mixed = halves.copy()
    mixed[::8] = (255, 0, 255, 0)
    return dict(flat=flat, halves=halves, edges=edges, extrema=np.tile(extrema, (45, 1)),
                smooth=smooth, random=random, mixed=mixed)


def host_reference(scalar, nodes, knots):
    lut = (ctypes.c_uint32 * (3 * 256 + 4))()
    assert scalar.lut3d_rgb_init(
        lut, nodes.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32)), 17, knots, 96, 192,
    ) == 0
    return scalar.lut3d_rgb_delta_live, lut


def host_delta(scalar, lut, words, round_word):
    output = words.copy()
    pointer = output.ctypes.data_as(ctypes.c_void_p)
    scalar(lut, pointer, ctypes.c_void_p(pointer.value + output.nbytes), round_word)
    return output


def load_kernel(path, name="FM_Lut3dNeonDelta"):
    """Read linked bytes and supply an A32 entry that interworks with Thumb."""
    with path.open("rb") as stream:
        elf = ELFFile(stream)
        symbol, = elf.get_section_by_name(".symtab").get_symbol_by_name(name)
        section = elf.get_section(symbol["st_shndx"])
        offset = (symbol["st_value"] & ~1) - section["sh_addr"]
        body = section.data()
        # LDR ip, [pc, #0]; BX ip; target. Keep the whole text section so
        # PC-relative pools and any out-of-line helper retain their offsets.
        address = arm_routine.BASE + offset + 16 + (symbol["st_value"] & 1)
        return struct.pack("<4I", 0xE59FC000, 0xE12FFF1C, address, 0) + body


class CortexA7(arm_routine.ArmRoutine, unittest.TestCase):
    run_kernel = reference.DeltaKernelTests.run_kernel
    symbols = {"kernel": arm_routine.BASE}

    def setUp(self):
        super().setUp()
        # The isolated board starts with no stock startup or lazy-FP handler.
        self.board.cpus[0].reg_write(CPACR, 0x00F00000)
        self.board.cpus[0].reg_write(FPEXC, 0x40000000)


@pytest.fixture(scope="module")
def kernels(tmp_path_factory):
    target = "arm-gnu-13.2-armv7a"
    try:
        toolchain = build_toolchain.resolve(target, reference.ROOT, None)
    except FileNotFoundError as error:
        pytest.skip(str(error))
    if not toolchain.cc.is_file():
        pytest.skip("install the pinned ARMv7-A toolchain")
    ensure_compiler(target, reference.ROOT)
    root = tmp_path_factory.mktemp("lut3d-neon")
    flags = ("-O3", "-mthumb", "-mcpu=cortex-a7", "-mfpu=neon-vfpv4", "-mfloat-abi=softfp",
             "-ffreestanding", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
             "-I", str(reference.LIB / "include"))
    objects = tuple(mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(toolchain.cc, reference.LIB / source, flags), root=root)
        for source in ("lut3d_neon.c", "lut3d_live_delta.S"))
    script = root / "probe.ld"
    script.write_text("SECTIONS { . = 0x200000; .text : { *(.text*) *(.rodata*) } }\n")
    return mod_ninja_link.build(mod_ninja_link.LinkEdge(toolchain.ld, script, objects, flags=()), root=root).elf


@pytest.fixture(params=("FM_Lut3dNeonDelta", "FM_Lut3dLiveDelta"), scope="module")
def kernel(request, kernels):
    case = CortexA7()
    case.code = load_kernel(kernels, request.param)
    case.setUp()
    try:
        yield case
    finally:
        case.tearDown()


def test_neon_matches_host_c(kernel):
    rng = np.random.default_rng(42)
    knots = list(range(0, 256, 16)) + [255]
    axes = reference.rgb_axes(17, [knots] * 3)
    patterns = rows(rng)
    tables = [rng.integers(0, 1 << 32, 17**3, dtype=np.uint32)]
    tables += [np.full(17**3, word, np.uint32) for word in (0, 0xFFFFFFFF, reference.LUT3D_RGB(1020, 2040, 2040),
                                                               reference.LUT3D_RGB(0, 2040, 0))]
    reference.HostTests.setUpClass()
    for nodes in tables:
        scalar, lut = host_reference(reference.HostTests.c, nodes, bytes(knots * 3))
        for name, row in patterns.items():
            for level in (0, 128, 255):
                expected = host_delta(scalar, lut, row, level * 0x10001)
                actual, _ = kernel.run_kernel("kernel", nodes, axes, row, (96, 192), level)
                np.testing.assert_array_equal(actual, expected, err_msg=f"{name}, round {level}")
    address = kernel.h.alloc(8)
    sentinel = b"\xa5" * 8
    kernel.h.write(address, sentinel)
    # No LUT or plane memory may be touched for an empty row.
    kernel.call("kernel", (0, address, address, 0), 100)
    assert kernel.h.read(address, 8) == sentinel


@pytest.fixture(scope="module")
def reuse_image(tmp_path_factory):
    target = "arm-gnu-13.2-armv7a"
    try:
        toolchain = build_toolchain.resolve(target, reference.ROOT, None)
    except FileNotFoundError as error:
        pytest.skip(str(error))
    if not toolchain.cc.is_file():
        pytest.skip("install the pinned ARMv7-A toolchain")
    ensure_compiler(target, reference.ROOT)
    root = tmp_path_factory.mktemp("lut3d-reuse")
    flags = ("-O3", "-mthumb", "-mcpu=cortex-a7", "-mfpu=neon-vfpv4", "-mfloat-abi=softfp",
             "-ffreestanding", "-fomit-frame-pointer", "-Wall", "-Wextra", "-Werror",
             "-I", str(reference.LIB / "include"))
    objects = tuple(mod_ninja_compile.build_object(
        mod_ninja_compile.ObjectEdge(toolchain.cc, reference.LIB / source, flags), root=root)
        for source in ("lut3d.c", "lut3d_reuse.c", "lut3d_neon.c", "lut3d_live_delta.S", "lut3d_delta.S"))
    script = root / "probe.ld"
    script.write_text("SECTIONS { . = 0x200000; .text : { *(.text*) *(.rodata*) } "
                      ".data : { *(.data*) *(.bss*) *(COMMON) } }\n")
    return mod_ninja_link.build(mod_ninja_link.LinkEdge(toolchain.ld, script, objects, flags=()), root=root).elf


def test_reuse_row_neon_matches_host_c(reuse_image):
    """The NEON span test and change match the host C, and far spans take the live delta walk."""
    case = CortexA7()
    case.code = load_kernel(reuse_image, "FM_Lut3dReuseRow")
    case.setUp()
    try:
        rng = np.random.default_rng(11)
        knots = list(range(0, 256, 16)) + [255]
        axes = reference.rgb_axes(17, [knots] * 3)
        reference.HostTests.setUpClass()
        host = reference.HostTests.c
        for nodes in (rng.integers(0, 1 << 32, 17**3, dtype=np.uint32),
                      np.full(17**3, reference.LUT3D_RGB(1020, 2040, 2040), np.uint32)):
            host_lut = (ctypes.c_uint32 * (3 * 256 + 4))()
            assert host.lut3d_rgb_init(host_lut, nodes.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32)), 17,
                                       bytes(knots * 3), 96, 192) == 0
            arm_nodes = case.h.alloc(nodes.nbytes)
            case.h.write(arm_nodes, nodes.astype("<u4").tobytes())
            arm_lut = case.h.alloc(3084)
            case.h.write(arm_lut, axes.astype("<u4").tobytes() + struct.pack("<III", arm_nodes, 96, 192))
            for trial in range(6):
                above = np.clip(np.cumsum(rng.integers(-4, 5, (512, 4)), axis=0) + 128, 0, 255).astype(np.uint8)
                below = np.clip(above.astype(int) + rng.integers(-3, 4, (512, 4)), 0, 255).astype(np.uint8)
                far = rng.random(64) < 0.3
                below[np.repeat(far, 8)] = rng.integers(0, 256, (8 * far.sum(), 4))
                above_out = np.clip(above.astype(int) + rng.integers(-60, 61, (1, 4)), 0, 255).astype(np.uint8)
                level = (0, 128, 255)[trial % 3]
                expected = below.copy()
                host.FM_Lut3dReuseRow(host_lut, ctypes.c_void_p(expected.ctypes.data),
                                      ctypes.c_void_p(above.ctypes.data), ctypes.c_void_p(above_out.ctypes.data),
                                      512, ctypes.c_uint32(level * 0x10001))
                words = case.plane(below)
                above_address = case.plane(above)
                out_address = case.plane(above_out)
                case.call("kernel", (arm_lut, words, above_address, out_address, 512, level * 0x10001), 2_000_000)
                np.testing.assert_array_equal(case.read_plane(words, below), expected, err_msg=f"trial {trial}")
                assert case.read_plane(above_address, above).tobytes() == above.tobytes()
    finally:
        case.tearDown()
