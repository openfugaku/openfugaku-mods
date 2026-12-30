"""Fill Git LFS files from the local object store; pull only what it lacks.

`git lfs pull` lists the whole tree with each file's size. In PR CI's
blobless sparse clone that makes Git fetch every blob the checkout left out
(about 2,000 camera captures under lab/), one request each, which takes
minutes. The lanes restore the LFS object store from a cache, so most files
are copied from it here without listing the tree at all, and the few the
cache lacks are downloaded one object at a time (download()).

Exact source paths can also be materialized outside sparse checkout patterns.
Reading their pointers from the index avoids widening the checkout or fetching
unrelated siblings.
"""
from __future__ import annotations

from contextlib import contextmanager
from contextvars import ContextVar
from functools import cache, lru_cache
import os
try:
    import fcntl
except ImportError:
    from tools import queue_lock as fcntl
import hashlib
import shutil
import stat
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
POINTER = b'version https://git-lfs.github.com/spec/v1\n'
BUILD_INPUTS_ENV = 'FUJIMOD_CHECKED_INPUTS_DIR'
POINTER_LIMIT = 1024
LFS_PROBE_BATCH_LIMIT = 64


class _BuildQueries:
    def __init__(self):
        self.filters: dict[Path, dict[str, str]] = {}
        self.indexed: dict[tuple[Path, str], tuple[str, int] | None] = {}
        self.pointers: dict[Path, tuple[tuple[int, ...], tuple[str, int] | None]] = {}


_QUERIES: ContextVar[_BuildQueries | None] = ContextVar('lfs_build_queries', default=None)


@lru_cache(maxsize=1)
def _inherited_queries(session: str) -> _BuildQueries:
    # Each process keeps its own Git answers for the inherited build.
    return _BuildQueries()


def _queries() -> _BuildQueries | None:
    if (queries := _QUERIES.get()) is not None:
        return queries
    if session := os.environ.get(BUILD_INPUTS_ENV):
        return _inherited_queries(session)
    return None


@contextmanager
def build_queries():
    """Reuse Git answers while one build owns its checkout inputs."""
    if _queries() is not None:
        yield
        return
    token = _QUERIES.set(_BuildQueries())
    try:
        yield
    finally:
        _QUERIES.reset(token)


def parse_pointer(content: bytes) -> tuple[str, int] | None:
    """The object id and size pointer text names, or None for anything else."""
    text = content[:POINTER_LIMIT]
    if not text.startswith(POINTER):
        return None
    fields = dict(line.split(' ', 1) for line in text.decode().splitlines()[1:] if ' ' in line)
    oid = fields.get('oid', '').removeprefix('sha256:')
    return (oid, int(fields['size'])) if len(oid) == 64 and fields.get('size', '').isdigit() else None


def _file_signature(info: os.stat_result) -> tuple[int, ...]:
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns


def pointer(path: Path) -> tuple[str, int] | None:
    """The object id and size a pointer file names, or None for a file that holds content."""
    queries = _queries()
    try:
        if queries is not None:
            signature = _file_signature(path.stat())
            if (known := queries.pointers.get(path)) is not None and known[0] == signature:
                return known[1]
        with path.open('rb') as stream:
            result = parse_pointer(stream.read(POINTER_LIMIT))
    except FileNotFoundError:
        return None
    if queries is not None:
        queries.pointers[path] = (signature, result)
    return result


def tracked_pointer(name: str, root: Path = ROOT) -> tuple[str, int] | None:
    """The pointer a tracked path names, read from its file or, when a sparse pattern
    leaves that file out, from the index entry the checkout still holds."""
    path = root / name
    if path.is_file():
        return pointer(path)
    return indexed_pointer(name, root)


def indexed_pointer(name: str, root: Path = ROOT) -> tuple[str, int] | None:
    """The LFS pointer in Git's index, without treating an untracked path as a source."""
    queries = _queries()
    key = (root, name)
    if queries is not None and key in queries.indexed:
        return queries.indexed[key]
    completed = subprocess.run(['git', 'cat-file', 'blob', ':' + name], cwd=root, capture_output=True)
    result = parse_pointer(completed.stdout) if completed.returncode == 0 else None
    if queries is not None:
        queries.indexed[key] = result
    return result


@cache
def object_store(root: Path) -> Path:
    common = subprocess.run(['git', 'rev-parse', '--git-common-dir'], cwd=root,
                            capture_output=True, text=True, check=True).stdout.strip()
    return (root / common).resolve() / 'lfs/objects'


def unfetched(path: Path) -> bool:
    """A file that holds its pointer, or that the checkout does not hold at all."""
    return not path.is_file() or pointer(path) is not None


def fill(paths: list[str], root: Path = ROOT) -> list[str]:
    """Copy each pointer file's object from the store into place; return the paths it lacks."""
    store = object_store(root)
    missing = []
    for name in paths:
        path = root / name
        named = tracked_pointer(name, root)
        if named is None:
            if not path.is_file():
                missing.append(name)
            continue
        oid, size = named
        stored = store / oid[:2] / oid[2:4] / oid
        if not stored.is_file() or stored.stat().st_size != size:
            missing.append(name)
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        partial = path.with_name(f'.{path.name}.lfs-fill')
        digest = hashlib.sha256()
        with stored.open('rb') as source, partial.open('wb') as destination:
            while chunk := source.read(1024 * 1024):
                digest.update(chunk)
                destination.write(chunk)
        if digest.hexdigest() != oid:
            partial.unlink()
            missing.append(name)
            continue
        if path.is_file():
            shutil.copymode(path, partial)
        os.replace(partial, path)
    return missing


def download(names: list[str], root: Path = ROOT, *, env=None) -> list[str]:
    """Download each named file's object by its pointer and write it in place; return the paths that failed.

    `git lfs fetch --include` and `git lfs pull --include` both list the whole
    tree first, and in PR CI's blobless sparse clone that fetches every blob the
    checkout left out, one request each: four missing files took 12 minutes.
    `git lfs smudge` downloads exactly the object the pointer on its input names.
    lfs.fetchexclude is lifted so a checkout that downloads nothing by default
    still downloads these.
    """
    failed = []
    environment = dict(os.environ if env is None else env)
    environment.pop('GIT_LFS_SKIP_SMUDGE', None)
    for name in names:
        named = tracked_pointer(name, root)
        if named is None:
            failed.append(name)
            continue
        oid, size = named
        text = (POINTER + f'oid sha256:{oid}\nsize {size}\n'.encode())
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        partial = path.with_name(f'.{path.name}.lfs-fill')
        with partial.open('wb') as out:
            smudged = subprocess.run(['git', '-c', 'lfs.fetchexclude=', 'lfs', 'smudge', '--', name], cwd=root,
                                     input=text, stdout=out, env=environment)
        with partial.open('rb') as content:
            valid = hashlib.file_digest(content, 'sha256').hexdigest() == oid
        if smudged.returncode != 0 or partial.stat().st_size != size or not valid:
            partial.unlink(missing_ok=True)
            failed.append(name)
            continue
        if path.is_file():
            shutil.copymode(path, partial)
        os.replace(partial, path)
    return failed


# The filter git lfs install configures, for a checkout that has none.
LFS_FILTER = ['-c', 'filter.lfs.process=git-lfs filter-process', '-c', 'filter.lfs.clean=git-lfs clean -- %f',
              '-c', 'filter.lfs.smudge=git-lfs smudge -- %f', '-c', 'filter.lfs.required=true']


def configure_clean_filter(root: Path = ROOT) -> None:
    """Let Git recognize materialized bytes without changing any index entries."""
    # Keep a real source modification time so Ninja sees a newly resolved OID
    # even when a previous build finished less than a second ago. A fresh CI
    # clone may have no LFS filter: install only its missing clean operation so
    # Git can reread these entries without mistaking content for a source edit.
    configured = subprocess.run(['git', 'config', '--get-regexp', r'^filter\.lfs\.(clean|process)$'],
                                cwd=root, capture_output=True)
    if configured.returncode == 1:
        subprocess.run(['git', 'config', '--local', 'filter.lfs.clean', 'git-lfs clean -- %f'],
                       cwd=root, check=True)
    elif configured.returncode:
        raise subprocess.CalledProcessError(configured.returncode, configured.args,
                                            configured.stdout, configured.stderr)


def refresh_stat(paths: list[str], root: Path) -> None:
    """Refresh pointer-sized index stats while preserving every indexed blob.

    Git can report a size change before applying the clean filter. Reinsert the
    same index records with empty stat fields, then let Git check the content.
    Stat metadata is optional. Prepare a private snapshot, then publish it only
    if Git's index is still the one we read and no other writer holds its lock.
    """
    if not paths:
        return
    name = subprocess.check_output(['git', 'rev-parse', '--git-path', 'index'], cwd=root, text=True).strip()
    index = (root / name).resolve()
    lock = index.with_name(index.name + '.lock')
    if lock.exists():
        return
    try:
        before = index.stat()
    except FileNotFoundError:
        return
    with tempfile.TemporaryDirectory(prefix='lfs-index-', dir=index.parent) as directory:
        snapshot = Path(directory) / 'index'
        shutil.copy(index, snapshot)
        environment = dict(os.environ, GIT_INDEX_FILE=str(snapshot))
        entries = subprocess.check_output(['git', 'ls-files', '--stage', '-z', '--', *paths],
                                          cwd=root, env=environment)
        flags = subprocess.check_output(['git', 'ls-files', '-v', '-z', '--', *paths],
                                        cwd=root, env=environment).split(b'\0')
        subprocess.run(['git', 'update-index', '-z', '--index-info'], cwd=root,
                       input=entries, env=environment, check=True)
        # --refresh only updates stat data. Without it diff-files still sees
        # every materialized blob as dirty until a separate git status runs.
        regular = [entry[2:] for entry in flags if entry[:1].upper() in (b'H', b'S')]
        if regular:
            subprocess.run(['git', '--literal-pathspecs', 'add', '--sparse', '--force', '--refresh',
                            '--pathspec-from-file=-', '--pathspec-file-nul'], cwd=root,
                           input=b'\0'.join(regular) + b'\0', env=environment, check=True)
        # --index-info resets entry flags as well as stat fields. Restore the
        # checkout policy flags from the locked snapshot; fsmonitor validity
        # stays invalidated because the materialized file's metadata changed.
        for option, names in (
            ('--skip-worktree', [entry[2:] for entry in flags if entry[:1].upper() == b'S']),
            ('--assume-unchanged', [entry[2:] for entry in flags if entry[:1].islower()]),
        ):
            if names:
                subprocess.run(['git', 'update-index', option, '-z', '--stdin'], cwd=root,
                               input=b'\0'.join(names) + b'\0', env=environment, check=True)
        # Link the completed file under Git's lock name atomically. No shared
        # lock is held while Git runs or while a large index is copied.
        try:
            os.link(snapshot, lock)
        except FileExistsError:
            return
        try:
            current = index.stat()
            if os.path.samestat(before, current) and before.st_mtime_ns == current.st_mtime_ns:
                os.replace(lock, index)
                return
        except BaseException:
            lock.unlink()
            raise
        lock.unlink()


class InputUnavailable(RuntimeError):
    """A tracked Git LFS file that is not in this checkout and could not be fetched.

    A test may skip for it; any other error of a request is a real failure."""


def ensure(paths: list[str], root: Path = ROOT, *, offline: bool = False, env=None) -> None:
    """Materialize exact LFS source paths, sharing one writer across build workspaces."""
    if not paths:
        return
    lock = object_store(root).parent / 'inputs.lock'
    lock.parent.mkdir(parents=True, exist_ok=True)
    with lock.open('a') as stream:
        fcntl.flock(stream, fcntl.LOCK_EX)
        paths = [name for name in dict.fromkeys(paths) if unfetched(root / name)]
        if not paths:
            return
        configure_clean_filter(root)
        missing = fill(paths, root)
        if missing and not offline:
            missing = download(missing, root, env=env)
        refresh_stat([name for name in paths if name not in missing], root)
        if missing:
            raise InputUnavailable('Git LFS inputs unavailable' + (' offline' if offline else '') + ': '
                                   + ', '.join(missing))


def _possible_lfs_source(path: Path, queries: _BuildQueries | None) -> bool:
    """Only a missing file or an on-disk pointer can need Git's filter decision."""
    try:
        info = path.stat()
        if not stat.S_ISREG(info.st_mode) or info.st_size < len(POINTER):
            return False
        signature = _file_signature(info)
        if queries is not None and (known := queries.pointers.get(path)) is not None and known[0] == signature:
            return known[1] is not None
        # Ordinary sources can contain arbitrary data. Leave pointer parsing
        # to the paths Git confirms use the LFS filter.
        with path.open('rb') as stream:
            possible = stream.read(len(POINTER)) == POINTER
        if queries is not None and not possible:
            queries.pointers[path] = (signature, None)
        return possible
    except OSError:
        return True


def resolve_inputs(paths: list[Path], root: Path = ROOT, *, offline: bool = False, env=None) -> None:
    """Resolve only graph-declared LFS sources, including sparse paths and submodules."""
    repositories: dict[Path, list[str]] = {}
    owners: dict[str, Path | None] = {}
    # A build asks about its whole source closure for every request (about
    # 6,000 paths, 33 times in an X70 release build), so the paths are
    # compared as text: a path's string already has pathlib's spelling.
    top = os.fspath(Path(root))
    below_top = top if top.endswith(os.sep) else top + os.sep

    def repository(directory: str) -> Path | None:
        if directory in owners:
            return owners[directory]
        if directory != top and not directory.startswith(below_top):
            return None
        owners[directory] = owner = (Path(directory) if os.path.exists(os.path.join(directory, '.git')) else
                                     repository(os.path.dirname(directory)) if directory != top else None)
        return owner

    for path in paths:
        text = os.fspath(path.absolute())
        if ((text == top or text.startswith(below_top))
                and (owner := repository(os.path.dirname(text))) is not None):
            name = text[len(os.fspath(owner)):].lstrip(os.sep)
            repositories.setdefault(owner, []).append(name if os.sep == '/' else name.replace(os.sep, '/'))
    queries = _queries()
    for owner, names in repositories.items():
        attributes = {} if queries is None else queries.filters.setdefault(owner, {})
        names = list(dict.fromkeys(names))
        unchecked = [name for name in names if name not in attributes]
        # Small batches often contain materialized firmware sections. Large
        # source closures are cheaper to ask Git about in one bulk query.
        if len(unchecked) <= LFS_PROBE_BATCH_LIMIT:
            unchecked = [name for name in unchecked if _possible_lfs_source(owner / name, queries)]
        if unchecked:
            fields = subprocess.run(['git', 'check-attr', '-z', '--stdin', 'filter'], cwd=owner,
                                    input='\0'.join(unchecked) + '\0', text=True,
                                    capture_output=True, check=True).stdout.split('\0')
            attributes.update(zip(fields[::3], fields[2::3]))
        pending = [name for name in names if attributes.get(name) == 'lfs' and unfetched(owner / name)
                   and indexed_pointer(name, owner) is not None]
        ensure(pending, owner, offline=offline, env=env)


def main(argv: list[str]) -> int:
    paths = [path for argument in argv for path in argument.split(',') if path]
    try:
        ensure(paths, offline=os.environ.get('GIT_ALLOW_PROTOCOL') == '')
    except RuntimeError as error:
        print(error, file=sys.stderr, flush=True)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))
