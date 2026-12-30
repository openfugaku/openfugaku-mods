"""Build the X-Processor 5 SD autostart patch of internal NOR flash and FFAUTO.BIN.

At power-on (with no buttons held), the XP5 mask boot ROM loads stock stage one
(flash 0x800..0x27240; 0x12000 bytes go to SRAM, the rest runs in place). After DDR is trained
and the stock reset stage is copied to DRAM 0, stock XIP code at 0xf0027168
loads its continuation address from the 64-bit literal at flash 0x27180 (inside
4 KiB subsector 0x27000..0x28000).

This patch changes only those 8 bytes (0x0 -> 0xf0040000) and places a small
AArch64 EL3 stub in the erased Sector 2 (0x40000..0x60000, 100% 0xff in stock).
On boot, the stub:
  1. Polls present-state bit 16, the bit the mask ROM's SD host initialization
     waits on, a bounded number of times without calling ROM code; with no SD
     card it returns to stock DRAM 0.
  2. Otherwise mounts the SD card with the mask ROM's filesystem driver, stops
     if a firmware update file is on it, reads and verifies FFAUTO.BIN, checks
     that every patched address lies in segment 5, verifies the stock reset
     stage CRC32 and call sites, and installs Stage A in the reset stage's NOP
     padding. Stage A installs Stage B in the zero padding after segment 4's
     code; Stage B installs the payload (for example xh2-card-loader) after
     stock code has loaded segment 5. Both stages restore their call word.
  3. On any error (absent SD card, missing/corrupt FFAUTO.BIN, firmware
     mismatch), leaves DRAM 0 untouched and boots stock.

    python -m tools.sd_boot.xp5_sd_autostart FIRMWARE_ID --output NEW_DIR

No camera I/O.
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path

from decomp.tools.mod_ninja_aarch64 import build_freestanding_elf
from tools import firmware_registry as registry, stock_facts

KIND = "xp5-sd-autostart"
SOURCE = registry.ROOT / "firmware/x-processor-5/sd-autostart"
FACTS_NAME = "sd-autostart.json"
BUILD_ROOT = registry.ROOT / "out" / "xp5-sd-autostart"
ERASED = 0xFF
SD_MAX_PAD_WRITES = 8
CONFIG_U64S = 39 + 2 * SD_MAX_PAD_WRITES + 2
REPORT_MAGIC = 0x50524D46  # 'FMRP'
REPORT_BYTES = 32
A64_RET = 0xD65F03C0
ENTRY_MAX = 0x100
AUTO_MAGIC = 0x55414D46  # 'FMAU'
AUTO_VERSION = 1
AUTO_MAX_WORDS = 16

CC_FLAGS = (
    "--target=aarch64-none-elf",
    "-march=armv8-a",
    "-mgeneral-regs-only",
    "-ffreestanding",
    "-fno-builtin",
    "-fno-pic",
    "-fno-pie",
    "-fno-stack-protector",
    "-fno-asynchronous-unwind-tables",
    "-fno-unwind-tables",
    "-fdata-sections",
    "-ffunction-sections",
    "-O2",
    "-Wall",
    "-Wextra",
    "-Werror",
)


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def num(value: int | str) -> int:
    return value if isinstance(value, int) else int(value, 0)


def load_facts(firmware_id: str) -> dict:
    """Load and validate a firmware's XP5 SD autostart facts."""
    entry = registry.load(firmware_id)
    facts_path = stock_facts.firmware_file(entry, FACTS_NAME)
    facts = json.loads(facts_path.read_text())
    if facts.get("kind") != KIND or facts.get("format_version") != 1 or facts["firmware_id"] != firmware_id:
        raise ValueError(f"{FACTS_NAME} does not describe {firmware_id}")
    if facts["source_sha256"] != entry["source"]["sha256"]:
        raise ValueError(f"{FACTS_NAME} identifies another firmware update")
    update_name = facts.get("update_filename", "")
    expected_name = registry.source_path(entry).name
    if update_name != expected_name or not update_name.isascii() or not (1 <= len(update_name) <= 15):
        raise ValueError(f"{FACTS_NAME} update_filename {update_name!r} does not match {expected_name!r}")
    flash = facts["flash"]
    if num(flash["redirect_offset"]) & 7 or num(flash["stub_offset"]) & 7:
        raise ValueError("Redirect literal and Sector-2 stub must be 8-byte aligned")
    return facts


def boot_rom_path(firmware_id: str) -> Path:
    """The mask ROM the facts name: the body's own capture, or the `rom_reference` body's.

    No ROM of a body without its own capture is registered; the facts then name the capture of a
    body with the same processor, and `rom_sha256` pins which bytes were used.
    """
    facts = load_facts(firmware_id)
    path = registry.boot_rom_path(registry.load(facts.get("rom_reference", firmware_id)))
    if sha(path.read_bytes()) != facts["rom_sha256"]:
        raise ValueError(f"{FACTS_NAME} identifies another boot ROM")
    return path


def config_u64s(facts: dict) -> list[int]:
    """The 57 uint64_t values matching struct fm_xp5_config in sd_autostart.c.

    A body whose reset stage decodes the patched section itself (``stage2.mode`` "direct",
    GFX100RF or X-M5) gets zero Stage B fields: call_site 0 makes the stub put the payload
    trampoline straight into the reset stage. ``region`` (min, max) lets the payload region
    lie outside patch_min..patch_max; absent, it is 0, 0 and the region must be inside.
    """
    flash, rom, sram, reset = facts["flash"], facts["rom"], facts["sram"], facts["reset_stage"]
    stage2 = dict(facts["stage2"])
    if stage2.get("mode") == "direct":
        for key in ("call_site", "call_old", "decode_fn", "trampoline_address", "trampoline_max_bytes",
                    "tail_address", "tail_word"):
            stage2[key] = 0
    region = facts.get("region", {})
    update_raw = facts["update_filename"].encode("ascii")
    if len(update_raw) > 15:
        raise ValueError(f"update_filename {facts['update_filename']!r} exceeds 15 bytes")
    update_w0, update_w1 = struct.unpack("<2Q", update_raw.ljust(16, b"\x00"))
    pad_writes = list(rom.get("sd_pad_writes", ()))
    if len(pad_writes) > SD_MAX_PAD_WRITES:
        raise ValueError(f"sd_pad_writes has {len(pad_writes)} entries (max {SD_MAX_PAD_WRITES})")
    pad_words: list[int] = []
    for pair in pad_writes:
        addr, val = num(pair[0]), num(pair[1])
        if addr == 0:
            raise ValueError("sd_pad_writes entry cannot use address 0")
        pad_words.extend((addr, val))
    pad_words.extend([0, 0] * (SD_MAX_PAD_WRITES - len(pad_writes)))
    values = [
        num(sram["stack_top"]),
        num(flash["stock_continuation"]),
        num(rom["clear_workspace"]),
        num(rom["mount"]),
        num(rom["open"]),
        num(rom["read"]),
        num(rom["close"]),
        num(rom["sd_clk_reg"]),
        num(rom["sd_clk_val"]),
        num(rom["sd_rst_reg"]),
        num(rom["sd_rst_val"]),
        num(rom["sdhci_present_state"]),
        num(rom["sdhci_card_inserted_mask"]),
        num(sram["auto_buffer"]),
        num(sram["auto_max_bytes"]),
        num(sram["workspace"]),
        num(sram["crc_table"]),
        num(reset["ram_address"]),
        num(reset["size"]),
        num(reset["crc32"]),
        num(reset["section4_call_site"]),
        num(reset["section4_call_old"]),
        num(reset["section4_decode_fn"]),
        num(reset["trampoline_address"]),
        num(reset["trampoline_max_bytes"]),
        num(stage2["call_site"]),
        num(stage2["call_old"]),
        num(stage2["decode_fn"]),
        num(stage2["trampoline_address"]),
        num(stage2["trampoline_max_bytes"]),
        num(rom["sdhci_present_polls"]),
        num(rom["sdhci_present_spin"]),
        num(sram["report"]),
        num(stage2["tail_address"]),
        num(stage2["tail_word"]),
        num(stage2["patch_min"]),
        num(stage2["patch_max"]),
        update_w0,
        update_w1,
        *pad_words,
        num(region.get("min", 0)),
        num(region.get("max", 0)),
    ]
    if len(values) != CONFIG_U64S:
        raise ValueError(f"Expected {CONFIG_U64S} config words, got {len(values)}")
    return values


@dataclass(frozen=True)
class Stub:
    elf: Path
    code: bytes
    entry_size: int
    config_offset: int
    symbols: dict[str, int]


def _elf(data: bytes):
    from elftools.elf.elffile import ELFFile

    return ELFFile(io.BytesIO(data))


def max_words(facts: dict) -> int:
    """How many single words one FFAUTO.BIN may patch on this body."""
    return int(facts.get("stage2", {}).get("max_words", AUTO_MAX_WORDS))


def _check_entry(code: bytes, symbols: dict[str, int], slot: dict) -> None:
    """Follow both sides of the linked pre-stack branches, skipping literal pools.

    A report or SRAM store commits that path to fm_copy, never direct stock.
    Track only constants needed to prove MMIO addresses; unknown stores count
    as RAM.
    """
    import capstone as cs
    from capstone.arm64 import ARM64_OP_IMM, ARM64_OP_MEM

    md = cs.Cs(cs.CS_ARCH_ARM64, cs.CS_MODE_ARM)
    md.detail = True
    base, image = symbols["fm_autostart_entry"], symbols["fm_image_load"]
    mmio = {num(slot["slot_one"]) + off for off in (0, 4, 8, 16, 24)}
    mmio.update(num(slot["slot_two"]) + off for off in (0, 4, 8, 12, 24))
    pending = [(base, {}, False)]
    seen = set()
    decoded = {}
    while pending:
        pc, regs, stored = pending.pop()
        key = pc, frozenset(regs.items()), stored
        if key in seen:
            continue
        seen.add(key)
        if not base <= pc < image:
            raise ValueError(f"Branch outside .entry: {pc:#x}")
        if pc not in decoded:
            decoded[pc] = next(md.disasm(code[pc - base:pc - base + 4], pc), None)
        ins = decoded[pc]
        if not ins or "sp" in ins.op_str or ins.mnemonic.startswith("bl"):
            raise ValueError(f"Unsafe pre-stack instruction at {pc:#x}: {ins}")
        if ins.mnemonic == "br" and (pc + 4 != symbols["fm_stock"] or ins.op_str != "x2"):
            raise ValueError(f"Unsafe pre-stack instruction at {pc:#x}: {ins}")
        op, args = ins.mnemonic, ins.operands
        if stored and (pc == symbols["fm_stock"] or op == "ret"):
            raise ValueError(f"Non-MMIO store on path to fm_stock at {pc:#x}")
        if op in ("br", "ret"):
            continue
        if op in ("b", "cbz", "cbnz", "tbz", "tbnz") or op.startswith("b."):
            pending.append((args[-1].imm, regs, stored))
            if op == "b" or (op == "cbz" and regs.get(ins.reg_name(args[0].reg)) == 0):
                continue
        else:
            regs = regs.copy()
            value = None
            if op in ("mov", "movk") and args[1].type == ARM64_OP_IMM:
                value = args[1].imm
                if op == "movk":
                    old = regs.get(ins.reg_name(args[0].reg).replace("w", "x"))
                    shift = args[1].shift.value
                    value = None if old is None else (old & ~(0xffff << shift)) | (value << shift)
            elif op == "ldr" and args[1].type == ARM64_OP_IMM and ins.op_str.startswith("x"):
                value = struct.unpack_from("<Q", code, args[1].imm - base)[0]
            elif any(arg.type == ARM64_OP_MEM for arg in args):
                mem = args[1].mem
                addr = regs.get(ins.reg_name(mem.base))
                if addr is not None and not mem.index and not ins.writeback:
                    addr += mem.disp
                else:
                    addr = None
                if (op == "ldr" and ins.op_str.startswith("x") and addr is not None
                        and image <= addr <= image + CONFIG_U64S * 8 - 8):
                    value = struct.unpack_from("<Q", code, addr - base)[0]
                elif op not in ("ldr", "ldur"):
                    stored |= op not in ("str", "stur") or not ins.op_str.startswith("w") or addr not in mmio
            for reg in ins.regs_access()[1]:
                regs.pop(ins.reg_name(reg).replace("w", "x"), None)
            if value is not None:
                dest = ins.reg_name(args[0].reg)
                regs[dest.replace("w", "x")] = value & (0xffffffff if dest.startswith("w") else 0xffffffffffffffff)
        pending.append((pc + 4, regs, stored))


def build_stub(facts: dict, root: Path = BUILD_ROOT, *, entry_address: int | None = None,
               diagnostic: bool = False) -> Stub:
    """Compile and link the AArch64 EL3 Sector-2 stub via Ninja, with fm_config filled.

    ``entry_address`` links the entry somewhere other than its flash address, for the
    SD boot rehearsal that runs the same stub from SRAM (xp5_recovery_stage_one).
    ``diagnostic`` builds a two-slot indicator with no payload installation code.
    """
    flash = facts["flash"]
    flash_addr = num(flash["mapped_address"]) + num(flash["stub_offset"]) if entry_address is None else entry_address
    run_addr = num(facts["sram"]["run_address"])
    max_size = num(flash["stub_max_size"])
    sources = tuple(SOURCE / name for name in ("sd_autostart_entry.c", "sd_autostart.c"))
    limit = max_words(facts)
    word_flags = () if limit == AUTO_MAX_WORDS else (f"-DAUTO_MAX_WORDS={limit}u",)
    if "auto_image_offset" in flash:  # FFAUTO.BIN's bytes in internal flash, not on the SD card
        image = num(flash["mapped_address"]) + num(flash["auto_image_offset"])
        word_flags += (f"-DAUTO_NOR_IMAGE={image:#x}ull",)
    entry_max, report_bytes = ENTRY_MAX, REPORT_BYTES
    if "second_slot" in facts:
        slot = facts["second_slot"]
        if (not isinstance(slot, dict) or slot.get("id") != "xt5-p9-3" or facts["firmware_id"] != "xt5-432"
                or "auto_image_offset" not in flash or facts["stage2"].get("mode") != "direct"):
            raise ValueError("Unsupported second slot")
        polls, spin = num(slot["polls"]), num(slot["spin"])
        if not 8 <= polls <= 0xffffffff or not 1 <= spin <= 0xffffffff:
            raise ValueError("Invalid second slot polls or spin")
        word_flags += ("-DAUTO_SECOND_SLOT", f"-DSECOND_POLLS={polls}u", f"-DSECOND_SPIN={spin}u")
        for key in ("slot_one", "slot_two", "lamp_clock", "lamp_reset", "gpio_base", "gpio_enable",
                    "lamp_green", "lamp_red"):
            address = num(slot.get(key, 0))
            if not 0xff900000 <= address < 0xff910000 or address % 4:
                raise ValueError(f"Invalid second slot address: {key}")
            word_flags += (f"-DAUTO_{key.upper()}={address:#x}u",)
        entry_max, report_bytes = 0x400, 44
        if diagnostic:
            word_flags += ("-DAUTO_DIAGNOSTIC",)
            report_bytes = 152
    elif diagnostic:
        raise ValueError("Diagnostic requires second_slot")
    elf_path = build_freestanding_elf(
        sources, SOURCE / "sd_autostart.ld", root=Path(root),
        compile_flags=(*CC_FLAGS, "-I", str(SOURCE), *word_flags),
        link_flags=(
            "--gc-sections", "--no-undefined", "-z", "max-page-size=0x1000",
            f"--defsym=fm_flash_address={flash_addr:#x}",
            f"--defsym=fm_run_address={run_addr:#x}",
            f"--defsym=fm_entry_max={entry_max:#x}",
            f"--defsym=fm_max_size={max_size:#x}",
        ),
    )

    elf = _elf(elf_path.read_bytes())
    entry_sec = elf.get_section_by_name(".entry")
    image_sec = elf.get_section_by_name(".image")
    if entry_sec is None or image_sec is None:
        raise ValueError("Linked XP5 SD autostart ELF is missing .entry or .image")
    if entry_sec["sh_addr"] != flash_addr or image_sec["sh_addr"] != run_addr:
        raise ValueError("Unexpected XP5 SD autostart section addresses")
    if entry_sec["sh_size"] > entry_max:
        raise ValueError(f".entry exceeds {entry_max:#x} bytes")
    load_addr = next(
        (seg["p_paddr"] for seg in elf.iter_segments() if seg["p_vaddr"] == run_addr and seg["p_filesz"]),
        None,
    )
    if load_addr != flash_addr + entry_sec["sh_size"]:
        raise ValueError("Stub .image does not immediately follow .entry in flash")

    symtab = elf.get_section_by_name(".symtab")
    symbols = {sym.name: sym["st_value"] for sym in symtab.iter_symbols() if sym.name}
    cfg_size = next(sym["st_size"] for sym in symtab.iter_symbols() if sym.name == "fm_config")
    if cfg_size != 8 * CONFIG_U64S or symbols["fm_config"] != run_addr:
        raise ValueError(f"fm_config size/address mismatch: size={cfg_size} addr={symbols.get('fm_config'):#x}")

    sram = facts["sram"]
    if run_addr + image_sec["sh_size"] > num(sram["workspace"]):
        raise ValueError("Stub image overlaps its SRAM workspace")
    layout = [
        (num(sram["workspace"]), num(sram["report"])),
        (num(sram["report"]), num(sram["report"]) + report_bytes),
        (num(sram["crc_table"]), num(sram["crc_table"]) + 0x400),
        (num(sram["stack_top"]), num(sram["stack_top"])),
    ]
    if any(end > following for (_, end), (following, _) in zip(layout, layout[1:])):
        raise ValueError("Stub SRAM workspace, report, CRC table and stack overlap")
    code = bytearray(entry_sec.data() + image_sec.data())
    config_at = entry_sec["sh_size"]
    code[config_at : config_at + cfg_size] = struct.pack(f"<{CONFIG_U64S}Q", *config_u64s(facts))
    if len(code) > num(flash["stub_max_size"]) or len(code) % 8:
        raise ValueError(f"Stub size {len(code)} invalid for budget {num(flash['stub_max_size'])}")
    if "second_slot" in facts:
        _check_entry(code, symbols, slot)
    return Stub(elf_path, bytes(code), entry_sec["sh_size"], config_at, symbols)


@dataclass(frozen=True)
class PatchArtifacts:
    subsector_stock: bytes
    subsector_patched: bytes
    subsector_uninstalled: bytes
    subsector_noerase_fwd: bytes
    subsector_noerase: bytes
    sector2_stub: bytes
    redirect_stock: bytes
    redirect_patched: bytes
    stub: Stub

    def summary(self) -> dict:
        items = (
            ("subsector_stock", self.subsector_stock),
            ("subsector_patched", self.subsector_patched),
            ("subsector_uninstalled", self.subsector_uninstalled),
            ("subsector_noerase_fwd", self.subsector_noerase_fwd),
            ("subsector_noerase", self.subsector_noerase),
            ("sector2_stub", self.sector2_stub),
        )
        return {
            name: dict(bytes=len(data), sha256=sha(data), crc32=f"{zlib.crc32(data):08x}")
            for name, data in items
        }


@dataclass(frozen=True)
class NoErasePatch:
    """The ordered program-only no-erase redirect subsectors.

    ``forwarder`` = stock + the tail forwarder only (ret still stock; camera still boots).
    ``full`` = forwarder + the ret flip (armed). Install writes ``forwarder``, verifies, THEN
    writes ``full`` — so the ret is never live while its forwarder slot is blank.
    """
    forwarder: bytes
    full: bytes
    ret_off: int
    fwd_off: int


def _noerase_subsector(sub_stock: bytes, stub_xip: int, aperture: int,
                       subsector_flash_off: int) -> "NoErasePatch":
    """Build the ordered program-only (no-erase) redirect subsectors.

    Instead of writing the all-zero handoff literal (0 -> stub, which would set
    bits and force an erase of this live subsector), this redirects the handoff
    gadget's `ret` with two pure 1->0 writes, leaving the literal at 0:
      - program a forwarder `b stub_xip` into an erased 4-byte slot in the tail;
      - rewrite the gadget's `ret` to `b forwarder` (a strict bit-subset).
    Every changed byte is 1->0, so the stock content-aware flash_write programs
    the subsector without erasing. Raises if any change would set a bit.
    """
    sub = bytearray(sub_stock)
    size = len(sub)
    # Locate the handoff gadget: ldr x30,#lit ; isb ; ret.
    ret_off = None
    for off in range(0, size - 12, 4):
        w0, w1, w2 = struct.unpack_from("<III", sub, off)
        if (w0 & 0xFF00001F) == 0x5800001E and w1 == 0xD5033FDF and w2 == 0xD65F03C0:
            ret_off = off + 8
            break
    if ret_off is None:
        raise ValueError("no-erase: handoff gadget 'ldr x30,#lit; isb; ret' not found")
    # Rewriting the gadget `ret` (0xd65f03c0) to `b forwarder` must itself be a
    # strict 1->0 edit, so the branch immediate must be a bit-subset of the ret
    # word. Pick the first 4-byte-aligned erased (0xFF) tail slot whose forward
    # branch from `ret` satisfies that.
    ret_stock = struct.unpack_from("<I", sub_stock, ret_off)[0]
    fwd_off = None
    for cand in range((max((i for i in range(size) if sub[i] != 0xFF), default=-1) + 4) & ~3,
                      size - 3, 4):
        if struct.unpack_from("<I", sub, cand)[0] != 0xFFFFFFFF:
            continue
        w3_cand = 0x14000000 | (((cand - ret_off) >> 2) & 0x03FFFFFF)
        if (w3_cand & ret_stock) == w3_cand:
            fwd_off, w3 = cand, w3_cand
            break
    if fwd_off is None:
        raise ValueError("no-erase: no erased forwarder slot yields a 1->0 ret edit")
    fwd_va = aperture + subsector_flash_off + fwd_off
    w2 = 0x14000000 | (((stub_xip - fwd_va) >> 2) & 0x03FFFFFF)          # forwarder -> b stub

    # Two ordered program-only steps (each a pure 1->0 write from the previous state):
    #   fwd  = stock + W2 forwarder  (ret still stock -> gadget still rets to literal 0 = DRAM 0,
    #          so the camera still boots normally; the forwarder is unreferenced until the ret flips)
    #   full = fwd  + W3 ret->b forwarder  (arms the redirect)
    # The installer must write `fwd` and read-back-verify it BEFORE writing `full`, so the ret is
    # never live while its forwarder slot is still blank (0xff/UNDEFINED).
    fwd = bytearray(sub_stock)
    struct.pack_into("<I", fwd, fwd_off, w2)
    full = bytearray(fwd)
    struct.pack_into("<I", full, ret_off, w3)

    def _assert_program_only(new: bytes, old: bytes, allowed: set[int], label: str) -> None:
        changed = [i for i in range(size) if new[i] != old[i]]
        if set(changed) != allowed:
            raise ValueError(f"no-erase {label}: changed bytes outside the expected slots")
        if not all((new[i] & old[i]) == new[i] for i in changed):
            raise ValueError(f"no-erase {label}: a change sets a bit (0->1) — would require an erase")

    fwd_slot = set(range(fwd_off, fwd_off + 4))
    ret_slot = set(range(ret_off, ret_off + 4))
    _assert_program_only(fwd, sub_stock, fwd_slot, "step-1 forwarder (from stock)")
    _assert_program_only(full, fwd, ret_slot, "step-2 ret-flip (from forwarder state)")
    _assert_program_only(full, sub_stock, fwd_slot | ret_slot, "full (from stock)")
    return NoErasePatch(forwarder=bytes(fwd), full=bytes(full), ret_off=ret_off, fwd_off=fwd_off)


def _read_flash_slice(firmware_id: str, facts: dict, flash_offset: int, size: int) -> bytes:
    entry = registry.load(firmware_id)
    dat_path = registry.source_path(entry)
    origin = num(facts["flash"]["dat_origin"])
    xor = num(facts["flash"]["xor"])
    with dat_path.open("rb") as stream:
        stream.seek(origin + flash_offset)
        raw = stream.read(size)
    if len(raw) != size:
        raise ValueError(f"Short read from {dat_path} at flash offset {flash_offset:#x}")
    return bytes(b ^ xor for b in raw)


def verify_stage2_facts(firmware_id: str, facts: dict) -> None:
    """Check the stage-2 facts against the mapped firmware image.

    Stage B lives in the zero padding between the end of segment 4's code and
    its first data word, so it is outside every BSS range the reset stage
    clears and nothing in the image refers to it.
    """
    stage2 = facts["stage2"]
    regions = registry.mapped_regions(registry.load(firmware_id))

    def word(address: int) -> int:
        for base, data in regions:
            if base <= address and address + 4 <= base + len(data):
                return struct.unpack_from("<I", data, address - base)[0]
        raise ValueError(f"{address:#x} is outside the mapped firmware image")

    site = num(stage2["call_site"])
    padding = num(stage2["trampoline_address"])
    padding_end = padding + num(stage2["trampoline_max_bytes"])
    if word(site) != num(stage2["call_old"]):
        raise ValueError("Stage-2 call site does not hold the stock call")
    target = site + (((word(site) & 0x03FFFFFF) ^ 0x02000000) - 0x02000000) * 4
    if word(site) >> 26 != 0x25 or target != num(stage2["decode_fn"]):
        raise ValueError("Stage-2 call site does not call the stock loader")
    if word(padding - 4) != A64_RET or any(word(a) for a in range(padding, padding_end, 4)):
        raise ValueError("Stage-2 padding is not zero bytes after a return")
    if padding_end != num(stage2["tail_address"]) or word(padding_end) != num(stage2["tail_word"]):
        raise ValueError("Stage-2 tail word mismatch")
    if abs(padding - site) >= 1 << 27:
        raise ValueError("Stage-2 padding is out of branch range")
    patch = (num(stage2["patch_min"]), num(stage2["patch_max"]))
    if patch not in [(base, base + len(data)) for base, data in regions]:
        raise ValueError("Stage-2 patch range is not one mapped firmware section")


def build_artifacts(firmware_id: str, *, root: Path = BUILD_ROOT, diagnostic: bool = False) -> PatchArtifacts:
    """Verify stock flash regions from the firmware DAT and produce offline patch artifacts."""
    facts = load_facts(firmware_id)
    flash = facts["flash"]
    reset = facts["reset_stage"]

    sub_off = num(flash["redirect_subsector_offset"])
    sub_size = num(flash["subsector_size"])
    sub_stock = _read_flash_slice(firmware_id, facts, sub_off, sub_size)
    if sha(sub_stock) != flash["redirect_subsector_sha256"]:
        raise ValueError("Stock redirect subsector SHA-256 mismatch")

    rel_redirect = num(flash["redirect_offset"]) - sub_off
    if not (0 <= rel_redirect <= sub_size - 8):
        raise ValueError("Redirect literal lies outside its subsector")
    stock_cont = num(flash["stock_continuation"])
    if struct.unpack_from("<Q", sub_stock, rel_redirect)[0] != stock_cont:
        raise ValueError("Stock redirect literal does not match stock_continuation")

    sec2_off = num(flash["stub_offset"])
    sec2_size = num(flash["sector_size"])
    sec2_stock = _read_flash_slice(firmware_id, facts, sec2_off, sec2_size)
    if sec2_stock != bytes([ERASED]) * sec2_size:
        raise ValueError("Target Sector 2 is not completely erased (0xff) in stock firmware")

    reset_stock = _read_flash_slice(firmware_id, facts, num(reset["flash_offset"]), num(reset["size"]))
    if sha(reset_stock) != reset["sha256"] or zlib.crc32(reset_stock) != num(reset["crc32"]):
        raise ValueError("Stock reset stage hash/CRC32 mismatch")
    call_site = num(reset["section4_call_site"])
    if struct.unpack_from("<I", reset_stock, call_site)[0] != num(reset["section4_call_old"]):
        raise ValueError("Stock Section-4 decode call instruction mismatch")

    if facts["stage2"].get("mode") != "direct":
        verify_stage2_facts(firmware_id, facts)
    stub = build_stub(facts, root=root, diagnostic=True) if diagnostic else build_stub(facts, root=root)
    stub_xip = num(flash["mapped_address"]) + sec2_off

    sub_patched = bytearray(sub_stock)
    struct.pack_into("<Q", sub_patched, rel_redirect, stub_xip)
    changed = [i for i, (a, b) in enumerate(zip(sub_stock, sub_patched)) if a != b]
    if not set(changed) <= set(range(rel_redirect, rel_redirect + 8)):
        raise ValueError("Subsector patch modified bytes outside the 8-byte redirect literal")

    sub_uninstalled = bytearray(sub_patched)
    struct.pack_into("<Q", sub_uninstalled, rel_redirect, stock_cont)
    if bytes(sub_uninstalled) != sub_stock:
        raise ValueError("Uninstalled subsector does not match stock byte-for-byte")

    noerase = _noerase_subsector(sub_stock, stub_xip, num(flash["mapped_address"]), sub_off)

    return PatchArtifacts(
        subsector_stock=sub_stock,
        subsector_patched=bytes(sub_patched),
        subsector_uninstalled=bytes(sub_uninstalled),
        subsector_noerase_fwd=noerase.forwarder,
        subsector_noerase=noerase.full,
        sector2_stub=stub.code,
        redirect_stock=struct.pack("<Q", stock_cont),
        redirect_patched=struct.pack("<Q", stub_xip),
        stub=stub,
    )


def encode_auto_payload(firmware_id: str, region_address: int, region: bytes,
                        words: list[tuple[int, int, int]]) -> bytes:
    """FFAUTO.BIN from a resident image and (address, expected old, new) words."""
    facts = load_facts(firmware_id)
    reset_crc = num(facts["reset_stage"]["crc32"])
    max_bytes = num(facts["sram"]["auto_max_bytes"])
    region = region + bytes(-len(region) % 4)
    if len(words) > max_words(facts):
        raise ValueError(f"Too many patch words ({len(words)} > {max_words(facts)})")

    body = bytearray()
    body += struct.pack("<IIII", reset_crc, region_address, len(region), len(words))
    for word in words:
        body += struct.pack("<III", *word)
    body += region

    total_bytes = 16 + len(body)
    if total_bytes > max_bytes:
        raise ValueError(f"FFAUTO.BIN is {total_bytes} bytes, over limit {max_bytes}")
    payload_crc = zlib.crc32(body) & 0xFFFFFFFF
    header_prefix = struct.pack("<IIII", AUTO_MAGIC, AUTO_VERSION, total_bytes, payload_crc)
    return header_prefix + bytes(body)


def build_auto_payload(firmware_id: str, linked_mod_dir: Path) -> bytes:
    """Package a linked AArch64 card-mode mod build (e.g. xh2-card-loader) into FFAUTO.BIN.

    Image-mode FujiMod builds go through ``tools.sd_boot.xp5_mods --autostart``, which checks
    the mods and splits their words by section.
    """
    manifest = json.loads((linked_mod_dir / "manifest.json").read_text())
    regions = manifest["regions"]
    if len(regions) != 1:
        raise ValueError(f"Expected 1 mod region for FFAUTO.BIN, got {len(regions)}")
    return encode_auto_payload(
        firmware_id, num(regions[0]["address"]), (linked_mod_dir / "region.bin").read_bytes(),
        [(num(w["address"]), num(w["old"]), num(w["new"])) for w in manifest["words"]])


def write_artifacts(artifacts: PatchArtifacts, output: Path, firmware_id: str) -> None:
    output.mkdir(parents=True, exist_ok=True)
    (output / "subsector-27000-stock.bin").write_bytes(artifacts.subsector_stock)
    (output / "subsector-27000-patched.bin").write_bytes(artifacts.subsector_patched)
    (output / "subsector-27000-uninstalled.bin").write_bytes(artifacts.subsector_uninstalled)
    (output / "sector2-stub.bin").write_bytes(artifacts.sector2_stub)
    (output / "redirect-stock.bin").write_bytes(artifacts.redirect_stock)
    (output / "redirect-patched.bin").write_bytes(artifacts.redirect_patched)
    manifest = dict(
        kind=KIND,
        firmware_id=firmware_id,
        stub_bytes=len(artifacts.sector2_stub),
        stub_sha256=sha(artifacts.sector2_stub),
        artifacts=artifacts.summary(),
    )
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("firmware_id")
    parser.add_argument("--output", type=Path, required=True, help="output directory for offline patch artifacts")
    args = parser.parse_args(argv)
    artifacts = build_artifacts(args.firmware_id)
    write_artifacts(artifacts, args.output, args.firmware_id)
    print(json.dumps(dict(stub_bytes=len(artifacts.sector2_stub), **artifacts.summary()), indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
