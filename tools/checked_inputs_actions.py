"""Leaf actions for the build-inputs Ninja graph.

One action materializes a Git LFS file. The other unpacks one firmware update
into the registry's ignored output. Both write only the paths the graph names.
"""

from __future__ import annotations

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

if not __package__:
    pass

from tools import firmware_registry
from tools.workspace import lfs
from tools.workspace.file_clone import clone_file


@contextmanager
def _registry_root(root: Path):
    """Resolve registry paths under the checkout that requested this action."""
    previous_root, previous_firmware = firmware_registry.ROOT, firmware_registry.FIRMWARE
    firmware_registry.ROOT = root
    firmware_registry.FIRMWARE = root / 'firmware'
    try:
        yield
    finally:
        firmware_registry.ROOT, firmware_registry.FIRMWARE = previous_root, previous_firmware


def main_checkout(root: Path) -> Path:
    """The main checkout that owns the repository of ``root``."""
    completed = subprocess.run(
        ['git', 'rev-parse', '--path-format=absolute', '--git-common-dir'],
        cwd=root, capture_output=True, text=True, check=True)
    return Path(completed.stdout.strip()).parent


def _replace(partial: Path, output: Path) -> None:
    if output.is_file():
        shutil.copymode(output, partial)
    os.replace(partial, output)


def materialize_lfs(record_path: Path, output: Path, *, root: Path | None = None) -> None:
    """Clone the pointer's content from the main checkout, or smudge it.

    The main checkout may already hold the object, commonly because another
    checkout fetched it. Cloning it copy-on-write costs no extra disk. The
    standard smudge handles every other case and downloads exactly one object.
    """
    root = Path(root or firmware_registry.ROOT)
    record = json.loads(Path(record_path).read_text())
    name, oid, size = record['path'], record['oid'], int(record['size'])
    output = Path(output)
    if output.resolve() != (root / name).resolve():
        raise ValueError(f'LFS output {output} is not {name}')
    lfs.configure_clean_filter(root)
    main = main_checkout(root)
    source = main / name
    if (source != output and source.is_file() and lfs.pointer(source) is None
            and source.stat().st_size == size
            and firmware_registry.file_sha256(source) == oid):
        output.parent.mkdir(parents=True, exist_ok=True)
        partial = output.with_name(f'.{output.name}.lfs-fill')
        partial.unlink(missing_ok=True)
        try:
            clone_file(source, partial)
            _replace(partial, output)
        finally:
            partial.unlink(missing_ok=True)
        lfs.refresh_stat([name], root)
        return
    text = (lfs.POINTER + f'oid sha256:{oid}\nsize {size}\n'.encode())
    output.parent.mkdir(parents=True, exist_ok=True)
    partial = output.with_name(f'.{output.name}.lfs-fill')
    environment = {key: value for key, value in os.environ.items()
                   if key != 'GIT_LFS_SKIP_SMUDGE'}
    try:
        with partial.open('wb') as stream:
            completed = subprocess.run(
                ['git', '-c', 'lfs.fetchexclude=', 'lfs', 'smudge', '--', name],
                cwd=root, input=text, stdout=stream, stderr=subprocess.PIPE,
                env=environment)
        if completed.returncode != 0:
            detail = completed.stderr.decode(errors='replace').strip()
            raise RuntimeError(f'git lfs smudge {name} failed: {detail}')
        if partial.stat().st_size != size or lfs.pointer(partial) is not None:
            raise RuntimeError(f'git lfs smudge {name} produced the wrong file')
        if firmware_registry.file_sha256(partial) != oid:
            raise RuntimeError(f'git lfs smudge {name} produced the wrong content')
        _replace(partial, output)
    finally:
        partial.unlink(missing_ok=True)
    lfs.refresh_stat([name], root)


def unpack_firmware(firmware_id: str, unit: str | None, manifest: Path, stamp: Path,
                    *, root: Path | None = None) -> None:
    """Replace one unpacked unit with a fresh unpack of its update."""
    root = Path(root or firmware_registry.ROOT).resolve()
    with _registry_root(root):
        entry = firmware_registry.load(firmware_id)
        output = (firmware_registry.unit_path(entry, 'mapped', unit) if unit
                  else firmware_registry.path(entry, 'mapped'))
        if not output.resolve().is_relative_to((root / '.tools').resolve()):
            raise ValueError(f'{firmware_id}/{unit or "main"} has no ignored unpack output')
        if Path(manifest).resolve() != (output / 'manifest.json').resolve():
            raise ValueError(f'{manifest} is not {output}/manifest.json')
        if Path(stamp).resolve() != (output / '.ninja-unpacked').resolve():
            raise ValueError(f'{stamp} is not {output}/.ninja-unpacked')
        source = firmware_registry.source_path(entry)
        if lfs.pointer(source) is not None:
            raise RuntimeError(f'{source} is still a Git LFS pointer')
        shutil.rmtree(output, ignore_errors=True)
        firmware_registry.unpack(entry, unit=unit)
        if not (output / 'manifest.json').is_file():
            raise RuntimeError(f'{firmware_id}/{unit or "main"} wrote no manifest')
        Path(stamp).write_text(json.dumps(dict(firmware=firmware_id, unit=unit or 'main')) + '\n')


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    lfs = commands.add_parser('lfs')
    lfs.add_argument('--root', type=Path)
    lfs.add_argument('--pointer', type=Path, required=True)
    lfs.add_argument('--output', type=Path, required=True)
    unpack = commands.add_parser('unpack')
    unpack.add_argument('--root', type=Path)
    unpack.add_argument('--firmware', required=True)
    unpack.add_argument('--unit')
    unpack.add_argument('--manifest', type=Path, required=True)
    unpack.add_argument('--stamp', type=Path, required=True)
    args = parser.parse_args(argv)
    if args.command == 'lfs':
        materialize_lfs(args.pointer, args.output, root=args.root)
    else:
        unpack_firmware(args.firmware, args.unit or None, args.manifest, args.stamp,
                        root=args.root)
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))
