"""Locate and verify installed Arm GNU 13.2.Rel1 tools for SD loader builds."""
import hashlib
import json
import os
from pathlib import Path
import platform

ROOT = Path(__file__).resolve().parents[1]
# From the official Darwin ARM64 archive, whose SHA-256 is
# 39c44f8af42695b7b871df42e346c09fee670ea8dfc11f17083e296ea2b0d279.
MACOS_FILES = {
    'bin/arm-none-eabi-gcc': 'fc7c83a32a7c8be08822941f411fe9fe0104508d2982fa9c5a8775c6d33e73d6',
    'bin/arm-none-eabi-as': 'd290638ecd5ded506dbb91268d05f5413a1480fcc7b4a7658661ff62c7bfbd71',
    'bin/arm-none-eabi-ld': 'e94db116ad3809df6217a2b88ed9830362855950040ba800dd1e555c80396b46',
    'bin/arm-none-eabi-nm': '024ac03954f70c6106acd2796e1944c538a9288e4cf65d94270c918f4ad5f71b',
    'bin/arm-none-eabi-objcopy': '83482aada074877bc229509db3e1267b4a7f7ef78c9f38dd740e9617516e4883',
    'libexec/gcc/arm-none-eabi/13.2.1/cc1': 'd39013b237873720edfd51b9a7e7b0ade4522411cc24d86ab1d5c5bd53159e30',
    'arm-none-eabi/bin/as': 'e8616d81feadc89560fbcaf47ee0958bdc036a6566c1afe5e6b6b2743bbb7a26',
}


def this_host():
    """This machine as the install directory names it: linux-x86_64, linux-aarch64, darwin-arm64."""
    return f'{platform.system().lower()}-{platform.machine().lower()}'


def install_directory(repository=ROOT, host=None):
    """Where decomp/toolchain/arm-gnu-13/setup.py installs a host's release (default: this one)."""
    return Path(repository) / '.tools/toolchains/arm-gnu-13.2.rel1' / (host or this_host())


def pins_file(repository=ROOT, host=None):
    """The tool hashes recorded for a Linux host's release (pins-<host>.json).

    macOS has none: its release's hashes are MACOS_FILES, which verified_files
    accepts as well, and its tools have the same names, so it reads the
    x86-64 file for the list of tools a build runs.
    """
    directory = Path(repository) / 'decomp/toolchain/arm-gnu-13'
    path = directory / f'pins-{host or this_host()}.json'
    return path if path.is_file() else directory / 'pins-linux-x86_64.json'


def bin_directory(repository=ROOT):
    """Explicit override first, then the checkout-local pinned installation.

    Slots share the toolchain directory with the main checkout.
    Missing installations return None; an explicit bad path is never hidden.
    """
    if override := os.environ.get('XPP_SEGMENT_LOADER_TOOLCHAIN'):
        return Path(override).expanduser().resolve()
    candidate = install_directory(repository) / 'bin'
    return candidate.resolve() if (candidate / 'arm-none-eabi-gcc').is_file() else None


def verified_files(directory, recorded_files):
    """Pin every compiler stage against a checked host's release hashes."""
    directory = Path(directory).resolve()
    actual = {}
    for relative in recorded_files:
        path = directory.parent / relative
        if not path.is_file():
            raise ValueError(f'Toolchain checksum mismatch: {relative}')
        with path.open('rb') as stream:
            actual[relative] = hashlib.file_digest(stream, 'sha256').hexdigest()
    linux_pins = (ROOT / 'decomp/toolchain/arm-gnu-13').glob('pins-linux-*.json')
    releases = [recorded_files, MACOS_FILES,
                *(json.loads(path.read_text()) for path in linux_pins)]
    if actual not in releases:
        raise ValueError('Toolchain checksum mismatch: compiler is not a pinned Arm GNU 13.2.Rel1 release')
    return actual
