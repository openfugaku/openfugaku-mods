"""Locate the still-only normal gain read.

The builder clears 0xf70 bytes and passes out + 4 to group 1. Its normal
path indexes a nine-column table, reads a configuration byte and keeps
the low eight bits. Other paths can use identical key sequences, so follow
the actual load at this call site. Never search for the keys in isolation.
"""


from decomp.tools.mod_aarch64 import direct_call_target
from decomp.tools.mod_xp5_imports import fingerprint, symbol

BUILDER = bytes.fromhex("fd7bbba9fd030091f35301a9f55b02a9f76303a9f40300aaf30301aa02ee815201008052")
TASK = bytes.fromhex("21423bd5df4303d5a20038d5421c40d383000058607862f821421bd5c0035fd6")
# Instruction shapes, lengths and call offsets. The builder's next helper
# is included in some ledgers. It starts immediately after the final branch.
BUILDERS = {
    "8bcff749c2907e1d7bba274b9bdaab32854e2c891918110f54ac5c76f97e1823": (0xb78, 0x564),
    "517b33f68f85c409e8f5fee957e5ccde94123d0ee21bbb813dd1bf35230a0d7d": (0xb6c, 0x55c),
}
GROUPS = {
    "d6cda9bb5f97685b230633c7e871877cebba3b8a1d32c18a9b104597bc1c731d": (0x211c, 0x618, 80, 0x965e),
    "feb7b38fed630c3d0cbcaf76005fe0b2ef89a7d64434e64dbd4657eac60672b0": (0x211c, 0x618, 80, 0x96e5),
    "48b000be7b8c69e542143b338a7f53775694ac0d42e0a165020fc13b143ad6e1": (0x1e3c, 0x714, 65, 0x9621),
    "4e58816f64d6625c334251e4253857d26d009058c9de39be4c9572869715f0d1": (0x1e7c, 0x754, 65, 0x9621),
}


def unique(image, pattern, label):
    addresses = list(image.patterns(pattern))
    if len(addresses) != 1:
        raise ValueError(f"expected one XP5 {label}, found {len(addresses)}")
    return addresses[0]


def match(image, start, profiles):
    for length in sorted({profile[0] for profile in profiles.values()}):
        profile = profiles.get(fingerprint(image.read(start, length)))
        if profile and profile[0] == length:
            return profile
    raise ValueError("unknown XP5 still processing shape")


def calls(image, base, size, offset, count, ordinal):
    target = direct_call_target(image.words(base + offset, 1)[0], base + offset)
    if target is None:
        raise ValueError("missing XP5 still processing call")
    sites = [4 * i for i, word in enumerate(image.words(base, size // 4))
             if direct_call_target(word, base + 4 * i) == target]
    if len(sites) != count or sites[ordinal - 1] != offset:
        raise ValueError("unexpected XP5 still processing call order")
    return target


def imports(image, facts):
    if image.arch != "aarch64":
        raise ValueError("XP5 development requires AArch64 firmware")
    builder = unique(image, BUILDER, "still builder")
    size, offset = match(image, builder, BUILDERS)
    group = calls(image, builder, size, offset, 1, 1)
    length, read, count, first = match(image, group, GROUPS)
    cfg = calls(image, group, length, read, count, 13)
    wrapper = image.read(cfg, 20)
    if (wrapper[:8] != bytes.fromhex("fd7bbfa9fd030091") or
            wrapper[12:] != bytes.fromhex("fd7bc1a8c0035fd6") or
            direct_call_target(image.words(cfg + 8, 1)[0], cfg + 8) is None):
        raise ValueError("unexpected XP5 configuration reader")
    # ADRP X1; ADD X1, X1, #lo12; LDR W0, [X1, X0, LSL #2].
    # The fingerprint retains the opcodes, registers and index scale.
    site = group + read
    page, add = image.instructions(site - 12, 8)
    keys = page.operands[1].imm + add.operands[2].imm
    if image.words(keys, 9) != tuple(range(first, first + 9)):
        raise ValueError("unexpected XP5 normal gain row")
    task = unique(image, TASK, "current task reader")
    rows = [
        symbol("processing_parameters_build", builder, image.read(builder, size),
               suffix=image.read(builder + size, 0x200)),
        symbol("still_nr_group1", group, image.read(group, length)),
        symbol("cfg_read", cfg, wrapper),
        symbol("still_nr_normal_keys", keys, image.read(keys, 36), kind="data"),
        symbol("tx_thread_identify", task, TASK, suffix=image.read(task + len(TASK), 8)),
    ]
    return {row["name"]: row for row in rows}
