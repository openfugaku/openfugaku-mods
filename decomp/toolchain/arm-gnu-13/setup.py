"""Install Arm GNU Toolchain 13.2.Rel1 (arm-none-eabi) into .tools.

The archive is Arm's binary release for the host: Linux x86-64, Linux ARM64
or macOS on Apple silicon. Each archive's SHA-256 and the hashes of the tools a
build runs are fixed (pins-<host>.json for Linux, toolchains/arm_gnu.MACOS_FILES
for macOS). An
already extracted copy can be linked instead of downloaded (`--existing DIR`);
the same tool hashes are checked.

    .venv/bin/python decomp/toolchain/arm-gnu-13/setup.py
    .venv/bin/python decomp/toolchain/arm-gnu-13/setup.py --existing /path/to/arm-gnu-toolchain-13.2.Rel1-x86_64-arm-none-eabi
"""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import shutil
import sys
import tarfile
import tempfile
import time
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[3]
from toolchains import arm_gnu  # noqa: E402

DOWNLOADS = 'https://developer.arm.com/-/media/Files/downloads/gnu/13.2.rel1/binrel/'
# host (as toolchains/arm_gnu.bin_directory names it) -> (archive, archive SHA-256, tool hashes)
RELEASES = {
    'linux-x86_64': ('arm-gnu-toolchain-13.2.rel1-x86_64-arm-none-eabi.tar.xz',
                     '6cd1bbc1d9ae57312bcd169ae283153a9572bd6a8e4eeae2fedfbc33b115fdbb',
                     json.loads(arm_gnu.pins_file(ROOT, 'linux-x86_64').read_text())),
    # Arm's published .sha256asc names this archive SHA-256.
    'linux-aarch64': ('arm-gnu-toolchain-13.2.rel1-aarch64-arm-none-eabi.tar.xz',
                      '8fd8b4a0a8d44ab2e195ccfbeef42223dfb3ede29d80f14dcf2183c34b8d199a',
                      json.loads(arm_gnu.pins_file(ROOT, 'linux-aarch64').read_text())),
    'darwin-arm64': ('arm-gnu-toolchain-13.2.rel1-darwin-arm64-arm-none-eabi.tar.xz',
                     '39c44f8af42695b7b871df42e346c09fee670ea8dfc11f17083e296ea2b0d279',
                     arm_gnu.MACOS_FILES),
}
HOST = arm_gnu.this_host()
TARGET = arm_gnu.install_directory(ROOT)   # where toolchains/arm_gnu.py looks


def file_sha256(path):
    with open(path, 'rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def check(root, pins):
    for name, digest in pins.items():
        path = Path(root) / name
        if not path.is_file() or file_sha256(path) != digest:
            raise ValueError(f'Arm GNU 13.2.Rel1 tool missing or changed: {name}')


def download(url, destination, attempts=4):
    """Fetch `url`, retrying transient network failures with backoff."""
    for attempt in range(attempts):
        try:
            with urllib.request.urlopen(url, timeout=60) as response, open(destination, 'wb') as stream:
                shutil.copyfileobj(response, stream)
            return
        except (urllib.error.URLError, OSError) as error:
            if attempt == attempts - 1:
                raise
            delay = 2 ** (attempt + 1)
            print(f'download failed ({error}); retrying in {delay} s', file=sys.stderr, flush=True)
            time.sleep(delay)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--existing', type=Path, help='link an extracted 13.2.Rel1 directory instead of downloading')
    args = parser.parse_args(argv)
    if HOST not in RELEASES:
        raise SystemExit(f'No pinned 13.2.Rel1 release for {HOST}; pinned hosts: {", ".join(RELEASES)}')
    name, archive_sha256, pins = RELEASES[HOST]
    if TARGET.exists() or TARGET.is_symlink():
        check(TARGET, pins)
        print(f'{TARGET} verified')
        return 0
    TARGET.parent.mkdir(parents=True, exist_ok=True)
    if args.existing:
        check(args.existing, pins)
        TARGET.symlink_to(args.existing.resolve())
        print(f'{TARGET} -> {args.existing.resolve()}')
        return 0
    with tempfile.TemporaryDirectory(dir=TARGET.parent) as temporary:
        archive = Path(temporary) / 'toolchain.tar.xz'
        download(DOWNLOADS + name, archive)
        if file_sha256(archive) != archive_sha256:
            raise SystemExit('Downloaded archive SHA-256 differs from the pinned release')
        with tarfile.open(archive) as bundle:
            bundle.extractall(temporary, filter='data')
        archive.unlink()
        extracted, = [path for path in Path(temporary).iterdir() if path.is_dir()]
        check(extracted, pins)
        extracted.rename(TARGET)
    print(f'{TARGET} installed')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
