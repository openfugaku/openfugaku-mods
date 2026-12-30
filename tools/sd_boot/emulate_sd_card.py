"""Emulate an SD card image in the X-T3 emulator and report LED-probe masks.

Runs an expanded cold DRAM image in RustApplicationBoard, loading modified pages,
setting start registers, optionally applying verified emulator patches, and
monitoring DRAM breadcrumb masks at 0x3f008 + 4*g until a trap, failure, or limit.
"""
from __future__ import annotations

import argparse
import dataclasses
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import time
from typing import Any, Literal

from tools.emulator.prepare import xp4_rom_start
from tools.sd_boot import sd_boot_v1_packed, sd_card_image

try:
    from emulator.boards.boot_profile import resolve_boot
    from tools.emulator.prepare.armv7a import RustApplicationBoard
    from fujimod.emulator import registers as R
except ImportError:
    RustApplicationBoard = None  # type: ignore[assignment, misc]
    resolve_boot = None  # type: ignore[assignment]
    R = None  # type: ignore[assignment]


# Red exception abort trap area installed in XP4 SD boot images
TRAP_START = 0x3FEC0
TRAP_END = 0x3FEFF
PROBE_MASKS_BASE = 0x3F008
CURRENT_THREAD_BASE = 0x5B730
TX_THREAD_CREATED_PTR = 0x5B6F8
TX_THREAD_CREATED_COUNT = 0x5B704
TX_THREAD_ID_WORD = 0x54485244  # 'THRD'
MONITOR_CODE_ADDR = 0x3E000
MONITOR_CODE_SIZE = 0x800
TOTAL_DRAM_BYTES = 63696896  # 60.75 MiB cold DRAM image
HANDOFF_ADDR = 0x900000
HANDOFF_SIZE = 0x5CC
UI_MODE_ADDR = 0x18C8208
PARK_CORE_PC = 0x11474E8
IDLE_BRANCH_ADDR = 0x11474EC
WFI_EXPECTED = 0xE320F003
EXPECTED_BRANCH = 0xEA000000 | (((PARK_CORE_PC - (IDLE_BRANCH_ADDR + 8)) >> 2) & 0xFFFFFF)

MODE_NAMES = {
    0x10: "usr",
    0x11: "fiq",
    0x12: "irq",
    0x13: "svc",
    0x17: "abt",
    0x1B: "und",
    0x1F: "sys",
}

THREAD_STATES = {
    0: "READY",
    1: "COMPLETED",
    2: "TERMINATED",
    3: "SUSPENDED",
    4: "SLEEP",
    5: "QUEUE_SUSP",
    6: "SEMAPHORE_SUSP",
    7: "EVENT_FLAG",
    8: "BLOCK_MEMORY",
    9: "BYTE_MEMORY",
    10: "IO_DRIVER",
    11: "FILE",
    12: "NETWORK",
    13: "MUTEX_SUSP",
}

SYNC_OBJECT_TYPES = {
    0x53454D41: "semaphore",
    0x4D555458: "mutex",
    0x51554555: "queue",
    0x45564E54: "event_flags",
    0x424C4F43: "block_pool",
    0x42595445: "byte_pool",
}


def parse_int_auto(s: str) -> int:
    """Parse integer from hex string (with or without 0x prefix)."""
    return int(s.strip(), 16)


def parse_emu_patch(patch_str: str) -> tuple[int, int, int]:
    """Parse ADDR:STOCKWORD:NEWWORD string into integers."""
    parts = patch_str.split(":")
    if len(parts) != 3:
        raise ValueError(
            f"Invalid --emu-patch format '{patch_str}'. Expected ADDR:STOCKWORD:NEWWORD"
        )
    addr = parse_int_auto(parts[0])
    stock = parse_int_auto(parts[1])
    new_word = parse_int_auto(parts[2])
    return (addr, stock, new_word)


def apply_emu_patch(board: Any, addr: int, stock: int, new_word: int) -> None:
    """Verify stock word at addr and write new_word, refusing on mismatch."""
    raw = board.read_memory(addr, 4)
    current = struct.unpack("<I", raw)[0]
    if current != stock:
        raise RuntimeError(
            f"EMULATOR-ONLY patch at {hex(addr)} refused: expected stock word {hex(stock)}, found {hex(current)}"
        )
    board.write_memory(addr, struct.pack("<I", new_word))
    print(
        f"EMULATOR-ONLY PATCH: applied at {hex(addr)}: {hex(stock)} -> {hex(new_word)}"
    )


def parse_int_hex_or_dec(s: str) -> int:
    """Parse integer from hex (with 0x prefix) or decimal string."""
    return int(s.strip(), 0)


def parse_handoff_word(arg: str) -> tuple[int, int]:
    """Parse OFFSET=VALUE string (hex or decimal) into integer offset and 32-bit value."""
    parts = arg.split("=")
    if len(parts) != 2:
        raise ValueError(
            f"Invalid --handoff-word format '{arg}'. Expected OFFSET=VALUE"
        )
    try:
        offset = parse_int_hex_or_dec(parts[0])
    except ValueError:
        raise ValueError(f"Invalid --handoff-word offset '{parts[0]}'")
    try:
        value = parse_int_hex_or_dec(parts[1])
    except ValueError:
        raise ValueError(f"Invalid --handoff-word value '{parts[1]}'")
    if not (0 <= offset < HANDOFF_SIZE):
        raise ValueError(
            f"--handoff-word offset {hex(offset)} out of range [0, {hex(HANDOFF_SIZE)})"
        )
    if offset % 4 != 0:
        raise ValueError(
            f"--handoff-word offset {hex(offset)} is not 4-aligned"
        )
    if not (0 <= value <= 0xFFFFFFFF):
        raise ValueError(
            f"--handoff-word value {hex(value)} out of 32-bit range"
        )
    return (offset, value)


def parse_clock_ratio(s: str) -> tuple[int, int]:
    """Parse instructions-per-timer-tick ratio NUM,DEN."""
    parts = s.replace("/", ",").replace(":", ",").split(",")
    if len(parts) != 2:
        raise ValueError(f"Invalid --clock format '{s}'. Expected NUM,DEN (e.g. 24,1)")
    try:
        num = int(parts[0].strip(), 0)
        den = int(parts[1].strip(), 0)
    except ValueError:
        raise ValueError(f"Invalid --clock values in '{s}'. Expected integers NUM,DEN")
    if den <= 0 or num <= 0:
        raise ValueError(f"--clock ratio must have positive integers, got {num},{den}")
    if num < den:
        raise ValueError(f"--clock throughput ratio must be >= 1 (num >= den), got {num}/{den}")
    return (num, den)


def apply_handoff_word(
    board: Any, offset: int, value: int, base_addr: int = HANDOFF_ADDR
) -> tuple[int, int, int]:
    """Write 32-bit VALUE at base_addr + offset, returning (offset, old_val, new_val)."""
    if not (0 <= offset < HANDOFF_SIZE):
        raise ValueError(
            f"--handoff-word offset {hex(offset)} out of range [0, {hex(HANDOFF_SIZE)})"
        )
    if offset % 4 != 0:
        raise ValueError(
            f"--handoff-word offset {hex(offset)} is not 4-aligned"
        )
    if not (0 <= value <= 0xFFFFFFFF):
        raise ValueError(
            f"--handoff-word value {hex(value)} out of 32-bit range"
        )
    target_addr = base_addr + offset
    raw_old = board.read_memory(target_addr, 4)
    old_val = struct.unpack("<I", raw_old)[0]
    board.write_memory(target_addr, struct.pack("<I", value))
    print(f"HARNESS INPUT: handoff +{hex(offset)} {hex(old_val)} -> {hex(value)}")
    return (offset, old_val, value)


def verify_idle_loop(board: Any) -> None:
    """Verify stock image words at 0x11474e8/0x11474ec are wfi and b 0x11474e8."""
    raw = board.read_memory(PARK_CORE_PC, 8)
    wfi_word, branch_word = struct.unpack("<2I", raw)
    expected_branch = 0xEA000000 | (((PARK_CORE_PC - (IDLE_BRANCH_ADDR + 8)) >> 2) & 0xFFFFFF)
    if wfi_word != WFI_EXPECTED:
        raise RuntimeError(
            f"Park core refused: expected wfi word {hex(WFI_EXPECTED)} at {hex(PARK_CORE_PC)}, "
            f"found {hex(wfi_word)}"
        )
    if branch_word != expected_branch:
        raise RuntimeError(
            f"Park core refused: expected branch word {hex(expected_branch)} at {hex(IDLE_BRANCH_ADDR)}, "
            f"found {hex(branch_word)}"
        )


def analyze_handoff_block(
    data: bytes, base_addr: int = HANDOFF_ADDR
) -> dict[str, Any]:
    """Extract handoff block metadata and non-zero 32-bit words."""
    non_zero_words = []
    for off in range(0, len(data), 4):
        word = struct.unpack_from("<I", data, off)[0]
        if word != 0:
            non_zero_words.append({
                "offset": hex(off),
                "value": hex(word),
                "word": hex(word),
            })
    return {
        "address": hex(base_addr),
        "size": hex(len(data)),
        "size_bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "non_zero_words": non_zero_words,
    }


def decode_probe_mask(mask: int) -> int | str:
    """Decode 32-bit probe mask: index of highest set bit, or 'blank' if 0."""
    if mask == 0:
        return "blank"
    return mask.bit_length() - 1


def _ensure_packed_stage() -> None:
    """Ensure sd_boot_v1_packed.stage() works even if the native host toolchain is absent."""
    try:
        sd_boot_v1_packed.stage()
    except (Exception, SystemExit):
        from tools import firmware_registry as registry
        root = registry.ROOT
        tools_path = root / "decomp/tools"
        from decomp.tools import build_toolchain
        import io
        import subprocess
        import tempfile
        from elftools.elf.elffile import ELFFile

        main_root = root
        tc = build_toolchain.resolve("arm-embedded-7.3.1-armv7a", main_root, main_root / ".tools")
        with tempfile.TemporaryDirectory(prefix="packed-image-") as work:
            subprocess.run(
                [str(tc.cc), "-marm", "-march=armv7-a", "-c", str(sd_boot_v1_packed.SOURCE), "-o", "packed.o"],
                cwd=work,
                check=True,
            )
            elf = ELFFile(io.BytesIO((Path(work) / "packed.o").read_bytes()))
            text = elf.get_section_by_name(".text").data()
            symbols = {
                s.name: s["st_value"]
                for s in elf.get_section_by_name(".symtab").iter_symbols()
                if s.name in (*sd_boot_v1_packed.HEADER, "packed_entry", "packed_records")
            }
        sd_boot_v1_packed.stage = lambda: (text, symbols)


def format_decoded_masks(decoded: list[int | str]) -> str:
    """Format 4 decoded masks as 'g0 / g1 / g2 / g3'."""
    return " / ".join(str(d) for d in decoded)


def read_probe_masks(board: Any) -> tuple[list[int], list[int | str]]:
    """Read probe masks at 0x3f008 + 4*g (g=0..3) and decode LED values."""
    masks = []
    decoded = []
    for g in range(4):
        addr = PROBE_MASKS_BASE + 4 * g
        mask_word = struct.unpack("<I", board.read_memory(addr, 4))[0]
        masks.append(mask_word)
        decoded.append(decode_probe_mask(mask_word))
    return masks, decoded


def merge_ranges(ranges: list[tuple[int, int]]) -> list[tuple[int, int]]:
    """Merge contiguous or overlapping (start, end) ranges."""
    if not ranges:
        return []
    sorted_ranges = sorted(ranges, key=lambda r: r[0])
    merged = [list(sorted_ranges[0])]
    for start, end in sorted_ranges[1:]:
        if start <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], end)
        else:
            merged.append([start, end])
    return [(s, e) for s, e in merged]


def load_card_image(board: Any, image: bytes) -> list[tuple[int, int]]:
    """Load expanded SD card image page-by-page, writing only differing pages.

    Pages are 4 KiB aligned in DRAM. The initial slice covers 0x100..0x1000
    to preserve 0x0..0x100 (ARM vectors and emulator reset stubs).
    """
    written_ranges: list[tuple[int, int]] = []
    total_len = len(image)
    if total_len <= 0x100:
        return written_ranges

    # Page 0: 0x100 .. min(4096, total_len)
    first_end = min(4096, total_len)
    first_size = first_end - 0x100
    if board.read_memory(0x100, first_size) != image[0x100:first_end]:
        board.write_memory(0x100, image[0x100:first_end])
        written_ranges.append((0x100, first_end))

    # Pages 1..N: 4 KiB pages [addr .. addr + 4096]
    for addr in range(4096, total_len, 4096):
        end = min(addr + 4096, total_len)
        size = end - addr
        if board.read_memory(addr, size) != image[addr:end]:
            board.write_memory(addr, image[addr:end])
            written_ranges.append((addr, end))

    return merge_ranges(written_ranges)


def extract_tcb_info(board: Any, tcb_ptr: int) -> dict[str, Any]:
    """Inspect TCB: ID word at offset 0, and search first 0x100 bytes for thread name."""
    if not tcb_ptr:
        return {"tcb_pointer": "0x0", "id_word": "0x0", "name": None, "runs": []}

    raw = board.read_memory(tcb_ptr, 0x100)
    id_word = struct.unpack_from("<I", raw, 0)[0]
    # Search for runs of >=4 printable characters (0x20..0x7e) past the 4-byte ID word
    runs = [
        m.group(0).decode("ascii", errors="replace").strip()
        for m in re.finditer(rb"[\x20-\x7e]{4,}", raw[4:])
    ]
    thread_name = runs[0] if runs else None
    return {
        "tcb_pointer": hex(tcb_ptr),
        "id_word": hex(id_word),
        "name": thread_name,
        "runs": runs,
    }


def decode_wait_object(board: Any, wait_obj_ptr: int) -> dict[str, Any] | None:
    """Decode wait object at wait_obj_ptr if decodable, else return raw address."""
    if not wait_obj_ptr:
        return None
    try:
        raw = board.read_memory(wait_obj_ptr, 8)
        sig, name_ptr = struct.unpack("<2I", raw)
        if sig in SYNC_OBJECT_TYPES:
            obj_type = SYNC_OBJECT_TYPES[sig]
            name = None
            if name_ptr != 0:
                try:
                    name_bytes = board.read_memory(name_ptr, 64)
                    name = name_bytes.split(b"\x00")[0].decode("ascii", errors="replace").strip()
                except Exception:
                    pass
            return {
                "address": hex(wait_obj_ptr),
                "type": obj_type,
                "name": name,
            }
    except Exception:
        pass
    return {"address": hex(wait_obj_ptr)}


def read_thread_census(board: Any) -> list[dict[str, Any]]:
    """Walk the ThreadX created-thread list at _tx_thread_created_ptr and record TCB metadata."""
    if not hasattr(board, "read_memory"):
        return []
    try:
        head_ptr = struct.unpack("<I", board.read_memory(TX_THREAD_CREATED_PTR, 4))[0]
        count = struct.unpack("<I", board.read_memory(TX_THREAD_CREATED_COUNT, 4))[0]
    except Exception:
        return []

    if not head_ptr:
        return []

    threads: list[dict[str, Any]] = []
    visited: set[int] = set()
    curr = head_ptr
    max_threads = min(max(count + 8, 32), 512)

    for _ in range(max_threads):
        if not curr or curr in visited:
            break
        visited.add(curr)

        try:
            tcb_bytes = board.read_memory(curr, 0xD0)
        except Exception:
            break

        if len(tcb_bytes) < 0xD0:
            break

        id_word = struct.unpack_from("<I", tcb_bytes, 0)[0]
        if id_word != TX_THREAD_ID_WORD:
            # TCB layout check failed; stop walk
            break

        name_ptr = struct.unpack_from("<I", tcb_bytes, 0x28)[0]
        state = struct.unpack_from("<I", tcb_bytes, 0x30)[0]
        wait_obj_ptr = struct.unpack_from("<I", tcb_bytes, 0x64)[0]
        next_ptr = struct.unpack_from("<I", tcb_bytes, 0x8C)[0]
        app_id = struct.unpack_from("<I", tcb_bytes, 0xCC)[0]

        name = None
        if name_ptr != 0:
            try:
                raw_name = board.read_memory(name_ptr, 64)
                name = raw_name.split(b"\x00")[0].decode("ascii", errors="replace").strip()
            except Exception:
                pass

        wait_object = decode_wait_object(board, wait_obj_ptr)

        threads.append({
            "name": name,
            "id": app_id,
            "state": state,
            "state_name": THREAD_STATES.get(state, f"state_{state}"),
            "wait_object": wait_object,
            "tcb_pointer": hex(curr),
        })

        curr = next_ptr
        if curr == head_ptr:
            break

    return threads


def read_core_registers(board: Any, core_idx: int) -> dict[str, str]:
    """Read all standard registers for a given core."""
    regs: dict[str, str] = {}
    if R is None:
        return regs
    for name, reg_id in R.NAMES.items():
        regs[name] = hex(board.cpus[core_idx].reg_read(reg_id))
    return regs


def dump_trap_frame(board: Any) -> dict[str, Any]:
    """Dump exception frame when stopped inside the SD card's exception trap.

    The trap stub replaced the first instruction of 0x57a54, reached from the
    dispatcher 0x57ae8 which keeps the frame pointer in r6.
    Frame layout:
      +0x00..+0x30: r0..r12
      +0x34: SPSR
      +0x38: ip
      +0x3c: faulting PC
    """
    if R is None:
        return {}

    r6 = board.cpus[0].reg_read(R.NAMES["r6"])
    frame_raw = board.read_memory(r6, 0x40)
    fr = struct.unpack("<16I", frame_raw)

    frame = {
        "base": hex(r6),
        "r0": hex(fr[0]),
        "r1": hex(fr[1]),
        "r2": hex(fr[2]),
        "r3": hex(fr[3]),
        "r4": hex(fr[4]),
        "r5": hex(fr[5]),
        "r6": hex(fr[6]),
        "r7": hex(fr[7]),
        "r8": hex(fr[8]),
        "r9": hex(fr[9]),
        "r10": hex(fr[10]),
        "r11": hex(fr[11]),
        "r12": hex(fr[12]),
        "spsr": hex(fr[13]),
        "ip": hex(fr[14]),
        "faulting_pc": hex(fr[15]),
    }
    spsr = fr[13]
    faulting_mode = spsr & 0x1F
    mode_str = MODE_NAMES.get(faulting_mode, f"mode_{hex(faulting_mode)}")

    adapter = board.cpus[0]
    banked: dict[str, str] = {}
    if faulting_mode in MODE_NAMES:
        for prefix in ("sp", "lr"):
            reg_name = f"{prefix}_{mode_str}"
            try:
                banked[reg_name] = hex(R.read_register(adapter, reg_name))
            except Exception as e:
                banked[reg_name] = f"error: {e}"

    all_banked: dict[str, str] = {}
    for prefix in ("sp", "lr"):
        for m in ("usr", "fiq", "irq", "svc", "abt", "und", "sys"):
            reg_name = f"{prefix}_{m}"
            try:
                all_banked[reg_name] = hex(R.read_register(adapter, reg_name))
            except Exception:
                pass

    snap0 = board.snapshot()["cores"][0]
    cp15_aborts = {
        "ifar": snap0["ifar"] if isinstance(snap0["ifar"], str) else hex(snap0["ifar"]),
        "ifsr": snap0["ifsr"] if isinstance(snap0["ifsr"], str) else hex(snap0["ifsr"]),
        "dfar": snap0["dfar"] if isinstance(snap0["dfar"], str) else hex(snap0["dfar"]),
        "dfsr": snap0["dfsr"] if isinstance(snap0["dfsr"], str) else hex(snap0["dfsr"]),
    }

    current_threads = []
    for c in range(4):
        tcb_ptr = struct.unpack("<I", board.read_memory(CURRENT_THREAD_BASE + 4 * c, 4))[0]
        tcb_info = extract_tcb_info(board, tcb_ptr)
        tcb_info["core"] = c
        current_threads.append(tcb_info)

    return {
        "frame_pointer": hex(r6),
        "frame": frame,
        "spsr": hex(spsr),
        "faulting_mode": hex(faulting_mode),
        "faulting_mode_name": mode_str,
        "faulting_pc": frame["faulting_pc"],
        "banked_registers": banked,
        "all_banked_registers": all_banked,
        "cp15_aborts": cp15_aborts,
        "current_threads": current_threads,
    }


StartMode = Literal["route", "rom"]


def start_mode_for(card_dir: str | Path) -> StartMode:
    """`rom` for a flash-loader card (the boot ROM reads its first stage from the SD card), else `route`."""
    return "rom" if xp4_rom_start.is_flash_loader_card(card_dir) else "route"


SD_BOOT_V1_CARD_SCHEMA = "xp4-mod-card-v1"


def rom_readable_card(card_dir: str | Path) -> bool:
    """A full-image FujiMod card (`xp4_mods card --loader full`) whose ffinit.bin and ffboot.bin the boot ROM reads,
    as SD boot v1 does on a camera (the X-S10 3.11, which has no flash-loader record, starts its card this way)."""
    card_dir = Path(card_dir)
    manifest = xp4_rom_start.card_manifest(card_dir) if card_dir.is_dir() else None
    return (manifest is not None and manifest.get("schema") == SD_BOOT_V1_CARD_SCHEMA
            and all((card_dir / name).is_file() for name in xp4_rom_start.RESERVED))


def emulate_sd_card(
    card_dir: str | Path,
    limit: int,
    out_dir: str | Path,
    mode: StartMode = "route",
    chunk: int = 5_000_000,
    emu_patches: list[tuple[int, int, int]] | None = None,
    handoff_words: list[tuple[int, int]] | None = None,
    park_cores: list[int] | None = None,
    board: Any | None = None,
    board_type: str = "discovery",
    quantum: int | None = None,
    clock: tuple[int, int] | None = None,
    no_led: bool = False,
    progress_every: int | None = None,
    sd_image: str | Path | None = None,
    export_sd_image: str | Path | None = None,
) -> dict[str, Any]:
    """Run SD card image in X-T3 emulator and report probe masks.

    `sd_image` is a raw image exported by an earlier run (strict board only): it is inserted in
    SD slot 1 in place of the declared empty SD card. `export_sd_image` names a new file that
    receives slot 1's SD card when the run ends.
    """
    if mode not in ("route", "rom"):
        raise ValueError(f"Unknown start mode '{mode}'. Expected 'route' or 'rom'")
    if mode != start_mode_for(card_dir) and not (mode == "rom" and rom_readable_card(card_dir)):
        raise ValueError(
            f"Mode '{mode}' does not fit this card: a flash-loader card starts from the boot ROM ('rom'), "
            "and only a full-image FujiMod card with its own ffinit.bin can"
        )
    if clock is None:
        print(
            "NOTE: No --clock specified; running with board default instructions_per_tick (1, 1). "
            "For strict hardware timing, specify --clock NUM,DEN (e.g. --clock 24,1)."
        )
    else:
        print(f"HARNESS INPUT: execution clock {clock[0]},{clock[1]} instructions per timer tick")
    if emu_patches is None:
        emu_patches = []
    if handoff_words is None:
        handoff_words = []
    if park_cores is None:
        park_cores = []

    unique_park_cores: list[int] = []
    for c in park_cores:
        if c not in (0, 1, 2, 3):
            raise ValueError(f"--park-core {c} out of range (expected 0..3)")
        if c == 0:
            raise ValueError("Parking core 0 is refused (core 0 must run the kernel)")
        if c not in unique_park_cores:
            unique_park_cores.append(c)

    if mode != "route" and handoff_words:
        raise ValueError("--handoff-word is only supported in route mode")
    if mode == "rom" and unique_park_cores:
        raise ValueError("--park-core needs a card image in RAM; the rom start loads none")

    for offset, value in handoff_words:
        if not (0 <= offset < HANDOFF_SIZE):
            raise ValueError(
                f"--handoff-word offset {hex(offset)} out of range [0, {hex(HANDOFF_SIZE)})"
            )
        if offset % 4 != 0:
            raise ValueError(
                f"--handoff-word offset {hex(offset)} is not 4-aligned"
            )
        if not (0 <= value <= 0xFFFFFFFF):
            raise ValueError(
                f"--handoff-word value {hex(value)} out of 32-bit range"
            )

    out_path = Path(out_dir)
    if out_path.exists():
        raise FileExistsError(f"Output directory '{out_path}' already exists; refusing to overwrite.")

    card_path = Path(card_dir)
    if card_path.is_dir():
        ffboot_path = card_path / "ffboot.bin"
        if not ffboot_path.is_file():
            raise FileNotFoundError(f"ffboot.bin not found in SD card directory {card_path}")
        raw_card_data = ffboot_path.read_bytes()
        manifest_path = card_path / "manifest.json"
        manifest = json.loads(manifest_path.read_text()) if manifest_path.is_file() else None
    elif card_path.is_file():
        ffboot_path = card_path
        raw_card_data = ffboot_path.read_bytes()
        manifest_path = card_path.parent / "manifest.json"
        manifest = json.loads(manifest_path.read_text()) if manifest_path.is_file() else None
    else:
        raise FileNotFoundError(f"SD card path does not exist: {card_path}")

    card_ffboot_sha256 = hashlib.sha256(raw_card_data).hexdigest()

    # Expand the SD card image to cold DRAM size. The ROM start reads the card itself and has no host-side image.
    if mode == "rom":
        expanded_card = b""
        expanded_sha256 = None
    else:
        # Route mode starts from RAM, so the SD card image must be expanded first. Only a
        # packed SD card image needs the stage; a complete (unpacked) SD card image is already a
        # RAM image and passes through (see sd_boot_v1_packed.is_packed). The length check
        # keeps a truncated packed SD card file from assembling the stage before expand()
        # refuses it.
        minimum_packed_size = (
            sd_boot_v1_packed.ORIGIN + sd_boot_v1_packed.MINIMUM_PACKED_HEADER_SIZE
        )
        if (
            sd_boot_v1_packed.is_packed(raw_card_data)
            and len(raw_card_data) >= minimum_packed_size
        ):
            _ensure_packed_stage()
        expanded_card = sd_boot_v1_packed.expand_packed_or_complete(raw_card_data, TOTAL_DRAM_BYTES)
        expanded_sha256 = hashlib.sha256(expanded_card).hexdigest()

    # Auto-detect LED monitor or respect --no-led
    monitor_slice = (
        expanded_card[MONITOR_CODE_ADDR : MONITOR_CODE_ADDR + MONITOR_CODE_SIZE]
        if len(expanded_card) >= MONITOR_CODE_ADDR + MONITOR_CODE_SIZE
        else b""
    )
    is_stock_monitor = bool(
        monitor_slice and monitor_slice == b"\xff" * len(monitor_slice)
    )

    is_production_manifest = False
    if manifest:
        variant_str = str(manifest.get("variant", "")).lower()
        mods_str = str(manifest.get("mods", "")).lower()
        kind_str = str(manifest.get("kind", "")).lower()
        is_production_manifest = (
            "production" in variant_str
            or "production" in mods_str
            or "production" in kind_str
            or manifest.get("production") is True
        )

    led_enabled = not no_led and not is_production_manifest and not is_stock_monitor and mode != "rom"
    if not led_enabled:
        print("no LED monitor")

    constructed_board_info: dict[str, Any] | None = None
    if board is None:
        if RustApplicationBoard is None or resolve_boot is None or R is None:
            raise RuntimeError("Rust emulator bindings not available.")

        firmware_id = manifest.get("firmware_id", "xt3-511") if manifest else "xt3-511"
        if board_type == "strict":
            from tools.bringup.emulator_target import APPLICATION_RECIPES

            recipe = APPLICATION_RECIPES.get(firmware_id)
            configuration_id = (
                recipe.configuration_id if recipe is not None else None
            ) or firmware_id
            profile = resolve_boot(firmware_id, configuration_id=configuration_id)
            if clock is not None:
                board_dict = dict(profile.board)
                board_dict["execution_clock"] = {"instructions_per_tick": clock}
                profile = dataclasses.replace(profile, board=board_dict)
            board_kwargs: dict[str, Any] = {
                "firmware_profile": profile,
                "storage_profile": "profile",
                "camera_settings": {"setup": "done", "language": "en"},
                "discovery": False,
            }
            constructor_args_record: dict[str, Any] = {
                "firmware_profile": getattr(profile, "firmware_id", firmware_id),
                "configuration_id": configuration_id,
                "storage_profile": "profile",
                "camera_settings": {"setup": "done", "language": "en"},
                "discovery": False,
            }
            if clock is not None:
                constructor_args_record["clock"] = list(clock)
                constructor_args_record["instructions_per_tick"] = list(clock)
        elif board_type == "discovery":
            profile = resolve_boot(firmware_id)
            if clock is not None:
                if hasattr(profile, "board") and profile.board is not None:
                    board_dict = dict(profile.board)
                    board_dict["execution_clock"] = {"instructions_per_tick": clock}
                    profile = dataclasses.replace(profile, board=board_dict)
                else:
                    raise RuntimeError(
                        f"Discovery profile for '{firmware_id}' does not support --clock"
                    )
            board_kwargs = {
                "firmware_profile": profile,
                "discovery": True,
                "storage_profile": "registered-update",
            }
            constructor_args_record = {
                "firmware_profile": getattr(profile, "firmware_id", firmware_id),
                "discovery": True,
                "storage_profile": "registered-update",
            }
            if clock is not None:
                constructor_args_record["clock"] = list(clock)
                constructor_args_record["instructions_per_tick"] = list(clock)
        else:
            raise ValueError(
                f"Unknown board type '{board_type}'. Expected 'discovery' or 'strict'"
            )

        if mode == "rom":
            if board_type != "strict":
                raise ValueError("The rom start needs the strict board")
            board_kwargs.update(xp4_rom_start.rom_start_options(firmware_id, card_path))
            constructor_args_record["rom_start"] = {
                "card_files": [name for name, _ in board_kwargs["rom_boot"]["card_files"]],
                "sd_transfer_ticks": xp4_rom_start.sd_transfer_ticks(profile),
            }

        if quantum is not None:
            board_kwargs["quantum"] = quantum
            constructor_args_record["quantum"] = quantum

        if sd_image is not None:
            if board_type != "strict":
                raise ValueError("--sd-image needs the strict board")
            board_kwargs["card_media"], _ = sd_card_image.card_media(profile, sd_image)

        board = RustApplicationBoard(**board_kwargs)
        constructed_board_info = {
            "kind": board_type,
            "constructor_args": constructor_args_record,
        }

    if quantum is not None:
        if not hasattr(board, "quantum"):
            raise RuntimeError(
                f"Scheduling quantum attribute 'quantum' is absent on board {type(board).__name__}"
            )
        board.quantum = quantum
        print(f"HARNESS INPUT: scheduling quantum {quantum}")

    handoff_snapshot: bytes | None = None
    handoff_block_info: dict[str, Any] | None = None
    applied_harness_inputs: list[tuple[int, int, int]] = []

    # In route mode, snapshot declared handoff block before SD card image load
    if mode == "route":
        firmware = board.profile.firmware
        initial = firmware["initial_registers"]
        handoff_address = firmware["loader_handoff"]["address"]
        if initial["r1"] != handoff_address:
            raise ValueError("The XP4 route requires a loader handoff in r1")
        # X-T30 2.01 reads the final word at +0x5cc in 0x0106fa6c.
        # Preserve the complete startup packet, including board-supplied settings.
        handoff_size = len(bytes.fromhex(firmware["loader_handoff"]["data"]))
        if any(offset + 4 > handoff_size for offset, _ in handoff_words):
            raise ValueError("Handoff word exceeds the selected loader packet")
        handoff_snapshot = board.read_memory(handoff_address, handoff_size)
        handoff_block_info = analyze_handoff_block(handoff_snapshot, handoff_address)

    # Load whole SD card image page-by-page; the rom start has none (the board's ROM reads the card)
    written_ranges = [] if mode == "rom" else load_card_image(board, expanded_card)

    if unique_park_cores:
        verify_idle_loop(board)

    # In route mode, restore declared handoff block and apply any --handoff-word overrides
    if mode == "route":
        assert handoff_snapshot is not None
        board.write_memory(handoff_address, handoff_snapshot)
        for offset, value in handoff_words:
            entry = apply_handoff_word(board, offset, value, handoff_address)
            applied_harness_inputs.append(entry)

    # Apply emulator-only patches if requested
    for addr, stock, new_word in emu_patches:
        apply_emu_patch(board, addr, stock, new_word)

    # Set core start registers according to mode
    if mode == "route":
        if hasattr(board, "cpus") and R is not None:
            for c in range(4):
                board.cpus[c].reg_write(R.PC, 0x180)
                board.cpus[c].reg_write(R.NAMES["r3"], firmware["entry"])
                board.cpus[c].reg_write(R.NAMES["r0"], initial["r0"])
                board.cpus[c].reg_write(R.NAMES["r1"], handoff_address)
    # The rom start leaves every core at the ROM reset vector the board declared.

    applied_park_cores: list[dict[str, Any]] = []
    for c in unique_park_cores:
        prev_pc = (
            board.cpus[c].reg_read(R.PC)
            if hasattr(board, "cpus") and R is not None
            else 0x180
        )
        if hasattr(board, "cpus") and R is not None:
            board.cpus[c].reg_write(R.PC, PARK_CORE_PC)
        print(
            f"HARNESS INPUT: park core {c} at {hex(PARK_CORE_PC)} "
            f"(emulator fairness; LED monitor not running)"
        )
        applied_park_cores.append({
            "core": c,
            "previous_pc": prev_pc,
        })

    start_registers = (
        [read_core_registers(board, c) for c in range(4)]
        if hasattr(board, "cpus") and R is not None
        else []
    )

    if progress_every is not None and chunk == 5_000_000:
        chunk = progress_every

    done = 0
    last_progress_insns = 0
    history: list[dict[str, Any]] = []
    ui_mode_trace: list[list[int | str | None]] = []
    ui_mode_trace_raw: list[list[int | None]] = []
    stop_reason = "limit"
    failure_text: str | None = None
    trap_details = None
    start_time = time.perf_counter()
    cores_summary: list[dict[str, Any]] = []

    while done < limit:
        step = min(chunk, limit - done)
        exc = None
        try:
            board.run(step)
        except Exception as e:
            exc = e

        done += step
        current_insns = (
            board.instructions
            if hasattr(board, "instructions") and isinstance(board.instructions, int)
            else done
        )
        wall_elapsed = time.perf_counter() - start_time

        if led_enabled:
            masks, decoded = read_probe_masks(board)
            decoded_str = format_decoded_masks(decoded)
        else:
            masks = []
            decoded = "not applicable"
            decoded_str = "no LED monitor"

        ui_val: int | None = None
        ui_hex: str | None = None
        try:
            raw_ui = bytes(board.read_memory(UI_MODE_ADDR, 4))
            ui_val = struct.unpack("<I", raw_ui)[0]
            ui_hex = hex(ui_val)
        except Exception:
            pass

        ui_mode_trace.append([current_insns, ui_hex])
        ui_mode_trace_raw.append([current_insns, ui_val])

        snapshot = board.snapshot()
        cores_summary = []
        for c_idx, c_snap in enumerate(snapshot["cores"]):
            pc_val = int(c_snap["pc"], 16) if isinstance(c_snap["pc"], str) else int(c_snap["pc"])
            cpsr_val = int(c_snap["cpsr"], 16) if isinstance(c_snap["cpsr"], str) else int(c_snap["cpsr"])
            cores_summary.append({
                "core": c_idx,
                "pc": hex(pc_val),
                "cpsr": hex(cpsr_val),
                "cpsr_mode": hex(cpsr_val & 0x1F),
                "waiting": c_snap["waiting"],
                "irq_entries": c_snap["irq_entries"],
                "prefetch_aborts": c_snap["prefetch_aborts"],
                "data_aborts": c_snap["data_aborts"],
                "undefined_entries": c_snap["undefined_entries"],
                "ifar": c_snap["ifar"] if isinstance(c_snap["ifar"], str) else hex(c_snap["ifar"]),
                "ifsr": c_snap["ifsr"] if isinstance(c_snap["ifsr"], str) else hex(c_snap["ifsr"]),
                "dfar": c_snap["dfar"] if isinstance(c_snap["dfar"], str) else hex(c_snap["dfar"]),
                "dfsr": c_snap["dfsr"] if isinstance(c_snap["dfsr"], str) else hex(c_snap["dfsr"]),
            })

        history.append({
            "instructions": current_insns,
            "wall_time": round(wall_elapsed, 4),
            "masks": [hex(m) for m in masks] if led_enabled else "not applicable",
            "decoded_masks": decoded if led_enabled else "not applicable",
            "ui_mode": ui_hex,
            "cores": cores_summary,
        })

        should_print_progress = False
        if progress_every is not None:
            if (current_insns - last_progress_insns >= progress_every) or current_insns >= limit:
                should_print_progress = True
                last_progress_insns = current_insns
        else:
            should_print_progress = True

        if should_print_progress:
            if progress_every is not None:
                pcs_str = ", ".join(f"core{c['core']}={c['pc']}" for c in cores_summary) if cores_summary else "N/A"
                print(
                    f"@{current_insns // 1_000_000}M instructions "
                    f"ui={ui_hex if ui_hex is not None else 'N/A'} "
                    f"pcs={pcs_str}",
                    flush=True,
                )
            else:
                if led_enabled:
                    print(
                        f"@{current_insns // 1_000_000}M instructions "
                        f"masks={[hex(m) for m in masks]} ({decoded_str}) "
                        f"ui={ui_hex if ui_hex is not None else 'N/A'} "
                        f"core0 pc={cores_summary[0]['pc']} pabt={cores_summary[0]['prefetch_aborts']}",
                        flush=True,
                    )
                else:
                    print(
                        f"@{current_insns // 1_000_000}M instructions "
                        f"no LED monitor "
                        f"ui={ui_hex if ui_hex is not None else 'N/A'} "
                        f"core0 pc={cores_summary[0]['pc']} pabt={cores_summary[0]['prefetch_aborts']}",
                        flush=True,
                    )

        pc0_val = int(cores_summary[0]["pc"], 16) if cores_summary else 0
        if TRAP_START <= pc0_val <= TRAP_END:
            stop_reason = "trap"
            break

        if board.failure:
            failure_dict = board.failure
            failure_text = (
                failure_dict.get("message", str(failure_dict))
                if isinstance(failure_dict, dict)
                else str(failure_dict)
            )
            stop_reason = failure_text
            break

        if exc is not None:
            failure_text = str(exc)
            stop_reason = failure_text
            break

    if stop_reason == "trap":
        trap_details = dump_trap_frame(board)

    if led_enabled:
        final_masks, final_decoded = read_probe_masks(board)
        final_decoded_str = format_decoded_masks(final_decoded)
    else:
        final_masks = []
        final_decoded = "not applicable"
        final_decoded_str = "no LED monitor"

    threads = read_thread_census(board)

    final_insns = (
        board.instructions
        if hasattr(board, "instructions") and isinstance(board.instructions, int)
        else done
    )
    final_pcs = [c["pc"] for c in cores_summary] if cores_summary else []
    final_ui_hex = ui_mode_trace[-1][1] if ui_mode_trace else None
    final_ui_val = ui_mode_trace_raw[-1][1] if ui_mode_trace_raw else None

    harness_inputs_data = [
        {
            "offset": hex(off),
            "old_value": hex(old_v),
            "new_value": hex(new_v),
            "old": hex(old_v),
            "new": hex(new_v),
        }
        for off, old_v, new_v in applied_harness_inputs
    ]
    for p in applied_park_cores:
        harness_inputs_data.append({
            "type": "park_core",
            "core": p["core"],
            "previous_pc": hex(p["previous_pc"]),
            "pc": hex(PARK_CORE_PC),
            "note": "emulator fairness; LED monitor not running",
        })
    if quantum is not None:
        harness_inputs_data.append({
            "type": "quantum",
            "quantum": quantum,
            "value": quantum,
        })
    if clock is not None:
        harness_inputs_data.append({
            "type": "clock",
            "clock": f"{clock[0]},{clock[1]}",
            "instructions_per_tick": list(clock),
            "ratio": list(clock),
        })
    if constructed_board_info is not None:
        harness_inputs_data.append({
            "type": "board",
            "kind": constructed_board_info["kind"],
            "board": constructed_board_info["kind"],
            "constructor_args": constructed_board_info["constructor_args"],
        })

    result_data = {
        "card_path": str(card_path),
        "card_ffboot_sha256": card_ffboot_sha256,
        "expanded_image_sha256": expanded_sha256,
        "limit": limit,
        "mode": mode,
        "board": board_type,
        "quantum": getattr(board, "quantum", None) if hasattr(board, "quantum") else quantum,
        "clock": list(clock) if clock is not None else [1, 1],
        "instructions_per_tick": list(clock) if clock is not None else [1, 1],
        "no_led": no_led,
        "led_monitor": led_enabled,
        "progress_every": progress_every,
        "threads": threads,
        "thread_count": len(threads),
        "mode_note": (
            "The board's declared loader handoff block is r1=0x900000; "
            "the real camera's loader passes r1=0xf6e0 and a different boot block."
            if mode == "route"
            else None
        ),
        "chunk_size": chunk,
        "emu_patches": [
            {"address": hex(a), "stock": hex(s), "new": hex(n)}
            for a, s, n in emu_patches
        ],
        "handoff_block": handoff_block_info,
        "handoff_address": hex(handoff_address) if mode == "route" else None,
        "handoff_size": hex(handoff_size) if mode == "route" else None,
        "handoff_sha256": handoff_block_info["sha256"] if handoff_block_info else None,
        "handoff_non_zero_words": handoff_block_info["non_zero_words"] if handoff_block_info else None,
        "park_cores": unique_park_cores,
        "harness_inputs": harness_inputs_data,
        "start_registers": start_registers,
        "written_ranges": [[hex(s), hex(e)] for s, e in written_ranges],
        "written_ranges_raw": [[s, e] for s, e in written_ranges],
        "stop_reason": stop_reason,
        "failure": failure_text,
        "failure_details": board.failure if board.failure else ({"message": failure_text} if failure_text else None),
        "total_instructions": final_insns,
        "per_core_pc": final_pcs,
        "final_pcs": final_pcs,
        "final_masks": [hex(m) for m in final_masks] if led_enabled else "not applicable",
        "final_decoded_masks": final_decoded if led_enabled else "not applicable",
        "final_decoded_str": final_decoded_str if led_enabled else "no LED monitor",
        "ui_mode": final_ui_hex,
        "ui_mode_at_stop": final_ui_hex,
        "ui_mode_trace": ui_mode_trace,
        "ui_mode_trace_raw": ui_mode_trace_raw,
        "trap_details": trap_details,
        "history": history,
    }

    # Write result.json
    out_path.mkdir(parents=True, exist_ok=False)
    with open(out_path / "result.json", "w", encoding="utf-8") as f:
        json.dump(result_data, f, indent=2)

    # Print human summary to stdout
    print("\n" + "=" * 60)
    print("SD-Boot SD Card Emulation Summary")
    print("=" * 60)
    print(f"SD Card Path:           {card_path}")
    print(f"ffboot SHA-256:      {card_ffboot_sha256}")
    print(f"Board:               {board_type}")
    if hasattr(board, "quantum"):
        print(f"Quantum:             {board.quantum}")
    if clock is not None:
        print(f"Clock:               {clock[0]},{clock[1]} instructions per timer tick")
    else:
        print("Clock:               (default 1,1; no --clock specified)")
    print(f"Mode:                {mode}")
    if handoff_block_info:
        print(f"Handoff Block:       {handoff_block_info['address']} ({handoff_block_info['size']}), SHA-256: {handoff_block_info['sha256']}")
        print(f"Handoff Non-Zero:    {len(handoff_block_info['non_zero_words'])} words")
        for nz in handoff_block_info["non_zero_words"]:
            print(f"  +{nz['offset']}: {nz['value']}")
    if harness_inputs_data:
        print("Harness Inputs:")
        for hi in harness_inputs_data:
            if hi.get("type") == "park_core" or "core" in hi:
                print(f"  park core {hi['core']} at {hi['pc']} (previous {hi['previous_pc']})")
                print("    (Note: LED monitor does not run on a parked core (masks are still read from memory))")
            elif hi.get("type") == "quantum":
                print(f"  scheduling quantum {hi['quantum']}")
            elif hi.get("type") == "clock":
                print(f"  execution clock {hi['clock']} instructions per timer tick")
            elif hi.get("type") == "board":
                print(f"  board kind={hi['kind']} args={hi['constructor_args']}")
            elif "offset" in hi:
                print(f"  handoff +{hi['offset']} {hi['old_value']} -> {hi['new_value']}")
    if unique_park_cores:
        print(f"Parked Cores:        {unique_park_cores} (Note: LED monitor does not run on a parked core (masks are still read from memory))")
    print(f"Total Instructions:  {final_insns:,}")
    print(f"Stop Reason:         {stop_reason}")
    if failure_text:
        print(f"Refusal/Failure:     {failure_text}")
    if final_pcs:
        print(f"Per-Core PCs:        {', '.join(f'core{i}={pc}' for i, pc in enumerate(final_pcs))}")
    if led_enabled:
        print(f"Final Masks Decoded: {final_decoded_str}")
        print(f"Final Masks (Hex):   {[hex(m) for m in final_masks]}")
    else:
        print("Final Masks:         not applicable (no LED monitor)")
    print(f"UI Mode at Stop:     {final_ui_hex if final_ui_hex is not None else 'N/A'}")

    if threads:
        state_counts: dict[str, int] = {}
        for t in threads:
            st_name = t.get("state_name", str(t.get("state")))
            state_counts[st_name] = state_counts.get(st_name, 0) + 1
        summary_str = ", ".join(f"{cnt} {st}" for st, cnt in sorted(state_counts.items()))
        print(f"Thread Census:       {len(threads)} threads ({summary_str})")
        for t in threads:
            w_str = ""
            if t.get("wait_object"):
                wo = t["wait_object"]
                if isinstance(wo, dict) and "name" in wo and wo["name"]:
                    w_str = f" [waiting on {wo.get('type', 'obj')} '{wo['name']}']"
                elif isinstance(wo, dict) and "address" in wo:
                    w_str = f" [waiting on {wo['address']}]"
                else:
                    w_str = f" [waiting on {wo}]"
            print(f"  - [{t['id']}] {t['name']!r} ({t.get('state_name', t.get('state'))}){w_str}")
    else:
        print("Thread Census:       none detected / ThreadX not initialized")

    if trap_details:
        print("\n--- Exception Trap Details ---")
        print(f"Faulting PC:         {trap_details['faulting_pc']}")
        print(f"Faulting Mode:       {trap_details['faulting_mode_name']} ({trap_details['faulting_mode']})")
        print(f"SPSR:                {trap_details['spsr']}")
        print(f"Frame Pointer (r6):  {trap_details['frame_pointer']}")
        print(f"IFAR / IFSR:         {trap_details['cp15_aborts']['ifar']} / {trap_details['cp15_aborts']['ifsr']}")
        print(f"DFAR / DFSR:         {trap_details['cp15_aborts']['dfar']} / {trap_details['cp15_aborts']['dfsr']}")
        if trap_details["banked_registers"]:
            print(f"Banked Registers:    {trap_details['banked_registers']}")
        print("Threads per core:")
        for t in trap_details["current_threads"]:
            print(f"  Core {t['core']}: TCB={t['tcb_pointer']} ID={t['id_word']} Name={t['name']}")
    elif board.failure:
        print(f"\nFailure Message:     {board.failure}")

    print("=" * 60)
    if export_sd_image is not None:
        result_data["sd_card_export"] = sd_card_image.export(board, export_sd_image)
        print(f"SD slot 1 SD card exported to {export_sd_image}")
    return result_data


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Emulate SD card image in X-T3 emulator and report probe masks."
    )
    parser.add_argument(
        "card_dir",
        metavar="CARD_DIR",
        type=Path,
        help="Path to SD card directory (containing ffboot.bin) or ffboot.bin file",
    )
    parser.add_argument(
        "--limit",
        type=int,
        required=True,
        help="Instruction limit (e.g. 60000000)",
    )
    parser.add_argument(
        "--out",
        dest="out_dir",
        type=Path,
        required=True,
        help="Output directory (must not already exist)",
    )
    parser.add_argument(
        "--mode",
        choices=["route", "rom"],
        default=None,
        help="Start mode: route (the default for a packed card) or rom (the boot ROM reads the card; "
        "the only start of a flash-loader card and the default for one)",
    )
    parser.add_argument(
        "--chunk",
        type=int,
        default=5_000_000,
        help="Chunk size in instructions between status checks (default: 5000000)",
    )
    parser.add_argument(
        "--emu-patch",
        dest="emu_patches",
        action="append",
        nargs="+",
        default=[],
        help="Emulator-only word patch ADDR:STOCKWORD:NEWWORD",
    )
    parser.add_argument(
        "--handoff-word",
        dest="handoff_words",
        action="append",
        nargs="+",
        default=[],
        help="Override 32-bit word in loader handoff block OFFSET=VALUE (route mode only)",
    )
    parser.add_argument(
        "--park-core",
        dest="park_cores",
        action="append",
        type=int,
        default=[],
        help="Park core N (1..3) in idle loop 0x11474e8 for emulator fairness (repeatable)",
    )
    parser.add_argument(
        "--board",
        dest="board_type",
        choices=["discovery", "strict"],
        default="discovery",
        help="Board execution kind: discovery (default) or strict",
    )
    parser.add_argument(
        "--quantum",
        type=int,
        default=None,
        help="Scheduling quantum in instructions per core step (default: board default, e.g. 1000)",
    )
    parser.add_argument(
        "--clock",
        type=str,
        default=None,
        help="Instructions per timer tick ratio NUM,DEN (e.g. 24,1)",
    )
    parser.add_argument(
        "--no-led",
        action="store_true",
        help="Skip LED-probe mask decoding (for production images without LED monitor)",
    )
    parser.add_argument(
        "--progress-every",
        type=int,
        default=None,
        help="Print progress every N instructions (e.g. 50000000)",
    )

    parser.add_argument(
        "--sd-image",
        type=Path,
        default=None,
        help="Raw SD card image from an earlier run to insert in slot 1 (strict board)",
    )
    parser.add_argument(
        "--export-sd-image",
        type=Path,
        default=None,
        help="New raw image file that receives slot 1's SD card at the end of the run",
    )

    args = parser.parse_args()

    # Flatten emu_patches list of lists
    flat_patches = [item for sublist in args.emu_patches for item in sublist]
    parsed_patches = [parse_emu_patch(p) for p in flat_patches]

    flat_handoff_words = [item for sublist in args.handoff_words for item in sublist]
    parsed_handoff_words = [parse_handoff_word(w) for w in flat_handoff_words]

    clock_ratio = parse_clock_ratio(args.clock) if args.clock else None

    try:
        emulate_sd_card(
            card_dir=args.card_dir,
            limit=args.limit,
            out_dir=args.out_dir,
            mode=args.mode or start_mode_for(args.card_dir),
            chunk=args.chunk,
            emu_patches=parsed_patches,
            handoff_words=parsed_handoff_words,
            park_cores=args.park_cores,
            board_type=args.board_type,
            quantum=args.quantum,
            clock=clock_ratio,
            no_led=args.no_led,
            progress_every=args.progress_every,
            sd_image=args.sd_image,
            export_sd_image=args.export_sd_image,
        )
    except FileExistsError as err:
        print(f"Error: {err}", file=sys.stderr)
        sys.exit(1)
    except Exception as err:
        print(f"Emulation failed: {err}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
