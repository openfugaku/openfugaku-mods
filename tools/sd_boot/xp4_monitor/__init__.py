"""Fujifilm X-T3 (xt3-511) SD-boot monitor and breadcrumb probe generator."""
from dataclasses import dataclass
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
from capstone.arm import ARM_OP_IMM, ARM_REG_PC

# Memory layout constants
MONITOR_ADDR = 0x0003e000
BUFFER_ADDR = 0x0003f000
BUFFER_SIZE = 32  # 32-byte cache line: [0]=id, [4]=seq, [8]=value, [c]=aux
DEFAULT_ROUTING_ADDR = 0x0003ff10
DEFAULT_CELL_DELAY = 0x00300000
PROBE_BASE_ADDR = 0x00030000
PROBE_STRIDE = 0x40
PROBE_REGION_START = 0x00030000
PROBE_REGION_END = 0x0003e000

# Existing XP4_BOOT_PATCHES['xt3-511'] entries that caller must drop:
#   - 0x180 and old parking trampoline at 0x3ff10..0x3ff30 (Patch 4)
#   - 0x579c4 and trampoline at 0x3fe80..0x3fe9c (Patch 6)
#   - 0x589d4 and trampoline at 0x3ff70..0x3ff90 (Patch 7)
#   - 0x11474f0 and trampoline at 0x3ff40..0x3ff60 (Patch 8)
DROPPED_PATCH_ADDRESSES = frozenset({
    0x180,
    0x3ff10, 0x3ff14, 0x3ff18, 0x3ff1c, 0x3ff20, 0x3ff24, 0x3ff28, 0x3ff2c, 0x3ff30,
    0x579c4,
    0x3fe80, 0x3fe84, 0x3fe88, 0x3fe8c, 0x3fe90, 0x3fe94, 0x3fe98, 0x3fe9c,
    0x589d4,
    0x3ff70, 0x3ff74, 0x3ff78, 0x3ff7c, 0x3ff80, 0x3ff84, 0x3ff88, 0x3ff8c, 0x3ff90,
    0x11474f0,
    0x3ff40, 0x3ff44, 0x3ff48, 0x3ff4c, 0x3ff50, 0x3ff54, 0x3ff58, 0x3ff5c, 0x3ff60,
})


@dataclass(frozen=True)
class Probe:
    site: int
    ident: int
    name: str
    expected_word: int | None = None
    group: int = 0
    meaning: str = ""


def load_probes(path: Path | str | None = None) -> list[Probe]:
    """Load and validate probe definitions from a JSON file.

    Validation on load:
      - File exists and parses as a JSON list
      - id in 1..31 (group 0 id 1 is reserved for routing.S)
      - group in 0..3
      - unique (group, id) across all probes
      - unique site across all probes
      - hex strings for 'site' and 'expected' parse properly
      - name is non-empty string, meaning is string
    """
    if path is None:
        path = Path(__file__).resolve().parent / "probes.json"
    else:
        path = Path(path)

    if not path.is_file():
        raise FileNotFoundError(f"Probes file not found: {path}")

    try:
        raw_text = path.read_text()
        data = json.loads(raw_text)
    except json.JSONDecodeError as e:
        raise ValueError(f"Invalid JSON in probes file {path}: {e}") from e

    if not isinstance(data, list):
        raise ValueError(f"Probes file {path} must contain a list of probe objects")

    def _parse_hex(val: str, field_name: str, index: int) -> int:
        if not isinstance(val, str) or not (val.startswith("0x") or val.startswith("0X")):
            raise ValueError(f"Probe at index {index} field '{field_name}' must be a hex string starting with 0x (got {val!r})")
        try:
            return int(val, 16)
        except ValueError as e:
            raise ValueError(f"Probe at index {index} field '{field_name}' invalid hex {val!r}") from e

    probes: list[Probe] = []
    seen_group_ids: set[tuple[int, int]] = set()
    seen_sites: set[int] = set()

    for idx, item in enumerate(data):
        if not isinstance(item, dict):
            raise ValueError(f"Probe at index {idx} must be a JSON object")

        for req in ("group", "id", "site", "expected", "name", "meaning"):
            if req not in item:
                raise ValueError(f"Probe at index {idx} missing required key '{req}'")

        group = item["group"]
        if not isinstance(group, int) or isinstance(group, bool) or not (0 <= group <= 3):
            raise ValueError(f"Probe at index {idx} has invalid group {group!r} (must be int 0..3)")

        ident = item["id"]
        if not isinstance(ident, int) or isinstance(ident, bool) or not (1 <= ident <= 31):
            raise ValueError(f"Probe at index {idx} has invalid id {ident!r} (must be int 1..31)")

        if group == 0 and ident == 1:
            raise ValueError(f"Probe at index {idx}: group 0 id 1 is reserved for routing.S")

        gid = (group, ident)
        if gid in seen_group_ids:
            raise ValueError(f"Probe at index {idx} has duplicate (group, id): {gid}")
        seen_group_ids.add(gid)

        site = _parse_hex(item["site"], "site", idx)
        if site in seen_sites:
            raise ValueError(f"Probe at index {idx} has duplicate site: 0x{site:x}")
        seen_sites.add(site)

        expected = _parse_hex(item["expected"], "expected", idx)

        name = item["name"]
        if not isinstance(name, str) or not name:
            raise ValueError(f"Probe at index {idx} has invalid name {name!r}")

        meaning = item.get("meaning", "")
        if not isinstance(meaning, str):
            raise ValueError(f"Probe at index {idx} has invalid meaning {meaning!r}")

        probes.append(Probe(
            site=site,
            ident=ident,
            name=name,
            expected_word=expected,
            group=group,
            meaning=meaning,
        ))

    return probes


DEFAULT_PROBES: list[Probe] = load_probes()

EXPECTED_STOCK_WORDS: dict[int, int] = {
    p.site: p.expected_word for p in DEFAULT_PROBES if p.expected_word is not None
}

TASK_AFFINITY_TABLE_ADDR = 0x147b9d4
TASK_AFFINITY_TABLE_TASKS = 0xa8
IDLE_TASK_IDS = frozenset({0x9e, 0x9f, 0xa0})

RDV_SPIN_START = 0x11370c8
RDV_SPIN_END = 0x11370f8
RDV_CORE0_BEQ_ADDR = 0x11370d0
RDV_PATCH_ADDRESSES = (0x11370dc, 0x11370e8, 0x11370f4)
RDV_NOP_WORD = 0xe1a00000


def build_affinity_patches(stock_ram: bytes) -> list[tuple[int, int, int]]:
    """Build word patches for task core-affinity table at 0x147b9d4.

    Pins all tasks in 1..0xa8 (except idle tasks 0x9e, 0x9f, 0xa0) to Core 0
    if stock pinned to Core 1, 2, or 3. Tasks with 0 or >3 are left untouched.
    """
    patches = []
    for n in range(1, TASK_AFFINITY_TABLE_TASKS + 1):
        if n in IDLE_TASK_IDS:
            continue
        addr = TASK_AFFINITY_TABLE_ADDR + 4 * (n - 1)
        stock_word, = struct.unpack_from("<I", stock_ram, addr)
        if stock_word in (1, 2, 3):
            patches.append((addr, stock_word, 0))
    return patches


AFFINITY_3CORE_TASK_IDS = frozenset({
    0x1d, 0x2a, 0x2b, 0x32, 0x3b, 0x3c, 0x3d, 0x3f, 0x42, 0x43, 0x44, 0x4a,
    0x4b, 0x4c, 0x4d, 0x4e, 0x57, 0x5b, 0x5c, 0x5d, 0x6a, 0x6b, 0x74, 0x75,
    0x76, 0x77, 0x78, 0x7d, 0x87, 0x8a, 0x8c, 0x8f, 0x90, 0x91, 0x92, 0x93,
    0x94, 0x97, 0x98, 0x99, 0x9b, 0x9c,
})


def build_affinity_3core_patches(stock_ram: bytes) -> list[tuple[int, int, int]]:
    """Build word patches for task core-affinity table for monitor-3core variant.

    Every task with stock value 3, EXCEPT id 0xa0 (idle task for core 3), becomes 2.
    Refuses if any of the expected 42 tasks does not hold stock value 3, or if any other task
    holds stock value 3.
    """
    patches = []
    for n in range(1, TASK_AFFINITY_TABLE_TASKS + 1):
        addr = TASK_AFFINITY_TABLE_ADDR + 4 * (n - 1)
        stock_word, = struct.unpack_from("<I", stock_ram, addr)
        if n == 0xa0:
            if stock_word != 3:
                raise ValueError(
                    f"Idle task 0xa0 at 0x{addr:x} holds 0x{stock_word:x}, expected stock 3"
                )
            continue
        if n in AFFINITY_3CORE_TASK_IDS:
            if stock_word != 3:
                raise ValueError(
                    f"Task {n:#x} at 0x{addr:x} holds 0x{stock_word:x}, expected stock 3"
                )
            patches.append((addr, 3, 2))
        else:
            if stock_word == 3:
                raise ValueError(
                    f"Unexpected task {n:#x} at 0x{addr:x} holds stock affinity 3"
                )
    if len(patches) != 42:
        raise ValueError(f"Expected 42 affinity patches for monitor-3core, got {len(patches)}")
    return patches


def build_rdv_fix_patches(stock_ram: bytes | None = None) -> list[tuple[int, int, int]]:
    """Build word patches for cross-core cache rendezvous spin in 0x1137050.

    Disassembles 0x11370c8..0x11370f8 from stock RAM with Capstone and asserts that
    the three patch sites (0x11370dc, 0x11370e8, 0x11370f4) and the Core 0 check (0x11370d0)
    all decode to `beq #0x11370c8`. Emits patches as (addr, stock_word, 0xe1a00000).
    """
    if stock_ram is None:
        stock_ram = get_stock_image("xt3-511")

    cs = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    cs.detail = True
    spin_bytes = stock_ram[RDV_SPIN_START:RDV_SPIN_END + 4]
    insns = {ins.address: ins for ins in cs.disasm(spin_bytes, RDV_SPIN_START)}

    all_check_addrs = [RDV_CORE0_BEQ_ADDR] + list(RDV_PATCH_ADDRESSES)
    for addr in all_check_addrs:
        if addr not in insns:
            raise ValueError(
                f"Address 0x{addr:x} not found in decoded rendezvous spin 0x{RDV_SPIN_START:x}..0x{RDV_SPIN_END:x}"
            )
        ins = insns[addr]
        if ins.mnemonic.lower() != "beq":
            raise ValueError(f"Address 0x{addr:x}: instruction '{ins.mnemonic}' is not 'beq'")
        if len(ins.operands) != 1 or ins.operands[0].type != ARM_OP_IMM or ins.operands[0].imm != RDV_SPIN_START:
            raise ValueError(
                f"Address 0x{addr:x}: instruction '{ins.mnemonic} {ins.op_str}' does not target 0x{RDV_SPIN_START:x}"
            )

    patches = []
    for addr in RDV_PATCH_ADDRESSES:
        stock_word, = struct.unpack_from("<I", stock_ram, addr)
        patches.append((addr, stock_word, RDV_NOP_WORD))
    return patches


RDV_3CORE_PATCH_ADDR = 0x11370f4
RDV_3CORE_EXPECTED_STOCK = 0x0afffff3


def build_rdv_3core_patches(stock_ram: bytes | None = None) -> list[tuple[int, int, int]]:
    """Build word patch for cross-core cache rendezvous spin for monitor-3core variant.

    NOPs only core 3's check: 0x11370f4 (stock 0x0afffff3 -> 0xe1a00000).
    Verifies that 0x11370d0, 0x11370dc, 0x11370e8, 0x11370f4 all decode to `beq #0x11370c8`
    and that 0x11370f4 holds 0x0afffff3. Refuses on mismatch.
    """
    if stock_ram is None:
        stock_ram = get_stock_image("xt3-511")

    cs = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    cs.detail = True
    spin_bytes = stock_ram[RDV_SPIN_START:RDV_SPIN_END + 4]
    insns = {ins.address: ins for ins in cs.disasm(spin_bytes, RDV_SPIN_START)}

    all_check_addrs = [RDV_CORE0_BEQ_ADDR] + list(RDV_PATCH_ADDRESSES)
    for addr in all_check_addrs:
        if addr not in insns:
            raise ValueError(
                f"Address 0x{addr:x} not found in decoded rendezvous spin 0x{RDV_SPIN_START:x}..0x{RDV_SPIN_END:x}"
            )
        ins = insns[addr]
        if ins.mnemonic.lower() != "beq":
            raise ValueError(f"Address 0x{addr:x}: instruction '{ins.mnemonic}' is not 'beq'")
        if len(ins.operands) != 1 or ins.operands[0].type != ARM_OP_IMM or ins.operands[0].imm != RDV_SPIN_START:
            raise ValueError(
                f"Address 0x{addr:x}: instruction '{ins.mnemonic} {ins.op_str}' does not target 0x{RDV_SPIN_START:x}"
            )

    stock_word, = struct.unpack_from("<I", stock_ram, RDV_3CORE_PATCH_ADDR)
    if stock_word != RDV_3CORE_EXPECTED_STOCK:
        raise ValueError(
            f"Rendezvous word at 0x{RDV_3CORE_PATCH_ADDR:x} holds 0x{stock_word:08x}, "
            f"expected stock 0x{RDV_3CORE_EXPECTED_STOCK:08x}"
        )

    expected_others = {
        0x11370d0: 0x0afffffc,
        0x11370dc: 0x0afffff9,
        0x11370e8: 0x0afffff6,
    }
    for addr, exp_val in expected_others.items():
        w, = struct.unpack_from("<I", stock_ram, addr)
        if w != exp_val:
            raise ValueError(
                f"Rendezvous word at 0x{addr:x} holds 0x{w:08x}, expected stock 0x{exp_val:08x}"
            )

    return [(RDV_3CORE_PATCH_ADDR, stock_word, RDV_NOP_WORD)]


DMA_IRQ_TARGET_ADDR = 0x013e67a0
DMA_IRQ_TARGET_STOCK = 0x00000002
DMA_IRQ_TARGET_CORE0 = 0x00000001
DMA_IRQ_TARGET_PATCH = (DMA_IRQ_TARGET_ADDR, DMA_IRQ_TARGET_STOCK, DMA_IRQ_TARGET_CORE0)


def build_dma_irq_patches(stock_ram: bytes | None = None) -> list[tuple[int, int, int]]:
    """Build word patch for DMA channel 0 IRQ CPU target mask at 0x013e67a0.

    Routes DMA channel 0 interrupt from Core 1 (0x2) to Core 0 (0x1).
    Refuses if stock word at 0x013e67a0 is not 0x00000002.
    """
    if stock_ram is None:
        stock_ram = get_stock_image("xt3-511")
    stock_word, = struct.unpack_from("<I", stock_ram, DMA_IRQ_TARGET_ADDR)
    if stock_word != DMA_IRQ_TARGET_STOCK:
        raise ValueError(
            f"DMA channel 0 IRQ descriptor at 0x{DMA_IRQ_TARGET_ADDR:x} holds 0x{stock_word:08x}, "
            f"expected stock 0x{DMA_IRQ_TARGET_STOCK:08x}"
        )
    return [DMA_IRQ_TARGET_PATCH]


CORE3_DESCRIPTOR_MASK_ADDRS = (
    0x013e64a0,
    0x013e64b0,
    0x013e67c0,
    0x013e67d0,
    0x013e69e0,
    0x013e6a50,
    0x013e6b90,
    0x013e6ba0,
)
DESCRIPTOR_MASK_CORE3_STOCK = 0x00000008
DESCRIPTOR_MASK_CORE2 = 0x00000004

KEYTIMER_ROUTING_ADDR = 0x010f66e8
KEYTIMER_ROUTING_STOCK = 0xe3a01008  # mov r1, #8
KEYTIMER_ROUTING_CORE2 = 0xe3a01004  # mov r1, #4


def build_irq2_patches(stock_ram: bytes | None = None) -> list[tuple[int, int, int]]:
    """Build word patches for routing core-3 interrupts to core 2 for monitor-3core-irq2.

    Moves the 8 interrupt descriptor table targets with stock mask 8 (core 3) to mask 4 (core 2),
    and repins the runtime keytimer interrupt routing at 0x010f66e8 from core 3 (mov r1, #8)
    to core 2 (mov r1, #4).
    Refuses if any stock word differs from expectation.
    """
    if stock_ram is None:
        stock_ram = get_stock_image("xt3-511")
    patches = []
    for addr in CORE3_DESCRIPTOR_MASK_ADDRS:
        stock_word, = struct.unpack_from("<I", stock_ram, addr)
        if stock_word != DESCRIPTOR_MASK_CORE3_STOCK:
            raise ValueError(
                f"Interrupt descriptor mask at 0x{addr:08x} holds 0x{stock_word:08x}, "
                f"expected stock 0x{DESCRIPTOR_MASK_CORE3_STOCK:08x}"
            )
        patches.append((addr, DESCRIPTOR_MASK_CORE3_STOCK, DESCRIPTOR_MASK_CORE2))

    timer_word, = struct.unpack_from("<I", stock_ram, KEYTIMER_ROUTING_ADDR)
    if timer_word != KEYTIMER_ROUTING_STOCK:
        raise ValueError(
            f"Keytimer routing instruction at 0x{KEYTIMER_ROUTING_ADDR:08x} holds 0x{timer_word:08x}, "
            f"expected stock 0x{KEYTIMER_ROUTING_STOCK:08x}"
        )
    patches.append((KEYTIMER_ROUTING_ADDR, KEYTIMER_ROUTING_STOCK, KEYTIMER_ROUTING_CORE2))
    return patches


class PatchList(list):
    """List of (address, old_word, new_word) patches with attached layout metadata."""
    def __init__(self, patches: list[tuple[int, int, int]], layout: dict[str, int]):
        super().__init__(patches)
        self.layout = layout


def find_toolchain(firmware_id: str = "xt3-511") -> tuple[Path, Path, Path]:
    """Locate (arm-none-eabi-as, arm-none-eabi-ld, arm-none-eabi-objcopy) via the repo build graph."""
    from tools import firmware_registry as registry
    from decomp.tools import build_cpu
    from decomp.tools import build_toolchain

    entry = registry.load(firmware_id)
    cpu = build_cpu.for_firmware(entry)
    tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
    build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)

    as_bin = None
    for d in (tools.cc.parent, tools.ld.parent):
        candidate = d / "arm-none-eabi-as"
        if candidate.is_file():
            as_bin = candidate
            break

    if as_bin is None:
        raise FileNotFoundError(f"arm-none-eabi-as not found under {tools.root}")

    return as_bin, tools.ld, tools.objcopy


def check_displaced_instruction(word: int, address: int) -> None:
    """Enforce rule (f): displaced instruction must be position-independent.

    Refuse if the displaced instruction is a branch (b/bl/blx/bx/cbz/cbnz),
    reads pc (pc-relative ldr/adr or operand pc), or otherwise references pc.
    """
    data = word.to_bytes(4, "little")
    cs = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    cs.detail = True
    insns = list(cs.disasm(data, address))
    if len(insns) != 1:
        raise ValueError(f"Address 0x{address:x}: unable to decode instruction word 0x{word:08x}")
    ins = insns[0]
    m = ins.mnemonic.lower()

    if m.startswith("b") or m in ("cbz", "cbnz"):
        raise ValueError(
            f"Probe site 0x{address:x} instruction 0x{word:08x} ({ins.mnemonic} {ins.op_str}) "
            f"is a branch (rule f violation)"
        )

    # svc/swi generates a supervisor exception; Capstone models the architectural
    # PC read into SPSR/LR, but svc itself is position-independent.
    if m not in ("svc", "swi") and ARM_REG_PC in ins.regs_read:
        raise ValueError(
            f"Probe site 0x{address:x} instruction 0x{word:08x} ({ins.mnemonic} {ins.op_str}) "
            f"reads PC (rule f violation)"
        )

    if re.search(r"\bpc\b", ins.op_str.lower()):
        raise ValueError(
            f"Probe site 0x{address:x} instruction 0x{word:08x} ({ins.mnemonic} {ins.op_str}) "
            f"references PC (rule f violation)"
        )


def assemble_and_link(
    asm_source: str,
    text_addr: int,
    defsyms: dict[str, int] | None = None,
    toolchain: tuple[Path, Path, Path] | None = None,
) -> bytes:
    """Assemble source with pinned as, link with ld at text_addr, and dump raw binary."""
    if toolchain is None:
        as_bin, ld_bin, objcopy_bin = find_toolchain()
    else:
        as_bin, ld_bin, objcopy_bin = toolchain

    with tempfile.TemporaryDirectory() as td:
        src_path = Path(td) / "code.S"
        obj_path = Path(td) / "code.o"
        elf_path = Path(td) / "code.elf"
        bin_path = Path(td) / "code.bin"

        src_path.write_text(asm_source)
        as_cmd = [str(as_bin), "-mcpu=cortex-a7", "-o", str(obj_path), str(src_path)]
        if defsyms:
            for k, v in defsyms.items():
                as_cmd.extend(["--defsym", f"{k}={v}"])
        subprocess.run(as_cmd, check=True, capture_output=True)

        ld_cmd = [str(ld_bin), "--section-start", f".text={text_addr:#x}"]
        if defsyms:
            for k, v in defsyms.items():
                ld_cmd.extend(["--defsym", f"{k}={v:#x}"])
        ld_cmd.extend(["-o", str(elf_path), str(obj_path)])
        subprocess.run(ld_cmd, check=True, capture_output=True)

        subprocess.run(
            [str(objcopy_bin), "-O", "binary", str(elf_path), str(bin_path)],
            check=True,
            capture_output=True,
        )
        return bin_path.read_bytes()


def make_branch_word(src_addr: int, dst_addr: int, toolchain: tuple[Path, Path, Path] | None = None) -> int:
    """Generate an ARM branch instruction word from src_addr to dst_addr using the pinned toolchain."""
    asm_text = f".syntax unified\n.arm\n.cpu cortex-a7\nb {dst_addr:#x}\n"
    data = assemble_and_link(asm_text, src_addr, toolchain=toolchain)
    return int.from_bytes(data, "little")


def get_stock_image(firmware_id: str = "xt3-511") -> bytes:
    """Load stock unpacked image bytes without modifying global XP4_BOOT_PATCHES."""
    from tools.sd_boot import xp4_mods
    return xp4_mods.stock_image(firmware_id)


def check_layout_overlaps(
    regions: dict[str, tuple[int, int]],
    non_replaced_patches: set[int],
) -> None:
    """Assert mutual exclusion of all monitor layout regions and non-replaced patch addresses."""
    sorted_regions = sorted(regions.items(), key=lambda kv: kv[1][0])
    for i in range(len(sorted_regions) - 1):
        name1, (start1, end1) = sorted_regions[i]
        name2, (start2, end2) = sorted_regions[i + 1]
        if start2 < end1:
            raise ValueError(
                f"Layout overlap: '{name1}' (0x{start1:x}..0x{end1:x}) "
                f"overlaps '{name2}' (0x{start2:x}..0x{end2:x})"
            )

    for name, (start, end) in regions.items():
        for patch_addr in non_replaced_patches:
            if start <= patch_addr < end:
                raise ValueError(
                    f"Layout collision: '{name}' (0x{start:x}..0x{end:x}) "
                    f"overlaps non-replaced patch address 0x{patch_addr:x}"
                )


def build_monitor_layout(
    probes: list[Probe] | Path | str | None = None,
    routing_addr: int = DEFAULT_ROUTING_ADDR,
    probe_base_addr: int = PROBE_BASE_ADDR,
    probe_stride: int = PROBE_STRIDE,
    variant: str = "monitor",
    probes_path: Path | str | None = None,
) -> dict[str, int]:
    """Compute mapping of region/component names to start addresses."""
    if isinstance(probes, (str, Path)):
        probes = load_probes(probes)
    elif probes_path is not None:
        probes = load_probes(probes_path)
    elif probes is None or [p.site for p in probes] == [0x589d4, 0x11474f0]:
        probes = DEFAULT_PROBES

    for probe in probes:
        if not (0 <= probe.group <= 3):
            raise ValueError(f"Probe '{probe.name}' group {probe.group} out of range (must be 0..3)")
        if not (0 < probe.ident <= 31):
            raise ValueError(f"Probe '{probe.name}' ID {probe.ident} out of range (must be 0 < ID <= 31)")

    for i, probe in enumerate(probes):
        probe_addr = probe_base_addr + i * probe_stride
        if not (PROBE_REGION_START <= probe_addr and probe_addr + probe_stride <= PROBE_REGION_END):
            raise ValueError(
                f"Probe '{probe.name}' slot 0x{probe_addr:x}..0x{probe_addr + probe_stride:x} "
                f"exceeds probe region 0x{PROBE_REGION_START:x}..0x{PROBE_REGION_END:x}"
            )

    layout: dict[str, int] = {
        "buffer": BUFFER_ADDR,
        "routing": routing_addr,
    }
    if variant in ("monitor", "monitor-core0", "monitor-rdv-fix", "monitor-dma-irq0", "monitor-3core", "monitor-3core-irq2"):
        layout["monitor"] = MONITOR_ADDR
    for i, probe in enumerate(probes):
        probe_addr = probe_base_addr + i * probe_stride
        layout[f"probe_{probe.name}"] = probe_addr
    return layout


def build_monitor_patches(
    probes: list[Probe] | Path | str | None = None,
    routing_addr: int = DEFAULT_ROUTING_ADDR,
    cell_delay: int = DEFAULT_CELL_DELAY,
    probe_base_addr: int = PROBE_BASE_ADDR,
    probe_stride: int = PROBE_STRIDE,
    firmware_id: str = "xt3-511",
    stock_image: bytes | None = None,
    non_replaced_patches: set[int] | None = None,
    variant: str = "monitor",
    probes_path: Path | str | None = None,
) -> list[tuple[int, int, int]]:
    """Build all patch tuples for the monitor, routing trampoline, and probes.

    variant selects the routing trampoline and optional patches:
      - 'monitor' (default): Core 1 monitor code at 0x3e000, routing.S at routing_addr.
      - 'core-test': Core 1 monitor at 0x3e000 NOT emitted; routing_core_test.S at routing_addr.
      - 'monitor-core0': identical to 'monitor' plus task core-affinity table patches.
      - 'monitor-rdv-fix': identical to 'monitor-core0' plus cross-core cache rendezvous spin patches.
      - 'monitor-dma-irq0': identical to 'monitor-rdv-fix' plus DMA channel 0 IRQ CPU target mask repinned to core 0.
      - 'monitor-3core': Core 3 monitor at 0x3e000, routing_3core.S at routing_addr, affinity repin of 42 tasks to core 2, rendezvous core 3 NOP.
      - 'monitor-3core-irq2': identical to 'monitor-3core' plus core-3 interrupt routing repinned to core 2 (8 descriptor masks and keytimer at 0x010f66e8).

    Returns a list of (address, expected_old_word, new_word) tuples.
    Attaches .layout dict to the returned list.
    """
    if variant not in ("monitor", "core-test", "monitor-core0", "monitor-rdv-fix", "monitor-dma-irq0", "monitor-3core", "monitor-3core-irq2"):
        raise ValueError(f"Unknown routing variant: {variant}")

    if isinstance(probes, (str, Path)):
        probes = load_probes(probes)
    elif probes_path is not None:
        probes = load_probes(probes_path)
    elif probes is None or [p.site for p in probes] == [0x589d4, 0x11474f0]:
        probes = DEFAULT_PROBES

    for probe in probes:
        if not (0 <= probe.group <= 3):
            raise ValueError(f"Probe '{probe.name}' group {probe.group} out of range (must be 0..3)")
        if not (0 < probe.ident <= 31):
            raise ValueError(f"Probe '{probe.name}' ID {probe.ident} out of range (must be 0 < ID <= 31)")

    num_groups = max((p.group for p in probes), default=0) + 1
    if not (1 <= num_groups <= 4):
        raise ValueError(f"Invalid number of groups: {num_groups} (must be 1..4)")

    for i, probe in enumerate(probes):
        probe_addr = probe_base_addr + i * probe_stride
        if not (PROBE_REGION_START <= probe_addr and probe_addr + probe_stride <= PROBE_REGION_END):
            raise ValueError(
                f"Probe '{probe.name}' slot 0x{probe_addr:x}..0x{probe_addr + probe_stride:x} "
                f"exceeds probe region 0x{PROBE_REGION_START:x}..0x{PROBE_REGION_END:x}"
            )

    pkg_dir = Path(__file__).resolve().parent
    probe_template_path = pkg_dir / "probe.S.in"

    toolchain = find_toolchain(firmware_id)
    ram = stock_image if stock_image is not None else get_stock_image(firmware_id)

    # 1. Assemble monitor.S at MONITOR_ADDR (0x3e000) for monitor variants
    monitor_bin = None
    if variant in ("monitor", "monitor-core0", "monitor-rdv-fix", "monitor-dma-irq0", "monitor-3core", "monitor-3core-irq2"):
        monitor_s_path = pkg_dir / "monitor.S"
        monitor_asm = monitor_s_path.read_text()
        monitor_bin = assemble_and_link(
            monitor_asm,
            MONITOR_ADDR,
            defsyms={"CELL": cell_delay, "BUF": BUFFER_ADDR, "GROUPS": num_groups},
            toolchain=toolchain,
        )
        if len(monitor_bin) > 0x800:
            raise ValueError(
                f"Monitor size {len(monitor_bin)} bytes exceeds 0x800 limit (0x3e000..0x3e7ff)"
            )

    # 2. Assemble routing trampoline at routing_addr (default 0x3ff10)
    if variant in ("monitor", "monitor-core0", "monitor-rdv-fix", "monitor-dma-irq0"):
        routing_s_path = pkg_dir / "routing.S"
        routing_asm = routing_s_path.read_text()
        routing_bin = assemble_and_link(
            routing_asm,
            routing_addr,
            defsyms={"monitor_entry": MONITOR_ADDR, "BUF": BUFFER_ADDR},
            toolchain=toolchain,
        )
    elif variant in ("monitor-3core", "monitor-3core-irq2"):
        routing_s_path = pkg_dir / "routing_3core.S"
        routing_asm = routing_s_path.read_text()
        routing_bin = assemble_and_link(
            routing_asm,
            routing_addr,
            defsyms={"monitor_entry": MONITOR_ADDR, "BUF": BUFFER_ADDR},
            toolchain=toolchain,
        )
    elif variant == "core-test":
        routing_s_path = pkg_dir / "routing_core_test.S"
        routing_asm = routing_s_path.read_text()
        routing_bin = assemble_and_link(
            routing_asm,
            routing_addr,
            defsyms={"BUF": BUFFER_ADDR},
            toolchain=toolchain,
        )

    # 3. Assemble each probe trampoline and validate displaced instruction
    probe_template = probe_template_path.read_text()
    probes_data: list[tuple[Probe, int, int, bytes]] = []

    for i, probe in enumerate(probes):
        probe_addr = probe_base_addr + i * probe_stride
        # Read stock word at probe.site
        stock_word, = struct.unpack_from("<I", ram, probe.site)
        expected = probe.expected_word if probe.expected_word is not None else EXPECTED_STOCK_WORDS.get(probe.site)
        if expected is not None and stock_word != expected:
            raise ValueError(
                f"Probe '{probe.name}' at site {probe.site:#x}: stock word {stock_word:#010x} "
                f"differs from expected {expected:#010x}"
            )
        check_displaced_instruction(stock_word, probe.site)

        # Instantiate probe template
        mask_offset = 8 + 4 * probe.group
        probe_asm = (
            probe_template
            .replace("@BUF@", f"{BUFFER_ADDR:#x}")
            .replace("@MASK_OFFSET@", str(mask_offset))
            .replace("@IDENT@", f"{probe.ident:#x}")
            .replace("@DISPLACED_WORD@", f"{stock_word:#010x}")
            .replace("@RETURN_ADDR@", f"{(probe.site + 4):#x}")
        )
        probe_bin = assemble_and_link(probe_asm, probe_addr, toolchain=toolchain)
        if len(probe_bin) > probe_stride:
            raise ValueError(
                f"Probe '{probe.name}' trampoline size {len(probe_bin)} bytes exceeds stride {probe_stride} bytes"
            )
        probes_data.append((probe, probe_addr, stock_word, probe_bin))

    # 4. Check layout boundaries and verify no overlaps
    regions: dict[str, tuple[int, int]] = {
        "buffer": (BUFFER_ADDR, BUFFER_ADDR + BUFFER_SIZE),
        "routing": (routing_addr, routing_addr + len(routing_bin)),
    }
    if monitor_bin is not None:
        regions["monitor"] = (MONITOR_ADDR, MONITOR_ADDR + len(monitor_bin))

    for probe, probe_addr, _, probe_bin in probes_data:
        regions[f"probe_{probe.name}"] = (probe_addr, probe_addr + len(probe_bin))

    # Determine non-replaced patches in XP4_BOOT_PATCHES['xt3-511']
    if non_replaced_patches is not None:
        non_replaced_patch_addrs = non_replaced_patches
    else:
        from tools.sd_boot import xp4_mods
        static_patches = getattr(xp4_mods, "XT3_STATIC_BOOT_PATCHES", None) if firmware_id == "xt3-511" else None
        if static_patches is not None:
            if variant in ("monitor-3core", "monitor-3core-irq2"):
                non_replaced_patch_addrs = {addr for addr, _, _ in static_patches if addr != 0x41fe0}
                non_replaced_patch_addrs.add(0x41fd4)
            else:
                non_replaced_patch_addrs = {addr for addr, _, _ in static_patches}
        else:
            all_existing_patches = xp4_mods.XP4_BOOT_PATCHES.get(firmware_id, [])
            non_replaced_patch_addrs = {
                addr for addr, _, _ in all_existing_patches
                if addr not in DROPPED_PATCH_ADDRESSES
                and not (MONITOR_ADDR <= addr < MONITOR_ADDR + 0x1000)
                and not (routing_addr <= addr < routing_addr + 0x100)
            }

    check_layout_overlaps(regions, non_replaced_patch_addrs)

    # 5. Build patch tuples
    patches: list[tuple[int, int, int]] = []

    # Helper: add word patches for binary in free space (asserting 0xffffffff in stock image)
    def add_free_space_words(base_addr: int, data: bytes):
        for offset in range(0, len(data), 4):
            word_addr = base_addr + offset
            word_val, = struct.unpack_from("<I", data, offset)
            stock_val, = struct.unpack_from("<I", ram, word_addr)
            if stock_val != 0xffffffff:
                raise AssertionError(
                    f"Free space address 0x{word_addr:x} holds 0x{stock_val:08x}, expected 0xffffffff"
                )
            patches.append((word_addr, 0xffffffff, word_val))

    # Free space words: monitor (if installed), routing, and probes
    if monitor_bin is not None:
        add_free_space_words(MONITOR_ADDR, monitor_bin)
    add_free_space_words(routing_addr, routing_bin)
    for _, probe_addr, _, probe_bin in probes_data:
        add_free_space_words(probe_addr, probe_bin)

    # Mask initialization patches for all 4 groups (0x3f008, 0x3f00c, 0x3f010, 0x3f014) in both variants
    for g in range(4):
        mask_addr = BUFFER_ADDR + 8 + 4 * g
        stock_mask, = struct.unpack_from("<I", ram, mask_addr)
        if stock_mask != 0xffffffff:
            raise AssertionError(
                f"Buffer mask address 0x{mask_addr:x} holds 0x{stock_mask:08x}, expected 0xffffffff"
            )
        patches.append((mask_addr, 0xffffffff, 0x00000000))

    # Site patches:
    # 0x180 site -> branch to routing_addr
    stock_180, = struct.unpack_from("<I", ram, 0x180)
    b_routing = make_branch_word(0x180, routing_addr, toolchain=toolchain)
    patches.append((0x180, stock_180, b_routing))

    # Each probe site -> branch to probe_addr
    for probe, probe_addr, stock_word, _ in probes_data:
        b_probe = make_branch_word(probe.site, probe_addr, toolchain=toolchain)
        patches.append((probe.site, stock_word, b_probe))

    # Task core-affinity table patches for 'monitor-core0', 'monitor-rdv-fix', and 'monitor-dma-irq0' variants
    if variant in ("monitor-core0", "monitor-rdv-fix", "monitor-dma-irq0"):
        patches.extend(build_affinity_patches(ram))
    elif variant in ("monitor-3core", "monitor-3core-irq2"):
        patches.extend(build_affinity_3core_patches(ram))

    # Cross-core cache rendezvous spin patches for 'monitor-rdv-fix' and 'monitor-dma-irq0' variants
    if variant in ("monitor-rdv-fix", "monitor-dma-irq0"):
        patches.extend(build_rdv_fix_patches(ram))
    elif variant in ("monitor-3core", "monitor-3core-irq2"):
        patches.extend(build_rdv_3core_patches(ram))

    # DMA channel 0 IRQ CPU target mask patch for 'monitor-dma-irq0' variant
    if variant == "monitor-dma-irq0":
        patches.extend(build_dma_irq_patches(ram))

    # Core 3 IRQ routing repinned to core 2 for 'monitor-3core-irq2' variant
    if variant == "monitor-3core-irq2":
        patches.extend(build_irq2_patches(ram))

    patches.sort(key=lambda t: t[0])
    layout = build_monitor_layout(probes, routing_addr, probe_base_addr, probe_stride, variant=variant)
    return PatchList(patches, layout)
