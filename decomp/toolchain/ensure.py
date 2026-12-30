"""Provision the compiler required by a build: a verified local installation, else a self-hosted runner's stored build, else the toolchains release, else main's artifact; sources only with --source."""
import argparse
from contextlib import contextmanager
import ctypes
import errno
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import uuid

from decomp.toolchain import artifacts, github_artifacts, recipe

ROOT = Path(__file__).resolve().parents[2]


def remove(path):
    if path.is_symlink() or path.is_file():
        path.unlink()
    elif path.exists():
        shutil.rmtree(path)


def exchange(first, second):
    """Swap what two paths name in one step; neither path is ever missing."""
    libc = ctypes.CDLL(None, use_errno=True)
    names = os.fsencode(first), os.fsencode(second)
    if sys.platform == 'darwin':
        failed = libc.renamex_np(*names, 2)  # RENAME_SWAP
    else:
        failed = libc.renameat2(-100, names[0], -100, names[1], 2)  # AT_FDCWD, RENAME_EXCHANGE
    if failed:
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code), str(first), None, str(second))


@contextmanager
def replacement(prefix):
    """Yield a path to install at, then swap the finished installation into `prefix`.

    Builds run the compiler at `prefix` without the installation lock, so it
    stays in place until its replacement is complete and verified. A failed
    installation leaves it untouched.
    """
    name = uuid.uuid4().hex[:10]
    staged = prefix.with_name(f'{prefix.name}.incoming-{name}')
    backup = prefix.with_name(f'{prefix.name}.previous-{name}')
    try:
        yield staged
        if not (prefix.exists() or prefix.is_symlink()):
            staged.rename(prefix)
            return
    except BaseException:
        remove(staged)
        raise
    # From here an interrupt keeps `staged`: after the exchange it is the previous installation.
    try:
        exchange(staged, prefix)
    except OSError as error:
        try:
            if error.errno not in (errno.EINVAL, errno.ENOSYS, errno.ENOTSUP, errno.EXDEV):
                raise
            # This filesystem cannot exchange two paths: the prefix is missing between two renames.
            prefix.rename(backup)
            try:
                staged.rename(prefix)
            except BaseException:
                backup.rename(prefix)
                raise
        except BaseException:
            remove(staged)
            raise
    else:
        staged.rename(backup)
    # Keep prior source installations and their logs; never delete user build trees.
    # A symlink to another checkout's installation holds nothing worth keeping.
    if backup.is_symlink():
        backup.unlink()


def installation_repository(repository, prefix):
    """Return the checkout owning a toolchain installed under its .tools directory."""
    prefix = Path(prefix).absolute()
    owner = Path(repository)
    # The final compiler may be in the Nix store. Keep the last checkout
    # along the symlink chain so its runtime and installation receipt are shared.
    visited = set()
    while prefix not in visited:
        visited.add(prefix)
        tools = prefix.parent.resolve()
        if tools.name == '.tools' and (tools.parent / '.git').exists():
            owner = tools.parent
        if not prefix.is_symlink():
            break
        prefix = Path(os.path.abspath(prefix.parent / prefix.readlink()))
    return owner


def state_path(repository, family, prefix, location=None):
    # Snapshots can build from one checkout while using a verified toolchain
    # installed in another. Keep state and locks beside that installation.
    repository = installation_repository(repository, prefix)
    # A different Nix store target must have its own verification record.
    location = location or prefix.resolve()
    key = hashlib.sha256(os.fsencode(location)).hexdigest()[:16]
    return repository / f'.tools/toolchain-state/{family}-{key}.json'


def read_state(path):
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return None


def tool_hashes(family, prefix):
    return {str(path.relative_to(prefix)): artifacts.digest(path) for path in recipe.outputs(family, prefix)}


def installed_state(repository, family, prefix):
    """Return the verification record of the installation at `prefix`, or None.

    An installation that turned the prefix into a link used to file its record
    by the prefix itself instead of the link's target.
    """
    state = read_state(state_path(repository, family, prefix))
    if state is None and prefix.is_symlink():
        state = read_state(state_path(repository, family, prefix, prefix.parent.resolve() / prefix.name))
    return state


def runtime_path(repository, prefix):
    return installation_repository(repository, prefix) / '.tools/arm-runtime/13.2.rel1/libgcc.a'


def runtime_valid(repository, family, prefix):
    if family != 'gcc4':
        return True
    from toolchains.arm_runtime import ARCHIVE_SHA256
    path = runtime_path(repository, prefix)
    return path.is_file() and artifacts.digest(path) == ARCHIVE_SHA256


def current_local(repository, family, prefix, fingerprint, state):
    try:
        if not all(path.is_file() and os.access(path, os.X_OK) for path in recipe.outputs(family, prefix)):
            return False
        if not runtime_valid(repository, family, prefix):
            return False
        if state is not None:
            # An installed compiler whose tools are the ones recorded is reused even
            # when the recipe's files changed since: a rebuild is asked for (--rebuild).
            return (state.get('host') == list(artifacts.host())
                    and state.get('tools') == tool_hashes(family, prefix))
        # Adopt installations made by the existing source builders only with evidence
        # that their maintained compiler recipe is exactly the current one.
        if family in ('gcc7', 'gcc9'):
            installed_recipe = json.loads((prefix / 'recipe.json').read_text())
            if installed_recipe['builder_sha256'] != artifacts.digest(repository / f'decomp/toolchain/native/{family}.py'):
                return False
            host_hash_key = 'host_sha256' if family == 'gcc7' else 'host_builder_sha256'
            if installed_recipe.get(host_hash_key) != artifacts.digest(repository / 'decomp/toolchain/native/host.py'):
                return False
            recorded = installed_recipe['host'] if family == 'gcc7' else installed_recipe['host']['identity']
            if (recorded['system'], recorded['architecture']) != artifacts.host():
                return False
            receipt = json.loads((prefix / 'installed.json').read_text())
            if not receipt or any(artifacts.digest(prefix / name) != row['sha256'] for name, row in receipt.items()):
                return False
        elif artifacts.host()[0] == 'Linux':
            expected = subprocess.check_output(['nix-instantiate', '--eval', '--strict', '--json',
                str(repository / 'decomp/toolchain/linux/default.nix'), '-A', 'all.drvPath'], text=True)
            actual = subprocess.check_output(['nix-store', '--query', '--deriver', str(prefix.resolve())], text=True)
            if json.loads(expected) != actual.strip():
                return False
        else:
            return False  # Unreceipted macOS fleet needs a current artifact/source build.
        artifacts.prepare_relocation(family, prefix)
        artifacts.smoke(family, prefix)
        return True
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError):
        return False


def install_package(package, repository, family, prefix):
    """Verify a packaged compiler beside `prefix`, then swap it in."""
    with replacement(prefix) as staged, tempfile.TemporaryDirectory(prefix='compiler-runtime-') as unused:
        # Builds link with a valid installed runtime while this runs, so leave that one alone.
        # Restoring adds a missing runtime and refuses to replace a different one.
        installed = family != 'gcc4' or runtime_valid(repository, family, prefix)
        artifacts.restore(package, staged, Path(unused) if installed else installation_repository(repository, prefix))
        tool_hashes(family, staged)


class NoArtifact(RuntimeError):
    """No artifact on main matches this compiler recipe and host; nothing is built from source unasked."""


def runner_store_install(repository, family, prefix, fingerprint):
    """Install from the self-hosted runner's cache store, where toolchains.yml keeps each build it packages.

    A self-hosted runner needs no GitHub artifact storage for its compilers: the
    toolchains.yml run that built them on this machine left the packaged
    directory in the store (FUJIMOD_CI_CACHE), under a key naming the host and
    family. Only a package whose manifest matches the current recipe and host is
    used, newest first. Returns None when the store has none.
    """
    store = os.environ.get('FUJIMOD_CI_CACHE')
    if not store or not Path(store).is_dir():
        return None
    label = github_artifacts.LABELS.get(tuple(artifacts.host()))
    if label is None:
        return None
    found = []
    for manifest_path in Path(store).glob(f'toolchains-*-{label}-{family}-*/paths/0/manifest.json'):
        try:
            found.append((manifest_path.stat().st_mtime, manifest_path, json.loads(manifest_path.read_text())))
        except (OSError, ValueError):
            continue
    for _, manifest_path, manifest in sorted(found, key=lambda row: row[0], reverse=True):
        if (manifest.get('schema') != 3 or manifest.get('family') != family
                or manifest.get('recipe_fingerprint') != fingerprint
                or manifest.get('host') != list(artifacts.host())):
            continue
        install_package(manifest_path.parent, repository, family, prefix)
        return dict(kind='runner-store', entry=manifest_path.parent.parent.parent.name,
                    revision=manifest['revision'])
    return None


RELEASE_TAG = 'toolchains'


def download_release_asset(asset_id, archive):
    """Download a release asset, retrying once only after a connection reset."""
    command = ['gh', 'api', '-H', 'Accept: application/octet-stream',
               f'repos/{github_artifacts.REPOSITORY}/releases/assets/{asset_id}']
    for attempt in range(2):
        try:
            # Reopen in write mode on every attempt so partial bytes never survive.
            with Path(archive).open('wb') as stream:
                subprocess.run(command, cwd=github_artifacts.ROOT, stdout=stream, stderr=subprocess.PIPE,
                               text=True, check=True)
            return
        except subprocess.CalledProcessError as error:
            detail = error.stderr or str(error)
            if isinstance(detail, bytes):
                detail = detail.decode(errors='replace')
            detail = detail.strip()
            if attempt == 0 and 'read: connection reset by peer' in detail.lower():
                print(f'Toolchain release download interrupted ({detail}); retrying once.',
                      file=sys.stderr, flush=True)
                continue
            print(f'Toolchain release download failed: {detail}', file=sys.stderr, flush=True)
            raise


def release_install(repository, family, prefix, fingerprint):
    """Install from the `toolchains` release, where toolchains.yml publishes each verified build.

    Assets are named toolchain-<family>-<host>-<recipe fingerprint>.tar, so only a
    build of the current recipe for this host matches. Returns None when the
    release has no such asset or GitHub does not answer.
    """
    label = github_artifacts.LABELS.get(tuple(artifacts.host()))
    if label is None:
        return None
    name = f'toolchain-{family}-{label}-{fingerprint}.tar'
    try:
        release = github_artifacts.api(f'releases/tags/{RELEASE_TAG}')
    except github_artifacts.Unavailable:
        return None
    asset = next((row for row in release.get('assets', []) if row.get('name') == name), None)
    if asset is None:
        return None
    with tempfile.TemporaryDirectory(prefix='compiler-release-') as temporary:
        archive, directory = Path(temporary) / name, Path(temporary) / 'artifact'
        download_release_asset(asset['id'], archive)
        directory.mkdir()
        subprocess.run(['tar', '-xf', str(archive), '-C', str(directory)], check=True)
        manifest = json.loads((directory / 'manifest.json').read_text())
        if (manifest.get('schema') != 3 or manifest.get('family') != family
                or manifest.get('recipe_fingerprint') != fingerprint
                or manifest.get('host') != list(artifacts.host())):
            return None
        install_package(directory, repository, family, prefix)
        return dict(kind='release', asset=name, revision=manifest['revision'])


def artifact_install(repository, family, prefix, fingerprint):
    try:
        for candidate in github_artifacts.candidates(family, artifacts.host()):
            with tempfile.TemporaryDirectory(prefix='compiler-artifact-') as temporary:
                directory = github_artifacts.download(candidate, Path(temporary) / 'artifact')
                manifest = json.loads((directory / 'manifest.json').read_text())
                if (manifest.get('schema') != 3 or manifest.get('family') != family
                        or manifest.get('recipe_fingerprint') != fingerprint
                        or manifest.get('host') != list(artifacts.host())):
                    continue
                install_package(directory, repository, family, prefix)
                return dict(kind='artifact', artifact_id=candidate['id'], revision=manifest['revision'])
    except github_artifacts.Unavailable as error:
        raise NoArtifact(f'GitHub did not answer the {family} compiler artifact lookup ({error}). Authenticate '
                         '`gh` (or set GH_TOKEN with Actions read access) and run this again.') from error
    raise NoArtifact(f'No compiler artifact on main matches the current {family} recipe for '
                     f'{"-".join(artifacts.host())}. Start "Build compiler toolchain artifacts" on main for '
                     f'{family} (on the pull request\'s branch when it changes the recipe), or build it here '
                     f'from pinned sources with `mise run toolchain -- {family} --source`.')


def ensure(repository, family, prefix=None, stamp=None, jobs=2, source=False, rebuild=False):
    repository = Path(repository).absolute()
    prefix = Path(prefix).absolute() if prefix is not None else repository / artifacts.install_path(family)
    if prefix.is_relative_to('/nix/store'):
        raise ValueError('Provision through the repository toolchain symlink, never directly into /nix/store')
    artifacts.require_host(family)
    prefix.parent.mkdir(parents=True, exist_ok=True)
    # Installing GCC 4 can replace the runner's cached directory with a
    # symlink into the Nix store. The lock must survive that change of target.
    state_dir = installation_repository(repository, prefix) / '.tools/toolchain-state'
    state_dir.mkdir(parents=True, exist_ok=True)
    with (state_dir / f'{family}.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        fingerprint = recipe.fingerprint(repository, family)
        new_link = False
        previous = installed_state(repository, family, prefix)
        if not rebuild and current_local(repository, family, prefix, fingerprint, previous):
            origin = previous.get('origin', {'kind': 'local'}) if previous else {'kind': 'local'}
            if previous and previous.get('recipe_fingerprint'):
                fingerprint = previous['recipe_fingerprint']   # the recipe it was built from
            print(f'{family}: verified local installation at {prefix}', flush=True)
        else:
            origin = None if source else (runner_store_install(repository, family, prefix, fingerprint)
                                          or release_install(repository, family, prefix, fingerprint)
                                          or artifact_install(repository, family, prefix, fingerprint))
            if source:
                print(f'{family}: building pinned sources at {prefix}', flush=True)
                with replacement(prefix) as staged:
                    # The build prefix is compiled into GCC. Move the build before testing it,
                    # so the test proves the compiler works away from that path.
                    built = staged.with_name(staged.name + '.build')
                    try:
                        artifacts.build_sources(family, built, jobs, repository=repository)
                        artifacts.prepare_relocation(family, built)
                        built.rename(staged)
                    finally:
                        remove(built)
                    if family == 'gcc4' and not runtime_valid(repository, family, prefix):
                        raise ValueError('Source builder did not install the verified ARM runtime')
                    artifacts.smoke(family, staged)
                    tool_hashes(family, staged)
                origin, new_link = {'kind': 'source'}, prefix.is_symlink()
        document = dict(schema=1, family=family, host=list(artifacts.host()),
                        recipe_fingerprint=fingerprint, tools=tool_hashes(family, prefix), origin=origin)
        # Record the verified installation under the path the next reader
        # will resolve, including a newly restored Nix store target.
        state_file = state_path(repository, family, prefix)
        state_file.parent.mkdir(parents=True, exist_ok=True)
        state_file.write_text(json.dumps(document, sort_keys=True, indent=2) + '\n')
        if new_link:
            # Nix protected the link it built from garbage collection, not the renamed one.
            artifacts.run('nix-store', '--realise', prefix.resolve(), '--add-root', prefix, '--indirect')
        if stamp is not None:
            stamp = Path(stamp)
            stamp.parent.mkdir(parents=True, exist_ok=True)
            stamp.write_text(json.dumps(document, sort_keys=True) + '\n')
        return prefix


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('family', choices=recipe.FAMILIES)
    parser.add_argument('--repository', type=Path, default=ROOT)
    parser.add_argument('--prefix', type=Path)
    parser.add_argument('--stamp', type=Path)
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--source', action='store_true',
                        help='Build from pinned sources instead of downloading main\'s artifact when installation is needed')
    parser.add_argument('--rebuild', action='store_true', help='Install again even when a working compiler is installed')
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    try:
        ensure(args.repository, args.family, args.prefix, args.stamp, args.jobs, args.source, args.rebuild)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(f'Compiler setup failed: {error}')


if __name__ == '__main__':
    main()
