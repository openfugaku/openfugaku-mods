"""Writer and field access for the FMBPATCH 2.0 boot patch container.

This module writes what
the builder and the host tests need; it does not know how runs are diffed or
which RAM is free on a camera.
"""

from dataclasses import dataclass
import struct

from tools.boot_patch import word_lz


MAGIC = b"FMBPATCH"
RESIDENT_MAGIC = b"FMBR"
FORMAT_MAJOR = 2
FORMAT_MINOR = 0
HEADER_SIZE = 128
FIRMWARE_ID_SIZE = 24
CHECK_ENTRY_SIZE = 12
RUN_ENTRY_SIZE = 20
GROUP_ENTRY_SIZE = 12
RESIDENT_HEADER_SIZE = 32
ISA_ARM32 = 1
# Header flag: the resident blob is stored packed (tools/boot_patch/word_lz.py).
FLAG_RESIDENT_PACKED = 1
RUN_EXECUTABLE = 1
RUN_OLD_CRC32 = 2
RUN_UNCHECKED = 4
RUN_ZERO = 8  # load-time runs only: zero the range, no bytes stored
RUN_CALL = 16  # resident runs only: call the address once the group is written
# The most stock bytes the patch keeps verbatim: one ARM instruction. Longer
# stock spans are kept only as address, length and CRC-32, so the file never
# carries a block of Fujifilm code.
STOCK_BYTES_VERBATIM = 4
STATE_FAILED = 0xFFFFFFFF
OUTCOME_OFFSET = RESIDENT_HEADER_SIZE
OUTCOME_MAGIC = 0x4354554F
OUTCOME_VERSION = 1
OUTCOME_GROUPS = 12
OUTCOME_SIZE = 64
# The resident image holds the header, the outcome record, then apply code.
RESIDENT_DATA_OFFSET = RESIDENT_HEADER_SIZE + OUTCOME_SIZE
GROUP_PENDING = 0
GROUP_APPLIED = 1
GROUP_FAILED = 2
FAILURE_NONE = 0
FAILURE_CHECK = 1
FAILURE_MEMORY = 2
FAILURE_RESIDENT = 3
FAILURE_ARGUMENT = 4
FAILURE_DIGEST = 5

HEADER_FIELDS = {
    "magic": 0x00,
    "format_major": 0x08,
    "format_minor": 0x0A,
    "header_size": 0x0C,
    "file_size": 0x10,
    "crc32": 0x14,
    "isa": 0x18,
    "flags": 0x1A,
    "firmware_id": 0x1C,
    "check_offset": 0x34,
    "check_count": 0x38,
    "immediate_offset": 0x3C,
    "immediate_count": 0x40,
    "resident_offset": 0x44,
    "resident_size": 0x48,
    "resident_address": 0x4C,
    "blob_offset": 0x50,
    "blob_size": 0x54,
    "boot_files_offset": 0x58,
    "boot_files_size": 0x5C,
    "boot_files_address": 0x60,
    "resident_stored_size": 0x64,
    "resident_literal_size": 0x68,
}


@dataclass(frozen=True)
class Check:
    """One RAM region stage 3 compares before writing anything."""

    address: int
    data: bytes


@dataclass(frozen=True)
class Run:
    """Old and new bytes at one RAM address."""

    address: int
    old: bytes
    new: bytes
    executable: bool = False
    # Reserved free RAM holds arbitrary power-on contents; its old bytes are
    # not compared before writing.
    unchecked: bool = False
    # A call run has no bytes: the resident apply calls its address once the
    # rest of its group is written.
    call: bool = False
    # Decoded resident runs may keep only the CRC of a long stock span.
    # In that case old is empty and this is compared with CRC32(actual RAM).
    old_crc32: int | None = None

    def matches_old(self, actual: bytes) -> bool:
        """Check observed old bytes, including a CRC-only decoded span."""
        actual = bytes(actual)
        if self.unchecked:
            return True
        if self.old_crc32 is not None:
            return len(actual) == len(self.new) and crc32(actual) == self.old_crc32
        return actual == self.old


@dataclass(frozen=True)
class Group:
    """Resident runs applied together at one trigger site."""

    runs: tuple[Run, ...]
    trigger_site: int


@dataclass(frozen=True)
class Patch:
    """A complete patch file before encoding."""

    firmware_id: str
    checks: tuple[Check, ...]
    immediate: tuple[Run, ...]
    groups: tuple[Group, ...]
    resident_address: int
    apply_code: bytes
    apply_entry: int = RESIDENT_DATA_OFFSET
    # The boot-file directory without its buffers (lib/boot-files), and the
    # address stage 3 copies it to before reading the files.
    boot_files: bytes = b""
    boot_files_address: int = 0
    # Store the resident blob packed; the loader decodes it into RAM. Only
    # loaders that decode in place (EXR II stage 3) take packed patches.
    pack_resident: bool = False


def crc32(data: bytes) -> int:
    """IEEE CRC32, the value zlib calls crc32."""
    import zlib

    return zlib.crc32(data) & 0xFFFFFFFF


def reseal(data: bytes) -> bytes:
    """Set file_size and crc32 after a caller edits bytes outside the header."""
    output = bytearray(data)
    struct.pack_into("<I", output, HEADER_FIELDS["file_size"], len(output))
    struct.pack_into(
        "<I", output, HEADER_FIELDS["crc32"], crc32(bytes(output[HEADER_SIZE:]))
    )
    return bytes(output)


def _align4(value: int) -> int:
    return (value + 3) & ~3


def _word(value: int, name: str) -> int:
    if not isinstance(value, int) or not 0 <= value <= 0xFFFFFFFF:
        raise ValueError(f"{name} does not fit a u32: {value!r}")
    return value


def _bytes(value: bytes, name: str) -> bytes:
    if not isinstance(value, (bytes, bytearray, memoryview)):
        raise TypeError(f"{name} must be bytes")
    return bytes(value)


def _append(blob: bytearray, data: bytes) -> int:
    offset = len(blob)
    blob.extend(data)
    return offset


def _append_like(blob: bytearray, data: bytes, address: int) -> int:
    """Append data at an offset with address's word alignment.

    The resident part starts word-aligned in RAM, so a run's blob bytes then
    share its RAM address's alignment and the apply checks and copies whole words.
    """
    blob.extend(bytes((address - len(blob)) % 4))
    return _append(blob, data)


def _firmware_field(identifier: str) -> bytes:
    try:
        encoded = identifier.encode("ascii")
    except UnicodeEncodeError as error:
        raise ValueError("firmware_id must be ASCII") from error
    if not encoded or len(encoded) >= FIRMWARE_ID_SIZE:
        raise ValueError("firmware_id must be 1 to 23 ASCII bytes")
    return encoded + b"\0" * (FIRMWARE_ID_SIZE - len(encoded))


def _refuse_stock_block(data: bytes, what: str) -> None:
    if len(data) > STOCK_BYTES_VERBATIM and any(data):
        raise ValueError(
            f"a {what} would keep {len(data)} stock bytes verbatim; "
            f"at most {STOCK_BYTES_VERBATIM} are allowed"
        )


def encode(patch: Patch) -> bytes:
    """Encode one patch with the documented 2.0 layout."""
    apply_code = _bytes(patch.apply_code, "apply_code")
    if not apply_code:
        raise ValueError("the resident part needs apply code")
    if patch.apply_entry < RESIDENT_DATA_OFFSET or patch.apply_entry % 4:
        raise ValueError("apply_entry must be 4-byte aligned code after the outcome record")
    if patch.apply_entry >= RESIDENT_DATA_OFFSET + len(apply_code):
        raise ValueError("apply_entry is outside the resident apply code")
    if len(patch.groups) > OUTCOME_GROUPS:
        raise ValueError(
            f"the resident outcome record holds at most {OUTCOME_GROUPS} groups"
        )

    file_blob = bytearray()
    check_table = bytearray()
    for check in patch.checks:
        data = _bytes(check.data, "check data")
        _refuse_stock_block(data, "check")
        check_table.extend(
            struct.pack(
                "<III",
                _word(check.address, "check address"),
                len(data),
                _append(file_blob, data),
            )
        )

    immediate_table = bytearray()
    for run in patch.immediate:
        old = _bytes(run.old, "run old bytes")
        new = _bytes(run.new, "run new bytes")
        if len(old) != len(new):
            raise ValueError("run old and new lengths differ")
        if run.call:
            raise ValueError("a call run must be resident")
        flags = RUN_EXECUTABLE if run.executable else 0
        if run.unchecked:
            old_offset = 0
            flags |= RUN_UNCHECKED
        else:
            _refuse_stock_block(old, "immediate run")
            old_offset = _append(file_blob, old)
        if run.unchecked and not any(new):
            new_offset = 0
            flags |= RUN_ZERO
        else:
            new_offset = _append(file_blob, new)
        immediate_table.extend(
            struct.pack(
                "<IIIII",
                _word(run.address, "run address"),
                len(old),
                old_offset,
                new_offset,
                flags,
            )
        )

    resident = bytearray(RESIDENT_DATA_OFFSET)
    resident.extend(apply_code)
    while len(resident) % 4:
        resident.append(0)

    groups = tuple(patch.groups)
    runs = tuple(run for group in groups for run in group.runs)

    group_offset = len(resident)
    resident.extend(b"\0" * (GROUP_ENTRY_SIZE * len(groups)))
    run_offset = len(resident)
    resident.extend(b"\0" * (RUN_ENTRY_SIZE * len(runs)))
    # Bitmap follows the run table; one initially clear bit per run.
    resident.extend(b"\0" * ((len(runs) + 7) // 8))
    while len(resident) % 4:
        resident.append(0)
    resident_blob_offset = len(resident)

    # Reuse one zero span for zero-initialized runs. Their checks remain
    # byte-for-byte checks; only their old-data storage is shared.
    zero_size = max((len(run.old) for run in runs
                     if not any(run.old) and not run.unchecked), default=0)
    # Three spare bytes let each zero run start the span at its own alignment.
    resident_blob = bytearray(zero_size + 3 if zero_size else 0)
    run_entries = bytearray()
    for run in runs:
        old = _bytes(run.old, "resident run old bytes")
        new = _bytes(run.new, "resident run new bytes")
        if run.old_crc32 is None and len(old) != len(new):
            raise ValueError("run old and new lengths differ")
        flags = RUN_EXECUTABLE if run.executable else 0
        length = len(new) if run.old_crc32 is not None else len(old)
        if run.call:
            if old or new:
                raise ValueError("a call run carries no bytes")
            old_offset = 0
            flags = RUN_CALL
        elif run.unchecked:
            old_offset = 0
            flags |= RUN_UNCHECKED
        elif run.old_crc32 is not None:
            old_offset = _append_like(resident_blob, struct.pack("<I", run.old_crc32), 0)
            flags |= RUN_OLD_CRC32
        elif not any(old):
            old_offset = run.address % 4
        elif len(old) > STOCK_BYTES_VERBATIM:
            old_offset = _append_like(resident_blob, struct.pack("<I", crc32(old)), 0)
            flags |= RUN_OLD_CRC32
        else:
            old_offset = _append_like(resident_blob, old, run.address)
        run_entries.extend(
            struct.pack(
                "<IIIII",
                _word(run.address, "run address"),
                length,
                old_offset,
                _append_like(resident_blob, new, run.address),
                flags,
            )
        )

    group_entries = bytearray()
    first_run = 0
    for group in groups:
        group_entries.extend(
            struct.pack(
                "<III",
                first_run,
                len(group.runs),
                _word(group.trigger_site, "trigger site"),
            )
        )
        first_run += len(group.runs)

    resident[group_offset : group_offset + len(group_entries)] = group_entries
    resident[run_offset : run_offset + len(run_entries)] = run_entries
    resident.extend(resident_blob)
    while len(resident) % 4:
        resident.append(0)
    struct.pack_into(
        "<8I",
        resident,
        0,
        int.from_bytes(RESIDENT_MAGIC, "little"),
        len(groups),
        group_offset,
        run_offset,
        len(runs),
        resident_blob_offset,
        patch.apply_entry,
        0,
    )
    # A pending outcome record the resident code fills in and the runtime mod
    # reads at REC: fixed fields plus one all-pending byte per group.
    struct.pack_into(
        "<13I",
        resident,
        OUTCOME_OFFSET,
        OUTCOME_MAGIC,
        OUTCOME_VERSION,
        OUTCOME_SIZE,
        0,
        len(groups),
        0,
        STATE_FAILED,
        0,
        0,
        0,
        0,
        0,
        0,
    )

    # A packed resident part keeps its head (header, outcome record, apply
    # code, tables and bitmap) as stored bytes, so a loader validates every
    # table before it decodes; only the blob after them is packed.
    if patch.pack_resident:
        literals, control = word_lz.pack(bytes(resident[resident_blob_offset:]))
        stored = bytes(resident[:resident_blob_offset]) + literals + control
        literal_size = len(literals)
    else:
        stored = bytes(resident)
        literal_size = 0

    check_offset = HEADER_SIZE
    immediate_offset = _align4(check_offset + len(check_table))
    resident_offset = _align4(immediate_offset + len(immediate_table))
    blob_offset = _align4(resident_offset + len(stored))
    boot_files = _bytes(patch.boot_files, "boot_files")
    if bool(boot_files) != bool(patch.boot_files_address) or patch.boot_files_address % 4:
        raise ValueError("boot files need a 4-byte aligned address, and only boot files do")
    boot_files_offset = _align4(blob_offset + len(file_blob)) if boot_files else 0

    file = bytearray(boot_files_offset + len(boot_files) if boot_files
                     else blob_offset + len(file_blob))
    file[0:8] = MAGIC
    struct.pack_into("<HH", file, 0x08, FORMAT_MAJOR, FORMAT_MINOR)
    struct.pack_into("<I", file, 0x0C, HEADER_SIZE)
    struct.pack_into("<I", file, 0x10, len(file))
    struct.pack_into("<HH", file, 0x18, ISA_ARM32,
                     FLAG_RESIDENT_PACKED if patch.pack_resident else 0)
    file[0x1C : 0x1C + FIRMWARE_ID_SIZE] = _firmware_field(patch.firmware_id)
    struct.pack_into(
        "<IIIIIIIII",
        file,
        0x34,
        check_offset,
        len(patch.checks),
        immediate_offset,
        len(patch.immediate),
        resident_offset,
        len(resident),
        _word(patch.resident_address, "resident address"),
        blob_offset,
        len(file_blob),
    )
    file[check_offset : check_offset + len(check_table)] = check_table
    file[immediate_offset : immediate_offset + len(immediate_table)] = immediate_table
    file[resident_offset : resident_offset + len(stored)] = stored
    if patch.pack_resident:
        struct.pack_into("<II", file, 0x64, len(stored), literal_size)
    file[blob_offset : blob_offset + len(file_blob)] = file_blob
    if boot_files:
        struct.pack_into("<III", file, 0x58, boot_files_offset, len(boot_files),
                         _word(patch.boot_files_address, "boot files address"))
        file[boot_files_offset : boot_files_offset + len(boot_files)] = boot_files
    struct.pack_into("<I", file, 0x14, crc32(bytes(file[HEADER_SIZE:])))
    return bytes(file)


def decode(data: bytes | bytearray | memoryview) -> Patch:
    """Decode and validate a complete FMBPATCH file."""
    raw = _bytes(data, "patch data")

    def require(condition: bool, message: str) -> None:
        if not condition:
            raise ValueError(message)

    def span(source: bytes, offset: int, size: int, what: str) -> bytes:
        require(offset <= len(source) and size <= len(source) - offset,
                f"{what} is outside its container")
        return source[offset:offset + size]

    require(len(raw) >= HEADER_SIZE, "patch header is truncated")
    require(raw[:8] == MAGIC, "invalid patch magic")
    major, minor = struct.unpack_from("<HH", raw, 0x08)
    require(major == FORMAT_MAJOR, f"unsupported patch major version {major}")
    require(minor <= FORMAT_MINOR, f"unsupported patch minor version {minor}")
    header_size, file_size, expected_crc = struct.unpack_from("<III", raw, 0x0C)
    require(header_size == HEADER_SIZE, "invalid patch header size")
    require(file_size == len(raw), "patch file size mismatch")
    require(crc32(raw[header_size:]) == expected_crc, "patch CRC mismatch")
    isa, header_flags = struct.unpack_from("<HH", raw, 0x18)
    require(isa == ISA_ARM32 and header_flags & ~FLAG_RESIDENT_PACKED == 0,
            "unsupported patch ISA or flags")
    packed = bool(header_flags & FLAG_RESIDENT_PACKED)
    require(not any(raw[0x6C:HEADER_SIZE]) and (packed or not any(raw[0x64:0x6C])),
            "nonzero reserved header bytes")

    firmware_field = raw[0x1C:0x1C + FIRMWARE_ID_SIZE]
    firmware_bytes, separator, padding = firmware_field.partition(b"\0")
    require(bool(firmware_bytes) and bool(separator) and not any(padding),
            "invalid firmware identity field")
    try:
        firmware_id = firmware_bytes.decode("ascii")
    except UnicodeDecodeError as error:
        raise ValueError("firmware identity is not ASCII") from error

    (check_offset, check_count, immediate_offset, immediate_count,
     resident_offset, resident_size, resident_address, blob_offset,
     blob_size) = struct.unpack_from("<9I", raw, 0x34)
    boot_files_offset, boot_files_size, boot_files_address = struct.unpack_from("<3I", raw, 0x58)
    check_table = span(raw, check_offset, check_count * CHECK_ENTRY_SIZE, "check table")
    immediate_table = span(raw, immediate_offset, immediate_count * RUN_ENTRY_SIZE,
                           "immediate table")
    stored_size, literal_size = struct.unpack_from("<II", raw, 0x64)
    if not packed:
        stored_size = resident_size
    stored = span(raw, resident_offset, stored_size, "resident part")
    resident = _unpack_resident(stored, resident_size, literal_size) if packed else stored
    file_blob = span(raw, blob_offset, blob_size, "file blob")
    require(check_offset == HEADER_SIZE and immediate_offset % 4 == 0 and
            resident_offset % 4 == 0 and blob_offset % 4 == 0,
            "unaligned or misplaced patch table")
    require(immediate_offset >= check_offset + len(check_table) and
            resident_offset >= immediate_offset + len(immediate_table) and
            blob_offset >= resident_offset + stored_size,
            "patch sections overlap")

    checks = []
    for index in range(check_count):
        address, length, data_offset = struct.unpack_from("<III", check_table,
                                                          index * CHECK_ENTRY_SIZE)
        checks.append(Check(address, span(file_blob, data_offset, length, "check data")))

    def file_run(index: int) -> Run:
        address, length, old_offset, new_offset, flags = struct.unpack_from(
            "<IIIII", immediate_table, index * RUN_ENTRY_SIZE)
        require(flags & ~(RUN_EXECUTABLE | RUN_UNCHECKED | RUN_ZERO) == 0,
                "unknown immediate run flags")
        require(not flags & RUN_ZERO or flags & RUN_UNCHECKED,
                "zero flag requires unchecked run")
        require(not flags & RUN_UNCHECKED or old_offset == 0,
                "unchecked run has old data")
        old = (bytes(length) if flags & RUN_UNCHECKED else
               span(file_blob, old_offset, length, "immediate old data"))
        new = bytes(length) if flags & RUN_ZERO else span(file_blob, new_offset, length,
                                                           "immediate new data")
        return Run(address, old, new, bool(flags & RUN_EXECUTABLE),
                   bool(flags & RUN_UNCHECKED))

    immediate = tuple(file_run(index) for index in range(immediate_count))
    require(len(resident) >= RESIDENT_DATA_OFFSET, "resident header is truncated")
    magic, group_count, group_offset, run_offset, run_count, resident_blob_offset, apply_entry, state = struct.unpack_from(
        "<8I", resident)
    require(magic == int.from_bytes(RESIDENT_MAGIC, "little"), "invalid resident magic")
    require(state == 0, "resident initial state is not clear")
    require(group_count <= OUTCOME_GROUPS, "too many resident groups")
    require(group_offset % 4 == 0 and run_offset % 4 == 0 and
            resident_blob_offset % 4 == 0, "unaligned resident table")
    require(group_offset >= RESIDENT_DATA_OFFSET and
            run_offset >= group_offset + group_count * GROUP_ENTRY_SIZE and
            resident_blob_offset >= run_offset + run_count * RUN_ENTRY_SIZE +
            (run_count + 7) // 8 and resident_blob_offset <= len(resident),
            "resident tables overlap or exceed resident part")
    require(apply_entry >= RESIDENT_DATA_OFFSET and apply_entry < group_offset,
            "resident apply entry is outside apply code")
    outcome = struct.unpack_from("<13I", resident, OUTCOME_OFFSET)
    require(outcome[:6] == (OUTCOME_MAGIC, OUTCOME_VERSION, OUTCOME_SIZE,
                            0, group_count, 0) and
            outcome[6] == STATE_FAILED and not any(outcome[7:]),
            "invalid resident outcome record")

    resident_blob = resident[resident_blob_offset:]
    resident_runs = []
    for index in range(run_count):
        address, length, old_offset, new_offset, flags = struct.unpack_from(
            "<IIIII", resident, run_offset + index * RUN_ENTRY_SIZE)
        require(flags & ~(RUN_EXECUTABLE | RUN_OLD_CRC32 | RUN_UNCHECKED |
                          RUN_ZERO | RUN_CALL) == 0, "unknown resident run flags")
        call = bool(flags & RUN_CALL)
        unchecked = bool(flags & RUN_UNCHECKED)
        old_crc = None
        if call:
            require(flags == RUN_CALL and length == 0 and old_offset == 0,
                    "invalid call run")
            old = new = b""
        else:
            require(not flags & RUN_ZERO, "resident zero run is unsupported")
            if unchecked:
                require(not flags & RUN_OLD_CRC32 and old_offset == 0,
                        "invalid unchecked resident run")
                old = bytes(length)
            elif flags & RUN_OLD_CRC32:
                digest = span(resident_blob, old_offset, 4, "resident old CRC")
                old_crc, = struct.unpack("<I", digest)
                old = b""
            else:
                old = span(resident_blob, old_offset, length, "resident old data")
            new = span(resident_blob, new_offset, length, "resident new data")
        resident_runs.append(Run(address, old, new, bool(flags & RUN_EXECUTABLE),
                                 unchecked, call, old_crc))

    groups = []
    first_run = 0
    for index in range(group_count):
        start, count, trigger = struct.unpack_from("<III", resident,
                                                   group_offset + index * GROUP_ENTRY_SIZE)
        require(start == first_run and count <= run_count - start,
                "resident groups do not partition runs")
        groups.append(Group(tuple(resident_runs[start:start + count]), trigger))
        first_run += count
    require(first_run == run_count, "resident groups do not cover runs")

    require(bool(boot_files_offset) == bool(boot_files_size) == bool(boot_files_address),
            "incomplete boot-file fields")
    if boot_files_size:
        require(boot_files_offset % 4 == 0 and boot_files_offset >= blob_offset + blob_size,
                "invalid boot-file offset")
        boot_files = span(raw, boot_files_offset, boot_files_size, "boot-file directory")
    else:
        boot_files = b""

    apply_code = resident[RESIDENT_DATA_OFFSET:group_offset]
    return Patch(firmware_id, tuple(checks), immediate, tuple(groups), resident_address,
                 apply_code, apply_entry, boot_files, boot_files_address, packed)


def _unpack_resident(stored: bytes, size: int, literal_size: int) -> bytes:
    """The resident part as RAM holds it: the stored head, then the blob."""
    if len(stored) < RESIDENT_HEADER_SIZE:
        raise ValueError("resident header is truncated")
    head_size = struct.unpack_from("<I", stored, 0x14)[0]
    if (head_size % 4 or size % 4 or literal_size % 4 or head_size > size or
            head_size > len(stored) or literal_size > len(stored) - head_size):
        raise ValueError("packed resident sizes are inconsistent")
    literals = stored[head_size:head_size + literal_size]
    control = stored[head_size + literal_size:]
    return stored[:head_size] + word_lz.unpack(literals, control, size - head_size)


def resident_image(data: bytes) -> bytes:
    """The resident part of an encoded patch as the loader puts it in RAM."""
    raw = _bytes(data, "patch data")
    resident_offset, resident_size = struct.unpack_from("<II", raw, 0x44)
    if not struct.unpack_from("<H", raw, 0x1A)[0] & FLAG_RESIDENT_PACKED:
        return raw[resident_offset:resident_offset + resident_size]
    stored_size, literal_size = struct.unpack_from("<II", raw, 0x64)
    return _unpack_resident(raw[resident_offset:resident_offset + stored_size],
                            resident_size, literal_size)
