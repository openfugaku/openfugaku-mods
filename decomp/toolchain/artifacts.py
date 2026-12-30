"""Build and restore host compiler artifacts using the existing pinned recipes.

Run from the repository root. Restores install into the normal repository paths;
only import artifacts from trusted workflow runs.
"""
import argparse
import gzip
from functools import partial
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from decomp.toolchain import recipe

VERSIONS = ('4.6.4', '4.6.3', '4.5.4', '4.4.7', '4.7.4')
DEPENDENCIES = ('GMP', 'MPFR', 'MPC')
MACOS_GCC4_HOMEBREW = {
    'gmp': '6.3.0', 'mpfr': '4.2.2', 'libmpc': '1.4.1',
    'ninja': '1.13.2', 'ccache': '4.14.1',
}


def run(*command, **kwargs):
    kwargs.setdefault('cwd', ROOT)
    return subprocess.run(list(map(str, command)), check=True, **kwargs)


def output(*command, **kwargs):
    return run(*command, stdout=subprocess.PIPE, text=True, **kwargs).stdout.strip()


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def host():
    return platform.system(), platform.machine()


def require_host(family):
    supported = {('Darwin', 'arm64'), ('Linux', 'x86_64'), ('Linux', 'aarch64')}
    if host() not in supported:
        raise ValueError(f'{family} does not support host {host()}')


def store_root(path):
    parts = Path(path).parts
    if parts[:3] != ('/', 'nix', 'store') or len(parts) < 4:
        raise ValueError(f'Expected a Nix store path: {path}')
    return str(Path(*parts[:4]))


def nix_dependencies(repository=ROOT):
    # Capture only build inputs, never the runner's credentials or full environment.
    code = '''import json, os, shutil
keys = [f'X70_{name}_{kind}' for name in ('GMP','MPFR','MPC') for kind in ('INCLUDE','LIB')]
print(json.dumps({**{key: os.environ[key] for key in keys},
                  'ninja': shutil.which('ninja'), 'ccache': shutil.which('ccache')}))'''
    try:
        return json.loads(output('nix', 'develop', '--no-update-lock-file', '--command',
                                 sys.executable, '-c', code, cwd=repository))
    except FileNotFoundError as error:
        if error.filename != 'nix':
            raise
        return homebrew_gcc4_dependencies()


def homebrew_gcc4_dependencies():
    """Use only the documented Homebrew versions when Nix is unavailable."""
    brew = shutil.which('brew')
    if not brew:
        raise RuntimeError('macOS GCC 4 builds need Nix or the documented Homebrew dependencies')
    dependencies = {}
    for formula, version in MACOS_GCC4_HOMEBREW.items():
        installed = output(brew, 'list', '--versions', formula)
        if installed.split() != [formula, version]:
            raise RuntimeError(f'GCC 4 Homebrew dependency {formula} must be exactly {version}; found {installed or "not installed"}')
        prefix = Path(output(brew, '--prefix', formula))
        if formula in ('gmp', 'mpfr', 'libmpc'):
            key = formula.upper().replace('LIB', '')
            dependencies[f'X70_{key}_INCLUDE'] = str(prefix / 'include')
            dependencies[f'X70_{key}_LIB'] = str(prefix / 'lib')
        else:
            executable = prefix / 'bin' / formula
            if not executable.is_file() or not os.access(executable, os.X_OK):
                raise RuntimeError(f'GCC 4 Homebrew dependency is missing its executable: {executable}')
            dependencies[formula] = str(executable)
    return dependencies


def install_path(family):
    if family == 'gcc4':
        return '.tools/camera-native-toolchain-linux' if host()[0] == 'Linux' else '.tools/camera-native-toolchain'
    return '.tools/arm-embedded-7.3.1-native' if family == 'gcc7' else '.tools/toolchains/aarch64/native'


def prepare_relocation(family, prefix):
    # GCC relocates its libexec search path, but --with-as/ld names the build prefix.
    # Put relative binutils links in that search path, ahead of those stale defaults.
    if prefix.is_symlink():
        return  # Nix outputs retain their paths through the exported store closure.
    versions = VERSIONS if family == 'gcc4' else ('7.3.1',) if family == 'gcc7' else ('9.2.1',)
    target = {'gcc4': 'arm-linux-gnueabi', 'gcc7': 'arm-none-eabi', 'gcc9': 'aarch64-none-elf'}[family]
    for version in versions:
        directory = prefix / f'gcc-{version}/libexec/gcc/{target}/{version}'
        directory.mkdir(parents=True, exist_ok=True)
        for name in ('as', 'ld'):
            link = directory / name
            relative = os.path.relpath(prefix / f'binutils/bin/{target}-{name}', directory)
            if link.is_symlink() and os.readlink(link) == relative:
                continue
            if link.exists() or link.is_symlink():
                raise FileExistsError(f'Unexpected GCC companion tool: {link}')
            link.symlink_to(relative)


def pack_prefix(prefix, archive):
    # Preserve executable modes and symlinks; upload-artifact's ZIP alone does not.
    excluded = {'src', 'build', 'bundle', 'logs', '.build.lock', '.install.lock'}
    with tarfile.open(archive, 'w:gz') as bundle:
        def select(member):
            parts = PurePosixPath(member.name).parts
            return None if len(parts) > 1 and parts[1] in excluded else member
        bundle.add(prefix, arcname="toolchain", filter=select)


def unpack_prefix(archive, prefix, archive_root="toolchain"):
    if prefix.exists() or prefix.is_symlink():
        raise FileExistsError(f'Refusing to replace existing prefix: {prefix}')
    with tarfile.open(archive) as bundle:
        for member in bundle.getmembers():
            parts = PurePosixPath(member.name).parts
            if not parts or parts[0] != archive_root or '..' in parts:
                raise ValueError(f'Unexpected archive path: {member.name}')
            if not (member.isfile() or member.isdir() or member.issym() or member.islnk()):
                raise ValueError(f'Unexpected archive member: {member.name}')
        # Nix and dependency symlinks intentionally point outside the prefix.
        prefix.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=prefix.parent) as temporary:
            bundle.extractall(temporary, filter='tar')
            (Path(temporary) / archive_root).rename(prefix)


def export_closure(roots, archive):
    paths = output('nix-store', '--query', '--requisites', *roots).splitlines()
    with gzip.open(archive, 'wb', compresslevel=6) as stream:
        with subprocess.Popen(['nix-store', '--export', *paths], stdout=subprocess.PIPE) as process:
            shutil.copyfileobj(process.stdout, stream)
            if process.wait():
                raise RuntimeError('Nix closure export failed')


def import_closure(archive):
    with gzip.open(archive, 'rb') as stream:
        with subprocess.Popen(['nix-store', '--import'], stdin=subprocess.PIPE,
                              stdout=subprocess.DEVNULL) as process:
            shutil.copyfileobj(stream, process.stdin)
            process.stdin.close()
            if process.wait():
                raise RuntimeError('Nix closure import failed')


def build(family, prefix, destination, jobs):
    require_host(family)
    if prefix.exists() or prefix.is_symlink() or destination.exists():
        raise FileExistsError('Build requires a fresh prefix and artifact directory')
    roots = build_sources(family, prefix, jobs)
    package(family, prefix, destination, roots)


def build_sources(family, prefix, jobs, repository=ROOT):
    execute = partial(run, cwd=repository)
    roots = []
    env = dict(os.environ, X70_NATIVE_TOOLCHAIN=str(prefix), X70_TOOLCHAIN_JOBS=str(jobs))
    if family == 'gcc4' and host()[0] == 'Linux':
        execute('bash', 'decomp/toolchain/linux/build.sh', 'all', env=env)
        roots.append(str(prefix.resolve()))
    else:
        dependencies = nix_dependencies(repository) if host()[0] == 'Darwin' and family in ('gcc4', 'gcc7') else {}
        roots.extend(store_root(Path(value).resolve()) for value in dependencies.values()
                     if Path(value).resolve().is_relative_to('/nix/store'))
        if family == 'gcc4':
            env.update({key: value for key, value in dependencies.items() if key.startswith('X70_')})
            env['PATH'] = os.pathsep.join([str(Path(dependencies[name]).parent)
                                         for name in ('ninja', 'ccache')] + [env['PATH']])
            execute('bash', 'decomp/toolchain/macos/build.sh', 'all', env=env)
        elif family == 'gcc7':
            # GCC 7's existing CLI expects one include/lib prefix per library.
            arguments = []
            for name in DEPENDENCIES if dependencies else ():
                directory = prefix / 'dependencies' / name.lower()
                directory.mkdir(parents=True)
                for link, kind in (('include', 'INCLUDE'), ('lib', 'LIB')):
                    (directory / link).symlink_to(dependencies[f'X70_{name}_{kind}'])
                arguments.extend(['--' + name.lower(), str(directory)])
            execute(sys.executable, 'decomp/toolchain/native/gcc7.py', '--prefix', prefix,
                '--jobs', jobs, *arguments)
        else:
            execute(sys.executable, 'decomp/toolchain/native/gcc9.py', '--prefix', prefix, '--jobs', jobs)
    return roots


def package(family, prefix, destination, roots=()):
    destination.mkdir(parents=True)
    prepare_relocation(family, prefix)
    pack_prefix(prefix, destination / 'toolchain.tar.gz')
    if roots:
        export_closure(sorted(set(roots)), destination / 'nix-closure.nar.gz')
    if family == 'gcc4':
        with tarfile.open(destination / 'arm-runtime.tar.gz', 'w:gz') as bundle:
            bundle.add(ROOT / '.tools/arm-runtime', arcname='arm-runtime')
    # Keep the exact source recipes and license texts with the built tools.
    with (destination / 'recipes.tar').open('wb') as stream:
        run('git', 'archive', 'HEAD', 'decomp/toolchain', 'toolchains', 'flake.nix',
            'flake.lock', stdout=stream)
    manifest = dict(schema=3, recipe_fingerprint=recipe.fingerprint(ROOT, family), family=family, host=list(host()), build_prefix=str(prefix),
                    install_path=install_path(family),
                    revision=output('git', 'rev-parse', 'HEAD'),
                    nix_roots=sorted(set(roots)),
                    sha256={path.name: digest(path) for path in destination.iterdir()})
    (destination / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    # Make the build prefix unavailable so restore must prove relocation works.
    prefix.rename(prefix.with_name(prefix.name + '.built'))


def check_manifest(destination):
    manifest = json.loads((destination / 'manifest.json').read_text())
    if manifest['schema'] != 3 or manifest['host'] != list(host()):
        raise ValueError('Artifact schema or host does not match')
    if manifest['install_path'] != install_path(manifest['family']):
        raise ValueError('Unexpected repository installation path')
    for name, expected in manifest['sha256'].items():
        if Path(name).name != name or digest(destination / name) != expected:
            raise ValueError(f'Artifact checksum differs: {name}')
    return manifest


def smoke(family, prefix):
    if family == 'gcc4':
        for version in VERSIONS:
            run('bash', 'decomp/toolchain/linux/smoke.sh',
                prefix / f'gcc-{version}/bin/arm-linux-gnueabi-gcc',
                str(prefix / 'binutils/bin/arm-linux-gnueabi-'))
        return
    version, target, cpu = ('7.3.1', 'arm-none-eabi', 'cortex-a7') if family == 'gcc7' else (
        '9.2.1', 'aarch64-none-elf', 'cortex-a53')
    for name, record in json.loads((prefix / 'installed.json').read_text()).items():
        if digest(prefix / name) != record['sha256']:
            raise ValueError(f'Installed tool checksum differs: {name}')
    with tempfile.TemporaryDirectory() as temporary:
        directory = Path(temporary)
        for driver, extension in (('gcc', 'c'), ('g++', 'cpp')):
            compiler = prefix / f'gcc-{version}/bin/{target}-{driver}'
            if output(compiler, '-dumpmachine') != target:
                raise ValueError('Unexpected compiler target')
            if output(compiler, '-dumpfullversion') != version:
                raise ValueError('Unexpected compiler release')
            source = directory / ('probe.' + extension)
            # GCC 7 ships newlib's C headers; a compiler without them fails mod sources.
            header = '#include <string.h>\n#include <stdlib.h>\n#include <assert.h>\n' if family == 'gcc7' else ''
            source.write_text(header + 'int add(int a, int b) { return a + b; }\n')
            run(compiler, '-mcpu=' + cpu, '-O1', '-c', source, '-o', directory / 'probe.o')
            for name in ('as', 'ld'):
                selected = Path(output(compiler, '-print-prog-name=' + name))
                expected = prefix / f'binutils/bin/{target}-{name}'
                if selected.resolve() != expected.resolve():
                    raise ValueError(f'Compiler selected a tool outside its installation: {selected}')
            run(compiler, '-nostdlib', '-r', directory / 'probe.o', '-o', directory / 'linked.o')
            run(prefix / f'binutils/bin/{target}-readelf', '-h', directory / 'linked.o')


def restore_runtime(archive, repository):
    with tempfile.TemporaryDirectory() as temporary:
        extracted = Path(temporary) / 'runtime'
        unpack_prefix(archive, extracted, archive_root='arm-runtime')
        target = repository / '.tools/arm-runtime'
        for source in extracted.rglob('*'):
            relative = source.relative_to(extracted)
            installed = target / relative
            if source.is_symlink():
                raise ValueError(f'Unexpected runtime symlink: {relative}')
            if source.is_file() and installed.exists() and digest(source) != digest(installed):
                raise ValueError(f'Existing ARM runtime differs: {relative}')
        shutil.copytree(extracted, target, dirs_exist_ok=True)


def restore(destination, prefix, repository=ROOT):
    manifest = check_manifest(destination)
    if (destination / 'nix-closure.nar.gz').exists():
        import_closure(destination / 'nix-closure.nar.gz')
    unpack_prefix(destination / 'toolchain.tar.gz', prefix)
    if manifest['family'] == 'gcc4':
        restore_runtime(destination / 'arm-runtime.tar.gz', repository)
    smoke(manifest['family'], prefix)
    print(f'Verified restored {manifest["family"]} from {manifest["revision"]}', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('build', 'restore'))
    parser.add_argument('--family', choices=('gcc4', 'gcc7', 'gcc9'), default='gcc4')
    parser.add_argument('--prefix', type=Path, help='Build prefix or explicit restore destination')
    parser.add_argument('--repository', type=Path, default=ROOT, help='Checkout receiving restored tools')
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--jobs', type=int, default=3)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    # Do not resolve the final component: Linux's prefix is a Nix output symlink.
    destination = args.output.resolve()
    if args.action == 'build' and args.prefix is None:
        parser.error('build requires --prefix')
    manifest = json.loads((destination / 'manifest.json').read_text()) if args.action == 'restore' else None
    prefix = args.prefix.absolute() if args.prefix else args.repository.absolute() / install_path(manifest['family'])
    if args.action == 'build':
        build(args.family, prefix, destination, args.jobs)
    else:
        restore(destination, prefix, args.repository.absolute())


if __name__ == '__main__':
    main()
