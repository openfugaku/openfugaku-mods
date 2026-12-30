"""Cache keys for the tools PR CI's setup installs and saves.

Caches of reusable pieces (mise tools, Cargo crates, sccache objects) fall
back to their newest entry when their key misses, so these keys only decide
when to save a fresh entry. The mise key covers both lockfiles and every
mise.toml table except tasks, so editing a task reuses the cache. The Cargo
key covers every Cargo.lock.

The build outputs restore only on an exact key, since an older one would be
wrong. The extension key is a SHA-256 over the files the FujiMod native
extension's release build reads: the FujiMod Rust sources, Cargo manifests
and lockfile, the catalogs and configuration JSON that build scripts embed,
the Unicorn submodule pin, and the tool and host-compiler pins. The
JavaScript key adds the JavaScript bindings' sources and the pnpm lockfile.
A documentation-only FujiMod commit reuses both; any compiled input or
compiler change misses.

The Git LFS key covers the input inventory and every LFS pointer in the checkout. Objects are named by
their content, so a cache from an older key still serves every file that did
not change, and a lane downloads only what its cache lacks.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = 2
EXTENSION_SCHEMA = 3
KIND = 'fujimod-python-extension'
JAVASCRIPT_KIND = 'fujimod-javascript-bindings'

# Paths the release extension compiles or embeds. The Unicorn gitlink is a
# tracked entry under `crates/`, so its commit identifies the vendored C.
INPUT_PATHS = ('Cargo.toml', 'Cargo.lock', '.cargo/',
               'crates/', ':(exclude,glob)crates/*/tests/**',
               'bindings/python/*/Cargo.toml', 'bindings/python/*/build.rs', 'bindings/python/*/src/**',
               'catalog/', 'configurations/', 'protocol/', 'mise.lock')
# What the JavaScript bindings' build reads beyond the extension's inputs.
JAVASCRIPT_PATHS = ('bindings/javascript/', 'package.json', 'pnpm-lock.yaml', 'pnpm-workspace.yaml')
# Host inputs outside FujiMod: the pinned tool lockfile, the compiler Cargo
# links with, and the build driver. Both mise.toml files count through
# tool_configuration().
ROOT_INPUTS = ('mise.lock', 'tools/build_fujimod_python.py',
               'tools/host-cc/cc', 'tools/host-cc/c++',
               'tools/host-cc/clang', 'tools/host-cc/clang++')
MISE_CONFIGURATIONS = ('mise.toml', 'fujimod/mise.toml')
MISE_LOCKS = ('mise.lock', 'fujimod/mise.lock')
# A [tasks] or [tasks.NAME] table header. mise.toml uses TOML 1.1 (multi-line
# inline tables), which Python's parser rejects, so tables are split as text.
TASKS = re.compile(r'^\[\s*tasks\s*[.\]]')
TABLE = re.compile(r'^\[')


def tool_configuration(path):
    """A mise.toml's text without its task tables, or b'missing'."""
    path = Path(path)
    if not path.is_file():
        return b'missing'
    kept, in_tasks = [], False
    for line in path.read_text().splitlines(keepends=True):
        if TABLE.match(line):
            in_tasks = bool(TASKS.match(line))
        if not in_tasks:
            kept.append(line)
    return ''.join(kept).encode()


def file_digest(path):
    path = Path(path)
    return hashlib.sha256(path.read_bytes()).digest() if path.is_file() else b'missing'


def mise_key(root=ROOT):
    """SHA-256 of what decides the tools mise installs."""
    root = Path(root)
    digest = hashlib.sha256(f'mise-tools/{SCHEMA}\0'.encode())
    for name in MISE_CONFIGURATIONS:
        digest.update(f'{name}\0'.encode() + hashlib.sha256(tool_configuration(root / name)).digest() + b'\0')
    for name in MISE_LOCKS:
        digest.update(f'{name}\0'.encode() + file_digest(root / name) + b'\0')
    return digest.hexdigest()


def git(arguments, root, input=None):
    return subprocess.run(['git', *arguments], cwd=root, check=True, input=input,
                          capture_output=True, text=True).stdout


def tracked_entries(root, paths=INPUT_PATHS):
    """(mode, object, path) for each tracked FujiMod input, from the index."""
    output = git(['ls-files', '-s', '-z', '--', *paths], Path(root) / 'fujimod')
    entries = []
    for row in output.split('\0'):
        if not row:
            continue
        metadata, path = row.split('\t', 1)
        mode, object_id, stage = metadata.split()
        if stage != '0':
            raise ValueError(f'FujiMod input has an unresolved merge stage: {path}')
        entries.append((mode, object_id, path))
    return entries


def dirty_state(root):
    """A stable digest of uncommitted FujiMod edits, or an empty string."""
    fujimod = Path(root) / 'fujimod'
    status = git(['status', '--porcelain', '--untracked-files=no'], fujimod)
    if not status:
        return ''
    digest = hashlib.sha256(status.encode())
    digest.update(git(['diff', 'HEAD'], fujimod).encode())
    for mode, _, path in tracked_entries(root):
        if mode != '160000':
            continue
        submodule = fujimod / path
        if not (submodule / '.git').exists():
            continue
        digest.update(git(['status', '--porcelain', '--untracked-files=no'], submodule).encode())
        digest.update(git(['diff', 'HEAD'], submodule).encode())
    return digest.hexdigest()


def build_key(kind, paths, root, schema=SCHEMA):
    root = Path(root)
    digest = hashlib.sha256(f'{kind}/{schema}\0'.encode())
    for mode, object_id, path in tracked_entries(root, paths):
        digest.update(f'{mode}\0{object_id}\0{path}\0'.encode())
    for name in sorted(ROOT_INPUTS):
        digest.update(f'{name}\0'.encode() + file_digest(root / name) + b'\0')
    for name in MISE_CONFIGURATIONS:
        digest.update(f'{name}\0'.encode() + hashlib.sha256(tool_configuration(root / name)).digest() + b'\0')
    if dirty := dirty_state(root):
        digest.update(b'dirty\0' + dirty.encode())
    return digest.hexdigest()


def extension_key(root=ROOT):
    """SHA-256 of every input the Linux release extension build reads."""
    return build_key(KIND, INPUT_PATHS, root, schema=EXTENSION_SCHEMA)


def javascript_key(root=ROOT):
    """SHA-256 of every input the JavaScript bindings' build reads."""
    paths = INPUT_PATHS + JAVASCRIPT_PATHS
    key = build_key(JAVASCRIPT_KIND, paths, root)
    # A local source build can import files that have not been staged yet.
    public = Path(root) / 'fujimod'
    extra = git(['ls-files', '--others', '--exclude-standard', '-z', '--', *paths], public)
    if not extra:
        return key
    digest = hashlib.sha256(key.encode())
    for name in extra.rstrip('\0').split('\0'):
        digest.update(name.encode() + b'\0' + file_digest(public / name))
    return digest.hexdigest()


def cargo_key(root=ROOT):
    """SHA-256 of every tracked Cargo.lock, in this checkout and FujiMod."""
    root = Path(root)
    digest = hashlib.sha256(f'cargo-crates/{SCHEMA}\0'.encode())
    for base, prefix in ((root, ''), (root / 'fujimod', 'fujimod/')):
        for name in sorted(filter(None, git(['ls-files', '-z', '--', ':(glob)**/Cargo.lock'], base).split('\0'))):
            digest.update(f'{prefix}{name}\0'.encode() + file_digest(base / name) + b'\0')
    return digest.hexdigest()


def lfs_key(root=ROOT):
    """Include changes to which existing objects the cache producer requests."""
    root = Path(root)
    entries = [row.split('\t', 1) for row in git(['ls-files', '-s', '-z'], root).split('\0') if row]
    paths = [path for _, path in entries]
    fields = git(['check-attr', '-z', '--stdin', 'filter'], root, input=''.join(path + '\0' for path in paths)).split('\0')
    stored = {path for path, _, value in zip(fields[0::3], fields[1::3], fields[2::3]) if value == 'lfs'}
    digest = hashlib.sha256(f'git-lfs/{SCHEMA}\0'.encode())
    for metadata, path in entries:
        # A previously tracked capture can become a required input without
        # changing any LFS pointer. PR CI's setup saves immutable snapshots.
        inventory = (path in {'tools/ci/inputs.py', 'tools/ci/steps.py', 'tools/ci/requirements.py'}
                     or (path.startswith('firmware/') and path.endswith('/firmware.json'))
                     or (path.startswith('decomp/mods/targets/') and path.endswith('.json')))
        if inventory or path in stored:
            digest.update(f'{metadata.split()[1]}\0{path}\0'.encode())
    return digest.hexdigest()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.parse_args(argv)
    # Workflow step output lines.
    print(f'mise={mise_key()}')
    print(f'cargo={cargo_key()}')
    # Release installs also contain the Python/JS wrappers for this exact commit.
    revision = git(['rev-parse', 'HEAD'], ROOT / 'fujimod').strip()
    installer = file_digest(ROOT / 'tools/workspace/fujimod_packages.py').hex()
    print(f'extension={revision}-{installer}-{extension_key()}')
    print(f'javascript={revision}-{installer}-{javascript_key()}')
    print(f'lfs={lfs_key()}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
