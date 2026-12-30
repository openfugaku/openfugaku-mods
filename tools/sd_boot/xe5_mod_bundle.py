"""Pack and validate a version 3 X-E5 SD card runtime bundle.

The file is a header of one 512-byte sector, the image without a run of zero
bytes, and the hook word table. The image must lie in the target's load window
(`mod_load_window_first` to `mod_load_window_end` of the build's target), the
window the resident loader checks. The header names the run; the loader reads the
bytes around it into memory it has checked to be zero. The run starts and ends
on a multiple of 512 bytes in the image, so each stored part starts on a sector
of the file and at an address of the same alignment, and stock's file read can
move whole sectors to their place.

Header bytes 72..75 name the offset of the image's `x70mod_rollback_ready` (0
when it has none): the function the loader's guard calls before it puts the
hook words back (lib/xe5-card-bundle FM_Xe5Bundle_watch). Older bundles carry 0
there and are taken back without being asked.

The load window lies in stock's page-table pool, which stock hands out from the
bottom, and the loader's guard takes its threshold from the image's first pool
page. So an image is packed only at its top placement: the address that ends it,
rounded up to the 16 KiB arena alignment, at the window's end. `pack` refuses
any other address unless `allow_low` (`--allow-low`, for tests and probes that
want a low image) is given. AArch64 runtime images are not relocatable, so the
build itself must be at that address: `tools/sd_boot/xe5_card_build.py` builds,
rebuilds at the top and packs in one command. `--top-region BUILD` prints the
region (`ADDRESS:SIZE`) that ends a build's image at the window's end.
"""

import argparse
from dataclasses import dataclass
from hashlib import sha256
import json
from pathlib import Path
import re
from struct import Struct
from zlib import crc32

from decomp.tools.mod_aarch64 import branch

MAGIC = b"XE5M"
VERSION = 3
SECTOR = 512
HEADER = Struct(f"<4sIQIIII32sIIII{SECTOR - 80}x")
WORD = Struct("<QII")
LATE_HOOK = Struct("<QQII")
# The word table checksum starts over the header from here: the INIT fields, the zero run, the padding.
CHECKED_FROM = 32
INIT = Struct("<8I")
SUBSCRIBER = Struct("<3QI4x")
BOOT_EVENTS = ("FM_BootSettings", "FM_BootScreenOn", "FM_BootBackground")
CARD_INIT_ENTRY = "x70mod_run_inits"
# The runtime contract's drain (lib/runtime_aarch64.S): nonzero once the image may be taken back.
READY_ENTRY = "x70mod_rollback_ready"
# AArch64 arenas are 16 KiB aligned (decomp/tools/mod_aarch64.py place()).
ARENA_ALIGN = 0x4000
# The resident loader reuses sector padding after retaining the first 128 bytes
# of its workspace of seven sectors (lib/xe5-card-bundle FM_XE5_WORKSPACE_SIZE).
MAX_WORDS = (7 * SECTOR - 128) // WORD.size
# The bound of the loaders with a workspace of three sectors: they refuse a
# bundle with more records at the header check and the camera runs stock.
FIRST_MAX_WORDS = (3 * SECTOR - 128) // WORD.size
TARGETS = Path(__file__).resolve().parents[2] / "decomp" / "mods" / "targets"
DEFAULT_TARGET = "xe5-112"
# Where the resident SD card loader opens the bundle (A:\\FFDB\\XE5MOD.BIN), as a path on the SD card,
# and the loader itself, as a mod named by directory. The staged loader installs from the copy that
# FujiMod's SD boot v2 loader (FUJIMOD.BIN) stages in DRAM; the pinned FujiMod must have that stage
# (FujiMod #1847): with an older pin the camera starts stock.
CARD_PATH = "FFDB/XE5MOD.BIN"
LOADER = "tools/sd_boot/xe5_card_loader_staged"


@dataclass(frozen=True)
class HookWord:
    site: int
    old_word: int
    new_word: int


@dataclass(frozen=True)
class Window:
    """Where an image may lie: from `first` (a page) up to `end`, exclusive."""
    first: int
    end: int


def load_window(target: str = DEFAULT_TARGET) -> Window:
    """The target's load window (its mod_load_window_first and mod_load_window_end)."""
    if Path(target).name != target or target in ("", ".", ".."):
        raise ValueError("Target must be a target name")
    fields = json.loads((TARGETS / f"{target}.json").read_text(encoding="utf-8"))
    try:
        window = Window(_number(fields["mod_load_window_first"]), _number(fields["mod_load_window_end"]))
    except KeyError as missing:
        raise ValueError(f"Target {target} declares no load window ({missing.args[0]})") from None
    if window.first % 4096 or window.end <= window.first:
        raise ValueError(f"Target {target} declares an invalid load window")
    return window


def delivers(target: str) -> bool:
    """Whether the target's mods reach the camera as an SD card bundle: it declares a load window."""
    path = TARGETS / f"{target}.json"
    return path.is_file() and "mod_load_window_first" in json.loads(path.read_text(encoding="utf-8"))


@dataclass(frozen=True)
class Bundle:
    load_address: int
    image: bytes
    words: tuple[HookWord, ...]
    init: tuple[int, ...]
    ready: int = 0
    deferred: tuple[HookWord, ...] = ()


def _number(value: int | str) -> int:
    if isinstance(value, str):
        return int(value, 0)
    if type(value) is not int:
        raise ValueError("Manifest numeric fields must be integers or integer strings")
    return value


def _validate_sizes(load_address: int, image_size: int, word_count: int, window: Window) -> None:
    if not window.first <= load_address < window.end or load_address % 4096:
        raise ValueError(f"Load address must be a page in the load window {window.first:#x}..{window.end:#x}")
    if not 0 < image_size <= window.end - load_address:
        raise ValueError(f"Image size must be between 1 and {window.end - load_address:#x} bytes "
                         f"(the load window ends at {window.end:#x})")
    if word_count > MAX_WORDS:
        raise ValueError(f"Word count exceeds {MAX_WORDS}")


def _zero_run(image: bytes) -> tuple[int, int]:
    """Offset and size of the first longest run of zero bytes between sector multiples.

    A run that reaches the end of the image ends there. An empty run sits at the end.
    """
    offset, size = len(image), 0
    for run in re.finditer(rb"\0+", image):
        start = -(-run.start() // SECTOR) * SECTOR
        end = run.end() if run.end() == len(image) else run.end() // SECTOR * SECTOR
        if end - start > size:
            offset, size = start, end - start
    return offset, size


def _validate_addresses(load_address: int, words: tuple[HookWord, ...]) -> None:
    if not 0 <= load_address < 1 << 64 or load_address % 4:
        raise ValueError("Load address must be an aligned unsigned 64-bit address")
    sites = set()
    for word in words:
        if not 0 <= word.site < 1 << 64 or word.site % 4:
            raise ValueError("Hook site must be an aligned unsigned 64-bit address")
        if word.site in sites:
            raise ValueError(f"Duplicate hook site {word.site:#x}")
        if not (0 <= word.old_word < 1 << 32 and 0 <= word.new_word < 1 << 32):
            raise ValueError(f"Hook words at {word.site:#x} must be unsigned 32-bit values")
        if word.old_word == word.new_word:
            raise ValueError(f"Old and new hook words are equal at {word.site:#x}")
        sites.add(word.site)


def _validate_init(init: tuple[int, ...], base: int, image: bytes) -> None:
    runner, code_size, *ranges = init
    if not 0 < runner <= code_size - 4 or runner % 4 or code_size > len(image):
        raise ValueError("Invalid card INIT entry or instruction bound")
    for phase, (offset, count) in enumerate(zip(ranges[::2], ranges[1::2]), 1):
        if not offset and not count:
            continue
        if not count or offset < code_size or offset % 8 or offset + count * SUBSCRIBER.size > len(image):
            raise ValueError("Invalid card INIT subscriber range")
        for index in range(count):
            handler, counter, label, slot = SUBSCRIBER.unpack_from(image, offset + index * SUBSCRIBER.size)
            if (handler % 4 or not base <= handler <= base + code_size - 4
                    or counter % 4 or not base + code_size <= counter <= base + len(image) - 4
                    or not base <= label < base + len(image) or slot != phase):
                raise ValueError("Invalid card INIT subscriber")


def _validate_ready(ready: int, init: tuple[int, ...]) -> None:
    if ready and (ready % 4 or not 0 < ready <= init[1] - 4):
        raise ValueError("The ready function must lie in the image's code")


def _ready_offset(manifest: dict, base: int, init: tuple[int, ...]) -> int:
    """The offset of the image's ready function, 0 when the image has none."""
    found = [symbol for symbol in manifest.get("symbols", ())
             if symbol["name"] == READY_ENTRY and symbol["section"] == ".text" and symbol["type"] == "STT_FUNC"]
    if len(found) > 1:
        raise ValueError(f"Expected at most one {READY_ENTRY}")
    if not found:
        return 0
    ready = _number(found[0]["address"]) - base
    if not ready:
        raise ValueError("The ready function must lie in the image's code, after its start")
    _validate_ready(ready, init)
    return ready


def top_placement(image_size: int, window: Window) -> tuple[int, int]:
    """The region that ends an image of `image_size` bytes at the window's end: the size rounded up
    to the arena alignment, the address below the window's end by that much."""
    size = -(-image_size // ARENA_ALIGN) * ARENA_ALIGN
    address = window.end - size
    if window.end % ARENA_ALIGN or address < window.first:
        raise ValueError(f"An image of {size:#x} bytes does not fit the load window")
    return address, size


def top_region(manifest_path_or_dir: str | Path) -> tuple[int, int]:
    """The region that ends a build's image at its target's window end (top_placement)."""
    path = Path(manifest_path_or_dir)
    if path.is_dir():
        path /= "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    regions = manifest["regions"]
    if len(regions) != 1:
        raise ValueError("A bundle requires exactly one image region")
    return top_placement(_number(regions[0]["size"]), load_window(manifest["target"]))


def _pack_init(manifest: dict, base: int, image: bytes) -> bytes:
    functions = [symbol for symbol in manifest.get("symbols", ())
                 if symbol["section"] == ".text" and symbol["type"] == "STT_FUNC"]
    runners = [symbol for symbol in functions if symbol["name"] == CARD_INIT_ENTRY]
    if len(runners) != 1:
        raise ValueError(f"Expected one linked card INIT entry {CARD_INIT_ENTRY}")
    inits = manifest.get("inits")
    if not isinstance(inits, list):
        raise ValueError("Missing card INIT subscriber table")
    # The AArch64 linker places .text first. Local handlers can extend past
    # every named function in the manifest, especially with repeated names.
    text = [section for section in manifest.get("immutable", ()) if _number(section["address"]) == base]
    if len(text) != 1:
        raise ValueError("Expected one linked code section at the load address")
    code_size = _number(text[0]["size"])
    if not 0 < code_size <= len(image) or sha256(image[:code_size]).hexdigest() != text[0]["sha256"]:
        raise ValueError("Linked code section differs from runtime image")
    ranges = []
    cursor = 0
    for event in BOOT_EVENTS:
        offset, count = 0, 0
        while cursor < len(inits) and inits[cursor]["event"] == event:
            row = inits[cursor]
            record = _number(row["subscriber"]) - base
            if not count:
                offset = record
            phase = BOOT_EVENTS.index(event) + 1
            if (record != offset + count * SUBSCRIBER.size
                    or not 0 <= record <= len(image) - SUBSCRIBER.size
                    or SUBSCRIBER.unpack_from(image, record)[0] != _number(row["address"])
                    or row["stage"] != ("early", "late", "overlays")[phase - 1]
                    or row["phase"] != ("startup", "main", "overlays")[phase - 1]):
                raise ValueError("Card INIT subscriber differs from linked image or phase")
            count += 1
            cursor += 1
        ranges.extend((offset, count))
    if cursor != len(inits):
        raise ValueError("Unexpected order or event in card INIT subscriber table")
    init = (_number(runners[0]["address"]) - base, code_size, *ranges)
    _validate_init(init, base, image)
    return INIT.pack(*init)


def _deferred_words(manifest: dict, base: int, image: bytes, code_size: int) -> tuple[HookWord, ...]:
    """Use the same linked FM_LateHook arrays the runtime installs after startup."""
    words = []
    for symbol in manifest["symbols"]:
        if not symbol["name"].startswith("FM_LateHook_deferred_"):
            continue
        start = _number(symbol["address"]) - base
        size = _number(symbol["size"])
        if (symbol["type"] != "STT_OBJECT" or symbol["section"] != ".rodata"
                or start < code_size or start % 8 or size <= 0 or size % LATE_HOOK.size
                or start + size > len(image)):
            raise ValueError("Invalid deferred hook array")
        for site, target, old, link in LATE_HOOK.iter_unpack(image[start:start + size]):
            if link not in (0, 1) or not base <= target <= base + code_size - 4:
                raise ValueError("Invalid deferred hook target or link")
            words.append(HookWord(site, old, branch(site, target, link=bool(link))))
    return tuple(words)


def pack(manifest_path_or_dir: str | Path, *, allow_low: bool = False) -> bytes:
    """Encode a single-region runtime image and its ordered checked hook words. The image must be
    at its top placement in the window (top_placement) unless `allow_low`."""
    path = Path(manifest_path_or_dir)
    if path.is_dir():
        path /= "manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    regions = manifest["regions"]
    if len(regions) != 1:
        raise ValueError("A bundle requires exactly one image region")
    region = regions[0]
    load_address = _number(region["address"])
    image_size = _number(region["size"])
    _validate_addresses(load_address, ())
    window = load_window(manifest["target"])
    _validate_sizes(load_address, image_size, len(manifest["words"]), window)
    top, _ = top_placement(image_size, window)
    if load_address != top and not allow_low:
        raise ValueError(f"Image at {load_address:#x} is not at the top of the load window: an image of "
                         f"{image_size:#x} bytes belongs at {top:#x} (build with --region "
                         f"{top:#x}:{window.end - top:#x}, or use tools/sd_boot/xe5_card_build.py); "
                         "pass --allow-low only for a test or probe that wants a low image")
    words = tuple(
        HookWord(_number(row["address"]), _number(row["old"]), _number(row["new"]))
        for row in manifest["words"]
    )
    _validate_addresses(load_address, words)
    filename = region["file"]
    if Path(filename).name != filename or filename in ("", ".", ".."):
        raise ValueError("Image file must be named relative to the manifest directory")
    with path.with_name(filename).open("rb") as stream:
        image = stream.read(image_size + 1)
    if len(image) != image_size:
        raise ValueError("Image size differs from the manifest")
    if sha256(image).hexdigest() != region["sha256"]:
        raise ValueError("Image SHA-256 differs from the manifest")

    init = _pack_init(manifest, load_address, image)
    ready = _ready_offset(manifest, load_address, INIT.unpack(init))
    deferred = _deferred_words(manifest, load_address, image, INIT.unpack(init)[1])
    records = words + deferred
    _validate_sizes(load_address, image_size, len(records), window)
    _validate_addresses(load_address, records)
    table = b"".join(WORD.pack(word.site, word.old_word, word.new_word) for word in records)
    zero_offset, zero_size = _zero_run(image)
    stored = image[:zero_offset] + image[zero_offset + zero_size:]
    front = (MAGIC, VERSION, load_address, image_size, crc32(stored), len(words))
    back = (init, zero_offset, zero_size, ready, len(deferred))
    checked = HEADER.pack(*front, 0, *back)[CHECKED_FROM:]
    return HEADER.pack(*front, crc32(table, crc32(checked)), *back) + stored + table


def unpack(data: bytes, target: str = DEFAULT_TARGET) -> Bundle:
    """Decode a complete bundle and validate its header, payloads, and hook words."""
    if len(data) < HEADER.size:
        raise ValueError("Truncated bundle header")
    (magic, version, load_address, image_size, image_crc, word_count, words_crc, init_bytes,
     zero_offset, zero_size, ready, deferred_count) = HEADER.unpack_from(data)
    if magic != MAGIC:
        raise ValueError("Invalid bundle magic")
    if version != VERSION:
        raise ValueError(f"Unsupported bundle version {version}")
    _validate_addresses(load_address, ())
    _validate_sizes(load_address, image_size, word_count + deferred_count, load_window(target))
    if zero_offset > image_size or zero_size > image_size - zero_offset:
        raise ValueError("Zero run lies outside the image")
    image_end = HEADER.size + image_size - zero_size
    expected_size = image_end + (word_count + deferred_count) * WORD.size
    if len(data) < expected_size:
        raise ValueError("Truncated bundle payload")
    if len(data) > expected_size:
        raise ValueError("Trailing bytes after bundle payload")
    stored, table = data[HEADER.size:image_end], data[image_end:]
    if crc32(stored) != image_crc:
        raise ValueError("Image CRC-32 mismatch")
    if crc32(table, crc32(data[CHECKED_FROM:HEADER.size])) != words_crc:
        raise ValueError("Word table CRC-32 mismatch")
    image = stored[:zero_offset] + bytes(zero_size) + stored[zero_offset:]
    words = tuple(HookWord(*fields) for fields in WORD.iter_unpack(table))
    _validate_addresses(load_address, words)
    init = INIT.unpack(init_bytes)
    _validate_init(init, load_address, image)
    _validate_ready(ready, init)
    return Bundle(load_address, image, words[:word_count], init, ready, words[word_count:])


def record_count(data: bytes) -> int:
    """The hook records of a packed bundle, immediate and deferred together."""
    fields = HEADER.unpack_from(data)
    return fields[5] + fields[11]


def loader_note(data: bytes) -> str | None:
    """What to tell whoever puts `data` on a card when only the 216-record loader takes it."""
    count = record_count(data)
    if count <= FIRST_MAX_WORDS:
        return None
    return (f"{count} hook records: more than {FIRST_MAX_WORDS}, so this bundle needs the resident loader "
            f"with the {MAX_WORDS}-record workspace; an older loader refuses it and the camera runs stock")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--top-region", action="store_true",
                        help="print the region ADDRESS:SIZE that ends the build's image at the window's end")
    parser.add_argument("--allow-low", action="store_true",
                        help="pack an image below its top placement (tests and probes only)")
    parser.add_argument("pack_dir", type=Path)
    parser.add_argument("output", type=Path, nargs="?")
    args = parser.parse_args()
    if not args.top_region and args.output is None:
        parser.error("an output file is required")
    try:
        if args.top_region:
            address, size = top_region(args.pack_dir)
            print(f"{address:#x}:{size:#x}")
            return
        data = pack(args.pack_dir, allow_low=args.allow_low)
        args.output.write_bytes(data)
        if note := loader_note(data):
            print(note)
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.exit(1, f"{parser.prog}: {exc}\n")


if __name__ == "__main__":
    main()
