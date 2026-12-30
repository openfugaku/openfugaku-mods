"""Install exact-commit FujiMod releases using uv, pnpm and mise.

Only missing releases/platforms and locally changed sources select a source
build. Invalid manifests, checksums and failed installs remain errors. The
checkout shim can prepend ``.tools/fujimod-packages/python/active`` to its
import path; native links also support consumers that prepend source paths.
"""
from __future__ import annotations

import argparse
import base64
from contextlib import contextmanager
from dataclasses import dataclass, replace
import fcntl
import json
import os
from pathlib import Path
import platform as host_platform
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Literal, Sequence
from urllib.error import HTTPError
from urllib.request import urlopen
from urllib.parse import quote

from tools.workspace.offline import environment
from tools.workspace import own_environment

ROOT = Path(__file__).resolve().parents[2]
REPOSITORY = 'openfugaku/openfugaku-tools'
MANIFEST = 'fujimod-packages.json'
Kind = Literal['python', 'javascript', 'cli']
PLATFORMS = {'linux-arm64', 'linux-x64', 'macos-arm64', 'any'}
CLI_PACKAGES = {'fujimod-mcp': 'fujimod-mcp',
                'fujimod-emulator': 'fujimod-emulator-cli'}


class IntegrityError(RuntimeError):
    """Published or cached content does not match its exact-commit contract."""


@dataclass(frozen=True)
class Asset:
    kind: Kind
    platform: str
    name: str
    sha256: str


@dataclass(frozen=True)
class Resolution:
    mode: Literal['prebuilt', 'source']
    commit: str
    platform: str
    path: Path
    reason: str = ''
    asset: Asset | None = None


def command(*arguments: str, cwd: Path, capture: bool = False) -> str:
    """Keep installer and compiler output off MCP's protocol stdout."""
    result = subprocess.run(arguments, cwd=cwd, check=True, text=True,
                            stdout=subprocess.PIPE if capture else sys.stderr,
                            stderr=subprocess.PIPE if capture else None)
    return result.stdout if capture else ''


def git(public: Path, *arguments: str) -> str:
    return command('git', *arguments, cwd=public, capture=True).strip()


def current_platform() -> str:
    system = {'Darwin': 'macos', 'Linux': 'linux'}.get(host_platform.system())
    machine = host_platform.machine().lower()
    arch = {'aarch64': 'arm64', 'arm64': 'arm64',
            'x86_64': 'x64', 'amd64': 'x64'}.get(machine)
    return f'{system}-{arch}' if system and arch else 'unsupported'


def native_platform_supported(target: str) -> bool:
    """Release runners establish these native library minimums."""
    if target.startswith('linux-'):
        libc, version = host_platform.libc_ver()
        return (libc == 'glibc' and bool(re.fullmatch(r'\d+\.\d+(?:\.\d+)*', version))
                and tuple(map(int, version.split('.')[:2])) >= (2, 39))
    if target == 'macos-arm64':
        version = host_platform.mac_ver()[0]
        return bool(version) and int(version.split('.')[0]) >= 15
    return False


def cache_root() -> Path:
    return Path(os.environ.get('XDG_CACHE_HOME', Path.home() / '.cache')) / 'fujimod/packages'


def fetch(url: str, destination: Path) -> None:
    """Publish a complete response atomically; never cache a truncated download."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as staged:
        temporary = Path(staged.name)
        try:
            with urlopen(url, timeout=30) as response:
                shutil.copyfileobj(response, staged)
            staged.close()
            temporary.replace(destination)
        finally:
            temporary.unlink(missing_ok=True)


def release_url(commit: str, name: str) -> str:
    return f'https://github.com/{REPOSITORY}/releases/download/build-{commit}/{quote(name, safe="")}'


def read_manifest(path: Path, commit: str) -> list[Asset]:
    try:
        document = json.loads(path.read_text())
        if (document['schema'] != 1 or document['commit'] != commit
                or not isinstance(document['assets'], list)):
            raise ValueError('schema, commit or asset list differs')
        assets = []
        names: set[str] = set()
        identities: set[tuple[str, str]] = set()
        for row in document['assets']:
            kind, target, name, digest = (row[key] for key in ('kind', 'platform', 'name', 'sha256'))
            if (kind not in ('python', 'javascript', 'cli') or target not in PLATFORMS
                    or not isinstance(name, str) or not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._+-]*', name)
                    or not isinstance(digest, str) or not re.fullmatch(r'[0-9a-f]{64}', digest)
                    or name in names or (kind, target) in identities
                    or (kind == 'python' and (not name.endswith('.whl') or target == 'any'))
                    or (kind == 'javascript' and (name != 'fujimod-js.tgz' or target != 'any'))
                    or (kind == 'cli' and name != f'fujimod-cli-{target}.tar.gz')):
                raise ValueError('invalid or duplicate asset')
            names.add(name)
            identities.add((kind, target))
            assets.append(Asset(kind, target, name, digest))
        return assets
    except (ValueError, KeyError, TypeError) as error:
        raise IntegrityError(f'Invalid FujiMod manifest for {commit}: {error}') from error


def prepare(kind: Kind, *, root: Path = ROOT, offline: bool = False) -> Resolution:
    """Resolve current public HEAD, including branch and nested submodule edits.

    Only the small release manifest is cached here. Package managers own
    downloads, checksum verification and their normal content caches.
    """
    root = Path(root)
    public = root / 'fujimod'
    if not (public / '.git').exists():
        raise RuntimeError('Initialize the FujiMod submodule before installing packages')
    commit = git(public, 'rev-parse', 'HEAD')
    if not re.fullmatch(r'[0-9a-f]{40}', commit):
        raise IntegrityError('FujiMod HEAD is not a full Git commit')
    target = current_platform()

    def source(reason: str) -> Resolution:
        return Resolution('source', commit, target, public, reason)

    if git(public, 'status', '--porcelain', '--untracked-files=normal', '--ignore-submodules=none'):
        return source('FujiMod checkout has local changes')
    if kind == 'javascript':
        target = 'any'
    elif target not in PLATFORMS or not native_platform_supported(target):
        return source('no release platform for this host')
    directory = cache_root() / commit
    manifest = directory / MANIFEST
    local_manifest = state_root(root) / kind / commit / MANIFEST
    if local_manifest.is_file():
        manifest = local_manifest
    if not manifest.exists():
        if offline:
            return source('release manifest is not cached offline')
        try:
            fetch(release_url(commit, MANIFEST), manifest)
        except HTTPError as error:
            if error.code == 404:
                return source('this commit has no published build')
            raise
    assets = read_manifest(manifest, commit)
    if manifest != local_manifest:
        local_manifest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(manifest, local_manifest)
    asset = next((item for item in assets if item.kind == kind
                  and item.platform == ('any' if kind == 'javascript' else target)), None)
    if asset is None:
        return source('this release has no matching package')
    return Resolution('prebuilt', commit, target, public, asset=asset)


def state_root(root: Path) -> Path:
    return root / '.tools/fujimod-packages'


def report(kind: Kind, result: Resolution, status: str) -> None:
    print(f'FujiMod {kind} {result.commit}: {status}', file=sys.stderr)


def offline_cache_miss(error: subprocess.CalledProcessError) -> bool:
    """Recognize documented manager misses, never general install failures."""
    detail = ((error.stdout or '') + (error.stderr or '')).lower()
    if any(word in detail for word in ('integrity', 'checksum', 'hash mismatch')):
        return False
    return ('err_pnpm_no_offline_tarball' in detail
            or ('not found in the cache' in detail and 'network was disabled' in detail))


def install_root(root: Path, result: Resolution, kind: Kind) -> Path:
    return state_root(root) / kind / result.commit / result.platform


@contextmanager
def installation(root: Path, kind: Kind):
    """One component's publications and cleanup share a checkout-local lock."""
    lock = state_root(root) / kind / 'install.lock'
    lock.parent.mkdir(parents=True, exist_ok=True)
    with lock.open('a') as stream:
        fcntl.flock(stream.fileno(), fcntl.LOCK_EX)
        try:
            yield
        finally:
            fcntl.flock(stream.fileno(), fcntl.LOCK_UN)


def managed_target(root: Path, kind: Kind, relative: str) -> Path:
    """A link record cannot authorize removal outside known generated outputs."""
    name = Path(relative)
    if name.is_absolute() or '..' in name.parts:
        raise IntegrityError('Unsafe installed package link record')
    if kind == 'javascript':
        allowed = relative in ('node_modules/fujimod',
                               'fujimod/bindings/javascript/dist',
                               'fujimod/bindings/javascript/pkg')
    else:
        prefix = 'fujimod/bindings/python/python/'
        payload = relative.removeprefix(prefix)
        allowed = (relative.startswith(prefix)
                   and payload.startswith(('fujimod/', 'fujimod.libs/'))
                   and bool(re.search(r'\.(so(?:\.[0-9.]+)?|dylib|dll|pyd)$', payload)))
    if not allowed:
        raise IntegrityError(f'Unexpected installed package output: {relative}')
    target = root / name
    # A redirected parent must never turn a generated-output cleanup into a
    # write outside the checkout (the final symlink itself is intentional).
    if not target.parent.resolve().is_relative_to(root.resolve()):
        raise IntegrityError(f'Installed output parent escapes checkout: {relative}')
    if kind == 'python' and target.is_dir() and not target.is_symlink():
        raise IntegrityError(f'Native payload must be a file: {relative}')
    return target


def relative_link(source: Path, target: Path) -> None:
    """A relative link survives restoring the whole checkout in another job."""
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent, prefix='.package-link-') as stage:
        link = Path(stage) / 'link'
        link.symlink_to(os.path.relpath(source, target.parent), target_is_directory=source.is_dir())
        link.replace(target)


def clear_links(root: Path, kind: Kind) -> None:
    record = state_root(root) / kind / 'links.json'
    if record.exists():
        # Validate every entry before deleting any output.
        paths = [managed_target(root, kind, relative) for relative in json.loads(record.read_text())]
        for path in paths:
            if path.is_symlink() and not path.resolve().is_relative_to(state_root(root).resolve()):
                continue
            if path.is_symlink():
                path.unlink()
            elif path.is_dir():
                shutil.rmtree(path)
            elif path.is_file():
                path.unlink()
        record.unlink()
    (state_root(root) / kind / 'active').unlink(missing_ok=True)


def publish_links(root: Path, kind: Kind, links: list[tuple[Path, Path]], active: Path) -> None:
    for _, target in links:
        managed_target(root, kind, str(target.relative_to(root)))
    clear_links(root, kind)
    for source, target in links:
        if target.exists() and target.is_dir() and not target.is_symlink():
            # Only ignored build outputs can be replaced. Source directories
            # never appear in this API's explicit link list.
            shutil.rmtree(target)
        relative_link(source, target)
    record = state_root(root) / kind / 'links.json'
    record.parent.mkdir(parents=True, exist_ok=True)
    record.write_text(json.dumps([str(target.relative_to(root)) for _, target in links]) + '\n')
    relative_link(active, state_root(root) / kind / 'active')


def install_python(*, python: Path | None = None, root: Path = ROOT,
                   offline: bool = False) -> Resolution:
    own_environment.require(root)
    with installation(Path(root), 'python'):
        return _install_python(python=python, root=root, offline=offline)


def _install_python(*, python: Path | None = None, root: Path = ROOT,
                    offline: bool = False) -> Resolution:
    root = Path(root)
    python = python or root / '.venv/bin/python'
    result = prepare('python', root=root, offline=offline)
    with environment(offline):
        if result.mode == 'source':
            return python_source(root, python, result)
        target = install_root(root, result, 'python')
        target.parent.mkdir(parents=True, exist_ok=True)
        # A fresh target prevents uv retaining stale bundled libraries from an
        # earlier install. Keep all wheel files together, including RPATH deps.
        if not target.exists():
            with tempfile.TemporaryDirectory(dir=target.parent, prefix='.python-') as temporary:
                stage = Path(temporary) / 'python'
                assert result.asset is not None
                requirement = Path(temporary) / 'requirements.txt'
                requirement.write_text(f'{release_url(result.commit, result.asset.name)} '
                                       f'--hash=sha256:{result.asset.sha256}\n')
                try:
                    command('uv', 'pip', 'install', '--python', str(python), '--no-deps',
                            '--require-hashes', '--target', str(stage),
                            *(['--offline'] if offline else []), '-r', str(requirement), cwd=root,
                            capture=offline)
                except subprocess.CalledProcessError as error:
                    if offline and offline_cache_miss(error):
                        return python_source(root, python, replace(result, mode='source',
                                              reason='uv package cache miss offline'))
                    if offline:
                        error.add_note((error.stdout or '') + (error.stderr or ''))
                    raise
                if not list((stage / 'fujimod').glob('_native*.so')) and not list((stage / 'fujimod').glob('_native*.pyd')):
                    raise IntegrityError('FujiMod wheel contains no native extension')
                stage.rename(target)
            report('python', result, 'prebuilt via uv')
        else:
            report('python', result, 'prebuilt installed cache')
        if not list((target / 'fujimod').glob('_native*.so')) and not list((target / 'fujimod').glob('_native*.pyd')):
            raise IntegrityError('Installed FujiMod wheel contains no native extension')
        source_root = root / 'fujimod/bindings/python/python'
        # Mirror only native payloads; checked-out Python code remains intact.
        # The active import path selects the complete canonical wheel package.
        links = [(path, source_root / path.relative_to(target))
                 for path in target.rglob('*') if path.is_file()
                 and (re.search(r'\.(so(?:\.[0-9.]+)?|dylib|dll|pyd)$', path.name))]
        publish_links(root, 'python', links, target)
        from tools.workspace.checkout_setup import EXTENSION_SOURCE, native_input_fingerprint
        (root / EXTENSION_SOURCE).write_text(native_input_fingerprint(root) + '\n')
    return result


def allow_source_build(kind: Kind, result: Resolution) -> None:
    if os.environ.get('FUJIMOD_REQUIRE_PREBUILT') == '1':
        raise RuntimeError(f'CI requires a published FujiMod {kind} package for '
                           f'{result.commit} ({result.reason})')


def python_source(root: Path, python: Path, result: Resolution) -> Resolution:
    allow_source_build('python', result)
    clear_links(root, 'python')
    report('python', result, f'source build ({result.reason})')
    command(str(python), 'tools/build_fujimod_python.py', cwd=root)
    return result


def install_javascript(*, prefix: Path | None = None, root: Path = ROOT,
                       offline: bool = False) -> Resolution:
    with installation(Path(root), 'javascript'):
        return _install_javascript(prefix=prefix, root=root, offline=offline)


def _install_javascript(*, prefix: Path | None = None, root: Path = ROOT,
                        offline: bool = False) -> Resolution:
    root = Path(root)
    result = prepare('javascript', root=root, offline=offline)
    with environment(offline):
        if result.mode == 'source':
            return javascript_source(root, result, offline=offline)
        target = prefix or install_root(root, result, 'javascript')
        if not target.resolve().is_relative_to(state_root(root).resolve()):
            raise ValueError('JavaScript package prefix must be inside .tools/fujimod-packages')
        target.parent.mkdir(parents=True, exist_ok=True)
        # Every package-manager mutation is in an ignored, isolated project.
        # Neither repository's tracked manifest or lockfile changes.
        assert result.asset is not None
        url = release_url(result.commit, result.asset.name)
        package = target / 'node_modules/fujimod'
        if not package.exists():
            with tempfile.TemporaryDirectory(dir=target.parent, prefix='.javascript-') as temporary:
                stage = Path(temporary) / 'javascript'
                stage.mkdir()
                manifest = json.loads((root / 'fujimod/bindings/javascript/package.json').read_text())
                version = manifest['version'] + '-dev.' + result.commit
                write_javascript_project(stage, url, result.asset.sha256, version)
                try:
                    command('pnpm', '--dir', str(stage), 'install', '--ignore-workspace',
                            '--frozen-lockfile', '--ignore-scripts',
                            *(['--offline'] if offline else []), cwd=root, capture=offline)
                except subprocess.CalledProcessError as error:
                    if offline and offline_cache_miss(error):
                        return javascript_source(root, replace(result, mode='source',
                                                 reason='pnpm package cache miss offline'), offline=True)
                    if offline:
                        error.add_note((error.stdout or '') + (error.stderr or ''))
                    raise
                if not (stage / 'node_modules/fujimod/dist').is_dir() or not (stage / 'node_modules/fujimod/pkg').is_dir():
                    raise IntegrityError('FujiMod JavaScript package lacks dist or pkg')
                if target.exists():
                    raise IntegrityError('Incomplete JavaScript install exists; remove its generated directory and retry')
                stage.rename(target)
            report('javascript', result, 'prebuilt via pnpm')
        else:
            report('javascript', result, 'prebuilt installed cache')
        if not (package / 'dist').is_dir() or not (package / 'pkg').is_dir():
            raise IntegrityError('FujiMod JavaScript package lacks dist or pkg')
        bindings = root / 'fujimod/bindings/javascript'
        publish_links(root, 'javascript', [(package / name, bindings / name)
                                           for name in ('dist', 'pkg')]
                      + [(package, root / 'node_modules/fujimod')], package)
    return result


def javascript_stamp(root: Path) -> Path:
    # Restored with the package state alongside dist and pkg.
    return state_root(root) / 'javascript/source-inputs'


def javascript_source(root: Path, result: Resolution, *, offline: bool) -> Resolution:
    from tools.ci.tool_cache import javascript_key

    allow_source_build('javascript', result)

    stamp = javascript_stamp(root)
    stamp.unlink(missing_ok=True)
    clear_links(root, 'javascript')
    report('javascript', result, f'source build ({result.reason})')
    if offline:
        tooling = root / 'fujimod/target/tooling/bin'
        if not all((tooling / name).is_file() for name in ('wasm-bindgen', 'wasm-bindgen-test-runner')):
            raise RuntimeError('Offline JavaScript source build needs cached wasm-bindgen tooling')
    else:
        command('node', 'scripts/install-tooling.ts', cwd=root / 'fujimod/bindings/javascript')
    inputs = javascript_key(root)
    command('pnpm', '--dir', str(root / 'fujimod/bindings/javascript'), 'run', 'build', cwd=root)
    relative_link(root / 'fujimod/bindings/javascript', root / 'node_modules/fujimod')
    stamp.write_text(inputs + '\n')
    return result


def write_javascript_project(target: Path, url: str, digest: str, version: str) -> None:
    """An isolated frozen lock gives pnpm the release manifest's SRI digest.

    JSON is YAML 1.2, so no separate YAML dependency or custom package reader
    is needed. The release is a self-contained package with no runtime deps.
    """
    sri = 'sha256-' + base64.b64encode(bytes.fromhex(digest)).decode('ascii')
    project = {'name': 'fujimod-packages', 'private': True,
               'dependencies': {'fujimod': url}}
    lock = {'lockfileVersion': '9.0',
            'settings': {'autoInstallPeers': True, 'excludeLinksFromLockfile': False},
            'importers': {'.': {'dependencies': {'fujimod': {'specifier': url, 'version': url}}}},
            'packages': {f'fujimod@{url}': {'resolution': {'tarball': url, 'integrity': sri},
                                          'version': version}},
            'snapshots': {f'fujimod@{url}': {}}}
    (target / 'package.json').write_text(json.dumps(project) + '\n')
    (target / 'pnpm-lock.yaml').write_text(json.dumps(lock) + '\n')


def mise_tool(result: Resolution) -> str:
    assert result.asset is not None
    return (f'github:{REPOSITORY}[asset_pattern={result.asset.name},'
            f'checksum=sha256:{result.asset.sha256},prerelease=true,bin_path=bin,strip_components=0]'
            f'@build-{result.commit}')


def install_clis(*, root: Path = ROOT, offline: bool = False) -> Path:
    """Install both native CLIs, returning their bin directory without running."""
    root = Path(root)
    with installation(root, 'cli'):
        binaries = _install_clis(root=root, offline=offline)
        relative_link(binaries, state_root(root) / 'cli/bin')
        return binaries


def _install_clis(*, root: Path = ROOT, offline: bool = False) -> Path:
    root = Path(root)
    result = prepare('cli', root=root, offline=offline)
    with environment(offline):
        if result.mode == 'prebuilt':
            tool = mise_tool(result)
            try:
                installed = Path(command('mise', 'where', tool, cwd=root, capture=True).strip())
            except subprocess.CalledProcessError:
                installed = None
            if installed is not None and all((installed / 'bin' / name).is_file() for name in CLI_PACKAGES):
                report('cli', result, 'prebuilt installed mise cache')
                return installed / 'bin'
            if not offline:
                # An explicit release tool needs no project config. Installing from
                # the checkout can also refresh unrelated tracked mise.lock entries.
                with tempfile.TemporaryDirectory(prefix='fujimod-mise-') as directory:
                    command('mise', 'install', tool, cwd=Path(directory))
                installed = Path(command('mise', 'where', tool, cwd=root, capture=True).strip())
                if not all((installed / 'bin' / name).is_file() for name in CLI_PACKAGES):
                    raise IntegrityError('FujiMod CLI archive lacks required binaries')
                report('cli', result, 'prebuilt via mise')
                return installed / 'bin'
        report('cli', result, f'source build ({result.reason or "CLI not installed offline"})')
        command('cargo', 'build', '--release', '--locked',
                '-p', 'fujimod-mcp', '-p', 'fujimod-emulator-cli', cwd=root / 'fujimod')
        metadata = json.loads(command('cargo', 'metadata', '--locked', '--no-deps', '--format-version=1',
                                      cwd=root / 'fujimod', capture=True))
        return Path(metadata['target_directory']) / 'release'


def cli_command(binary: str, arguments: Sequence[str] = (), *, root: Path = ROOT,
                offline: bool = False) -> list[str]:
    if binary not in CLI_PACKAGES:
        raise ValueError(f'Unsupported FujiMod executable: {binary}')
    return [str(install_clis(root=root, offline=offline) / binary), *arguments]


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=ROOT)
    parser.add_argument('--offline', action='store_true')
    subparsers = parser.add_subparsers(dest='operation', required=True)
    python = subparsers.add_parser('python')
    python.add_argument('--python', type=Path)
    javascript = subparsers.add_parser('javascript')
    javascript.add_argument('--prefix', type=Path)
    subparsers.add_parser('clis')
    subparsers.add_parser('setup')
    cli = subparsers.add_parser('cli')
    cli.add_argument('binary', choices=CLI_PACKAGES)
    cli.add_argument('arguments', nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    options = {'root': args.root.resolve(), 'offline': args.offline}
    if args.operation == 'python':
        install_python(python=args.python, **options)
    elif args.operation == 'javascript':
        install_javascript(prefix=args.prefix, **options)
    elif args.operation == 'clis':
        install_clis(**options)
    elif args.operation == 'setup':
        install_python(**options)
        install_javascript(**options)
        install_clis(**options)
    else:
        arguments = args.arguments
        if arguments[:1] == ['--']:
            arguments = arguments[1:]
        executable = cli_command(args.binary, arguments, **options)
        os.execv(executable[0], executable)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
