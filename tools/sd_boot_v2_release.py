#!/usr/bin/env python3
"""Assemble an sd-boot-v2 release and a first-install SD card tree for one firmware.

The release directory receives latest.json and the content-addressed store
files written by fujimod-release-manifest. The optional card tree contains
the firmware's loader at the root, A.JSN and STATE.JSN under
FUJIMOD/SYSTEM/<folder> (firmware_registry.release_folder, an 8.3 name), and
the same store files under FUJIMOD/SYSTEM/STORE.

The firmware argument is a tools/firmware_registry id. EXR Processor II uses
a shared stage 2. XPP currently takes a release-store loader build for
offline validation through --xpp-loader. Device-selected images also need
the matching original --stock-card for the full-image comparison.
Pinned inputs are downloaded and checked against
tools/sd_boot_v2_release_inputs.json, with verified downloads cached under
.tools/ota-release-inputs; one is published only when a mod or library in the
image declares it in `release_files`.

A mod image directory from `decomp/tools/mod.py build --mode image` adds
/firmware.patch: the tool builds the FujiMod update with
tools/firmware_update.py and the boot patch with tools.boot_patch.build, from
the firmware's published boot-patch facts and its registered stock update.
Its optional extensions.bin is published as /lib/extensions.bin. Built patches
are cached under .tools/ota-release-patch.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import urllib.error
import urllib.parse
import urllib.request
import uuid
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable

ROOT = Path(__file__).resolve().parents[1]

from tools import stock_facts
from tools import firmware_registry
from tools.bringup.locators import sd_boot_v2_autostart


def execution_root() -> Path:
    """The root this process runs in: a build step's scratch root, else the checkout."""
    from decomp.tools import ninja_graph
    return ninja_graph.execution_root() or ROOT

INPUTS_PATH = ROOT / "tools/sd_boot_v2_release_inputs.json"
INPUT_CACHE = ROOT / ".tools/ota-release-inputs"
FUJIMOD = ROOT / "fujimod"
MODS_DIRECTORY = ROOT / "decomp/mods"
LIBRARIES_DIRECTORY = MODS_DIRECTORY / "lib"

# One stage 2 serves every EXR Processor II body. The NAND bootloader hands it
# the body's release identity in r0, and tools/sd-card-loaders checks every other
# stage-2 fact against each body's catalog document before it builds the image.

STAGE2_IMAGE_LIMIT = 0x1F000
STAGE3_PATH = "/boot/fujimod.bin"
STAGE3_CAPACITY = 0x20000
PATCH_PATH = "/firmware.patch"
EXTENSIONS_PATH = "/lib/extensions.bin"
# The mod that confirms a release at REC; without it every boot counts as failed.
CONFIRMING_MOD = "sd-boot-v2-runtime"
PATCH_CACHE = ROOT / ".tools/ota-release-patch"
BOOT_PATCH_DOCUMENT = "boot-patch.generated.json"
STORE_DIRECTORY = "FUJIMOD/SYSTEM/STORE"
SYSTEM_DIRECTORY = "FUJIMOD/SYSTEM"
FIRST_INSTALL_GENERATION = 1

_RELEASE_PATH = re.compile(r"^/[^/\x00-\x1f\\]+(?:/[^/\x00-\x1f\\]+)*$")


def sha256_file(path: Path) -> str:
    with Path(path).open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def store_name(digest: str) -> str:
    """The camera store name for a full SHA-256 digest."""
    return digest[:8].upper() + "." + digest[8:11].upper()


def validate_release_path(path: str) -> None:
    if (
        not isinstance(path, str)
        or not path
        or len(path) > 127
        or not _RELEASE_PATH.fullmatch(path)
        or any(part in (".", "..") for part in path.split("/")[1:])
        or any(
            ord(character) < 32 or 0x7F <= ord(character) <= 0x9F
            for character in path
        )
    ):
        raise ValueError(
            f"invalid release path {path!r}: paths are absolute, contain no empty, "
            "'.' or '..' segments, and have no trailing slash"
        )


def validate_version(version: str) -> None:
    if (
        not isinstance(version, str)
        or not version.strip()
        or len(version) > 127
        or any(
            ord(character) < 32 or 0x7F <= ord(character) <= 0x9F
            for character in version
        )
    ):
        raise ValueError("version must be 1 to 127 characters without control characters")


@dataclass(frozen=True)
class PinnedInput:
    name: str
    path: Path
    release_path: str
    size: int
    sha256: str
    source: str


@dataclass(frozen=True)
class BuildResult:
    firmware: str
    identity: str
    version: str
    release: Path
    manifest: dict
    card: Path | None
    patch: Path | None = None


def download_pinned_input(
    name: str,
    record: dict,
    cache_dir: Path = INPUT_CACHE,
    opener=None,
) -> Path:
    """Download one pinned input and verify its size and SHA-256."""
    url = record.get("url")
    if not isinstance(url, str):
        raise ValueError(f"input {name!r} has no URL")
    parsed = urllib.parse.urlsplit(url)
    if parsed.scheme not in ("http", "https"):
        raise ValueError(f"input {name!r} URL must use http or https: {url}")
    filename = Path(urllib.parse.unquote(parsed.path)).name
    if not filename or filename in (".", ".."):
        raise ValueError(f"input {name!r} URL has no usable file name: {url}")
    digest = record.get("sha256")
    size = record.get("bytes")
    cache = Path(cache_dir) / digest / filename
    if cache.is_file() and cache.stat().st_size == size and sha256_file(cache) == digest:
        return cache

    opener = opener or urllib.request.urlopen
    request = urllib.request.Request(
        url, headers={"User-Agent": "FujiMod OTA release builder"}
    )
    try:
        with opener(request, timeout=60) as response:
            data = response.read()
    except (urllib.error.URLError, TimeoutError, OSError) as error:
        raise ValueError(f"input {name!r} download failed: {url}: {error}") from error
    if len(data) != size:
        raise ValueError(
            f"input {name!r} downloaded {len(data)} bytes, expected {size} from {url}"
        )
    actual = hashlib.sha256(data).hexdigest()
    if actual != digest:
        raise ValueError(
            f"input {name!r} downloaded SHA-256 {actual}, expected {digest} from {url}"
        )
    cache.parent.mkdir(parents=True, exist_ok=True)
    temporary = cache.with_name(cache.name + "." + uuid.uuid4().hex + ".tmp")
    try:
        temporary.write_bytes(data)
        temporary.replace(cache)
    finally:
        temporary.unlink(missing_ok=True)
    return cache


def load_pinned_inputs(
    path: Path = INPUTS_PATH,
    *,
    cache_dir: Path = INPUT_CACHE,
    opener=None,
) -> dict[str, PinnedInput]:
    """Read every pin, downloading and verifying its bytes."""
    path = Path(path)
    try:
        document = json.loads(path.read_text())
    except json.JSONDecodeError as error:
        raise ValueError(f"{path}: invalid JSON: {error}") from error
    if document.get("schema") != 1 or not isinstance(document.get("inputs"), dict):
        raise ValueError(f"{path}: expected schema 1 and an inputs object")

    inputs: dict[str, PinnedInput] = {}
    for name, record in document["inputs"].items():
        if not isinstance(record, dict):
            raise ValueError(f"{path}: input {name!r} is not an object")
        size = record.get("bytes")
        digest = record.get("sha256")
        if not isinstance(size, int) or size < 0:
            raise ValueError(f"{path}: input {name!r} has no valid byte count")
        if not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest):
            raise ValueError(f"{path}: input {name!r} has no valid SHA-256")
        release_path = record.get("release_path")
        validate_release_path(release_path)
        location = download_pinned_input(name, record, Path(cache_dir), opener)
        actual_size = location.stat().st_size
        if actual_size != size:
            raise ValueError(
                f"{path}: input {name!r} is {actual_size} bytes, expected {size}"
            )
        actual_digest = sha256_file(location)
        if actual_digest != digest:
            raise ValueError(
                f"{path}: input {name!r} SHA-256 is {actual_digest}, expected {digest}"
            )
        if name == "cert" and b"-----BEGIN CERTIFICATE-----" not in location.read_bytes():
            raise ValueError(f"{path}: input {name!r} is not a PEM certificate bundle")
        inputs[name] = PinnedInput(
            name=name,
            path=location,
            release_path=release_path,
            size=size,
            sha256=digest,
            source=record["url"],
        )

    for required in ("cert",):
        if required not in inputs:
            raise ValueError(f"{path}: missing the {required!r} input")
    return inputs


def declared_release_files(
    mod_image: Path, inputs: dict[str, PinnedInput], *, metadata_inputs: set[Path] | None = None
) -> set[str]:
    """The release paths the mods and libraries in `mod_image` declare.

    A release publishes a pinned input only when a mod or library in the image
    declares it in `release_files`, so a build without the component that reads
    a file does not carry it. The trust bundle belongs to the library whose
    client verifies against it, not to each mod that calls that library. A
    declaration naming a path no pinned input provides is refused rather than
    silently dropped."""
    try:
        manifest = json.loads((Path(mod_image) / "manifest.json").read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"{mod_image}: no readable mod image manifest") from error
    provided = {item.release_path for item in inputs.values()}
    declared: set[str] = set()

    def declare(metadata: Path) -> dict:
        if metadata_inputs is not None:
            metadata_inputs.add(metadata)
        document = json.loads(metadata.read_text())
        paths = document.get("release_files") or []
        if not isinstance(paths, list):
            raise ValueError(f"{metadata}: release_files must be a list")
        for path in paths:
            validate_release_path(path)
            if path not in provided:
                raise ValueError(
                    f"{metadata}: release file {path!r} has no pinned input in "
                    f"{INPUTS_PATH.relative_to(ROOT)}"
                )
            declared.add(path)
        return document

    def name_of(entry) -> str:
        return str(entry.get("name") if isinstance(entry, dict) else entry)

    # The XPP image records its selected extension libraries explicitly.
    # Older images derive their closure from each mod's extension metadata.
    pending = [name_of(entry) for entry in manifest.get("libs") or []]
    extension_libs = manifest.get("extension_libs")
    if extension_libs is not None:
        pending += [name_of(entry) for entry in extension_libs]
    port_directories = None
    for entry in manifest.get("mods") or []:
        name = name_of(entry)
        directory = entry.get("directory") if isinstance(entry, dict) else None
        metadata = (ROOT / directory if directory else MODS_DIRECTORY / name) / "mod.json"
        if not metadata.is_file():
            # XPP image manifests list resident library owners alongside mods.
            # The image linker gives the event library's assembly its own owner.
            library = "event" if name == "lib-event-boot" else name.removeprefix("lib-")
            if name.startswith("lib-") and (LIBRARIES_DIRECTORY / library / "lib.json").is_file():
                pending.append(library)
                continue
            if port_directories is None:
                from tools.sd_boot.xpp_availability import compiled_mod_directories

                port_directories = compiled_mod_directories(manifest.get("target"))
            if name not in port_directories:
                raise ValueError(f"{mod_image}: no metadata for mod {name!r}")
            metadata = port_directories[name] / "mod.json"
        extension = declare(metadata).get("extension")
        if extension_libs is None and isinstance(extension, dict):
            pending += [str(name) for name in extension.get("libs") or []]
    seen: set[str] = set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        metadata = LIBRARIES_DIRECTORY / name / "lib.json"
        if metadata.is_file():
            library = declare(metadata)
            if extension_libs is None:
                pending += [str(lib) for lib in library.get("libs") or []]
    return declared


def stage2_for(entry: dict, image_path: Path | None = None) -> tuple[bytes, str]:
    """Return the shared stage 2 and the body's release identity."""
    firmware_id = entry["id"]
    if not sd_boot_v2_autostart.supported(entry):
        raise ValueError(
            f"{firmware_id}: stage 2 is built for {sd_boot_v2_autostart.EXR2} bodies only"
        )
    if image_path is None:
        from tools.sd_v2_build import prepare_stage2
        image_path = prepare_stage2()
    image_path = Path(image_path)
    try:
        image = image_path.read_bytes()
    except OSError as error:
        raise ValueError(f"{firmware_id}: cannot read stage 2 {image_path}: {error}") from error
    if not image:
        raise ValueError(f"{firmware_id}: stage 2 {image_path} is empty")
    if len(image) > STAGE2_IMAGE_LIMIT:
        raise ValueError(
            f"{firmware_id}: stage 2 {image_path} is {len(image)} bytes, "
            f"above the {STAGE2_IMAGE_LIMIT:#x}-byte chainable limit"
        )
    return image, firmware_registry.release_identity(firmware_id)


def xpp_boot_files(entry: dict, loader: Path) -> tuple[dict[str, bytes], int]:
    """Validate a fixed-loader build before pairing it with the release."""
    from tools.boot_patch.xpp import load_facts

    firmware_id = entry["id"]
    if entry["generation"]["processor"] != "X-Processor Pro":
        raise ValueError(f"{firmware_id}: --xpp-loader requires X-Processor Pro")
    facts = load_facts(firmware_id)
    manifest = json.loads((loader / "manifest.json").read_text())
    release_store = manifest.get("release_store", {})
    capacity = release_store.get("patch_capacity")
    if (
        manifest.get("format_version") != 1
        or manifest.get("kind") != "xpp-fixed-sd-boot-v2-loader"
        or manifest.get("firmware_id") != firmware_id
        or manifest.get("source_sha256") != entry["source"]["sha256"]
        or release_store.get("record_address") != facts["release_record_space"]["address"]
        or type(capacity) is not int
        or not 0 < capacity <= facts["staging"]["size"]
    ):
        raise ValueError(f"{loader}: expected a release-store loader for {firmware_id}")
    from tools.sd_boot import xpp_sd_autostart

    files = {}
    names = ["ffboot.bin", "ffsys.bin"]
    opt_in = xpp_sd_autostart.MANIFEST_NAME
    if opt_in in manifest.get("files", {}):
        names.append(opt_in)
    for name in names:
        data = (loader / name).read_bytes()
        declared = manifest.get("files", {}).get(name, {})
        if not data or declared != {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}:
            raise ValueError(f"{loader / name}: does not match the loader manifest")
        files[name] = data
    if opt_in in files:
        expected = xpp_sd_autostart.sd_card_manifest(
            files["ffboot.bin"], xpp_sd_autostart.load_facts(firmware_id)
        )
        if files[opt_in] != expected:
            raise ValueError(f"{loader / opt_in}: does not describe the paired loader")
    return files, capacity


def support(entry: dict) -> str | None:
    """Why this body cannot build a first-install SD boot v2 image, or None.

    The unit is the processor platform, not one body: stage 2 receives the
    body's release identity, and every other fact comes from the body's own
    published catalog documents. A body gains support by publishing those
    documents, not by a name list here, and loses it while the confirming
    runtime mod lists it as `unported`."""
    if not sd_boot_v2_autostart.supported(entry):
        return f"{entry['id']}: stage 2 is built for {sd_boot_v2_autostart.EXR2} bodies only"
    try:
        boot_patch_facts(entry)
    except ValueError as error:
        return f"{entry['id']}: {error}"
    unported = json.loads((ROOT / "decomp/mods" / CONFIRMING_MOD / "mod.json").read_text()).get("unported", {})
    if entry["id"] in unported:
        return f"{entry['id']}: {CONFIRMING_MOD} is not ported: {unported[entry['id']]}"
    return None


def xpp_support(entry: dict) -> str | None:
    """Why this X-Processor Pro body cannot ship SD boot v2 + SD autostart, or None.

    Kept separate from support(): that helper selects EXR Processor II bodies for
    the shared stage-2 image, and tools/ci/bodies.py uses it to pick CI bodies.
    An XPP body needs its fixed-loader boot-patch facts, SD autostart facts and a
    ported confirming runtime instead."""
    from tools.boot_patch import xpp
    from tools.sd_boot import xpp_sd_autostart

    if entry.get("generation", {}).get("processor") != "X-Processor Pro":
        return f"{entry['id']}: not an X-Processor Pro body"
    facts_file = stock_facts.firmware_file(entry, "sd-boot-v2.json")
    if not facts_file.is_file():
        return f"{entry['id']}: no SD boot v2 boot-patch facts"
    try:
        xpp.load_facts(entry["id"])
    except (OSError, KeyError, ValueError) as error:
        return f"{entry['id']}: {error}"
    autostart_file = stock_facts.firmware_file(entry, "sd-autostart.json")
    if not autostart_file.is_file():
        return f"{entry['id']}: no SD autostart facts"
    try:
        xpp_sd_autostart.load_facts(entry["id"])
    except (OSError, KeyError, ValueError) as error:
        return f"{entry['id']}: {error}"
    unported = json.loads((ROOT / "decomp/mods" / CONFIRMING_MOD / "mod.json").read_text()).get("unported", {})
    if entry["id"] in unported:
        return f"{entry['id']}: {CONFIRMING_MOD} is not ported: {unported[entry['id']]}"
    return None


def stage3_for(path: Path) -> Path:
    path = Path(path)
    if not path.is_file():
        raise ValueError(f"stage 3 is not a file: {path}")
    size = path.stat().st_size
    if size == 0:
        raise ValueError(f"stage 3 is empty: {path}")
    if size > STAGE3_CAPACITY:
        raise ValueError(
            f"stage 3 is {size} bytes, above the {STAGE3_CAPACITY:#x}-byte load capacity"
        )
    return path


def boot_patch_facts(entry: dict) -> dict:
    """The firmware's published boot-patch facts from the FujiMod catalog."""
    if entry["generation"]["processor"] == "X-Processor Pro":
        from tools.boot_patch.xpp import load_facts

        return load_facts(entry["id"])

    from tools.bringup.catalog_files import catalog_firmwares

    directories = [
        directory for firmware, _, directory in catalog_firmwares() if firmware["id"] == entry["id"]
    ]
    if len(directories) != 1:
        raise ValueError(f"{entry['id']}: expected one catalog firmware document")
    path = directories[0] / BOOT_PATCH_DOCUMENT
    if not path.is_file():
        raise ValueError(f"{entry['id']}: no published boot-patch facts at {path}")
    try:
        facts = json.loads(path.read_text())
    except json.JSONDecodeError as error:
        raise ValueError(f"{path}: invalid JSON") from error
    if facts.get("firmware_id") != entry["id"]:
        raise ValueError(
            f"{path}: boot-patch facts are for {facts.get('firmware_id')!r}, "
            f"expected {entry['id']!r}"
        )
    if facts.get("update_sha256") != entry["source"]["sha256"]:
        raise ValueError(f"{path}: boot-patch facts describe another stock update")
    return facts


def build_firmware_patch(
    firmware_id: str,
    mod_image: Path,
    *,
    facts: dict | None = None,
    official_dat: Path | None = None,
    stock_card: Path | None = None,
    output: Path | None = None,
    shared_selector: int | None = None,
) -> Path:
    """Build /firmware.patch from a mod image build and the registered stock DAT."""
    from tools import firmware_update
    from tools.boot_patch.build import build_boot_patch

    entry = firmware_registry.load(firmware_id)
    if facts is None:
        facts = boot_patch_facts(entry)
    official = (
        Path(official_dat)
        if official_dat is not None
        else firmware_registry.source_path(entry)
    )
    if not official.is_file():
        raise ValueError(f"{firmware_id}: the registered stock update is not at {official}")
    mod_image = Path(mod_image)
    if not (mod_image / "manifest.json").is_file():
        raise ValueError(f"{mod_image}: no mod image manifest.json")
    manifest = json.loads((mod_image / "manifest.json").read_text())
    if CONFIRMING_MOD not in {mod["name"] for mod in manifest.get("mods") or []}:
        reasons = [
            reason["message"]
            for row in manifest.get("availability") or []
            if row.get("name") == CONFIRMING_MOD
            for reason in row.get("reasons") or [] if reason.get("message")
        ]
        detail = ": " + "; ".join(reasons) if reasons else ""
        raise ValueError(
            f"{mod_image}: the image does not include {CONFIRMING_MOD}, so the camera "
            f"would never confirm the release and would fall back after two boots{detail}"
        )

    if entry["generation"]["processor"] == "X-Processor Pro":
        # XPP compares against the composed RAM image. Selected targets need
        # their original stock card and have no top-level <firmware>.json.
        from tools.boot_patch import xpp
        from tools.sd_boot.xpp_mods import check_stock_selection

        check_stock_selection(firmware_id, manifest.get("device_selector"), stock_card)
        if shared_selector is None:
            patch = xpp.build(facts, official, mod_image, stock_card=stock_card)
        else:
            if manifest.get("device_selector") != shared_selector:
                raise ValueError("Image and shared loader selectors differ")
            patch = xpp.build(facts, official, mod_image, stock_card=stock_card, shared_selector=shared_selector)
    else:
        if stock_card is not None:
            raise ValueError("--stock-card requires an XPP device-selected image")
        target = json.loads((ROOT / "decomp/mods/targets" / f"{firmware_id}.json").read_text())
        our_dat = firmware_update.build(firmware_id, mod_image)[0] if target.get("flash_update") else None
        patch = build_boot_patch(facts, official, mod_image, our_dat)
    digest = hashlib.sha256(patch).hexdigest()
    destination = Path(output) if output is not None else PATCH_CACHE / f"{digest[:16]}.patch"
    if destination.is_file() and sha256_file(destination) == digest:
        return destination
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(destination.name + "." + uuid.uuid4().hex + ".tmp")
    try:
        temporary.write_bytes(patch)
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)
    return destination


def release_files(
    inputs: dict[str, PinnedInput],
    declared: set[str],
    stage3: Path | None,
    patch: Path | None = None,
    extensions: Path | None = None,
) -> list[tuple[str, Path]]:
    """Every (release path, source file) the release manifest lists.

    `declared` names the pinned inputs the image's mods declared; none is
    published without a declaration."""
    pinned = {item.release_path: item for item in inputs.values()}
    files = [(pinned[path].release_path, pinned[path].path) for path in sorted(declared)]
    if stage3 is not None:
        files.append((STAGE3_PATH, stage3))
    if patch is not None:
        files.append((PATCH_PATH, patch))
    if extensions is not None:
        files.append((EXTENSIONS_PATH, extensions))
    return sorted(files)


def manifest_tool() -> Path:
    """Build and return fujimod-release-manifest."""
    # The checkout's mise environment pins the Rust toolchain; a shell
    # outside it may have cargo on PATH but no default toolchain.
    mise = shutil.which("mise")
    if mise is None:
        raise RuntimeError("mise is unavailable; cannot build fujimod-release-manifest")
    target = FUJIMOD / "target"
    result = subprocess.run(
        [
            mise,
            "exec",
            "--",
            "cargo",
            "build",
            "--quiet",
            "--manifest-path",
            str(FUJIMOD / "Cargo.toml"),
            "-p",
            "fujimod-release-manifest",
            "--target-dir",
            str(target),
        ],
        cwd=ROOT,
        text=True,
        capture_output=True,
    )
    if result.returncode != 0:
        raise RuntimeError(
            "cannot build fujimod-release-manifest:\n"
            + (result.stderr or result.stdout)
        )
    executable = target / "debug/fujimod-release-manifest"
    if not executable.is_file():
        raise RuntimeError(f"cargo did not write {executable}")
    return executable


def run_manifest_tool(
    executable: Path,
    identity: str,
    version: str,
    release: Path,
    files: list[tuple[str, Path]],
) -> None:
    release.mkdir(parents=True, exist_ok=True)
    pairs = [f"{manifest_path}={source}" for manifest_path, source in files]
    root = execution_root()
    commit = subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=root, text=True
    ).strip()
    date = subprocess.check_output(
        ["git", "show", "-s", "--format=%cs", "HEAD"], cwd=root, text=True
    ).strip()
    metadata = ["--date", date, "--commit", commit]
    notes_path = root / "release-notes" / f"{version}.md"
    if notes_path.is_file():
        for note in release_note_bullets(notes_path):
            metadata.extend(("--note", note))
    result = subprocess.run(
        [
            str(executable),
            "--firmware",
            identity,
            "--version",
            version,
            *metadata,
            "--output",
            str(release),
            "--",
            *pairs,
        ],
        cwd=root,
        text=True,
        capture_output=True,
    )
    if result.returncode != 0:
        raise RuntimeError(
            "fujimod-release-manifest failed:\n" + (result.stderr or result.stdout)
        )


def release_note_bullets(path: Path) -> list[str]:
    """Return up to eight Markdown bullets, bounded by UTF-8 byte length."""
    notes = []
    for line in path.read_text().splitlines():
        line = line.strip()
        if not line.startswith("- "):
            continue
        note = line[2:].strip()
        while len(note.encode("utf-8")) > 64:
            note = note[:-1]
        if note:
            notes.append(note)
        if len(notes) == 8:
            break
    return notes


def validate_release(
    release: Path,
    identity: str,
    version: str,
    files: list[tuple[str, Path]],
) -> dict:
    """Check the tool's manifest and store files against the exact inputs."""
    manifest_path = release / "latest.json"
    try:
        document = json.loads(manifest_path.read_text())
    except (OSError, json.JSONDecodeError) as error:
        raise ValueError(f"{manifest_path}: cannot read release manifest: {error}") from error
    if not {"firmware", "version", "fs"} <= set(document) or set(document) - {
        "firmware", "version", "date", "commit", "notes", "fs"
    }:
        raise ValueError(f"{manifest_path}: unexpected fields")
    if document["firmware"] != identity:
        raise ValueError(
            f"{manifest_path}: firmware is {document['firmware']!r}, expected {identity!r}"
        )
    if document["version"] != version:
        raise ValueError(
            f"{manifest_path}: version is {document['version']!r}, expected {version!r}"
        )
    fs = document["fs"]
    if not isinstance(fs, dict):
        raise ValueError(f"{manifest_path}: fs is not an object")

    expected: dict[str, tuple[str, int]] = {}
    for name, source in files:
        validate_release_path(name)
        expected[name] = (sha256_file(source), source.stat().st_size)
    if set(fs) != set(expected):
        raise ValueError(
            f"{manifest_path}: fs paths {sorted(fs)} do not match {sorted(expected)}"
        )
    for name, (digest, size) in expected.items():
        entry = fs[name]
        if not isinstance(entry, dict) or entry.get("sha256") != digest or entry.get("size") != size:
            raise ValueError(f"{manifest_path}: entry for {name!r} does not match the input")

    names = {"latest.json"}
    for name, (digest, size) in expected.items():
        store = store_name(digest)
        names.add(store)
        path = release / store
        if not path.is_file():
            raise ValueError(f"{manifest_path}: missing store file {store} for {name!r}")
        if path.stat().st_size != size or sha256_file(path) != digest:
            raise ValueError(f"{release}: store file {store} does not match {name!r}")
    actual = {entry.name for entry in release.iterdir() if entry.is_file()}
    extra_directories = [entry.name for entry in release.iterdir() if not entry.is_file()]
    if actual != names or extra_directories:
        raise ValueError(
            f"{release}: unexpected release files {sorted(actual ^ names)}"
            + (f" and directories {sorted(extra_directories)}" if extra_directories else "")
        )
    return document


def write_json(path: Path, document: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as output:
        output.write(json.dumps(document, indent=2, ensure_ascii=False) + "\n")


def first_install_manifest(manifest: dict) -> dict:
    identity = manifest["firmware"]
    folder = firmware_registry.release_folder(identity)
    return {
        **({"firmware": identity} if identity.startswith(folder + "-") else {}),
        "gen": FIRST_INSTALL_GENERATION,
        "version": manifest["version"],
        "fs": {
            path: entry["sha256"]
            for path, entry in sorted(manifest["fs"].items())
        },
    }


def first_install_state() -> dict:
    return {
        "a": {
            "gen": FIRST_INSTALL_GENERATION,
            "attempts": 0,
            "confirmed": False,
        },
        "b": {"gen": -1, "attempts": 0, "confirmed": False},
        "stage2": {"attempts": 0, "confirmed": False},
    }


def write_card_tree(
    card: Path,
    boot_files: dict[str, bytes],
    manifest: dict,
    release: Path,
) -> None:
    folder = firmware_registry.release_folder(manifest["firmware"])
    if card.exists() and (not card.is_dir() or any(card.iterdir())):
        raise ValueError(f"card directory must be absent or empty: {card}")
    card.mkdir(parents=True, exist_ok=True)
    for name, data in boot_files.items():
        (card / name).write_bytes(data)

    store = card / STORE_DIRECTORY
    store.mkdir(parents=True, exist_ok=True)
    for entry in manifest["fs"].values():
        name = store_name(entry["sha256"])
        shutil.copyfile(release / name, store / name)

    system = card / SYSTEM_DIRECTORY / folder
    write_json(system / "A.JSN", first_install_manifest(manifest))
    write_json(system / "STATE.JSN", first_install_state())


def check_card_tree(card: Path, boot_files: dict[str, bytes], manifest: dict) -> None:
    """Check an SD card tree against the release store names and boot state."""
    folder = firmware_registry.release_folder(manifest["firmware"])
    expected = {
        *boot_files,
        f"{SYSTEM_DIRECTORY}/{folder}/A.JSN",
        f"{SYSTEM_DIRECTORY}/{folder}/STATE.JSN",
    }
    for entry in manifest["fs"].values():
        expected.add(f"{STORE_DIRECTORY}/{store_name(entry['sha256'])}")
    actual = {
        entry.relative_to(card).as_posix()
        for entry in card.rglob("*")
        if entry.is_file()
    }
    if actual != expected:
        raise ValueError(
            f"{card}: card tree differs: missing {sorted(expected - actual)}, "
            f"extra {sorted(actual - expected)}"
        )
    for name, data in boot_files.items():
        if (card / name).read_bytes() != data:
            raise ValueError(f"{card / name}: differs from the loader image")

    system = card / SYSTEM_DIRECTORY / folder
    expected_manifest = first_install_manifest(manifest)
    try:
        actual_manifest = json.loads((system / "A.JSN").read_text())
    except json.JSONDecodeError as error:
        raise ValueError(f"{card}: A.JSN is invalid JSON") from error
    if actual_manifest != expected_manifest:
        raise ValueError(f"{card}: A.JSN does not describe the packaged release")
    expected_state = first_install_state()
    try:
        actual_state = json.loads((system / "STATE.JSN").read_text())
    except json.JSONDecodeError as error:
        raise ValueError(f"{card}: STATE.JSN is invalid JSON") from error
    if actual_state != expected_state:
        raise ValueError(f"{card}: STATE.JSN does not start a first-install count")

    for path, digest in actual_manifest["fs"].items():
        validate_release_path(path)
        store = card / STORE_DIRECTORY / store_name(digest)
        if sha256_file(store) != digest:
            raise ValueError(f"{card}: store file for {path!r} does not match its digest")


def build(
    firmware_id: str,
    version: str,
    release: Path,
    card: Path | None = None,
    stage3: Path | None = None,
    mod_image: Path | None = None,
    *,
    inputs_path: Path = INPUTS_PATH,
    cache_dir: Path = INPUT_CACHE,
    stage2_path: Path | None = None,
    xpp_loader: Path | None = None,
    stock_card: Path | None = None,
    manifest_executable: Path | None = None,
    opener=None,
    patch_output: Path | None = None,
    patch: Path | None = None,
    extensions: Path | None = None,
    release_paths: Iterable[str] = (),
) -> BuildResult:
    """Build the release and optional first-install card tree.

    A mod image directory adds /firmware.patch, built from that image and the
    registered stock update, and /lib/extensions.bin when it contains
    extensions.bin. `extensions` names the pack directly for a resident image
    that is installed separately, such as a runtime artifact.

    Pinned inputs such as /etc/ssl/cert.pem are published only when a mod or
    library in the image declares them in `release_files`; `release_paths`
    declares extra ones for a harness that assembles a card without a mod
    image.
    """
    entry = firmware_registry.load(firmware_id)
    if stock_card is not None and (xpp_loader is None or patch is not None):
        raise ValueError("--stock-card requires --xpp-loader and a patch built from the mod image")
    # Refuse unusable output directories before building or reading any loader.
    release = Path(release)
    if release.exists() and not release.is_dir():
        raise ValueError(f"release output is not a directory: {release}")
    if card is not None:
        card = Path(card)
        release_resolved, card_resolved = release.resolve(), card.resolve()
        if (
            release_resolved == card_resolved
            or release_resolved.is_relative_to(card_resolved)
            or card_resolved.is_relative_to(release_resolved)
        ):
            raise ValueError("release output and card tree must use separate directories")
        if card.exists() and (not card.is_dir() or any(card.iterdir())):
            raise ValueError(f"card directory must be absent or empty: {card}")
    patch_capacity = None
    if xpp_loader is None:
        stage2, identity = stage2_for(entry, stage2_path)
        boot_files = {"FM_EXR2.BIN": stage2}
    else:
        if stage2_path is not None or stage3 is not None or mod_image is None:
            raise ValueError("--xpp-loader requires --mod-image and uses its own boot files")
        boot_files, patch_capacity = xpp_boot_files(entry, Path(xpp_loader))
        identity = firmware_registry.release_identity(firmware_id)
    validate_version(version)
    stage3_path = stage3_for(stage3) if stage3 is not None else None

    patch_path = None
    if patch is not None:
        patch_path = Path(patch)
        if not patch_path.is_file():
            raise ValueError(f"{patch_path}: prepared firmware patch is not a file")
    elif mod_image is not None:
        options = {} if stock_card is None else {"stock_card": stock_card}
        patch_path = build_firmware_patch(firmware_id, mod_image, output=patch_output, **options)
    if patch_capacity is not None and patch_path.stat().st_size > patch_capacity:
        raise ValueError(f"{patch_path}: exceeds the XPP loader's {patch_capacity:#x}-byte patch capacity")
    extensions_path = None
    if extensions is not None:
        extensions_path = Path(extensions)
        if not extensions_path.is_file():
            raise ValueError(f"{extensions_path}: extension pack is not a file")
    elif mod_image is not None:
        candidate = Path(mod_image) / "extensions.bin"
        if candidate.is_file():
            extensions_path = candidate
    inputs = load_pinned_inputs(inputs_path, cache_dir=cache_dir, opener=opener)
    declared = set(release_paths)
    if mod_image is not None:
        declared |= declared_release_files(mod_image, inputs)
    provided = {item.release_path for item in inputs.values()}
    for path in sorted(declared):
        validate_release_path(path)
        if path not in provided:
            raise ValueError(f"no pinned release input provides {path}")
    files = release_files(inputs, declared, stage3_path, patch_path, extensions_path)
    executable = manifest_executable or manifest_tool()
    run_manifest_tool(executable, identity, version, release, files)
    manifest = validate_release(release, identity, version, files)
    if card is not None:
        write_card_tree(card, boot_files, manifest, release)
        check_card_tree(card, boot_files, manifest)
    return BuildResult(
        firmware=firmware_id,
        identity=identity,
        version=version,
        release=release,
        manifest=manifest,
        card=card,
        patch=patch_path,
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", required=True, help="firmware_registry id, for example x70-110")
    parser.add_argument("--version", required=True, help="release version")
    parser.add_argument("--output", type=Path, required=True, help="release output directory")
    parser.add_argument("--card", type=Path, required=True, help="first-install card directory")
    parser.add_argument("--stage3", type=Path, help="optional stage-3 boot program")
    parser.add_argument("--stock-card", type=Path, help="Original stock card for a device-selected XPP image")
    parser.add_argument("--xpp-loader", type=Path, help="XPP release-store loader build for offline validation")
    parser.add_argument(
        "--mod-image",
        type=Path,
        help="mod.py image build directory to build /firmware.patch from",
    )
    parser.add_argument("--inputs", type=Path, default=INPUTS_PATH, help=argparse.SUPPRESS)
    parser.add_argument("--patch-output", type=Path, help=argparse.SUPPRESS)
    parser.add_argument(
        "--manifest-tool", type=Path, help="use an existing fujimod-release-manifest"
    )
    args = parser.parse_args()
    try:
        result = build(
            args.firmware,
            args.version,
            args.output,
            args.card,
            stage3=args.stage3,
            mod_image=args.mod_image,
            xpp_loader=args.xpp_loader,
            stock_card=args.stock_card,
            inputs_path=args.inputs,
            manifest_executable=args.manifest_tool,
            patch_output=args.patch_output,
        )
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{error}\n")
    print(f"release: {result.release}")
    print(f"card: {result.card}")
    if result.patch is not None:
        print(f"patch: {result.patch}")
    if args.stage3 is not None and result.patch is not None:
        # Stage 3 and its patch make an SD boot v2 release for this body.
        from tools.bringup import progress

        progress.record(firmware_registry.load(args.firmware), "sd-boot-v2-fujimod-built", "pass",
                        source="tools.sd_boot_v2_release")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
