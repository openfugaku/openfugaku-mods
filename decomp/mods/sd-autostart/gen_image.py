#!/usr/bin/env python3
"""Generate sd_autostart_image.c from the target's checked block builder.

The target names the checked firmware. The generator refuses a target whose
SD autostart facts are missing or whose update does not match the target hash.
The block builder verifies the stock block before this script emits the CRC32
of the stock, patched and uninstalled blocks and the stub bytes.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[3]

from tools import firmware_registry as registry  # noqa: E402
from tools.sd_boot import xp4_sd_autostart, xpp_sd_autostart  # noqa: E402
from tools import stock_facts

# Everything the generated file depends on besides the firmware: the block builder and the code it
# runs, the stub's sources and linker script, the compile and link recipes, the toolchain choice,
# and the card layout the stub's configuration is checked against.
READ_BY_BUILD = (
    'tools/firmware_registry.py',
    'tools/sd_boot/xp4_sd_autostart.py',
    'tools/sd_boot/xp4_flash_loader.py',
    'tools/sd_boot/xp4_flash_loader_build.py',
    'tools/sd_boot/xp4_mods.py',
    'decomp/tools/mod_ninja_compile.py',
    'decomp/tools/mod_ninja_link.py',
    'decomp/tools/build_toolchain.py',
    'firmware/x-processor-4/sd-autostart/sd_autostart.c',
    'firmware/x-processor-4/sd-autostart/sd_autostart_card.h',
    'firmware/x-processor-4/sd-autostart/sd_autostart_entry.c',
    'firmware/x-processor-4/sd-autostart/sd_autostart.ld',
    'fujimod/crates/recovery/assets/sd-boot-v1-xp4-loader.generated.json',
)

XPP_READ_BY_BUILD = (
    'tools/firmware_registry.py',
    'tools/firmware_bytes.py',
    'tools/sd_boot/xpp_sd_autostart.py',
    'tools/sd_boot/xpp_flash_loader.py',
    'tools/sd_boot/xpp_sd_boot_v2_loader.py',
    'tools/sd_boot/xpp_segment_loader.py',
    'decomp/tools/mod_ninja_compile.py',
    'decomp/tools/mod_ninja_link.py',
    'toolchains/arm_gnu.py',
    'firmware/x-processor-pro/sd-autostart/sd_autostart.c',
    'firmware/x-processor-pro/sd-autostart/sd_autostart_entry.c',
    'firmware/x-processor-pro/sd-autostart/copy_loop_entry.S',
    'firmware/x-processor-pro/sd-autostart/sd_autostart.ld',
)


def relative(path):
    """Repository-relative name; symbolic links to large inputs are not followed."""
    try:
        return str(Path(os.path.abspath(path)).relative_to(ROOT))
    except ValueError:
        return None


def hex_bytes(data):
    return "\n".join("    " + " ".join(f"0x{byte:02x}," for byte in data[index:index + 16])
                     for index in range(0, len(data), 16))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--inputs", required=True, type=Path)
    args = parser.parse_args()

    try:
        target = json.loads(args.target.read_text())
        firmware_id = target["firmware"]
        entry = registry.load(firmware_id)
        if target.get("firmware_sha256") != entry["source"]["sha256"]:
            raise ValueError(f"{firmware_id}: target hash differs from the registry")
        is_xpp = target.get("backend") == "xpp"
        builder = xpp_sd_autostart if is_xpp else xp4_sd_autostart
        facts = builder.load_facts(firmware_id)
    except (KeyError, FileNotFoundError, ValueError) as error:
        print(json.dumps({"kind": "target-input", "message": str(error)}), file=sys.stderr)
        return 78

    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="sd-autostart-", dir=args.out) as temporary:
        blocks = builder.build_blocks(firmware_id, root=Path(temporary))
    spec = facts["block"]
    number = xp4_sd_autostart.num
    stub = blocks.stub if is_xpp else blocks.stub.code
    redirect = number(spec['redirect_offset'])
    stub_base = number(spec['stub_offset']) & ~0xfff
    stub_span = 0x2000 if is_xpp else 0x1000
    is_copy_loop = is_xpp and xpp_sd_autostart.copy_loop(facts)
    masked = bytearray(blocks.patched)
    masked[stub_base:stub_base + 0x1000] = b'\xff' * 0x1000
    if is_copy_loop:
        if (redirect >= 0x1000 or blocks.uninstalled[:0x1000] != blocks.patched[:0x1000]
                or number(spec['stub_offset']) != stub_base
                or blocks.uninstalled[stub_base + 4:stub_base + stub_span]
                != blocks.patched[stub_base + 4:stub_base + stub_span]
                or len(stub) > stub_span):
            raise ValueError("the images do not fit the copy-loop installer's stub layout")
    elif (redirect >= 0x1000 or blocks.uninstalled[:0x1000] != blocks.stock[:0x1000]
            or blocks.uninstalled[stub_base:stub_base + stub_span] != blocks.patched[stub_base:stub_base + stub_span]
            or number(spec['stub_offset']) - stub_base + len(stub) > stub_span):
        raise ValueError("the images do not fit the installer's stub layout")
    if not is_xpp:
        # sd_autostart_card.c reads ffinit.bin's words and the end of the stub's prefix in one 4 KiB piece.
        config, prefix = xp4_sd_autostart.ffinit_config_offset(), number(facts['card']['ffinit_prefix_bytes'])
        if config & 3 or (config & 0xfff) + 12 > 0x1000 or prefix > (config & ~0xfff) + 0x1000:
            raise ValueError("ffinit.bin's configuration words do not fit one 4 KiB piece")
    # Stubs earlier installers wrote on this body (the X-T20's v1 to v8); a body without any
    # leaves the table zero, which the installer skips.
    legacy = [spec[f"v{version}_crc32"] for version in range(1, 9) if f"v{version}_crc32" in spec]
    if legacy and len(legacy) not in (7, 8):
        raise ValueError("legacy autostart CRCs must list v1 through v7 or v8")
    xpp_extra = []
    if is_xpp and legacy:
        xpp_extra.append("    .legacy = {")
        for crc in legacy:
            second = crc.get('stub_second_subsector')
            second_field = f"0x{second}u" if second else "0u"
            xpp_extra.append(
                f"        {{0x{crc['stub_subsector']}u, 0x{crc['uninstalled']}u, "
                f"0x{crc['patched']}u, {second_field}}},"
            )
        xpp_extra.append("    },")
    if is_copy_loop:
        stock0_stub = blocks.stock[:0x1000] + blocks.patched[0x1000:]
        stock0_removed = blocks.stock[:0x1000] + blocks.uninstalled[0x1000:]
        xpp_extra.extend((
            f"    .stubEntryWord = {struct.unpack_from('<I', blocks.patched, stub_base)[0]:#010x}u,",
            f"    .removedEntryWord = {struct.unpack_from('<I', blocks.uninstalled, stub_base)[0]:#010x}u,",
            f"    .stubSubRemovedCrc = {zlib.crc32(blocks.uninstalled[stub_base:stub_base + 0x1000]):#010x}u,",
            f"    .stock0StubCrc = {zlib.crc32(stock0_stub):#010x}u,",
            f"    .stock0RemovedStubCrc = {zlib.crc32(stock0_removed):#010x}u,",
        ))
    if is_xpp and 'legacy_redirect' in spec:
        lr = spec['legacy_redirect']
        lr_off = number(lr['offset'])
        lr_stock = number(lr['stock_word'])
        lr_patched = number(lr['patched_word'])
        if struct.unpack_from('<I', blocks.stock, lr_off)[0] != lr_stock:
            raise ValueError("legacy_redirect stock_word does not match block 0")
        sub0_legacy = bytearray(blocks.stock[:0x1000])
        struct.pack_into('<I', sub0_legacy, lr_off, lr_patched)
        xpp_extra.extend((
            f"    .legacyRedirectOffset = {lr_off:#x}u,",
            f"    .legacyStockWord = {lr_stock:#010x}u,",
            f"    .legacyPatchedWord = {lr_patched:#010x}u,",
            f"    .sub0LegacyPatchedCrc = {zlib.crc32(sub0_legacy):#010x}u,",
        ))
    lines = [
        "/* Generated by gen_image.py; do not edit. */",
        '#include "sd_autostart.h"',
        "",
        # The installer reads the X-Processor 4 stub's configuration words in place.
        "static const unsigned char stub[] = {" if is_xpp else
        "static const unsigned char stub[] __attribute__((aligned(4))) = {",
        hex_bytes(stub),
        "};",
        "",
        "const struct SdAutostart_Image SdAutostart_image = {",
        f"    {len(blocks.stock):#x}, {zlib.crc32(blocks.stock):#010x}u, {zlib.crc32(blocks.patched):#010x}u,",
        f"    {zlib.crc32(blocks.uninstalled):#010x}u, {redirect:#x},",
        f"    {struct.unpack_from('<I', blocks.stock, redirect)[0]:#010x}u, "
        f"{struct.unpack_from('<I', blocks.patched, redirect)[0]:#010x}u,",
        f"    {number(spec['stub_offset']):#x}, {len(stub)}, 0x1000,",
        f"    {zlib.crc32(blocks.stock[:0x1000]):#010x}u, {zlib.crc32(blocks.patched[:0x1000]):#010x}u,",
        f"    {zlib.crc32(blocks.stock[stub_base:stub_base + 0x1000]):#010x}u, "
        f"{zlib.crc32(blocks.patched[stub_base:stub_base + 0x1000]):#010x}u, stub,",
        f"    {stub_base + 0x1000:#x},",
        f"    {zlib.crc32(blocks.stock[stub_base + 0x1000:stub_base + 0x2000]):#010x}u, "
        f"{zlib.crc32(blocks.patched[stub_base + 0x1000:stub_base + 0x2000]):#010x}u,",
        f"    {zlib.crc32(masked):#010x}u,",
        *xpp_extra,
        *([] if is_xpp else [f"    .stubConfig = {blocks.stub.config_offset:#x},"]),
        "};",
        "",
    ]
    if is_xpp:
        lines.extend((
            "const unsigned char SdAutostart_stockSector[0x1000] = {",
            hex_bytes(blocks.stock[:0x1000]),
            "};",
            "",
        ))
    (args.out / "sd_autostart_image.c").write_text("\n".join(lines))

    inputs = {}
    read_by_build = XPP_READ_BY_BUILD if is_xpp else READ_BY_BUILD
    variant_inputs = (
        (stock_facts.firmware_file(entry, "update-load-map.json"),)
        if is_xpp else ()
    )
    for path in (registry.source_path(entry), stock_facts.firmware_file(entry, xp4_sd_autostart.FACTS_NAME),
                 stock_facts.firmware_file(entry, "flash-loader.json"), *variant_inputs,
                 *(ROOT / name for name in read_by_build)):
        name = relative(path)
        if name is None:
            raise ValueError(f"input is outside the repository: {path}")
        inputs[name] = sha256(Path(path).read_bytes()).hexdigest()
    args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + "\n")
    print(f"wrote sd_autostart_image.c ({len(stub)} stub bytes) to {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
