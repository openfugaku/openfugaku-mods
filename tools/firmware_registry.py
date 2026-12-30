#!/usr/bin/env python3
"""Registry of supplied firmware images: identity, layout and paths.

Every image has `firmware/<model>/<version>/firmware.json` (format in
firmware/README.md), and may have a `research.json` beside it with the facts
only this repository uses. Tools resolve a firmware by id (`xt1-552`) or source hash
instead of hard-coding paths. This module never touches a camera and never
executes firmware.

    firmware_registry.py list
    firmware_registry.py show ID
    firmware_registry.py download ID...      # update files from Fujifilm, checked against the entry
    firmware_registry.py scan DAT            # candidate LZ streams and section-6 overlay tables
    firmware_registry.py unpack ID [--force] # regions, manifest, strings, ELF
    firmware_registry.py verify ID           # hashes of the DAT and unpacked regions

Unpacked output for registry-scanned images goes to ignored
`.tools/firmware/<id>/` and is regenerable. Readers request it from the Ninja
build-inputs graph (tools/checked_inputs.py), so a checkout does not need a
prior `unpack`. X70 1.10 is special: `firmware/mapped/` comes from
tools/unpack_x70.py and tools/make_elf.py, on first use where it is not tracked.
"""
import argparse
import contextlib
import copy
import fcntl
from functools import lru_cache
from dataclasses import dataclass, replace
from typing import NewType
import hashlib
import io
import json
import os
import shutil
from pathlib import Path
import re
import struct
import sys
import tempfile
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
from tools import prepared_inputs

FIRMWARE = ROOT / "firmware"
SCHEMA = 1
# Facts about our research on an image: captures, ledgers, notes. An entry reads the same with or without it.
RESEARCH = "research.json"
INNER_MARK = 0xaaaaffff


class RegistryError(Exception):
    pass


class BootRomMissing(RegistryError):
    """A checkout without captures that holds no boot ROM read from a camera."""


class UnknownUnit(RegistryError):
    """The firmware has no code image of that name, as an update with one payload per variant has no `main`."""


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def file_sha256(path):
    with Path(path).open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def decompress_zstd(packed, message):
    """The decompressed bytes; a RegistryError with `message` for a damaged stream."""
    # Imported on use: PR CI's Preflight reads the registry's records with the
    # container's Python, which has no compression module (tools/ci/preflight_environment.py).
    from compression import zstd
    try:
        return zstd.decompress(packed)
    except zstd.ZstdError as error:
        raise RegistryError(message) from error


def number(value):
    return value if value is None or isinstance(value, int) else int(value, 0)


def release_identity(firmware_id):
    """The release identity for a registry id: the id uppercased.

    Stage 2, stage 3, the release manifest and the boot-patch header name the
    firmware with this identity, so every host tool derives it here. The
    character set and 31-character limit are the release manifest's.
    """
    identity = firmware_id.upper()
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]*", identity) or len(identity) > 31:
        raise ValueError(f"{firmware_id}: {identity!r} is not a valid release firmware id")
    return identity


def release_folder(firmware_id):
    """The release's directory under FUJIMOD/SYSTEM: an 8.3 name.

    The stock file system service, through which the runtime mod confirms a
    release, reads no long file names. The folder is the release identity when
    it has at most eight characters ("X70-110"), otherwise the identity
    without its hyphens ("X100T-111" -> "X100T111"). If that still exceeds
    eight characters, use just the model. FM_OTA_firmwareFolder
    in decomp/mods/lib/sd-boot-v2-store applies the same rule on the camera.
    """
    identity = release_identity(firmware_id)
    folder = identity if len(identity) <= 8 else identity.replace("-", "")
    if len(folder) > 8 and re.fullmatch(r"[A-Z0-9][A-Z0-9_]{5,7}-[0-9]{3}", identity):
        return identity[:-4]
    if not 1 <= len(folder) <= 8 or "." in folder:
        raise ValueError(f"{firmware_id}: release identity {identity!r} has no 8.3 system folder")
    return folder


# --- registry -------------------------------------------------------------------

class _Records(dict):
    """The records read from one firmware directory by id: `load` adds the one it is asked for,
    `entries` replaces them with a complete set."""
    complete = False


# {(root, firmware directory): _Records}, for this process.
_ENTRIES = {}


def entries(root=None):
    """{id: entry} for every firmware.json, with `_dir` set to its directory."""
    result = _entries(root)
    sys.audit("firmware_registry.read", result.values())
    return result


def _entries(root):
    if root is not None:
        root_dir = Path(root)
        if root_dir.resolve() != ROOT.resolve():
            return _read_entries(root_dir, root_dir / "firmware")
    key = (str(ROOT), str(FIRMWARE))
    read = _ENTRIES.get(key, _Records())
    if not read.complete:
        # A record already handed out stays the one object of its firmware.
        read = _ENTRIES[key] = _Records(_read_entries(ROOT, FIRMWARE) | read)
        read.complete = True
    return read


def forget():
    """Read every record again from now on, for a caller that adds or changes one on disk."""
    _ENTRIES.clear()


def manifest_roots(root_dir, firmware_dir):
    """Search roots and directory levels above each firmware.json, also watched by Ninja."""
    return ((firmware_dir, 2), (root_dir / ".tools/viewer-candidates", 1))


def _merged(entry, research, where):
    """The entry with the private facts beside it, which must not repeat a public one."""
    for key, value in research.items():
        if key not in entry:
            entry[key] = value
        elif isinstance(value, dict) and isinstance(entry[key], dict):
            _merged(entry[key], value, f"{where}.{key}")
        else:
            raise RegistryError(f"{where}.{key}: recorded in both firmware.json and {RESEARCH}")
    return entry


def record(directory):
    """One firmware's recorded facts: firmware.json, with research.json's beside it."""
    entry = json.loads((directory / "firmware.json").read_text())
    research = directory / RESEARCH
    return _merged(entry, json.loads(research.read_text()), entry["id"]) if research.is_file() else entry


def _read_entries(root_dir=ROOT, firmware_dir=FIRMWARE):
    out = {}
    paths = (path for directory, depth in manifest_roots(root_dir, firmware_dir)
             for path in directory.glob("*/" * depth + "firmware.json"))
    for path in sorted(paths):
        entry = _read_entry(path, root_dir)
        if entry["id"] in out:
            raise RegistryError(f"duplicate firmware id {entry['id']}")
        out[entry["id"]] = entry
    return out


def _read_entry(path, root_dir):
    entry = record(path.parent)
    if entry.get("schema") != SCHEMA:
        raise RegistryError(f"{path}: expected schema {SCHEMA}")
    entry["_dir"] = path.parent
    source = entry['source']
    if 'original' in source:
        # Serialized identity describes storage; consumers inspect the DAT.
        # Preserve the storage record so source_path verifies both layers.
        original = source['original']
        if source.get('compression') != 'zstd':
            raise RegistryError(f"{path}: unsupported source compression")
        filename = original['filename']
        if Path(filename).name != filename or filename in ('', '.', '..'):
            raise RegistryError(f"{path}: invalid original filename")
        cached = root_dir / '.tools/firmware-sources' / original['sha256'] / filename
        entry['source'] = {**source, **original,
                           'path': str(cached.relative_to(root_dir)), 'storage': source}
    return entry


def _named_manifests(firmware_id, root_dir, firmware_dir):
    """The firmware.json paths whose directories spell this id: x-t1/5.52 or xt1/5.52 for xt1-552."""
    model, _, release = firmware_id.rpartition('-')
    spelled = model.replace('-', ''), release
    for directory, depth in manifest_roots(root_dir, firmware_dir):
        if depth == 1:
            paths = [directory / firmware_id / 'firmware.json']
        else:
            paths = [version / 'firmware.json' for body in directory.glob('*')
                     if body.name.replace('-', '') == spelled[0]
                     for version in body.glob('*') if version.name.replace('.', '') == spelled[1]]
        yield from (path for path in paths if path.is_file())


def _read_named(firmware_id, root_dir=ROOT, firmware_dir=FIRMWARE):
    """One firmware's record from the directory its id names, or None."""
    found = [entry for path in _named_manifests(firmware_id, root_dir, firmware_dir)
             if (entry := _read_entry(path, root_dir))["id"] == firmware_id]
    if len(found) > 1:
        raise RegistryError(f"duplicate firmware id {firmware_id}")
    return found[0] if found else None


def load(firmware_id, *, root=None):
    """One firmware's record. It reads no other firmware's, unless no directory has this id's name."""
    if root is not None and Path(root).resolve() != ROOT.resolve():
        entry = _read_named(firmware_id, Path(root), Path(root) / "firmware")
    else:
        read = _ENTRIES.setdefault((str(ROOT), str(FIRMWARE)), _Records())
        entry = read.get(firmware_id)
        if entry is None and (entry := _read_named(firmware_id, ROOT, FIRMWARE)) is not None:
            read[firmware_id] = entry
    if entry is None:
        registry = _entries(root)
        if firmware_id not in registry:
            raise RegistryError(f"unknown firmware {firmware_id!r}; known: {', '.join(registry)}")
        entry = registry[firmware_id]
    # A cached lookup has no file-open event for asset dependency tracing.
    sys.audit("firmware_registry.read", (entry,))
    return entry


def by_sha256(digest):
    for entry in entries().values():
        if entry["source"]["sha256"] == digest:
            return entry
    raise RegistryError(f"no registered firmware has DAT SHA-256 {digest}")


def path(entry, key):
    """Repository path for one of the entry's path fields (`mapped`, `corpus`, ...)."""
    value = entry["paths"].get(key)
    if value is None:
        raise RegistryError(f"{entry['id']} has no {key} path")
    return ROOT / value


def in_place_boot_rom(entry):
    """Path of an uncompressed boot ROM capture, without opening it.

    A caller that only describes the ROM needs no capture on disk. One that
    reads it goes through boot_rom_path, which fetches and checks the bytes.
    """
    source, content = entry['boot_rom']['source'], entry['boot_rom']['content']
    if ('compression' in source or 'original' in source
            or (source['size'], source['sha256']) != (content['size'], content['sha256'])):
        raise RegistryError(f"{entry['id']}: the boot ROM is not stored as an uncompressed capture")
    return relative_registry_path(source['path'], root=ROOT)


def boot_rom_path(entry):
    """Resolve only a declared ROM asset or an explicit firmware reference."""
    visited = set()
    while True:
        firmware_id = entry['id']
        if firmware_id in visited:
            raise RegistryError(f'Boot ROM reference cycle at {firmware_id}')
        visited.add(firmware_id)
        rom = entry.get('boot_rom')
        if rom is not None:
            content = rom['content']
            output = ROOT / '.tools/boot-roms' / content['sha256'] / 'bootrom.bin'
            if 'source' not in rom:
                # A checkout without captures takes a ROM its user read from their own camera.
                hint = f'the boot ROM is read from a camera; put it at {output.relative_to(ROOT)}'
                if not output.is_file():
                    raise BootRomMissing(f'{firmware_id}: {hint}')
                if len(data := output.read_bytes()) != content['size'] or sha256(data) != content['sha256']:
                    raise RegistryError(f'{firmware_id}: the boot ROM file differs; {hint}')
                return output
            source = rom['source']
            asset = relative_registry_path(source['path'], root=ROOT)
            from tools.workspace import lfs
            if lfs.unfetched(asset):
                lfs.resolve_inputs([asset], ROOT, offline=os.environ.get('GIT_ALLOW_PROTOCOL') == '')
            packed = asset.read_bytes()
            if len(packed) != source['size'] or sha256(packed) != source['sha256']:
                raise RegistryError(f'{firmware_id}: stored boot ROM identity differs')
            if 'compression' not in source and 'original' not in source:
                # An uncompressed capture that is exactly the ROM is used in place.
                if (content['size'] != len(packed) or content['sha256'] != source['sha256']):
                    raise RegistryError(f'{firmware_id}: boot ROM content differs from its capture')
                return asset
            original = source.get('original')
            if source.get('compression') != 'zstd' or not original:
                raise RegistryError(f'{firmware_id}: boot ROM compression or identity differs')
            data = decompress_zstd(packed, f'{firmware_id}: invalid zstd boot ROM')
            if len(data) != original['size'] or sha256(data) != original['sha256']:
                raise RegistryError(f'{firmware_id}: decoded boot ROM identity differs')
            # A capture can cover more than the ROM: the ROM is its first
            # content['size'] bytes (a read past the X-T2's 32 KiB ROM returns
            # boot-control and DRAM-controller registers, not ROM).
            if content['size'] > len(data):
                raise RegistryError(f'{firmware_id}: boot ROM is larger than its capture')
            data = data[:content['size']]
            if sha256(data) != content['sha256']:
                raise RegistryError(f'{firmware_id}: decoded boot ROM identity differs')
            if not output.is_file() or output.read_bytes() != data:
                output.parent.mkdir(parents=True, exist_ok=True)
                temporary = output.with_name('bootrom.' + uuid4().hex + '.bin')
                try:
                    temporary.write_bytes(data)
                    temporary.replace(output)
                finally:
                    temporary.unlink(missing_ok=True)
            return output
        reference = entry.get('boot_reference')
        if reference is None:
            raise RegistryError(f'{firmware_id} has no registered boot ROM asset')
        entry = load(reference)


def relative_registry_path(value, *, root=ROOT):
    if (not isinstance(value, str) or not value or Path(value).is_absolute()
            or '..' in Path(value).parts):
        raise RegistryError(f'Invalid registered path: {value!r}')
    return Path(root) / value


def stored_copy(entry, *, root=None):
    """The compressed copy of an update this checkout holds or could fetch from Git LFS, or None: the registry names
    none, or the checkout downloads updates instead."""
    stored = entry['source'].get('storage')
    if stored is None:
        return None
    from tools.workspace import lfs
    root = ROOT if root is None else root
    path = relative_registry_path(stored['path'], root=root)
    return path if path.is_file() or lfs.indexed_pointer(str(path.relative_to(root)), root) else None


@contextlib.contextmanager
def source_lock(source):
    """Held by the one process that is writing an update file."""
    lock = ROOT / '.tools/firmware-sources/locks' / (sha256(source['path'].encode()) + '.lock')
    lock.parent.mkdir(parents=True, exist_ok=True)
    with lock.open('a') as stream:
        fcntl.flock(stream, fcntl.LOCK_EX)
        yield


def source_path(entry):
    """Return verified DAT bytes, materializing a compressed source atomically and downloading an update this
    checkout neither has nor could fetch from Git LFS."""
    source = entry['source']
    output = relative_registry_path(source['path'], root=ROOT)
    stored = source.get('storage')
    asset = output if stored is None else relative_registry_path(stored['path'], root=ROOT)
    from tools.workspace import lfs
    offline = os.environ.get('GIT_ALLOW_PROTOCOL') == ''
    if not asset.is_file() and not offline and lfs.indexed_pointer(str(asset.relative_to(ROOT)), ROOT) is None:
        return download(entry)
    if lfs.unfetched(asset):
        lfs.resolve_inputs([asset], ROOT, offline=offline)
    if stored is None:
        return output
    # Different Ninja workspaces can request the same cold source at once.
    # Check under its publication lock so a later writer cannot replace the
    # verified input after another workspace has already built against it.
    with source_lock(source):
        if (output.is_file() and output.stat().st_size == source['size']
                and prepared_inputs.reload_sha256(output) == source['sha256']):
            # A checkout that downloaded the update has no compressed copy of it.
            if asset.is_file() and (asset.stat().st_size != stored['size']
                                    or prepared_inputs.reload_sha256(asset) != stored['sha256']):
                raise RegistryError(f"{entry['id']}: compressed source identity differs")
            return output

        packed = asset.read_bytes()
        if len(packed) != stored['size'] or sha256(packed) != stored['sha256']:
            raise RegistryError(f"{entry['id']}: compressed source identity differs")
        data = decompress_zstd(packed, f"{entry['id']}: invalid zstd source")
        if len(data) != source['size'] or sha256(data) != source['sha256']:
            raise RegistryError(f"{entry['id']}: original DAT identity differs")
        output.parent.mkdir(parents=True, exist_ok=True)
        temporary = output.with_name(output.name + '.' + uuid4().hex)
        try:
            temporary.write_bytes(data)
            temporary.replace(output)
        finally:
            temporary.unlink(missing_ok=True)
        return output


def emulator_profile(entry, *, configuration_id=None, overlays=(), update=None, boot_rom=None, nand=None, settings=None):
    """Prepare a run configuration (the registered one unless named) and host inputs."""
    from emulator.boards.profile import ProfileInputs, resolve
    selected_configuration = entry.get('configuration_id') if configuration_id is None else configuration_id
    if type(selected_configuration) is not str:
        raise RegistryError(f"{entry.get('id', 'firmware')} has no registered configuration_id")
    selected_update = source_path(entry) if update is None else Path(update)
    selected_rom = boot_rom_path(entry) if boot_rom is None else Path(boot_rom)
    selected_nand = None if nand is None else Path(nand)
    selected_settings = None if settings is None else Path(settings)
    inputs = ProfileInputs(selected_update, selected_rom,
                           selected_nand, selected_settings)
    return resolve(selected_configuration, inputs=inputs, overlays=overlays,
                   expected_firmware_id=entry['id'])


@lru_cache(maxsize=None)
def registered_emulator_profile(firmware_id):
    """The registered run configuration of one firmware, prepared once per process."""
    return emulator_profile(load(firmware_id))


def source_roots():
    """{firmware id: repository directories whose code targets it}.

    `decomp/firmwares/<id>/` always belongs to its firmware; a firmware's
    `source-roots.json` there names any further directories.
    """
    decomp = ROOT / "decomp/firmwares"
    roots = {}
    for directory in sorted(path for path in decomp.iterdir() if path.is_dir()):
        declared = directory / "source-roots.json"
        extra = json.loads(declared.read_text())["roots"] if declared.is_file() else []
        roots[directory.name] = (directory, *(ROOT / item for item in extra))
    return roots


@lru_cache(maxsize=None)
def firmware_for_source(path):
    """The registered firmware whose declared source roots contain path."""
    selected = Path(path).resolve()
    matches = [(len(root.parts), firmware) for firmware, directories in source_roots().items()
               for root in directories if selected.is_relative_to(root.resolve())]
    if not matches:
        raise RegistryError(f"{selected} is outside every firmware's declared source roots")
    depth, firmware = max(matches)
    if [item for item in matches if item[0] == depth and item[1] != firmware]:
        raise RegistryError(f"{selected} lies in source roots of several firmwares")
    load(firmware)
    return firmware




FirmwareAddress = NewType('FirmwareAddress', int)
FirmwareByteCount = NewType('FirmwareByteCount', int)
FlashStorageOffset = NewType('FlashStorageOffset', int)


@dataclass(frozen=True)
class ViewerSegment:
    identifier: int
    load: FirmwareAddress
    size: FirmwareByteCount
    bss: FirmwareAddress
    bss_size: FirmwareByteCount
    flash_storage: FlashStorageOffset
    flash_storage_size: FirmwareByteCount
    header_size: FirmwareByteCount
    compressed: int

    @classmethod
    def read(cls, data, offset):
        return cls(*struct.unpack_from('<9I', data, offset))


@dataclass(frozen=True)
class ViewerRecord:
    decoded_size: FirmwareByteCount
    packed_size: FirmwareByteCount
    chunks: int
    chunk_size: FirmwareByteCount
    method: int


@dataclass(frozen=True)
class ViewerLayout:
    inverted: bytes
    segments: tuple[ViewerSegment, ...]
    records: tuple[ViewerRecord, ...]
    extra_overlay: bool


def validate_xm1_viewer(source, stock):
    """Check the X-M1 1.50 container, carried restore lists and bounded layouts."""
    def require(condition, field):
        if not condition:
            raise RegistryError('Incompatible X-M1 1.50 DAT: ' + field)

    require(type(source) is bytes and 0x25c <= len(source) <= 64 * 1024 * 1024,
            'firmware size must be 0x25c..64 MiB')
    original = source_path(stock).read_bytes()
    require(len(original) == stock['source']['size'] and sha256(original) == stock['source']['sha256'],
            'stock compatibility reference differs from registry')
    word = lambda data, offset: struct.unpack_from('<I', data, offset)[0]
    require(word(source, 0) == 4, 'outer type')
    require(source[4:0x204] == original[4:0x204], 'camera identity records')
    require(struct.unpack_from('<2I', source, 0x204) == (1, 0x50), 'version words')
    require(word(source, 0x210) == 1 and source[0x214:0x23c] == b'\xff' * 40,
            'selector or range fill')
    require(source[0x23c:0x25c] == original[0x23c:0x25c], 'main and auxiliary ranges')
    main_offset, main_size = struct.unpack_from('<2I', source, 0x23c)
    require(main_offset == 0 and main_size == 0x24a0020, 'main extent')
    inverted = invert(source)
    main = memoryview(inverted)[0x25c:0x25c + main_size]
    require(len(main) == main_size, 'truncated main extent')
    require(word(source, 0x20c) == (~sum(main) & 0xffffffff), 'main checksum')
    end = 0x25c + main_size
    for offset, stride, bound in ((0x244, 4, 0x10000), (0x250, 8, 0x42000)):
        start, size, checksum = struct.unpack_from('<3I', source, offset)
        require(start + 0x25c == end and size % stride == 0, 'auxiliary extent')
        end += size
        data = source[start + 0x25c:end]
        require(len(data) == size and data == original[start + 0x25c:end], 'carried restore list')
        require((~sum(data) & 0xffffffff) == checksum, 'auxiliary checksum')
        require(all(position + count <= bound for position, count in
                    struct.iter_unpack('<2H' if stride == 4 else '<2I', data)), 'restore-list bounds')
    require(len(source) == end, 'container extent')
    root = word(main, 0x140000)
    require(root in (0x4061c040, 0x4061c010), 'segment-table root')
    compact = root == 0x4061c010
    table = 0x140010 if compact else 0x140040
    extents = 0x140160 if compact else 0x1401b0
    header = 0x140154 if compact else 0x1401a4
    header3 = 0x140134 if compact else 0x140184
    alias = lambda offset: 0x4061c000 + offset - 0x140000
    require(struct.unpack_from('<3I', main, 0x140004) == (alias(header), 0, alias(header3)),
            'recognized-header pointers')
    require(word(main, header3) == 0x1234 and word(main, header) == alias(extents)
            and word(main, header + 8) == 0x360000, 'recognized headers')
    require(word(main, table + 8 * 36) == 0xffffffff, 'segment terminator')
    segments = tuple(ViewerSegment.read(main, table + index * 36) for index in range(8))
    original_main = memoryview(invert(original))[0x25c:0x25c + main_size]
    expected_segments = tuple(ViewerSegment.read(original_main, 0x140040 + index * 36) for index in range(8))
    image4 = segments[4]
    prefix = 0x61c400 - image4.load
    require(0 <= prefix <= 0x400 and image4.load % 4 == 0, 'image-4 load address')
    require(image4.size == expected_segments[4].size + prefix, 'image-4 stock-address preservation')
    normalized = replace(image4, load=0x61c400, size=expected_segments[4].size)
    require(segments[:4] + (normalized,) + segments[5:] == expected_segments, 'segment geometry')
    records = []
    for segment in segments[4:6]:
        record = ViewerRecord(*struct.unpack_from('<5I', main, segment.flash_storage))
        require(record.chunk_size == 0x4000 and record.method == 4
                and record.chunks == (record.packed_size + 0x3fff) // 0x4000, 'compressed header arithmetic')
        require(20 <= record.packed_size <= segment.flash_storage_size, 'compressed extent')
        require(segment.flash_storage + segment.flash_storage_size <= main_size - 32
                and all(other.identifier == segment.identifier or other.flash_storage <= segment.flash_storage
                        or segment.flash_storage + segment.flash_storage_size <= other.flash_storage for other in segments),
                'compressed flash bounds')
        records.append(record)
    require(image4.size == records[0].decoded_size + 0x28
            and image4.bss == image4.load + records[0].decoded_size
            and image4.bss + image4.bss_size == segments[5].load, 'image-4 decoded/BSS relations')
    require(segments[5].size == records[1].decoded_size, 'image-5 decoded extent')
    require(segments[4].flash_storage + records[0].packed_size <= segments[5].flash_storage
            and segments[5].flash_storage + records[1].packed_size <= segments[2].flash_storage
            and segments[2].flash_storage + segments[2].size <= main_size - 32, 'image ordering')
    trailer = struct.unpack_from('<7I2H', main, main_size - 32)
    normalized_trailer = (*trailer[:5], 0x61c400, expected_segments[4].size, *trailer[7:])
    require(trailer[5:7] == (image4.load, image4.size)
            and normalized_trailer == struct.unpack_from('<7I2H', original_main, main_size - 32),
            'trailer words')
    for index, (identifier, address, size, resource) in enumerate(((0, 0x1100000, 0xac5a0, 0x44),
              (2, 0x11c0000, 0x1cca0, 0x46), (3, 0x11e0000, 0x26a5e0, 0x47))):
        require(struct.unpack_from('<6I', main, extents + index * 24) ==
                (identifier, address, size, 0, 0, resource), 'resident overlay layout')
    require(word(main, header + 4) == 0x1100000, 'resident overlay load')
    terminator = word(main, extents + 72)
    extra_overlay = compact and terminator == 1
    if extra_overlay:
        require(struct.unpack_from('<6I', main, extents + 72) == (1, 0x144a5e0, 0x1000, 0, 0, 0x45)
                and word(main, extents + 96) == 0xffffffff, 'additional compact overlay')
    else:
        require(terminator == 0xffffffff, 'overlay terminator')
    return ViewerLayout(inverted, segments, tuple(records), extra_overlay)


def prepare_xm1_viewer(source, filename, *, configuration_id="xm1-150-rec", overlays=(), private_overlays=()):
    """Validate a 1.50-compatible DAT and materialize a private immutable profile."""
    stock = load('xm1-150')
    layout = validate_xm1_viewer(source, stock)
    entry = copy.deepcopy(stock)
    inverted, rows = layout.inverted, layout.segments
    staging = ROOT / '.tools' / 'viewer-uploads' / uuid4().hex
    staging.mkdir(parents=True, mode=0o700)
    dat = staging / 'firmware.DAT'
    dat.write_bytes(source)
    decompress = _decoder().decompress
    for index, stream in enumerate(entry['unpack']['streams'], 4):
        row = rows[index]
        offset = number(stream['dat_offset'])
        window = row.flash_storage_size
        declared, packed = struct.unpack_from('<2I', inverted, offset)
        shift = number(stock['unpack']['streams'][index - 4]['base']) - row.load
        if not 20 <= packed <= window or declared != stream['decoded_size'] + shift:
            raise RegistryError(f'{stream["name"]}: unsupported compressed extent')
        decoded, _ = decompress(inverted[offset:offset + packed])
        if len(decoded) != declared:
            raise RegistryError(f'{stream["name"]}: decoded extent differs')
        expected = (32, number(stream['base']), number(stream['initialized_size']))
        if inner_header(decoded[shift:]) != expected:
            raise RegistryError(f'{stream["name"]}: stock stage header changed')
        words = struct.unpack_from('<8I', decoded, shift)
        expected_entry = 0x69cdf8 if index == 4 else 0xd985a4
        if words != (0, expected[1], expected[2], expected_entry, 0, 0, 0, INNER_MARK):
            raise RegistryError(f'{stream["name"]}: stage entry changed')
        stream.update(base=hex(row.load), initialized_size=hex(row.size), decoded_size=len(decoded),
                      packed_size=packed, header_offset=shift,
                      stage_base=stock['unpack']['streams'][index - 4]['base'],
                      stage_initialized_size=stock['unpack']['streams'][index - 4]['initialized_size'],
                      sha256=sha256(decoded))
    for spec in entry['unpack']['raw_units']:
        offset, size = number(spec['dat_offset']), number(spec['initialized_size'])
        data = inverted[offset:offset + size]
        if (inner_header(data) != (32, number(spec['base']), size) or
                struct.unpack_from('<I', data, 12)[0] != number(spec['entry_point'])):
            raise RegistryError(f'{spec["name"]}: kernel header changed')
        spec['sha256'] = sha256(data)
    unit_overlays = entry['unpack']['overlays']
    offset, size = number(unit_overlays['dat_offset']), number(unit_overlays['size'])
    unit_overlays['sha256'] = sha256(inverted[offset:offset + size])
    for spec in unit_overlays['units']:
        offset, size = number(spec['dat_offset']), number(spec['size'])
        spec['sha256'] = sha256(inverted[offset:offset + size])
    if layout.extra_overlay:
        extra = dict(name='overlay45', logical_id=1, semaphore='0x45', address='0x144a5e0',
                     size='0x1000', dat_offset=hex(0x25c + rows[6].flash_storage + 0x144a5e0 - 0x1100000))
        begin = number(extra['dat_offset'])
        extra['sha256'] = sha256(inverted[begin:begin + 0x1000])
        unit_overlays['units'].append(extra)
    overlay_records(entry, inverted)
    digest = sha256(source)
    candidate_id = 'xm1-150-viewer-' + digest[:16] + '-' + uuid4().hex[:12]
    directory = ROOT / '.tools' / 'viewer-candidates' / candidate_id
    directory.mkdir(parents=True, mode=0o700)
    entry['_dir'] = directory
    entry['id'] = candidate_id
    entry['source'] = dict(path=str(dat.relative_to(ROOT)), filename=filename,
                           size=len(source), sha256=digest, outer_type=4)
    entry['paths'] = dict(mapped=f'.tools/firmware/{candidate_id}',
                          boot_rom=str(boot_rom_path(stock).relative_to(ROOT)))
    unpack(entry)
    from tools.emulator.prepare.firmware_profile import resolve, checked_profile
    from emulator.boards.profile import thaw
    from tools.emulator.prepare.reference_profiles import projected_bytes, encoded
    template = resolve('xm1-150', configuration_id=configuration_id,
                       overlays=overlays, private_overlays=private_overlays)
    firmware = thaw(template.firmware)
    firmware['firmware_id'] = candidate_id
    firmware['source_sha256'] = digest
    firmware['manifest'] = dict(path=str((path(entry, 'mapped') / 'manifest.json').relative_to(ROOT)),
                                sha256=file_sha256(path(entry, 'mapped') / 'manifest.json'))
    for item in firmware['boot_layout']['units']:
        manifest = unit_path(entry, 'mapped', item['unit']) / 'manifest.json'
        item['manifest'] = dict(path=str(manifest.relative_to(ROOT)), sha256=file_sha256(manifest))
    for item in firmware['boot_layout']['flash_slices']:
        offset = number(firmware['flash_dat_bias']) + number(item['offset'])
        size = number(item['size'])
        item['sha256'] = sha256(inverted[offset:offset + size])
    views = json.loads(projected_bytes(firmware['control_bus_views']))
    views['firmware_id'] = candidate_id
    views['source_sha256'] = digest
    firmware['control_bus_views'] = dict(id=firmware['control_bus_views']['id'], data=views,
                                        sha256=sha256(encoded(views)))
    parts = dict(soc=thaw(template.soc), board=thaw(template.board), firmware=firmware)
    (directory / 'firmware.json').write_text(json.dumps(
        {key: value for key, value in entry.items() if key != '_dir'}, indent=2) + '\n')
    profile = checked_profile(entry, template.run_selection, parts, path=template.profile_file,
        source_paths=thaw(template.reference_paths), root=ROOT)
    identity = dict(filename=filename, sha256=digest, model='X-M1', version='1.50',
                    modified=digest != stock['source']['sha256'], can_replace=True)
    forget()
    return profile, identity

def lazy_streams(entry):
    """Compressed streams the firmware decodes to one fixed address on demand.

    Each is an overlay-like unit: its code runs over the resident map, so
    analysis and static reads combine it with ``main``.
    """
    return [s for s in entry['unpack'].get('streams', []) if 'lazy_unit' in s]


def overlay_unit_names(entry):
    """Units that run over the resident map: loader overlays and lazy streams."""
    return ([s['name'] for s in entry['unpack'].get('overlays', {}).get('units', [])]
            + [s['name'] for s in lazy_streams(entry)])


def runtime_code_streams(entry):
    """Streams the resident map holds as data and the firmware runs as code.

    The update file flags such a stream non-executable and the descriptor map
    places its bytes with the resident program, so it is neither an overlay
    nor a lazy stream: its bytes stay in ``main``. Each is analyzed as its own
    unit over the resident program, so its functions get an export without
    re-analyzing ``main``.
    """
    return [s for s in entry['unpack'].get('streams', []) if 'runtime_code_unit' in s]


def runtime_code_section(entry, stream, sections, read):
    """The resident section that holds one runtime-code stream, marked executable.

    ``runtime_code_unit.descriptor`` names a resident {address, length} pair of
    CPU words that must equal the section's base and the stream's decoded size.
    ``read(section)`` returns a section's bytes.
    """
    name, spec = stream['name'], stream['runtime_code_unit']
    if stream.get('executable'):
        raise RegistryError(f'{name}: a resident executable stream is analyzed with main')
    if not isinstance(spec.get('basis'), str) or not spec['basis'].strip():
        raise RegistryError(f'{name}: runtime-code unit requires a documented basis')
    base, descriptor = number(spec['base']), number(spec['descriptor'])
    section = next((s for s in sections if s.get('sha256') == stream['sha256']), None)
    if section is None:
        raise RegistryError(f'{name}: no resident section holds the stream')
    if section['address'] != base or section['size'] != stream['decoded_size']:
        raise RegistryError(f'{name}: the resident section does not map the stream at its base')
    if section.get('executable'):
        raise RegistryError(f'{name}: the resident section is already executable')
    words = '<2Q' if entry['cpu']['arch'] == 'aarch64' else '<2I'
    width = struct.calcsize(words)
    holder = next((s for s in sections if s is not section
                   and s['address'] <= descriptor and descriptor + width <= s['address'] + s['size']), None)
    if holder is None:
        raise RegistryError(f'{name}: runtime-code descriptor {descriptor:#x} is not in the resident map')
    offset = descriptor - holder['address']
    if struct.unpack(words, read(holder)[offset:offset + width]) != (base, section['size']):
        raise RegistryError(f'{name}: runtime-code descriptor disagrees with base and decoded size')
    return dict(section, executable=1, runtime_code_descriptor=descriptor)


_RUNTIME_CODE_MANIFESTS = {}
def runtime_code_manifest(entry, unit):
    """A runtime-code unit's manifest: its one resident section, executable, over ``main``."""
    main = mapped_manifest(entry)
    key = entry['id'], unit, id(main)
    if key not in _RUNTIME_CODE_MANIFESTS:
        stream = next(s for s in runtime_code_streams(entry) if s['name'] == unit)
        section = runtime_code_section(entry, stream, main['sections'], lambda s: (ROOT / s['file']).read_bytes())
        _RUNTIME_CODE_MANIFESTS[key] = dict(
            main, unit=unit, unit_kind='runtime-code', sections=[section],
            notes='Runtime code: a resident section the update file flags non-executable, analyzed as its own unit '
                  'over main. Basis: ' + stream['runtime_code_unit']['basis'])
    return _RUNTIME_CODE_MANIFESTS[key]


def unit_names(entry):
    """Independent mapped units. Overlays may reuse addresses across units."""
    if entry['unpack'].get('independent_streams'):
        names = [s['name'] for s in entry['unpack']['streams'] if s.get('executable')]
    else:
        names = ["main"] + overlay_unit_names(entry) + [s['name'] for s in runtime_code_streams(entry)]
    names += [s['name'] for s in entry['unpack'].get('raw_units', [])]
    if (any(not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*", name)
            for name in names) or len(names) != len(set(names))):
        raise RegistryError(f"{entry['id']}: mapped units require unique safe names")
    return names


def unit_path(entry, key, unit="main"):
    if unit not in unit_names(entry):
        raise UnknownUnit(f"{entry['id']}: unknown unit {unit!r}")
    root = path(entry, key)
    if key == 'mapped' and unit in {s['name'] for s in runtime_code_streams(entry)}:
        return root  # its bytes are a section of the resident map
    if entry['unpack'].get('independent_streams') and unit != 'main':
        if unit in {s['name'] for s in entry['unpack']['streams'] if s.get('executable')}:
            return root / 'streams' / unit
    spec=next((s for s in entry['unpack'].get('raw_units', []) if s['name']==unit),None)
    if spec is not None:
        explicit=spec.get('paths',{}).get(key)
        if explicit is not None:
            # Checked lexically: workspace slots link parts of .tools/ to the
            # main checkout, so resolving symlinks would leave .tools/.
            selected=Path(os.path.normpath(ROOT/explicit))
            if not selected.is_relative_to(ROOT/'.tools'):
                raise RegistryError('Raw unit cache path must remain under .tools/')
            return selected
        return root / 'raw' / unit
    return root if unit == "main" else root / "overlays" / unit


_MANIFESTS = {}
_SIZED_MANIFESTS = {}


def mapped_manifest(entry, unit="main", *, verify_sizes=True):
    """The section manifest (firmware/mapped/manifest.json schema) for an entry.
    Sections' `file` fields are repository-relative."""
    if unit != 'main' and unit in {s['name'] for s in runtime_code_streams(entry)}:
        return runtime_code_manifest(entry, unit)
    manifest_path = unit_path(entry, "mapped", unit) / "manifest.json"
    container = entry['unpack']['method'] in ('len-sections', 'sunp-container')
    if container and not entry['unpack'].get('executable_mapping'):
        raise RegistryError(f"{entry['id']} has no executable mapping; "
                            f"its container map is {unit_path(entry, 'mapped', unit) / 'container-manifest.json'}")
    key = str(manifest_path)
    # A request runs git and Ninja, so a process makes it once per manifest.
    if ((key not in _MANIFESTS or not manifest_path.is_file())
            and manifest_path.resolve().is_relative_to((ROOT / '.tools').resolve())):
        from tools import checked_inputs
        checked_inputs.request_unpacked(entry, unit)
    try:
        data = prepared_inputs.reload_bytes(manifest_path)
    except FileNotFoundError:
        if unit != "main" or entry["unpack"]["method"] != "x70-flash-map":
            raise RegistryError(f"{manifest_path} is missing; the unpack graph produced no manifest")
        _unpack_flash_map(entry)
        data = prepared_inputs.reload_bytes(manifest_path)
    cached = _MANIFESTS.get(key)
    if cached is None or cached[0] is not data:
        manifest = json.loads(data)
        if manifest.get("unit", "main") != unit:
            raise RegistryError(f"{manifest_path}: wrong mapped unit")
        if manifest["source_sha256"] != entry["source"]["sha256"]:
            raise RegistryError(f"{manifest_path} belongs to {manifest['source_sha256']}, "
                                f"not {entry['id']}")
        if entry['unpack'].get('segment_table'):
            _validate_segment_manifest(entry, manifest)
        cached = (data, manifest)
        _MANIFESTS[key] = cached
    manifest = cached[1]
    if verify_sizes and _SIZED_MANIFESTS.get(key) is not data:
        sections = manifest["sections"] + manifest.get('unresolved_segments', [])
        from tools.workspace import lfs
        lfs.resolve_inputs([ROOT / section['file'] for section in sections], ROOT,
                           offline=os.environ.get('GIT_ALLOW_PROTOCOL') == '')
        for section in sections:
            if (ROOT / section["file"]).stat().st_size != section["size"]:
                raise RegistryError(f"{section['file']} does not match its manifest size")
        _SIZED_MANIFESTS[key] = data
    return copy.deepcopy(manifest)


def aliases(entry):
    """Address offsets at which the mapped sections are also visible (0 = itself)."""
    alias = number(entry["cpu"].get("uncached_alias"))
    return [0] + ([alias] if alias else [])


def regions(entry, unit="main"):
    """[(base, bytes)] for every executable mapped section, sorted by base."""
    manifest = mapped_manifest(entry, unit=unit)
    return sorted((s["address"], (ROOT / s["file"]).read_bytes())
                  for s in manifest["sections"] if s.get("executable", True))


def mapped_regions(entry, unit="main"):
    """[(base, bytes)] for every mapped section (including rodata and data), sorted by base."""
    manifest = mapped_manifest(entry, unit=unit)
    return sorted((s["address"], (ROOT / s["file"]).read_bytes())
                  for s in manifest["sections"] if "address" in s)


def unique_regions(entry):
    """Explicit compatibility view; refuse overlapping banks instead of picking one."""
    result = sorted(r for unit in unit_names(entry) for r in regions(entry, unit))
    for (base, data), (following, _) in zip(result, result[1:]):
        if base + len(data) > following:
            raise RegistryError(f"{entry['id']}: overlapping units require a unit selector")
    return result


# --- unpacking --------------------------------------------------------------------

def _decoder():
    from fujimod import firmware
    return firmware


def invert(data):
    return _decoder().invert(data)


def inner_header(decoded):
    return _decoder().inner_header(decoded)


def _raw_bytes(entry, spec, inverted, size):
    method = spec.get('method')
    if method == 'boot-rom':
        data = boot_rom_path(entry).read_bytes()
        if len(data) != size or sha256(data) != spec['sha256']:
            raise RegistryError(f"{spec['name']}: the boot ROM's size or hash differs")
        return data
    if method not in ('inner-header', 'extent'):
        raise RegistryError('unsupported raw mapping method')
    try:
        data = _decoder().raw(
            bytes(inverted), number(spec['dat_offset']), size, number(spec['base']),
            32 if entry['cpu']['arch'] == 'arm32' else 64,
            number(spec['header_word_bits']) if method == 'inner-header' else None,
            number(spec['entry_point']) if method == 'inner-header' else None)
    except (ValueError, OverflowError) as error:
        raise RegistryError(f"{spec['name']}: {error}") from error
    if len(data) != size or sha256(data) != spec['sha256']:
        raise RegistryError(f"{spec['name']}: decoded size or hash differs")
    return data


def raw_records(entry, inverted):
    """Verify independent initialized images with explicit source/run extents.

    Inner-header units additionally verify their declared header. Extent units
    require a documented mapping and an aligned entry within supplied bytes;
    a matching function byte-search hit cannot supply a run address.
    """
    unit_names(entry)
    records = []
    for spec in entry['unpack'].get('raw_units', []):
        method = spec.get('method')
        if method not in ('inner-header', 'extent', 'boot-rom'):
            raise RegistryError('unsupported raw unit method')
        offset, size = number(spec.get('dat_offset')), number(spec['initialized_size'])
        data = _raw_bytes(entry, spec, inverted, size)
        base = number(spec['base'])
        entry_point = number(spec['entry_point'])
        if method in ('extent', 'boot-rom'):
            if not isinstance(spec.get('basis'), str) or not spec['basis'].strip():
                raise RegistryError('Raw extent unit requires a documented mapping basis')
            if entry_point % 4 or not base <= entry_point < base+size:
                raise RegistryError('Raw extent entry must be aligned within initialized bytes')
        records.append(dict(spec, address=base, size=size, dat_offset=offset,
                            entry_point=entry_point, data=data))
    return records


def resident_raw_records(entry, inverted):
    """Hash-pinned raw ranges included alongside resident compressed streams.

    An inner-header range additionally verifies base, initialized size and entry.
    Extent-only ranges require explicit mappings: no byte search infers addresses.
    """
    records = []
    names = {s['name'] for s in entry['unpack'].get('streams', [])}
    for spec in entry['unpack'].get('raw_regions', []):
        name = spec['name']
        if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]*', name):
            raise RegistryError('raw region requires a safe name')
        if name in names:
            raise RegistryError(f'{name}: duplicate resident region name')
        names.add(name)
        offset, size, base = (number(spec[k]) for k in ('dat_offset', 'size', 'base'))
        data = _raw_bytes(entry, spec, inverted, size)
        records.append(dict(spec, address=base, size=size, dat_offset=offset, data=data))
    return records


def lazy_stream_record(entry, stream, decoded, resident):
    """Verify one lazy stream against its loader row in the resident map.

    ``lazy_unit.descriptor`` names a resident {address, length} pair of CPU
    words that must equal the declared run base and the complete decoded size.
    The decoded bytes must not overlap any resident mapping.
    """
    name, spec = stream['name'], stream['lazy_unit']
    if stream.get('executable'):
        raise RegistryError(f'{name}: a resident stream cannot also be a lazy unit')
    if not isinstance(spec.get('basis'), str) or not spec['basis'].strip():
        raise RegistryError(f'{name}: lazy unit requires a documented mapping basis')
    if len(decoded) != stream['decoded_size'] or sha256(decoded) != stream['sha256']:
        raise RegistryError(f'{name}: decoded size or hash differs')
    base, descriptor = number(spec['base']), number(spec['descriptor'])
    words = '<2Q' if entry['cpu']['arch'] == 'aarch64' else '<2I'
    width = struct.calcsize(words)
    row = next((data[descriptor - start:descriptor - start + width] for start, data in resident
                if start <= descriptor and descriptor + width <= start + len(data)), None)
    if row is None:
        raise RegistryError(f'{name}: lazy descriptor {descriptor:#x} is not in the resident map')
    if struct.unpack(words, row) != (base, len(decoded)):
        raise RegistryError(f'{name}: lazy descriptor disagrees with base and decoded size')
    if any(start < base + len(decoded) and base < start + len(data) for start, data in resident):
        raise RegistryError(f'{name}: lazy unit overlaps the resident map')
    return dict(name=name, address=base, size=len(decoded), dat_offset=number(stream['dat_offset']),
                descriptor=descriptor, data=decoded)


def write_lazy_unit(entry, record, compression, force=False):
    unit, data = record['name'], record['data']
    out = unit_path(entry, 'mapped', unit)
    if (out / 'manifest.json').exists() and not force:
        raise RegistryError(f'{out} exists; pass --force to rewrite it')
    if not out.resolve().is_relative_to((ROOT / '.tools').resolve()):
        raise RegistryError('lazy unit output must be under ignored .tools/')
    out.mkdir(parents=True, exist_ok=True)
    binary = out / f'{unit}.bin'
    binary.write_bytes(data)
    section = dict(name=unit, file=str(binary.relative_to(ROOT)), address=record['address'],
                   size=record['size'], DAT_offset=record['dat_offset'], sha256=sha256(data),
                   executable=True, compression=compression, lazy_descriptor=record['descriptor'])
    image = out / f"{entry['id']}-{unit}.elf"
    image.write_bytes(elf(entry['cpu']['arch'], record['address'], [(record['address'], data, len(data), 7)]))
    manifest = dict(firmware_id=entry['id'], unit=unit, unit_kind='lazy-stream',
                    source_sha256=entry['source']['sha256'], arch=entry['cpu']['arch'],
                    aliases=aliases(entry), elf=str(image.relative_to(ROOT)), sections=[section],
                    unmapped_BSS=[],
                    notes='Lazily decoded stream at the run address of its verified resident loader row; '
                          'not a camera RAM observation. Load time and residency are not established.')
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (out / 'strings.tsv').write_text(''.join(
        f"{unit}\t0x{record['address'] + m.start():08x}\t{m.group().decode('ascii')}\n"
        for m in re.finditer(rb'[\x20-\x7e]{4,}', data)))
    return manifest


def unpack_lazy_unit(entry, unit, force=False):
    """Decode one lazy stream, checking its loader row in the existing resident map."""
    stream = next(s for s in lazy_streams(entry) if s['name'] == unit)
    source = source_path(entry).read_bytes()
    if sha256(source) != entry['source']['sha256'] or len(source) != entry['source']['size']:
        raise RegistryError('Lazy unit source differs from the registry')
    decoded, compression = _decoder().decompress(invert(source)[number(stream['dat_offset']):])
    record = lazy_stream_record(entry, stream, decoded, mapped_regions(entry))
    return write_lazy_unit(entry, record, compression, force=force)


def write_raw_units(entry, inverted, selected=None, force=False):
    records = raw_records(entry, inverted)
    if selected is not None and selected not in {r['name'] for r in records}:
        raise RegistryError(f'{selected}: --unit unpack requires a registered raw initialized unit')
    manifests = []
    for record in records:
        unit = record['name']
        if selected is not None and selected != unit:
            continue
        out = unit_path(entry, 'mapped', unit)
        if (out/'manifest.json').exists() and not force:
            raise RegistryError(f'{out} exists; pass --force to rewrite it')
        if not out.resolve().is_relative_to((ROOT/'.tools').resolve()):
            raise RegistryError('raw unit output must be under ignored .tools/')
        out.mkdir(parents=True, exist_ok=True)
        data = record['data']
        binary = out/f'{unit}.bin'; binary.write_bytes(data)
        section = dict(name=unit, address=record['address'], size=record['size'],
                       file=str(binary.relative_to(ROOT)), sha256=sha256(data),
                       executable=True,
                       compression='raw '+record['method']+' image')
        if record['dat_offset'] is not None:
            section['DAT_offset'] = record['dat_offset']
        image = out/f"{entry['id']}-{unit}.elf"
        image.write_bytes(elf(entry['cpu']['arch'], record['entry_point'], [(record['address'], data, len(data), 7)]))
        manifest = dict(firmware_id=entry['id'], unit=unit, unit_kind='raw-initialized',
                        source_sha256=entry['source']['sha256'], arch=entry['cpu']['arch'],
                        aliases=aliases(entry), elf=str(image.relative_to(ROOT)), sections=[section], unmapped_BSS=[],
                        notes='Static raw '+record['method']+' mapping; entry and complete initialized bytes verified. No camera behavior or BSS claim.')
        (out/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
        (out/'strings.tsv').write_text(''.join(f"{unit}\t0x{record['address']+m.start():08x}\t{m.group().decode('ascii')}\n"
                                             for m in re.finditer(rb'[\x20-\x7e]{4,}', data)))
        manifests.append(manifest)
    return manifests


def overlay_records(entry, inverted):
    """Decode the loader's bounded 9-word section / 6-word overlay tables.

    DAT bias is checked independently against every declared compressed stream.
    All pointers must stay inside the pinned descriptor block; payloads must
    stay inside raw section 6. No X70 address or byte pattern is assumed.
    """
    spec = entry["unpack"].get("overlays")
    if not spec:
        return []
    if spec["method"] != "section-table-32":
        raise RegistryError("unknown overlay table format")
    offset, base, size = (number(spec[k]) for k in ('dat_offset', 'base', 'size'))
    if sha256(bytes(inverted[offset:offset + size])) != spec['sha256']:
        raise RegistryError("overlay table digest differs")
    try:
        records = _decoder().overlays(
            bytes(inverted), offset, base, size,
            number(entry['cpu'].get('uncached_alias')) or 0,
            number(spec['flash_dat_bias']), number(spec['section_id']),
            [(number(s['base']), number(s['dat_offset']))
             for s in entry['unpack']['streams'] if s.get('executable')])
    except (ValueError, OverflowError) as error:
        raise RegistryError(str(error)) from error
    for record in records:
        dat, length = record['dat_offset'], record['size']
        record['sha256'] = sha256(bytes(inverted[dat:dat + length]))
    expected = [{k: number(v) if k in ("logical_id", "semaphore", "address", "size", "dat_offset") else v
                 for k, v in row.items()} for row in spec["units"]]
    if records != expected:
        raise RegistryError("overlay table/payload disagrees with registered units")
    return records


def discover_overlay_tables(inverted, streams, *, descriptor_size=0x400):
    """Locate bounded section-6 tables using decoded mapping records as anchors.

    This is a private locator for the known 32-bit descriptor layout: the
    descriptor block occupies the 0x400 bytes before the first initialized
    stage in RAM. Its DAT offset and pointer alias are discovered, not copied
    from another body. Rust validates each candidate table and its payloads.
    Multiple valid candidates remain explicit; no table is chosen implicitly.
    """
    if descriptor_size < 36 or descriptor_size & (descriptor_size - 1):
        raise RegistryError('descriptor block size must be a power of two of at least 36 bytes')
    mapped = [s for s in streams if s.get('executable')
              and number(s.get('header_word_bits')) == 32]
    if not mapped or len(mapped) != sum(bool(s.get('executable')) for s in streams):
        return []
    inverted = bytes(inverted)
    mappings = [(number(s['base']), number(s['dat_offset'])) for s in mapped]
    candidates = {}
    for stream in mapped:
        base = number(stream.get('stage_base', stream['base'])) - descriptor_size
        if base < 0 or base % descriptor_size:
            continue
        needle = struct.pack('<I', number(stream['base']))
        position = 0
        while (hit := inverted.find(needle, position)) >= 0:
            position = hit + 1
            row_offset = hit - 4
            if row_offset < 0 or row_offset + 36 > len(inverted):
                continue
            row = struct.unpack_from('<9I', inverted, row_offset)
            bias = number(stream['dat_offset']) - row[5]
            if (row[8] != 1 or row[2] != number(stream['initialized_size'])
                    or row[6] < number(stream['packed_size']) or bias < 0):
                continue
            # The anchor row and both table roots must fit the same block.
            for offset in range(max(row_offset % 4, row_offset - descriptor_size + 36), row_offset, 4):
                if offset + descriptor_size > len(inverted):
                    continue
                section_pointer, group_pointer = struct.unpack_from('<2I', inverted, offset)
                virtual_base = section_pointer & -descriptor_size
                alias = virtual_base - base
                if (alias < 0 or (alias and (alias & (alias - 1) or alias & base))
                        or not virtual_base < section_pointer < virtual_base + descriptor_size
                        or not virtual_base < group_pointer < virtual_base + descriptor_size
                        or section_pointer % 4 or group_pointer % 4):
                    continue
                key = (offset, base, alias)
                if key in candidates:
                    continue
                digest = sha256(inverted[offset:offset + descriptor_size])
                try:
                    units = _decoder().overlays(inverted, offset, base, descriptor_size,
                                                alias, bias, 6, mappings)
                except (ValueError, OverflowError):
                    continue
                if not units:
                    continue
                for unit in units:
                    unit['sha256'] = sha256(inverted[unit['dat_offset']:unit['dat_offset'] + unit['size']])
                    for field in ('semaphore', 'address', 'size', 'dat_offset'):
                        unit[field] = hex(unit[field])
                spec = dict(method='section-table-32', dat_offset=hex(offset), base=hex(base),
                            size=hex(descriptor_size), sha256=digest,
                            flash_dat_bias=hex(bias), section_id=6, units=units)
                candidates[key] = dict(overlays=spec, uncached_alias=hex(alias))
    return [candidates[key] for key in sorted(candidates)]


def scan(source):
    """Decode stream candidates and locate independently validated overlay tables."""
    streams = _decoder().scan(source)
    candidates = discover_overlay_tables(invert(source), streams)
    if len(candidates) == 1:
        status = 'unique bounded section-6 table matched every executable stream'
    elif candidates:
        status = 'ambiguous: multiple valid descriptor blocks; no table selected'
    else:
        status = ('no bounded section-6 table matched every executable stream in the '
                  'supported 32-bit, 0x400-byte descriptor layout; absence is not established')
    return dict(streams=streams, overlay_candidates=candidates, overlay_discovery=status)


def elf(arch, entry_point, segments):
    """Minimal ELF for static Ghidra import; not a bootable camera image.
    segments: [(base, data, memory size, flags)]."""
    wide = arch == "aarch64"
    if wide:
        header_size, ph_size = 64, 56
    elif arch == "arm32":
        header_size, ph_size = 52, 32
    else:
        raise RegistryError(f"no ELF writer for {arch}")
    position = (header_size + ph_size * len(segments) + 0xfff) & ~0xfff
    if wide:
        header = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01" + bytes(9),
                             2, 183, 1, entry_point, header_size, 0, 0,
                             header_size, ph_size, len(segments), 0, 0, 0)
    else:
        header = struct.pack("<16sHHIIIIIHHHHHH", b"\x7fELF\x01\x01\x01" + bytes(9),
                             2, 40, 1, entry_point, header_size, 0, 0x05000000,
                             header_size, ph_size, len(segments), 0, 0, 0)
    body = bytearray(position - header_size - ph_size * len(segments))
    headers = bytearray()
    for base, data, size, flags in segments:
        if wide:
            headers += struct.pack("<IIQQQQQQ", 1, flags, position, base, base,
                                   len(data), size, 0x1000)
        else:
            headers += struct.pack("<8I", 1, position, base, base, len(data), size, flags, 0x1000)
        body += data
        position += len(data)
        padding = -position & 0xfff
        body += bytes(padding)
        position += padding
    return header + headers + body


def descriptor_records(entry, inverted):
    """Checked source descriptors with initialized and allocation extents."""
    from tools import firmware_segments
    try:
        return firmware_segments.records(entry, inverted)
    except (ValueError, KeyError, struct.error) as error:
        raise RegistryError(str(error)) from error


def _segment_layout_hash(entry):
    return sha256(json.dumps(dict(segment_table=entry['unpack']['segment_table'],
                                 streams=entry['unpack']['streams']), sort_keys=True).encode())


def _validate_segment_manifest(entry, manifest):
    if manifest.get('provenance', {}).get('layout_sha256') != _segment_layout_hash(entry):
        raise RegistryError('Mapped descriptor layout differs; regenerate into fresh ignored output')
    source = source_path(entry).read_bytes()
    if len(source) != entry['source']['size'] or sha256(source) != entry['source']['sha256']:
        raise RegistryError('Mapped descriptor source identity differs')
    records = descriptor_records(entry, invert(source))
    streams = {number(s['dat_offset']): s for s in entry['unpack']['streams']}
    allocations = [dict(a, segment_id=r['segment_id']) for r in records for a in r['allocations']]
    if manifest.get('allocations') != allocations:
        raise RegistryError('Mapped allocation records differ from checked descriptors')
    for field, addressed in (('sections', True), ('unresolved_segments', False)):
        expected = [r for r in records if (r['address'] is not None) == addressed]
        actual = manifest.get(field, [])
        if len(actual) != len(expected):
            raise RegistryError('Mapped initialized segment set differs from descriptors')
        for section, record in zip(actual, expected):
            for key in ('segment_id', 'size', 'sha256', 'descriptor'):
                if section.get(key) != record[key]:
                    raise RegistryError('Mapped initialized identity differs from descriptor')
            if section.get('address') != record['address']:
                raise RegistryError('Mapped initialized address differs from descriptor')
            stream = streams.get(record['dat_offset'])
            executable = record.get('executable', False) or (stream or {}).get('executable', False)
            if section.get('executable') != executable or section.get('DAT_offset') != record['dat_offset']:
                raise RegistryError('Mapped initialized source or executable claim differs from descriptor')
            if stream is not None:
                expected_stream = dict(name=stream['name'], DAT_offset=record['dat_offset'],
                                       sha256=stream['sha256'], decoded_size=number(stream['decoded_size']))
                if section.get('stream') != expected_stream:
                    raise RegistryError('Mapped initialized stream identity differs from descriptor')
            if (ROOT / section['file']).stat().st_size != record['size']:
                raise RegistryError('Mapped initialized file size differs from descriptor')


def _unpack_segments(entry, force=False):
    from tools import firmware_segments
    out = path(entry, 'mapped')
    if not out.resolve().is_relative_to((ROOT / '.tools').resolve()):
        raise RegistryError('segment output must be under ignored .tools/')
    if out.exists() and any(out.iterdir()) and not force:
        raise RegistryError(f'{out} exists; use a fresh output or --force for derived output')
    source = source_path(entry).read_bytes()
    if len(source) != entry['source']['size'] or sha256(source) != entry['source']['sha256']:
        raise RegistryError('Segment source identity differs from registry')
    try:
        records = firmware_segments.initialized_records(entry, invert(source), _decoder())
    except (ValueError, KeyError, OverflowError, struct.error) as error:
        raise RegistryError(str(error)) from error
    # Complete validation precedes output: an invalid table cannot leave a partial map.
    out.mkdir(parents=True, exist_ok=True)
    sections, unresolved, allocations, segments, strings = [], [], [], [], []
    for record in records:
        data = record['data']
        binary = out / (record['name'] + '.bin')
        binary.write_bytes(data)
        section = dict(name=record['name'], segment_id=record['segment_id'],
                       file=str(binary.relative_to(ROOT)), size=len(data), sha256=record['sha256'],
                       DAT_offset=record['dat_offset'], descriptor=record['descriptor'],
                       executable=record['executable'], compression=record['compression'])
        if 'stream' in record:
            section['stream'] = record['stream']
        if record['address'] is None:
            unresolved.append(section)
            continue
        base = record['address']
        section['address'] = base
        sections.append(section)
        allocations.extend(dict(item, segment_id=record['segment_id']) for item in record['allocations'])
        segments.append((base, data, len(data), 7 if record['executable'] else 6))
        strings.extend(f"{record['name']}\t0x{base + m.start():08x}\t{m.group().decode('ascii')}\n"
                       for m in re.finditer(rb'[\x20-\x7e]{4,}', data))
    image = out / (entry['id'] + '.elf')
    image.write_bytes(elf(entry['cpu']['arch'], number(entry['unpack']['entry_point']), sorted(segments)))
    manifest = dict(firmware_id=entry['id'], source_sha256=entry['source']['sha256'],
                    arch=entry['cpu']['arch'], aliases=aliases(entry),
                    elf=str(image.relative_to(ROOT)), sections=sections,
                    allocations=allocations, unresolved_segments=unresolved,
                    provenance=dict(kind='registry-regeneration', layout_sha256=_segment_layout_hash(entry)),
                    notes='Checked descriptor map. Only sections contain verified initialized bytes; '
                          'allocations describe declared extents, not RAM geometry or reset contents. '
                          'Analysis ELF contains initialized bytes only and is not a boot image.')
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (out / 'strings.tsv').write_text(''.join(strings))
    return manifest


def _unpack_flash_map(entry, force=False):
    """X70 1.10's sections, which have their own tools and a tracked directory. The manifest is
    written last, so a reader never meets half of them."""
    from tools import make_elf, unpack_x70
    out = path(entry, "mapped")
    out.mkdir(parents=True, exist_ok=True)
    with open(out.parent / f".{out.name}.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        manifest = out / "manifest.json"
        if not manifest.is_file() or force:
            source_path(entry)  # The unpacker opens the update itself, so it has to be here first.
            with tempfile.TemporaryDirectory(prefix=f".{out.name}-", dir=out.parent) as directory:
                fresh = Path(directory)
                with contextlib.redirect_stdout(io.StringIO()):
                    unpack_x70.main(out=fresh)
                    make_elf.main(fresh)
                for file in sorted(fresh.iterdir(), key=lambda file: file.name == manifest.name):
                    os.replace(file, out / file.name)
    return json.loads(manifest.read_text())


def unpack(entry, force=False, unit=None):
    """Decode every declared stream, verify it, and write regions, manifest,
    strings.tsv and an analysis ELF to the entry's mapped directory."""
    _MANIFESTS.clear()
    _SIZED_MANIFESTS.clear()
    if entry['unpack'].get('segment_table'):
        if unit is not None:
            raise RegistryError('Descriptor map exposes one resident unit')
        return _unpack_segments(entry, force=force)
    if entry['unpack'].get('independent_streams'):
        if force:
            raise RegistryError('Independent streams do not support --force')
        if entry['unpack']['method'] != 'inner-header-scan':
            raise RegistryError('Independent streams require inner-header-scan')
        selected = [s for s in entry['unpack']['streams'] if s.get('executable')
                    and (unit is None or s['name'] == unit)]
        if not selected:
            raise RegistryError('No matching independent executable stream')
        source = source_path(entry).read_bytes()
        if sha256(source) != entry['source']['sha256'] or len(source) != entry['source']['size']:
            raise RegistryError('Independent stream source differs from the registry')
        inverted = invert(source)
        decoded_streams = []
        for stream in selected:
            out = unit_path(entry, 'mapped', stream['name'])
            if out.exists() or not out.resolve().is_relative_to((ROOT / '.tools').resolve()):
                raise RegistryError(f'Independent stream output unavailable: {out}')
            decoded, compression = _decoder().decompress(inverted[number(stream['dat_offset']):])
            if sha256(decoded) != stream['sha256']:
                raise RegistryError(f"{stream['name']}: decoded hash mismatch")
            bits, base, initialized = inner_header(decoded[number(stream.get('header_offset', 0)):])
            if (bits, base, initialized) != (number(stream['header_word_bits']), number(stream['base']),
                                              number(stream['initialized_size'])):
                raise RegistryError(f"{stream['name']}: inner header differs")
            decoded_streams.append((stream, out, decoded[:initialized], compression))
        summaries = []
        for stream, out, data, compression in decoded_streams:
            name = stream['name']
            out.mkdir(parents=True)
            binary = out / f'{name}.bin'
            binary.write_bytes(data)
            section = dict(name=name, file=str(binary.relative_to(ROOT)), address=number(stream['base']),
                           size=len(data), DAT_offset=number(stream['dat_offset']), sha256=sha256(data),
                           executable=True, compression=compression)
            image = out / f"{entry['id']}-{name}.elf"
            image.write_bytes(elf(entry['cpu']['arch'], 0, [(section['address'], data, len(data), 7)]))
            manifest = dict(firmware_id=entry['id'], unit=name, unit_kind='independent-stream',
                            source_sha256=entry['source']['sha256'], arch=entry['cpu']['arch'],
                            aliases=aliases(entry), elf=str(image.relative_to(ROOT)), sections=[section],
                            unmapped_BSS=[], notes='Individual inner-header map; overlapping streams are not combined. '
                            'Execution entry, overlays and camera behavior are not established.')
            (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
            (out / 'strings.tsv').write_text(''.join(
                f"{name}\t0x{section['address']+m.start():08x}\t{m.group().decode('ascii')}\n"
                for m in re.finditer(rb'[\x20-\x7e]{4,}', data)))
            summaries.append(section)
        return dict(sections=summaries)
    if entry['unpack']['method'] in ('len-sections', 'sunp-container'):
        if unit is not None or (force and not entry['unpack'].get('executable_mapping')):
            raise RegistryError('Container extraction does not support --unit or --force')
        out = path(entry, 'mapped')
        if force and out.exists():
            shutil.rmtree(out)
        from tools import firmware_containers
        source = source_path(entry).read_bytes()
        if sha256(source) != entry['source']['sha256'] or len(source) != entry['source']['size']:
            raise RegistryError('Container source differs from the registry')
        if not out.resolve().is_relative_to((ROOT / '.tools').resolve()):
            raise RegistryError('Container output must be under ignored .tools/')
        try:
            return firmware_containers.unpack(entry, source, out)
        except (ValueError, KeyError) as error:
            raise RegistryError(str(error)) from error
    if entry['unpack']['method'] == 'sony-fdat':
        from tools.sony_firmware import unpack as unpack_sony
        return unpack_sony(entry, force=force, unit=unit)
    if entry['unpack']['method'] == 'ricoh-gr-lz':
        if unit is not None:
            raise RegistryError('Ricoh decoder currently exposes only the resident analysis unit')
        from tools.unpack_ricoh import unpack as unpack_ricoh, FormatError
        try:
            return unpack_ricoh(entry, force=force)
        except FormatError as error:
            raise RegistryError(str(error)) from error
    if unit is not None and unit in {s['name'] for s in lazy_streams(entry)}:
        return unpack_lazy_unit(entry, unit, force=force)
    if unit is not None:
        source = source_path(entry).read_bytes()
        if sha256(source) != entry['source']['sha256'] or len(source) != entry['source']['size']:
            raise RegistryError('Selected raw unit source differs from registry')
        return write_raw_units(entry,invert(source),selected=unit,force=force)[0]
    decompress = _decoder().decompress
    if entry["unpack"]["method"] == "x70-flash-map":
        return _unpack_flash_map(entry, force)
    if entry["unpack"]["method"] != "inner-header-scan":
        raise RegistryError(f"unknown unpack method {entry['unpack']['method']}")
    out = path(entry, "mapped")
    if not out.resolve().is_relative_to((ROOT / ".tools").resolve()):
        raise RegistryError("unpacked output must be under ignored .tools/")
    if unit is None and (out / "manifest.json").exists() and not force:
        raise RegistryError(f"{out} exists; pass --force to rewrite it")
    source = source_path(entry).read_bytes()
    if sha256(source) != entry["source"]["sha256"] or len(source) != entry["source"]["size"]:
        raise RegistryError(f"{entry['source']['path']} does not match the registry")
    out.mkdir(parents=True, exist_ok=True)
    inverted = invert(source)
    sections, strings, segments, lazy = [], [], [], []
    for stream in entry["unpack"]["streams"]:
        decoded, header = decompress(inverted[number(stream["dat_offset"]):])
        if sha256(decoded) != stream["sha256"]:
            raise RegistryError(f"{stream['name']}: decoded hash mismatch")
        relative = (out / f"{stream['name']}.bin").relative_to(ROOT)
        if not stream.get("executable"):
            (ROOT / relative).write_bytes(decoded)
            if 'lazy_unit' in stream:
                lazy.append((stream, decoded, header))
            continue
        header_offset = number(stream.get('header_offset', 0))
        bits, base, initialized = inner_header(decoded[header_offset:])
        expected = (number(stream.get('stage_base', stream['base'])),
                    number(stream.get('stage_initialized_size', stream['initialized_size'])))
        if (base, initialized) != expected:
            raise RegistryError(f"{stream['name']}: inner header disagrees with the registry")
        base, initialized = number(stream['base']), number(stream['initialized_size'])
        # Only bytes present inside the declared initialized extent are mapped;
        # several streams decode shorter or longer than that extent.
        data = decoded[:initialized]
        (ROOT / relative).write_bytes(data)
        sections.append(dict(name=stream["name"], file=str(relative), address=base,
                             size=len(data), DAT_offset=number(stream["dat_offset"]),
                             sha256=sha256(data), decoded_size=len(decoded),
                             initialized_size=initialized, compression=header))
        segments.append((base, data, len(data), 7))
        for m in re.finditer(rb"[\x20-\x7e]{4,}", data):
            strings.append(f"{stream['name']}\t0x{base + m.start():08x}\t{m.group().decode('ascii')}\n")
    for record in resident_raw_records(entry, inverted):
        name, base, data = record['name'], record['address'], record['data']
        relative = (out / f'{name}.bin').relative_to(ROOT)
        (ROOT / relative).write_bytes(data)
        executable = record.get('executable', True)
        sections.append(dict(name=name, file=str(relative), address=base, size=len(data),
                             DAT_offset=record['dat_offset'], sha256=sha256(data),
                             executable=executable, compression='raw XOR-DAT bytes'))
        segments.append((base, data, len(data), 7 if executable else 6))
        strings.extend(f"{name}\t0x{base + m.start():08x}\t{m.group().decode('ascii')}\n"
                       for m in re.finditer(rb'[\x20-\x7e]{4,}', data))
    ordered = sorted(segments, key=lambda s: s[0])
    for current, following in zip(ordered, ordered[1:]):
        if current[0] + current[2] > following[0]:
            raise RegistryError('resident raw/stream mappings overlap')
    segments.sort(key=lambda s: s[0])
    resident = [(base, bytes(data)) for base, data, _, _ in segments]
    lazy = [(lazy_stream_record(entry, stream, decoded, resident), header)
            for stream, decoded, header in lazy]
    arch = entry["cpu"]["arch"]
    entry_point = number(entry["unpack"].get("entry_point")) or segments[0][0]
    elf_name = f"{entry['id']}.elf"
    (out / elf_name).write_bytes(elf(arch, entry_point, segments))
    (out / "strings.tsv").write_text("".join(strings))
    manifest = dict(firmware_id=entry["id"], source_sha256=entry["source"]["sha256"],
                    arch=arch, aliases=aliases(entry), elf=str((out / elf_name).relative_to(ROOT)),
                    sections=sections, unmapped_BSS=[],
                    notes="Static inner-header map from firmware_registry.py; not validated "
                          "by a camera RAM capture. BSS and update checksums are not modelled.")
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    records = overlay_records(entry, inverted)
    if records:
        spec = entry["unpack"]["overlays"]
        table = inverted[number(spec["dat_offset"]):number(spec["dat_offset"]) + number(spec["size"])]
        table_file = out / "overlay-descriptors.bin"
        table_file.write_bytes(table)
        descriptor = dict(name="overlay-descriptors", file=str(table_file.relative_to(ROOT)),
                          address=number(spec["base"]), size=len(table),
                          DAT_offset=number(spec["dat_offset"]), sha256=sha256(table), executable=False)
        for record in records:
            unit = record["name"]
            unit_dir = unit_path(entry, "mapped", unit)
            unit_dir.mkdir(parents=True, exist_ok=True)
            data = inverted[record["dat_offset"]:record["dat_offset"] + record["size"]]
            binary = unit_dir / f"{unit}.bin"
            binary.write_bytes(data)
            section = dict(record, file=str(binary.relative_to(ROOT)), executable=True,
                           DAT_offset=record["dat_offset"], compression="raw section bytes")
            unit_elf = unit_dir / f"{entry['id']}-{unit}.elf"
            unit_elf.write_bytes(elf(arch, record["address"], [
                (descriptor["address"], table, len(table), 6),
                (record["address"], data, len(data), 7)]))
            unit_manifest = dict(firmware_id=entry["id"], unit=unit,
                                 source_sha256=entry["source"]["sha256"], arch=arch,
                                 aliases=aliases(entry), elf=str(unit_elf.relative_to(ROOT)),
                                 sections=[descriptor, section], unmapped_BSS=[],
                                 notes="Independent raw overlay unit from verified loader descriptors; "
                                       "not a camera RAM observation. Other overlay banks are not mapped.")
            (unit_dir / "manifest.json").write_text(json.dumps(unit_manifest, indent=2) + "\n")
            (unit_dir / "strings.tsv").write_text("".join(
                f"{unit}\t0x{record['address'] + m.start():08x}\t{m.group().decode('ascii')}\n"
                for m in re.finditer(rb"[\x20-\x7e]{4,}", data)))
    for record, header in lazy:
        write_lazy_unit(entry, record, header, force=force)
    write_raw_units(entry, inverted, force=force)
    return manifest


def verify(entry):
    report = dict(id=entry["id"], source=entry["source"]["path"])
    source = source_path(entry)
    report["source_ok"] = source.is_file() and file_sha256(source) == entry["source"]["sha256"]
    if entry['unpack'].get('independent_streams'):
        report['mapped_ok'] = False
        report['mapped_error'] = 'Overlapping streams are mapped as independent units'
        try:
            report['units'] = {unit: len(mapped_manifest(entry, unit=unit)['sections'])
                               for unit in unit_names(entry) if unit != 'main'}
            report['independent_units_ok'] = True
        except (RegistryError, OSError, KeyError) as error:
            report['independent_units_ok'] = False
            report['independent_units_error'] = str(error)
        return report
    if entry['unpack']['method'] in ('len-sections', 'sunp-container'):
        from tools import firmware_containers
        try:
            report['sections'] = firmware_containers.verify(entry, source.read_bytes(), path(entry, 'mapped'))
            report['container_ok'] = True
        except (ValueError, OSError, KeyError) as error:
            report['container_ok'] = False
            report['container_error'] = str(error)
        if not entry['unpack'].get('executable_mapping'):
            report['mapped_ok'] = False
            report['mapped_error'] = 'Executable mapping has not been established for this container'
            return report
        if not report['container_ok']:
            report['mapped_ok'] = False
            report['mapped_error'] = report['container_error']
            return report
    try:
        manifest = mapped_manifest(entry)
        report["sections"] = len(manifest["sections"])
        report["mapped_ok"] = True
        report["units"] = {}
        for unit in unit_names(entry)[1:]:
            report["units"][unit] = len(mapped_manifest(entry, unit=unit)["sections"])
    except RegistryError as error:
        report["mapped_ok"] = False
        report["mapped_error"] = str(error)
    for key in ("corpus", "ledger"):
        if entry["paths"].get(key):
            report[f"{key}_present"] = path(entry, key).exists()
    return report


def download(entry):
    """Fetch an update file from Fujifilm to the path a build reads, unless it is there already."""
    import urllib.request
    source = entry['source']
    output = relative_registry_path(source['path'], root=ROOT)
    with source_lock(source):
        if output.is_file() and prepared_inputs.reload_sha256(output) == source['sha256']:
            return output
        if not source.get('url'):
            raise RegistryError(f"{entry['id']}: Fujifilm no longer publishes this update")
        print(f"Downloading {entry['model']} {entry['version']} from {source['url']}", file=sys.stderr, flush=True)
        with urllib.request.urlopen(source['url']) as response:
            data = response.read(source['size'] + 1)
        if len(data) != source['size'] or sha256(data) != source['sha256']:
            raise RegistryError(f"{entry['id']}: {source['url']} is not the registered update")
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as stream:
            stream.write(data)
        os.replace(stream.name, output)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("list")
    for name in ("show", "verify"):
        commands.add_parser(name).add_argument("id")
    commands.add_parser("download").add_argument("id", nargs="+")
    scan_parser = commands.add_parser("scan")
    scan_parser.add_argument("dat", type=Path)
    unpack_parser = commands.add_parser("unpack")
    unpack_parser.add_argument("id")
    unpack_parser.add_argument("--force", action="store_true")
    unpack_parser.add_argument('--unit', help='unpack one registered raw initialized unit or lazy stream without rewriting resident/overlay outputs')
    args = parser.parse_args()
    try:
        if args.command == "list":
            for entry in entries().values():
                print(f"{entry['id']:12} {entry['model']:8} {entry['version']:6} "
                      f"{entry['cpu']['arch']:8} {entry['generation']['processor']}")
        elif args.command == "show":
            entry = load(args.id)
            print(json.dumps({k: v for k, v in entry.items() if not k.startswith("_")}, indent=2))
        elif args.command == "download":
            for name in args.id:
                print(download(load(name)))
        elif args.command == "scan":
            print(json.dumps(scan(args.dat.read_bytes()), indent=2))
        elif args.command == "unpack":
            manifest = unpack(load(args.id), args.force, args.unit)
            for section in manifest["sections"]:
                if 'address' in section:
                    print(f"{section['name']}: {section['address']:#010x} + {section['size']:#x}")
                else:
                    print(f"{section['name']}: DAT {section['dat_offset']:#x} + {section['size']:#x}")
            if 'elf' in manifest:
                print(manifest['elf'])
        elif args.command == "verify":
            report = verify(load(args.id))
            print(json.dumps(report, indent=2))
            if (not report["source_ok"] or report.get('container_ok') is False
                    or report.get('independent_units_ok') is False):
                return 1
    except RegistryError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
