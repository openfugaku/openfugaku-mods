"""Build Arm GNU 9.2.1 AArch64 compiler frontends natively on Linux and Apple Silicon.

No target runtime, libc, emulator, or camera access is needed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import tarfile
import urllib.request
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from decomp.toolchain.native import host

ROOT = Path(__file__).resolve().parents[3]
PREFIX = ROOT / '.tools/toolchains/aarch64/native'
ARM_SOURCE = 'https://developer.arm.com/-/media/Files/downloads/gnu-a/9.2-2019.12/srcrel/'
BINUTILS_COMMIT = 'da3b036b57c0d409fc1fc3e25597fa13dc71baf5'
SOURCES = {
    'gcc': ('gcc-arm-src-snapshot-9.2-2019.12.tar.xz',
            '068cf2598c714540c3be36ce09b7a80725e871e1d58847a53cb06d8c51c1a9d0',
            ARM_SOURCE + 'gcc-arm-src-snapshot-9.2-2019.12.tar.xz'),
    'binutils': ('binutils.tar.gz', '095236574023e3674869257a9fe6d9142cc769b89b28a3e410f207b1bccd70f9',
                 'https://codeload.github.com/RTEMS/sourceware-mirror-binutils-gdb/tar.gz/' + BINUTILS_COMMIT),
    'gmp': ('gmp.tar.xz', 'a3c2b80201b89e68616f4ad30bc66aee4927c3ce50e33929ca819d5c43538898',
            'https://ftp.gnu.org/gnu/gmp/gmp-6.3.0.tar.xz'),
    'mpfr': ('mpfr.tar.xz', 'b67ba0383ef7e8a8563734e2e889ef5ec3c3b898a01d00fa0a6869ad81c6ce01',
             'https://ftp.gnu.org/gnu/mpfr/mpfr-4.2.2.tar.xz'),
    'mpc': ('mpc.tar.gz', 'ab642492f5cf882b74aa0cb730cd410a81edcdbec895183ce930e706c1c759b8',
            'https://ftp.gnu.org/gnu/mpc/mpc-1.3.1.tar.gz'),
}
CONFIG_COMMIT = '00b15927496058d23e6258a28d8996f87cf1f191'
CONFIG_HASHES = {
    'config.guess': 'e3d148130e9151735f8b9a8e69a70d06890ece51468a9762eb7ac0feddddcc2f',
    'config.sub': '11c54f55c3ac99e5d2c3dc2bb0bcccbf69f8223cc68f6b2438daa806cf0d16d8',
}


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def fetch(path, expected, url):
    if not path.exists():
        partial = path.with_suffix(path.suffix + '.part')
        urllib.request.urlretrieve(url, partial)
        if digest(partial) != expected:
            raise ValueError(f'{partial}: download hash differs')
        partial.replace(path)
    if digest(path) != expected:
        raise ValueError(f'{path}: cached download hash differs')


def patch_host(source):
    """Only Darwin host selection and obsolete bundled zlib detection change."""
    path = source / 'gcc/config.host'
    if path.exists():
        text = path.read_text()
        old = '  *-darwin*)\n'
        if text.count(old) != 1:
            raise ValueError('Unexpected GCC Darwin host selection')
        path.write_text(text.replace(old, '  aarch64-*-darwin*)\n'
                                    '    out_host_hook_obj=host-default.o\n'
                                    '    host_extra_gcc_objs="driver-aarch64.o"\n'
                                    '    host_xmake_file="${host_xmake_file} aarch64/x-aarch64"\n'
                                    '    ;;\n' + old))
        # Current libc++ pulls locale declarations through standard containers.
        # Load them before GCC poisons the C ctype names with safe-ctype macros.
        path = source / 'gcc/system.h'
        text = path.read_text()
        old = '#include "safe-ctype.h"'
        if text.count(old) != 1:
            raise ValueError('Unexpected GCC safe-ctype include')
        path.write_text(text.replace(old, '#ifdef __cplusplus\n#include <locale>\n#endif\n' + old))
    path = source / 'zlib/zutil.h'
    text = path.read_text()
    old = '#if defined(MACOS) || defined(TARGET_OS_MAC)'
    if text.count(old) != 1:
        raise ValueError('Unexpected zlib classic Mac OS guard')
    path.write_text(text.replace(old, '#if (defined(MACOS) || defined(TARGET_OS_MAC)) '
                                '&& !defined(__APPLE__)'))


def run(command, directory, log, env):
    print('RUN', ' '.join(map(str, command)), flush=True)
    with log.open('a') as stream:
        # PWD keeps the shell's logical directory: the whitespace-free alias,
        # not the resolved path its configure scripts and libtool refuse.
        result = subprocess.run(command, cwd=directory, env=dict(env, PWD=str(directory)),
                                stdout=stream,
                                stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f'Command failed ({result.returncode}); see {log}')


def build(prefix, jobs):
    for name in ('downloads', 'src', 'build', 'logs'):
        (prefix / name).mkdir(parents=True, exist_ok=True)
    selected = host.configuration()
    recipe = dict(builder_sha256=digest(Path(__file__)), sources=SOURCES,
                  config=CONFIG_HASHES, host=selected,
                  host_builder_sha256=digest(Path(host.__file__)))
    recipe = json.loads(json.dumps(recipe))
    stamp = prefix / 'recipe.json'
    if stamp.exists() and json.loads(stamp.read_text()) != recipe:
        raise ValueError('Recipe or host changed; use a fresh --prefix')
    for component, (filename, expected, url) in SOURCES.items():
        fetch(prefix / 'downloads' / filename, expected, url)
    for name, expected in CONFIG_HASHES.items():
        fetch(prefix / 'downloads' / name, expected,
              f'https://raw.githubusercontent.com/chipp/gnu-config/{CONFIG_COMMIT}/{name}')
    if not stamp.exists():
        if any((prefix / 'src').iterdir()):
            raise ValueError('Unrecorded sources exist; use a fresh --prefix')
        for component, (filename, _, _) in SOURCES.items():
            directory = prefix / 'src' / component
            directory.mkdir()
            members = ['gcc-arm-src-snapshot-9.2-2019.12'] if component == 'gcc' else []
            exclusions = (['--exclude=gcc-arm-src-snapshot-9.2-2019.12/gcc/testsuite',
                           '--exclude=gcc-arm-src-snapshot-9.2-2019.12/libstdc++-v3/testsuite']
                          if component == 'gcc' else [])
            subprocess.run(['tar', 'xf', str(prefix / 'downloads' / filename),
                            '--strip-components=1', *exclusions,
                            '-C', str(directory), *members], check=True)
            if component == 'gcc':
                # GCC requires its built-in selftest inputs even for all-gcc.
                subprocess.run(['tar', 'xf', str(prefix / 'downloads' / filename),
                                '--strip-components=1', '-C', str(directory),
                                'gcc-arm-src-snapshot-9.2-2019.12/gcc/testsuite/selftests'], check=True)
            if component in ('gcc', 'binutils'):
                if platform.system() == 'Darwin':
                    patch_host(directory)
            for name in CONFIG_HASHES:
                (directory / name).write_bytes((prefix / 'downloads' / name).read_bytes())
        stamp.write_text(json.dumps(recipe, indent=2) + '\n')
    env = dict(os.environ, LC_ALL='C', LANG='C', SOURCE_DATE_EPOCH='1575849600')
    env['PATH'] = str(prefix / 'binutils/bin') + os.pathsep + env['PATH']
    flags = [f'CC={selected["cc"]}', f'CXX={selected["cxx"]}',
             f'CFLAGS={selected["cflags"]}', f'CXXFLAGS={selected["cxxflags"]}']
    for component in ('gmp', 'mpfr', 'mpc', 'binutils', 'gcc'):
        directory = prefix / 'build' / component
        directory.mkdir(exist_ok=True)
        install = prefix / ('gcc-9.2.1' if component == 'gcc' else 'binutils' if component == 'binutils' else 'dependencies')
        configure = [str(prefix / 'src' / component / 'configure'), '--prefix=' + str(install), *flags]
        if component in ('gmp', 'mpfr', 'mpc'):
            configure += ['--disable-shared', '--enable-static', '--with-pic']
            if component != 'gmp':
                # Not --with-gmp/--with-mpfr: MPFR's configure runs realpath on them, which resolves the
                # whitespace-free alias back to the path it refuses.
                configure += ['CPPFLAGS=-I' + str(install / 'include'), 'LDFLAGS=-L' + str(install / 'lib')]
        else:
            configure += ['--target=aarch64-none-elf', '--disable-nls', '--disable-werror', 'MAKEINFO=true']
            if component == 'binutils':
                configure += ['--disable-gdb', '--disable-sim', '--disable-gprof', '--disable-gdbserver']
            else:
                configure += ['--enable-languages=c,c++', '--disable-multilib', '--disable-libssp',
                              '--disable-lto', '--disable-bootstrap', '--disable-shared', '--disable-threads',
                              '--disable-tls', '--without-headers', '--with-newlib', '--without-isl',
                              '--with-gnu-as', '--with-gnu-ld', '--with-pkgversion=Arm GNU 9.2-2019.12 native host',
                              '--with-as=' + str(prefix / 'binutils/bin/aarch64-none-elf-as'),
                              '--with-ld=' + str(prefix / 'binutils/bin/aarch64-none-elf-ld')]
                configure += ['--with-' + name + '=' + str(prefix / 'dependencies') for name in ('gmp', 'mpfr', 'mpc')]
        log = prefix / 'logs' / (component + '.log')
        if not (directory / 'Makefile').exists():
            run(configure, directory, log, env)
        run(['make', '-j' + str(jobs), 'all-gcc' if component == 'gcc' else 'all', 'MAKEINFO=true'], directory, log, env)
        run(['make', 'install-gcc' if component == 'gcc' else 'install', 'MAKEINFO=true'], directory, log, env)
    record_install(prefix)


def record_install(prefix):
    """Publish an installation only after every required tool is native arm64."""
    receipt = {}
    names = ['gcc-9.2.1/bin/aarch64-none-elf-' + name for name in ('gcc', 'g++')]
    names += ['gcc-9.2.1/libexec/gcc/aarch64-none-elf/9.2.1/' + name for name in ('cc1', 'cc1plus')]
    names += ['binutils/bin/aarch64-none-elf-' + name for name in ('as', 'ld', 'objcopy', 'readelf')]
    for name in names:
        path = prefix / name
        kind = host.verify_executable(path)
        receipt[name] = dict(sha256=digest(path), format=kind)
    (prefix / 'installed.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print('Installed native compiler:', prefix / names[0], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prefix', type=Path, default=PREFIX)
    parser.add_argument('--jobs', type=int, default=6)
    args = parser.parse_args()
    host.require_supported()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    prefix = args.prefix.resolve()
    prefix.mkdir(parents=True, exist_ok=True)
    with host.building(prefix) as alias:
        build(alias, args.jobs)


if __name__ == '__main__':
    main()
