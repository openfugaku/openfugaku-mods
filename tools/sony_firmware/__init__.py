"""Hash-pinned Sony FDAT extraction using the upstream fwtool implementation."""

import json
import os
from pathlib import Path
import re
import subprocess
import sys

EXTRACTOR_URL = "https://github.com/ma1co/fwtool.py"
EXTRACTOR_REVISION = "cdba742b73eed5981480c326aeb30033aabf0223"


def checked_members(entry, extracted):
    """Check every declared member before publishing any analysis mapping."""
    from tools.firmware_registry import RegistryError, file_sha256

    members = []
    for spec in entry["unpack"]["members"]:
        member = (extracted / spec["member"]).resolve()
        if not member.is_relative_to(extracted.resolve()):
            raise RegistryError("Sony member escapes the extraction directory")
        if not member.is_file() or member.stat().st_size != spec["size"]:
            raise RegistryError(f"Sony member missing or wrong size: {spec['member']}")
        if file_sha256(member) != spec["sha256"]:
            raise RegistryError(f"Sony member hash mismatch: {spec['member']}")
        members.append((spec, member))
    return members


def unpack(entry, force=False, unit=None):
    from tools.firmware_registry import ROOT, RegistryError, elf, file_sha256, path, source_path

    if unit is not None:
        raise RegistryError("Sony FDAT exposes one declared analysis image")
    source = source_path(entry)
    if source.stat().st_size != entry["source"]["size"] or file_sha256(source) != entry["source"]["sha256"]:
        raise RegistryError("Sony updater differs from its registered source")
    extractor = Path(os.environ.get("SONY_FWTOOL_ROOT", ROOT / "toolchains/sony-fwtool")).resolve()
    if not (extractor / "fwtool.py").is_file():
        raise RegistryError(f"Clone {EXTRACTOR_URL} at {EXTRACTOR_REVISION} into {extractor}; "
                            "run with a Python environment containing pycryptodomex and pyyaml")
    revision = subprocess.check_output(["git", "-C", str(extractor), "rev-parse", "HEAD"], text=True).strip()
    if revision != EXTRACTOR_REVISION or subprocess.run(
        ["git", "-C", str(extractor), "diff", "--quiet", "HEAD", "--", "fwtool.py", "fwtool"]
    ).returncode:
        raise RegistryError("Sony extractor does not match its pinned upstream revision")
    output = path(entry, "mapped")
    if not output.resolve().is_relative_to((ROOT / ".tools/firmware").resolve()):
        raise RegistryError("Sony extraction must remain under the firmware cache")
    if (output / "manifest.json").exists() and not force:
        raise RegistryError(f"{output} exists; pass --force to verify and republish it")
    extracted = output / "extracted"
    if not extracted.exists():
        output.mkdir(parents=True, exist_ok=True)
        subprocess.run([sys.executable, str(extractor / "fwtool.py"), "unpack", "-f", str(source),
                        "-o", str(extracted)], check=True)
    members = checked_members(entry, extracted)
    sections, artifacts, strings = [], [], []
    for spec, member in members:
        record = dict(name=spec["name"], file=str(member.relative_to(ROOT)),
                      size=spec["size"], sha256=spec["sha256"])
        artifacts.append(record)
        if spec.get("analysis_image"):
            data = member.read_bytes()
            sections.append(dict(record, address=0, executable=True))
            strings.extend(f"{spec['name']}\t0x{m.start():08x}\t{m[0].decode('ascii')}\n"
                           for m in re.finditer(rb"[ -~]{4,}", data))
    if len(sections) != 1:
        raise RegistryError("Sony entry must declare exactly one image for offset-based analysis")
    image = (ROOT / sections[0]["file"]).read_bytes()
    elf_path = output / f"{entry['id']}.elf"
    elf_path.write_bytes(elf("arm32", 0x30, [(0, image, len(image), 7)]))
    (output / "strings.tsv").write_text("".join(strings))
    manifest = dict(firmware_id=entry["id"], source_sha256=entry["source"]["sha256"],
                    arch="arm32", aliases=[0], elf=str(elf_path.relative_to(ROOT)), sections=sections,
                    artifacts=artifacts, unmapped_BSS=[], extractor_revision=revision,
                    notes=entry["unpack"]["limits"])
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest
