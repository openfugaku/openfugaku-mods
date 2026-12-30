"""Host compiler selection and executable verification for pinned GCC recipes."""
import contextlib
import fcntl
import hashlib
import os
from pathlib import Path
import platform
import subprocess


def alias_directory():
    """A whitespace-free directory for build aliases: X70_TOOLCHAIN_ALIAS_DIR,
    else ~/.cache/openfugaku-toolchain-aliases, else /Users/Shared on macOS."""
    candidates = [Path(os.environ['X70_TOOLCHAIN_ALIAS_DIR'])] if os.environ.get('X70_TOOLCHAIN_ALIAS_DIR') else []
    candidates.append(Path.home() / '.cache/openfugaku-toolchain-aliases')
    if platform.system() == 'Darwin':
        candidates.append(Path('/Users/Shared/openfugaku-toolchain-aliases'))
    for directory in candidates:
        if any(character.isspace() for character in str(directory)):
            continue
        try:
            directory.mkdir(parents=True, exist_ok=True)
        except OSError:
            continue
        return directory
    raise ValueError('No whitespace-free directory for build aliases; set X70_TOOLCHAIN_ALIAS_DIR')


@contextlib.contextmanager
def building(prefix):
    """Hold `prefix`'s build lock and yield a whitespace-free path to it.

    Old binutils and GCC configure scripts refuse a source path that contains
    whitespace, so such a prefix builds through a symlink named by a hash of
    the prefix (a failed make resumes through the same path). The symlink is
    removed when the build ends; the installed compilers do not use it once
    they are relocated.
    """
    with (prefix / '.build.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if not any(character.isspace() for character in str(prefix)):
            yield prefix
            return
        alias = alias_directory() / hashlib.sha256(str(prefix).encode()).hexdigest()[:12]
        if alias.is_symlink() and Path(os.readlink(alias)) != prefix:
            raise ValueError(f'{alias} does not point to {prefix}')
        if not alias.is_symlink():
            alias.symlink_to(prefix, target_is_directory=True)
        try:
            yield alias
        finally:
            alias.unlink()
            with contextlib.suppress(OSError):
                alias.parent.rmdir()


def require_supported():
    pair = platform.system(), platform.machine()
    if pair not in {('Darwin', 'arm64'), ('Linux', 'aarch64'), ('Linux', 'x86_64')}:
        raise ValueError(f'Unsupported native compiler host: {pair}')


def configuration():
    require_supported()
    darwin = platform.system() == 'Darwin'
    cc = os.environ.get('X70_HOST_CC', '/usr/bin/clang' if darwin else '/usr/bin/gcc')
    cxx = os.environ.get('X70_HOST_CXX', '/usr/bin/clang++' if darwin else '/usr/bin/g++')
    identity = dict(system=platform.system(), architecture=platform.machine(),
                    compiler=subprocess.check_output([cc, '--version'], text=True),
                    cxx=subprocess.check_output([cxx, '--version'], text=True))
    if darwin:
        identity['sdk'] = subprocess.check_output(['xcrun', '--show-sdk-version'], text=True)
    # Old GNU C sources require the pre-C23 language and tentative definitions.
    cflags = '-O2 -std=gnu11 -fcommon -fno-strict-aliasing -fwrapv -Wno-error'
    cxxflags = '-O2 -std=gnu++11 -fno-strict-aliasing -fwrapv -Wno-error'
    if darwin:
        cflags += ' -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-function-pointer-types'
        cxxflags += ' -Wno-register -Wno-c++11-narrowing -fbracket-depth=1024'
    return dict(cc=cc, cxx=cxx, cflags=cflags, cxxflags=cxxflags, identity=identity)


def verify_executable(path):
    require_supported()
    kind = subprocess.check_output(['file', '-b', str(path)], text=True).strip()
    if platform.system() == 'Darwin':
        valid = kind == 'Mach-O 64-bit executable arm64'
    else:
        architecture = 'ARM aarch64' if platform.machine() == 'aarch64' else 'x86-64'
        valid = kind.startswith('ELF 64-bit LSB') and architecture in kind
    if not valid:
        raise ValueError(f'{Path(path)}: expected native {platform.machine()} executable; got {kind}')
    return kind
