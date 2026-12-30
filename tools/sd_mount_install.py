#!/usr/bin/env python3
"""Install a prepared X70 SD build through the camera mount, with readback verification.

Run by the camera queue; preparation and builds happen before submission.
"""
import argparse
import errno
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import time


def sha(path):
    with path.open('rb') as source:
        return hashlib.file_digest(source, 'sha256').hexdigest()


def card_sha(path):
    """Read through FSKit instead of accepting cached macOS file data."""
    with path.open('rb') as source:
        fcntl.fcntl(source.fileno(), fcntl.F_NOCACHE, 1)
        return hashlib.file_digest(source, 'sha256').hexdigest()


TRANSIENT = (errno.ENODEV, errno.ENOTCONN, errno.EIO)


def live(mount):
    """A mounted FSKit volume serves this file from memory."""
    try:
        (mount / 'regions.json').stat()
    except OSError:
        return False
    return (mount / 'sd').is_dir()


def wait_for_mount(mount, deadline):
    while not live(mount):
        if time.monotonic() >= deadline:
            raise RuntimeError(f'Queue camera mount is unavailable: {mount}')
        time.sleep(0.1)


def card_manifest(directory, expected):
    """One bundle's SD card manifest, checked against the hash its bundle records."""
    path = directory / 'sd-card.json'
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != expected:
        raise RuntimeError('Prepared manifest SHA-256 mismatch')
    return json.loads(data)


def manifest(directory, expected, system):
    """The SD card manifest of the firmware whose system directory is FUJIMOD/SYSTEM/`system`."""
    record = card_manifest(directory, expected)
    files = record.get('files')
    remove = [f'FUJIMOD/SYSTEM/{system}/B.JSN']
    if not isinstance(files, dict) or not files or record.get('remove') != remove:
        raise ValueError('Invalid SD card manifest')
    for name, digest in files.items():
        parts = name.split('/') if isinstance(name, str) else []
        if (not parts or any(part in ('', '.', '..') or '\\' in part for part in parts)
                or not isinstance(digest, str) or len(digest) != 64
                or any(c not in '0123456789abcdef' for c in digest)):
            raise ValueError(f'Invalid SD card manifest entry: {name!r}')
    if set(files) & set(remove):
        raise ValueError('SD card manifest removes an installed file')
    return record


def copy(directory, mount, record):
    for name, expected in record['files'].items():
        destination = mount / 'sd' / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        with (directory / 'sd-card' / name).open('rb') as source, destination.open('wb') as target:
            shutil.copyfileobj(source, target)
            target.flush()
            os.fsync(target.fileno())
        actual = card_sha(destination)
        print(f'Readback {name}: {actual}', flush=True)
        if actual != expected:
            raise RuntimeError(f'SD card readback SHA-256 mismatch: {name}')
    for name in record['remove']:
        (mount / 'sd' / name).unlink(missing_ok=True)
    print('SD files installed and verified.', flush=True)


def install(directory, manifest_sha256):
    from tools.camera_sd_card_files import require_writes
    require_writes('install SD files through the camera')
    directory = Path(directory)
    record = manifest(directory, manifest_sha256, 'X70-110')
    for name, expected in record['files'].items():
        if sha(directory / 'sd-card' / name) != expected:
            raise RuntimeError(f'Prepared file SHA-256 mismatch: {name}')
    selected = os.environ.get('FUJIMOD_CAMERA_MOUNT')
    if not selected:
        raise RuntimeError('Run this installer through the camera queue (missing FUJIMOD_CAMERA_MOUNT)')
    mount = Path(selected)
    deadline = time.monotonic() + 90
    wait_for_mount(mount, deadline)
    for attempt in range(3):
        try:
            copy(directory, mount, record)
            return
        except OSError as error:
            if error.errno not in TRANSIENT or attempt == 2:
                raise RuntimeError(f'Camera mount failed during install: {error}') from error
            wait_for_mount(mount, deadline)


def interrupted(signum, frame):
    raise KeyboardInterrupt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--manifest-sha256', required=True)
    args = parser.parse_args()
    signal.signal(signal.SIGTERM, interrupted)
    install(args.build, args.manifest_sha256)


if __name__ == '__main__':
    main()
