"""Canonical compiler recipe inputs, identity and installed executable layout."""
import hashlib
import json
from pathlib import Path

FAMILIES = ('gcc4', 'gcc7', 'gcc9')
VERSIONS = ('4.6.4', '4.6.3', '4.5.4', '4.4.7', '4.7.4')


def inputs(repository, family):
    root = Path(repository)
    paths = [root / 'decomp/toolchain/recipe.py', root / 'decomp/toolchain/artifacts.py']
    if family == 'gcc4':
        paths.extend(root / name for name in ('flake.nix', 'flake.lock', 'toolchains/arm_runtime.py'))
        for directory in ('linux', 'macos'):
            paths.extend(path for path in (root / 'decomp/toolchain' / directory).rglob('*')
                         if path.is_file() and path.suffix in ('.py', '.sh', '.nix', '.c', '.patch')
                         and not path.name.startswith('test_'))
    elif family in ('gcc7', 'gcc9'):
        paths.extend(root / 'decomp/toolchain/native' / name for name in (family + '.py', 'host.py'))
        if family == 'gcc7':
            paths.extend(root / name for name in ('flake.nix', 'flake.lock'))
    else:
        raise ValueError(f'Unknown compiler family: {family}')
    return tuple(sorted(set(paths)))


def fingerprint(repository, family):
    root = Path(repository)
    document = {path.relative_to(root).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
                for path in inputs(root, family)}
    return hashlib.sha256(json.dumps(document, sort_keys=True).encode()).hexdigest()


def outputs(family, prefix):
    prefix = Path(prefix)
    versions = VERSIONS if family == 'gcc4' else ('7.3.1',) if family == 'gcc7' else ('9.2.1',)
    target = {'gcc4': 'arm-linux-gnueabi', 'gcc7': 'arm-none-eabi', 'gcc9': 'aarch64-none-elf'}[family]
    paths = [prefix / f'binutils/bin/{target}-{name}'
             for name in ('as', 'ld', 'objcopy', 'readelf', 'objdump')]
    for version in versions:
        paths.append(prefix / f'gcc-{version}/bin/{target}-gcc')
        paths.append(prefix / f'gcc-{version}/libexec/gcc/{target}/{version}/cc1')
        if family != 'gcc4':
            paths.append(prefix / f'gcc-{version}/bin/{target}-g++')
            paths.append(prefix / f'gcc-{version}/libexec/gcc/{target}/{version}/cc1plus')
    return tuple(paths)
