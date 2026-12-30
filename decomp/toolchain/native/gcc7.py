"""Build Arm Embedded GCC 7.3.1 and binutils natively on Linux or Apple Silicon.

Compiler frontends plus newlib's C headers (`arm-none-eabi/include`), which freestanding
sources include (<string.h>, <stdlib.h>, <assert.h>); no target libc binaries, libgcc,
debugger, or camera access.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))

from decomp.toolchain.native import host
RELEASE = 'gcc-arm-none-eabi-7-2018-q2-update'
SOURCE_HASH = '965c5755edffbab0320736285d17de3f4189bee1801099a17f6c9aeb0218acf0'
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
        subprocess.run(['curl', '-fL', '--retry', '3', '-o', str(partial), url], check=True)
        if digest(partial) != expected:
            raise ValueError(f'{partial}: download hash differs')
        partial.replace(path)
    if digest(path) != expected:
        raise ValueError(f'{path}: cached download hash differs')


def patch_host(source):
    """Host support only; ARM optimizers and code generators stay pristine."""
    if platform.system() != 'Darwin':
        return
    if source.name == 'gcc':
        path = source / 'gcc/config.host'
        text = path.read_text()
        old = '  *-darwin*)\n'
        if text.count(old) != 1:
            raise ValueError('Unexpected GCC Darwin host selection')
        path.write_text(text.replace(old, '  aarch64-*-darwin*)\n'
                                    '    out_host_hook_obj=host-default.o\n    ;;\n' + old))
    # Modern SDKs define TARGET_OS_MAC, which this old zlib interprets as
    # classic Mac OS and consequently replaces the POSIX fdopen declaration.
    path = source / 'zlib/zutil.h'
    text = path.read_text()
    old = '#if defined(MACOS) || defined(TARGET_OS_MAC)'
    if text.count(old) != 1:
        raise ValueError('Unexpected zlib classic Mac OS guard')
    path.write_text(text.replace(old, '#if (defined(MACOS) || defined(TARGET_OS_MAC)) '
                                '&& !defined(__APPLE__)'))


def run_logged(command, directory, log, env):
    print('RUN', ' '.join(map(str, command)), flush=True)
    with log.open('a') as stream:
        # PWD keeps the shell's logical directory: the whitespace-free alias,
        # not the resolved path its configure scripts and libtool refuse.
        result = subprocess.run(command, cwd=directory, env=dict(env, PWD=str(directory)),
                                stdout=stream,
                                stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f'Command failed ({result.returncode}); see {log}')


def dependency_configuration(args, cc):
    """Record actual host libraries, including distro-managed Linux inputs."""
    receipts = {}
    options = []
    for name in ('gmp', 'mpfr', 'mpc'):
        explicit = getattr(args, name)
        if explicit is not None and not (platform.system() == 'Linux' and explicit.resolve() == Path('/usr')):
            root = explicit.absolute()
            include = root / 'include'
            library = root / 'lib' / ('lib' + name +
                                      ('.dylib' if platform.system() == 'Darwin' else '.so'))
            options.append('--with-' + name + '=' + str(root))
        else:
            if platform.system() != 'Linux':
                raise ValueError('macOS requires explicit dependency prefixes')
            library = Path(subprocess.check_output(
                [cc, '-print-file-name=lib' + name + '.so'], text=True).strip())
            if not library.is_absolute() or not library.is_file():
                raise ValueError(f'Missing lib{name} development library; install lib{name}-dev')
            include = Path('/usr/include')
            if not (include / (name + '.h')).exists():
                multiarch = subprocess.check_output([cc, '-print-multiarch'], text=True).strip()
                include = include / multiarch
            options.extend(['--with-' + name + '-include=' + str(include),
                            '--with-' + name + '-lib=' + str(library.parent)])
        receipts[name] = {str(path): digest(path) for path in
                          (include / (name + '.h'), library)}
    return receipts, options


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prefix', type=Path,
                        default=ROOT / '.tools/arm-embedded-7.3.1-native')
    parser.add_argument('--jobs', type=int, default=6)
    darwin = platform.system() == 'Darwin'
    for name, formula in (('gmp', 'gmp'), ('mpfr', 'mpfr'), ('mpc', 'libmpc')):
        parser.add_argument('--' + name, type=Path,
                            default=Path('/opt/homebrew/opt') / formula if darwin else None)
    args = parser.parse_args()
    host.require_supported()
    if platform.system() == 'Darwin' and any(getattr(args, name) is None
                                             for name in ('gmp', 'mpfr', 'mpc')):
        parser.error('macOS requires explicit --gmp, --mpfr, and --mpc prefixes')
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    prefix = args.prefix.resolve()
    live = (ROOT / '.tools/camera-native-toolchain').resolve()
    if prefix == live or live in prefix.parents or prefix in live.parents:
        parser.error('The live fleet toolchain is immutable; choose a separate prefix')
    prefix.mkdir(parents=True, exist_ok=True)
    with host.building(prefix) as alias:
        for name in ('gmp', 'mpfr', 'mpc'):
            value = getattr(args, name)
            if value is not None and value.resolve().is_relative_to(prefix):
                setattr(args, name, alias / value.resolve().relative_to(prefix))
        build(alias, args)


def reported_program(cc, name):
    """The compiler program GCC names for `name`, normalized: GCC answers through its own bin
    directory (`gcc-7.3.1/bin/../libexec/...`), and the installation receipt and its readers
    (decomp/tools/build_toolchain.py) name `gcc-7.3.1/libexec/...`. `bin` is a real directory
    in the installation, so removing `..` lexically names the same file."""
    reported = subprocess.check_output([str(cc), '-print-prog-name=' + name], text=True).strip()
    return Path(os.path.normpath(reported))


def install_newlib_headers(prefix, env, jobs):
    """Install newlib's C headers where the compiler searches: gcc-7.3.1/arm-none-eabi/include.

    The compiler is built `--without-headers`, so it ships none. Newlib installs its headers
    only together with its libraries, so it is built with the Arm release's options (its
    feature macros come from them) and installed into a staging directory under build/;
    only `include/` is kept, and the libraries are not part of the installation."""
    directory = prefix / 'build/newlib'
    stage = prefix / 'build/newlib-install'
    log = prefix / 'logs/newlib.log'
    environment = dict(env, PATH=os.pathsep.join(
        [str(prefix / 'gcc-7.3.1/bin'), str(prefix / 'binutils/bin'), env['PATH']]))
    directory.mkdir(exist_ok=True)
    if not (directory / 'Makefile').exists():
        run_logged([str(prefix / 'src/newlib/configure'), '--target=arm-none-eabi',
                    '--prefix=' + str(stage), '--disable-multilib', '--disable-nls',
                    '--enable-newlib-io-long-long', '--enable-newlib-io-c99-formats',
                    '--enable-newlib-register-fini', '--enable-newlib-retargetable-locking',
                    '--disable-newlib-supplied-syscalls'], directory, log, environment)
    run_logged(['make', '-j' + str(jobs), 'all-target-newlib'], directory, log, environment)
    run_logged(['make', 'install-target-newlib'], directory, log, environment)
    destination = prefix / 'gcc-7.3.1/arm-none-eabi/include'
    shutil.rmtree(destination, ignore_errors=True)
    shutil.copytree(stage / 'arm-none-eabi/include', destination)


def build(prefix, args):
    env = dict(os.environ, LC_ALL='C', LANG='C')
    configuration = dict(host.configuration())
    if platform.system() == 'Linux':
        # GCC 14 and later diagnose old bundled readline declarations as errors.
        configuration['cflags'] += (' -Wno-error=implicit-function-declaration'
                                    ' -Wno-error=int-conversion'
                                    ' -Wno-error=incompatible-pointer-types')
    dependencies, dependency_options = dependency_configuration(args, configuration['cc'])
    recipe = dict(builder_sha256=digest(Path(__file__)),
                  host_sha256=digest(Path(host.__file__)), dependencies=dependencies,
                  host=configuration['identity'], system=platform.platform(),
                  source_sha256=SOURCE_HASH)
    stamp = prefix / 'recipe.json'
    if stamp.exists() and json.loads(stamp.read_text()) != recipe:
        raise ValueError('Build recipe or host dependencies changed; use a fresh prefix')
    for name in ('downloads', 'bundle', 'src', 'build', 'logs'):
        (prefix / name).mkdir(exist_ok=True)
    archive = prefix / 'downloads' / (RELEASE + '-src.tar.bz2')
    fetch(archive, SOURCE_HASH, 'https://developer.arm.com/-/media/Files/downloads/'
          'gnu-rm/7-2018q2/' + archive.name)
    for name, expected in CONFIG_HASHES.items():
        fetch(prefix / 'downloads' / name, expected,
              f'https://raw.githubusercontent.com/chipp/gnu-config/{CONFIG_COMMIT}/{name}')
    if not stamp.exists():
        if any((prefix / 'src').iterdir()):
            raise ValueError('Unrecorded sources exist; use a fresh prefix')
        subprocess.run(['tar', 'xjf', str(archive), '-C', str(prefix / 'bundle')], check=True)
        for component in ('binutils', 'gcc'):
            nested = prefix / 'bundle' / RELEASE / 'src' / (component + '.tar.bz2')
            subprocess.run(['tar', 'xjf', str(nested), '--exclude=gcc/gcc/testsuite',
                            '--exclude=gcc/libstdc++-v3/testsuite', '-C', str(prefix / 'src')],
                           check=True)
            if component == 'gcc':
                # GCC 7's build requires these small built-in selftest inputs.
                subprocess.run(['tar', 'xjf', str(nested), '-C', str(prefix / 'src'),
                                'gcc/gcc/testsuite/selftests'], check=True)
            source = prefix / 'src' / component
            patch_host(source)
            for name in CONFIG_HASHES:
                shutil.copyfile(prefix / 'downloads' / name, source / name)
        subprocess.run(['tar', 'xjf', str(prefix / 'bundle' / RELEASE / 'src/newlib.tar.bz2'),
                        '-C', str(prefix / 'src')], check=True)
        for name in CONFIG_HASHES:
            shutil.copyfile(prefix / 'downloads' / name, prefix / 'src/newlib' / name)
        stamp.write_text(json.dumps(recipe, indent=2) + '\n')
    common = ['--target=arm-none-eabi', '--disable-nls', 'MAKEINFO=true',
              'CC=' + configuration['cc'], 'CXX=' + configuration['cxx'],
              'CFLAGS=' + configuration['cflags'], 'CXXFLAGS=' + configuration['cxxflags']]
    for component in ('binutils', 'gcc'):
        directory = prefix / 'build' / component
        directory.mkdir(exist_ok=True)
        install = prefix / ('gcc-7.3.1' if component == 'gcc' else component)
        configure = [str(prefix / 'src' / component / 'configure'),
                     '--prefix=' + str(install), *common]
        if component == 'binutils':
            configure += ['--disable-werror', '--disable-gdb', '--disable-sim']
        else:
            configure += ['--enable-languages=c,c++', '--disable-multilib', '--disable-libssp',
                          '--disable-lto', '--disable-bootstrap', '--disable-shared',
                          '--disable-threads', '--disable-tls', '--without-headers',
                          '--with-newlib', '--with-gnu-as', '--with-gnu-ld', '--without-isl',
                          '--with-as=' + str(prefix / 'binutils/bin/arm-none-eabi-as'),
                          '--with-ld=' + str(prefix / 'binutils/bin/arm-none-eabi-ld')]
            configure += dependency_options
        log = prefix / 'logs' / (component + '.log')
        if not (directory / 'Makefile').exists():
            run_logged(configure, directory, log, env)
        run_logged(['make', '-j' + str(args.jobs),
                    'all-gcc' if component == 'gcc' else 'all', 'MAKEINFO=true'], directory, log, env)
        run_logged(['make', 'install-gcc' if component == 'gcc' else 'install', 'MAKEINFO=true'],
                   directory, log, env)
    install_newlib_headers(prefix, env, args.jobs)
    cc = prefix / 'gcc-7.3.1/bin/arm-none-eabi-gcc'
    files = [cc, prefix / 'gcc-7.3.1/bin/arm-none-eabi-g++']
    files += [reported_program(cc, name) for name in ('cc1', 'cc1plus')]
    files += [prefix / 'binutils/bin' / ('arm-none-eabi-' + name)
              for name in ('as', 'ld', 'objcopy', 'readelf')]
    receipts = {}
    for path in files:
        if not path.is_relative_to(prefix):
            # GCC reports its own programs under the resolved prefix, not the alias.
            path = prefix / path.relative_to(prefix.resolve())
        kind = host.verify_executable(path)
        receipts[str(path.relative_to(prefix))] = dict(sha256=digest(path), format=kind)
    (prefix / 'installed.json').write_text(json.dumps(receipts, indent=2) + '\n')
    print('Installed:', cc)


if __name__ == '__main__':
    main()
