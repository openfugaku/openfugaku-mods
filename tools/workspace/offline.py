"""Local-only preparation guards shared by the release wrapper and checkout setup."""
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
import re
import subprocess
from typing import NamedTuple


@contextmanager
def environment(enabled=True):
    """Apply supported offline controls to Git, uv, Cargo and toolchain shims.

    Keep these controls through the release subprocess and its Ninja children,
    not just the initial dependency setup. Restore the caller's environment.
    Preserve configured hooks; resolver controls are not a network sandbox
    for arbitrary hook code.
    """
    if not enabled:
        yield
        return
    values = dict(GIT_NO_LAZY_FETCH='1', GIT_ALLOW_PROTOCOL='',
                  GIT_TERMINAL_PROMPT='0', GIT_LFS_SKIP_SMUDGE='1',
                  UV_OFFLINE='1', UV_PYTHON_DOWNLOADS='never',
                  CARGO_NET_OFFLINE='true', RUSTUP_AUTO_INSTALL='0',
                  MISE_AUTO_INSTALL='false')
    count = int(os.environ.get('GIT_CONFIG_COUNT', '0'))
    for offset, (key, value) in enumerate((
            ('filter.lfs.process', 'git-lfs filter-process --skip'),
            ('filter.lfs.smudge', 'git-lfs smudge --skip -- %f'),
            ('submodule.recurse', 'false'))):
        values[f'GIT_CONFIG_KEY_{count + offset}'] = key
        values[f'GIT_CONFIG_VALUE_{count + offset}'] = value
    values['GIT_CONFIG_COUNT'] = str(count + 3)
    previous = {key: os.environ.get(key) for key in values}
    os.environ.update(values)
    try:
        yield
    finally:
        for key, value in previous.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value


def git(path, *arguments, binary=False):
    result = subprocess.run(['git', *arguments], cwd=path, check=True,
                            capture_output=True, text=not binary)
    return result.stdout


class Pin(NamedTuple):
    """One gitlink offline preparation records, optionally excused when absent.

    `contract` names the target tree's own rule that made an absent gitlink
    optional. None means the repository is present and must be verified.
    """
    path: Path
    commit: str
    contract: str | None = None


def repository_present(path):
    """Whether a gitlink's directory holds an initialized repository."""
    path = Path(path)
    return (path / '.git').exists() and not path.is_symlink()


def update_none_gitlinks(path, commit):
    """Relative gitlink paths the target commit's own .gitmodules marks update=none.

    Read the committed blob, never the checked-out file: a dirty or edited
    working-tree .gitmodules cannot change which gitlinks are optional. A
    commit without the blob has no optional gitlinks.
    """
    try:
        listing = git(path, 'config', '--blob', f'{commit}:.gitmodules',
                      '--get-regexp', r'^submodule\..*\.(path|update)$')
    except subprocess.CalledProcessError as error:
        if error.returncode == 1:
            return {}
        raise RuntimeError(f'Offline preparation cannot read {commit}:.gitmodules in {path}') from error
    paths, updates = {}, {}
    for line in listing.splitlines():
        key, _, value = line.partition(' ')
        if key.startswith('submodule.') and key.endswith('.path'):
            paths[key[len('submodule.'):-len('.path')]] = value.strip()
        elif key.startswith('submodule.') and key.endswith('.update'):
            updates[key[len('submodule.'):-len('.update')]] = value.strip()
    return {relative: 'submodule update = none'
            for name, relative in paths.items() if updates.get(name) == 'none'}


def local_submodules(path, commit):
    """Preflight every recorded gitlink before any checkout or submodule update.

    `--no-fetch` alone can still clone an uninitialized submodule. Require an
    existing repository and its target commit, recursively from target trees,
    rather than inspecting the currently checked-out .gitmodules.

    A gitlink the target commit's own .gitmodules marks `update = none` is
    optional: an absent repository is recorded as skipped. A present one is
    verified like any other, so optional never means unchecked.
    """
    path = Path(path)
    if not repository_present(path):
        raise RuntimeError(f'Offline preparation requires an initialized repository: {path}')
    try:
        git(path, 'cat-file', '-e', f'{commit}^{{commit}}')
        tree = git(path, 'ls-tree', '-r', '-z', commit)
    except subprocess.CalledProcessError as error:
        raise RuntimeError(f'Offline preparation requires local commit/tree {commit} in {path}') from error
    optional = update_none_gitlinks(path, commit)
    pins = [Pin(path, commit)]
    for row in filter(None, tree.split('\0')):
        fields, relative = row.split('\t', 1)
        mode, kind, sha = fields.split()
        if mode != '160000':
            continue
        child = Path(relative)
        if child.is_absolute() or '..' in child.parts or not (path / child).resolve().is_relative_to(path.resolve()):
            raise RuntimeError(f'Unsafe submodule path: {relative}')
        target = path / child
        contract = optional.get(relative)
        if contract is not None and not target.is_symlink() and not (target / '.git').exists():
            pins.append(Pin(target, sha, contract))
            continue
        pins.extend(local_submodules(target, sha))
    return pins


def verify_submodules(pins):
    """A repository at the wrong commit or with tracked edits must never reach Cargo.

    Optional gitlinks without a local repository have nothing to verify; every
    present repository, optional or not, is checked exactly as before.
    """
    for pin in pins:
        if pin.contract is not None:
            continue
        path, commit = pin.path, pin.commit
        if git(path, 'rev-parse', 'HEAD').strip() != commit:
            raise RuntimeError(f'Offline checkout did not select recorded commit {commit}: {path}')
        if git(path, 'status', '--porcelain', '--untracked-files=no', '--ignore-submodules=all').strip():
            raise RuntimeError(f'Offline checkout has tracked edits: {path}')


def skipped_submodules(pins):
    """The absent optional gitlinks preparation excused, with their contract."""
    return [dict(path=str(pin.path), commit=pin.commit, contract=pin.contract)
            for pin in pins if pin.contract is not None]


def report_skipped(pins):
    """Print each excused optional gitlink so the run log shows what was not required."""
    for entry in skipped_submodules(pins):
        print(f'Offline preparation skipped optional gitlink: {entry["path"]} '
              f'at {entry["commit"]} ({entry["contract"]})', flush=True)


def materialize_inputs(path, main, names, *, identities=None):
    """Hydrate only named inputs with local LFS checkout, then verify pointer identity.

    LFS checkout never downloads, but can exit zero while leaving a pointer
    whose object is absent. Check actual bytes, not its exit code. Read the
    expected pointer from the index, never from a possibly modified file.
    """
    from tools.workspace import checkout_setup
    from tools.workspace.preflight import input_path

    path, main = Path(path), Path(main)
    identities = identities or {}
    entries = checkout_setup.index_entries(path)
    for name in dict.fromkeys(names):
        target = input_path(path, name)
        expected = identities.get(name)
        lfs = None
        blob = entries.get(name)
        if blob and int(git(path, 'cat-file', '-s', blob)) <= 1024:
            content = git(path, 'cat-file', 'blob', blob, binary=True)
            if content.startswith(checkout_setup.LFS_POINTER):
                match = re.fullmatch(r'version https://git-lfs.github.com/spec/v1\n'
                                     r'oid sha256:([0-9a-f]{64})\nsize ([0-9]+)\n',
                                     content.decode('ascii'))
                if not match:
                    raise RuntimeError(f'Unsupported LFS pointer for required input: {target}')
                lfs = match.group(1), int(match.group(2))
                if expected is not None and expected != lfs:
                    raise RuntimeError(f'Mapped identity differs from committed LFS pointer: {target}')
                expected = lfs
        if lfs is not None:
            for repository in (None, main):
                if target.is_file() and not checkout_setup.is_lfs_pointer(target):
                    break
                storage = ()
                if repository is not None:
                    media = next((line.removeprefix('LocalMediaDir=') for line in
                                  git(repository, 'lfs', 'env').splitlines()
                                  if line.startswith('LocalMediaDir=')), None)
                    if not media or not Path(media).is_absolute():
                        raise RuntimeError(f'Cannot locate local LFS storage for {repository}')
                    storage = ('-c', f'lfs.storage={Path(media).parent}')
                checkout_setup.command('git', *storage, 'lfs', 'checkout', name, cwd=path)
        input_path(path, name)
        if not target.is_file() or target.is_symlink() or checkout_setup.is_lfs_pointer(target):
            raise RuntimeError(f'Offline preparation requires materialized local input/LFS object: {target}')
        if expected is not None:
            if target.stat().st_size != expected[1]:
                raise RuntimeError(f'Offline input size differs from its declared identity: {target}')
            with target.open('rb') as stream:
                actual = hashlib.file_digest(stream, 'sha256').hexdigest()
            if actual != expected[0]:
                raise RuntimeError(f'Offline input differs from its committed pointer or mapped identity: {target}')


def prepare_inputs(path, main):
    """Use the release registry and existing preparation asset, not the online pull list."""
    from tools.release.build import load_bodies
    from tools.workspace.preflight import firmware_input_paths, mapped_firmware_inputs
    from tools.workspace.checkout_setup import LFS_INPUTS, share_firmware_cache

    firmware_ids = [body['firmware'] for body in load_bodies(path / 'tools/release/bodies.json')]
    share_firmware_cache(path, main, firmware_ids=firmware_ids)
    names = firmware_input_paths(firmware_ids)
    mapped = mapped_firmware_inputs(firmware_ids)
    materialize_inputs(path, main, [*names, *mapped], identities=mapped)
    materialize_inputs(path / 'fujimod', main / 'fujimod', [LFS_INPUTS['fujimod']])
