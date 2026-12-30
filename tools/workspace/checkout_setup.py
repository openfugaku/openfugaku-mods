"""Prepare an extra checkout (slot or worktree) to build and test like the main checkout.

Heavy toolchains and the generated corpus are symlinked to the main checkout's
copies. Everything else the main checkout already holds is cloned copy-on-write,
using no extra disk: hydrated LFS files, the unpacked firmware cache (which
stays local to the checkout) and, when it was built from the same FujiMod
commit, the native extension. Cargo uses the main checkout's home path so the
sccache compile cache hits across checkouts. Submodules move to the checkout's
pinned commits and the Python environment is installed.
"""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from tools.workspace import git_maintenance, own_environment
from tools.workspace.offline import (environment, local_submodules, prepare_inputs,
                                     report_skipped, verify_submodules)

SHARED_TOOLS = (
    '.tools/rust-native',
    '.tools/camera-native-toolchain',
    '.tools/camera-native-toolchain-linux',
    '.tools/arm-embedded-7.3.1-macos',
    '.tools/arm-embedded-7.3.1-native',
    '.tools/toolchains',
    '.tools/arm-runtime',
    '.tools/opengl-es2',
    '.tools/corpus',
)
LFS_INPUTS = {
    '.': 'firmware/x100vi/1.31/original/FPUPDATE.DAT',
    'fujimod': 'apps/web/src/engine/assets/default-scene.raf.zst',
}
LFS_FILTER_PROCESS = 'filter.lfs.process=git-lfs filter-process'
LFS_POINTER = b'version https://git-lfs.github.com/spec/v1'
LOCAL_MISE = 'mise.local.toml'
EXTENSION = 'fujimod/bindings/python/python/fujimod/_native.abi3.so'
# The same native-build input fingerprint used by the remote CI cache.
EXTENSION_SOURCE = '.tools/native-extension-source'


def git(*arguments, cwd):
    return subprocess.run(['git', *arguments], cwd=cwd, check=True,
                          capture_output=True, text=True).stdout


def native_input_fingerprint(path):
    """Identify compiled inputs and toolchain pins independently of commit history."""
    from tools.ci.tool_cache import extension_key
    return extension_key(path)


def main_checkout(path):
    """The main checkout that owns the repository of the checkout at ``path``."""
    return Path(git('rev-parse', '--path-format=absolute', '--git-common-dir',
                    cwd=path).strip()).parent


def command(*arguments, cwd):
    subprocess.run(arguments, cwd=cwd, check=True)


def local_copy_path(path):
    """Choose a sibling name that preserves a checkout-local ignored directory."""
    candidate = path.with_name(path.name + '.slot-local')
    number = 2
    while candidate.exists() or candidate.is_symlink():
        candidate = path.with_name(path.name + f'.slot-local-{number}')
        number += 1
    return candidate


def link_shared_tools(path, main):
    """Share immutable inputs and installed toolchains with the main checkout."""
    for relative in SHARED_TOOLS:
        link = path / relative
        target = main / relative
        link.parent.mkdir(parents=True, exist_ok=True)
        if link.is_symlink() and link.resolve() == target.resolve():
            continue
        if link.is_symlink():
            link.unlink()
        elif link.exists():
            link.rename(local_copy_path(link))
        link.symlink_to(target)


def ensure_firmware_cache(path):
    """Keep raw-unit cache paths inside this checkout's ignored .tools tree.

    A cache or unit directory linked to another checkout makes the registry
    refuse to unpack into it, so those links are removed; share_firmware_cache
    then clones a local copy.
    """
    cache = path / '.tools/firmware'
    cache.parent.mkdir(parents=True, exist_ok=True)
    if cache.is_symlink() and not cache.resolve().is_relative_to(cache.parent.resolve()):
        cache.unlink()
    cache.mkdir(parents=True, exist_ok=True)
    for unit in cache.iterdir():
        if unit.is_symlink() and not unit.resolve().is_relative_to(cache.resolve()):
            unit.unlink()


def clone_file(source, destination):
    """Copy-on-write clone, using no extra disk; False where the filesystem cannot."""
    arguments = ['cp', '-c'] if sys.platform == 'darwin' else ['cp', '--reflink=always']
    destination.parent.mkdir(parents=True, exist_ok=True)
    # cp may truncate its output before the filesystem rejects a clone.
    with tempfile.TemporaryDirectory(dir=destination.parent) as directory:
        staged = Path(directory) / destination.name
        if subprocess.run([*arguments, str(source), str(staged)], capture_output=True).returncode:
            return False
        staged.replace(destination)
    return True


def is_lfs_pointer(path):
    with open(path, 'rb') as file:
        return file.read(len(LFS_POINTER)) == LFS_POINTER


def index_entries(path):
    """Blob id of every tracked file."""
    rows = (row.split('\t', 1) for row in git('ls-files', '-s', '-z', cwd=path).split('\0') if row)
    return {name: fields.split()[1] for fields, name in rows}


def share_lfs_files(path, main):
    """Clone the LFS files the main checkout already holds, instead of downloading or copying.

    A file is shared when both checkouts track the same pointer and the main
    checkout's copy is the unmodified content. Returns how many were cloned.
    """
    names = [name for name in git('lfs', 'ls-files', '-n', cwd=path).splitlines() if name]
    ours, theirs = index_entries(path), index_entries(main)
    modified = set(git('diff', '--name-only', '-z', cwd=main).split('\0'))
    cloned = 0
    for name in names:
        target, source = path / name, main / name
        if (ours.get(name) is None or ours[name] != theirs.get(name) or name in modified
                or not target.is_file() or not source.is_file()
                or not is_lfs_pointer(target) or is_lfs_pointer(source)):
            continue
        if not clone_file(source, target):
            break
        cloned += 1
    return cloned


def share_firmware_cache(path, main, *, firmware_ids=None):
    """Clone the main checkout's unpacked firmware units this checkout has not unpacked."""
    source = main / '.tools/firmware'
    if not source.is_dir():
        return
    for unit in sorted(source.iterdir()):
        if firmware_ids is not None and unit.name not in firmware_ids:
            continue
        target = path / '.tools/firmware' / unit.name
        if unit.is_dir() and not unit.is_symlink() and not target.exists():
            arguments = ['cp', '-c', '-R'] if sys.platform == 'darwin' else ['cp', '--reflink=always', '-R']
            if subprocess.run([*arguments, str(unit), str(target)], capture_output=True).returncode:
                shutil.rmtree(target, ignore_errors=True)
                return


def share_cargo_home(path, main):
    """Give the checkout the main checkout's Cargo and rustup home paths.

    sccache keys a registry crate by its source path, so one CARGO_HOME path
    lets every checkout reuse the crates any of them compiled.
    """
    local = path / LOCAL_MISE
    homes = main / '.tools/rust-native'
    local.write_text(f'[env]\nCARGO_HOME = "{homes}/cargo"\nRUSTUP_HOME = "{homes}/rustup"\n')
    if shutil.which('mise'):
        command('mise', 'trust', str(local), cwd=path)


def share_native_extension(path, main):
    """Clone the main checkout's extension when its compiled inputs match."""
    record, extension = main / EXTENSION_SOURCE, main / EXTENSION
    if not (record.is_file() and extension.is_file() and (path / 'fujimod' / '.git').exists()):
        return False
    if extension.is_symlink():
        # A repaired wheel's extension requires the libraries installed beside it.
        return False
    fingerprint = native_input_fingerprint(path)
    if record.read_text().strip() != fingerprint or not clone_file(extension, path / EXTENSION):
        return False
    (path / EXTENSION_SOURCE).parent.mkdir(parents=True, exist_ok=True)
    (path / EXTENSION_SOURCE).write_text(fingerprint + '\n')
    return True


def update_submodules(path, *, offline=False):
    """Move submodules to the checkout's pinned commits, fetching from the main checkout."""
    if offline:
        with environment():
            commit = git('rev-parse', 'HEAD', cwd=path).strip()
            pins = local_submodules(path, commit)
            report_skipped(pins)
            # No --init: the preflight must find every repository already initialized.
            git('submodule', 'update', '-q', '--no-fetch', '--force', '--checkout',
                '--recursive', cwd=path)
            verify_submodules(pins)
        return
    # Recursive: generators check nested pins such as json-schema-to-c's jsmn.
    # Nested clones do not read this repository's config, and some nested
    # pins (libfuji's camlib) name SSH URLs; fetch every GitHub pin over HTTPS.
    git('-c', 'protocol.file.allow=always', '-c', 'url.https://github.com/.insteadOf=git@github.com:',
        'submodule', 'update', '-q', '--init', '--force',
        '--checkout', '--recursive', cwd=path)
    # FujiMod's own Unicorn source builds the CPU backend.
    if (path / 'fujimod' / '.git').exists():
        git('submodule', 'update', '-q', '--init', '--force', '--checkout', cwd=path / 'fujimod')
    share_submodule_objects(path)


def share_submodule_objects(path):
    """Borrow the main checkout's submodule objects so each checkout stores only its own.

    Each submodule's repository is found through Git at the same path in both
    checkouts: the main checkout keeps FujiMod's in fujimod/.git, not under
    .git/modules as a worktree does."""
    main = main_checkout(path)
    if main == path.resolve():
        return
    listed = git('submodule', 'foreach', '--quiet', '--recursive', 'echo "$displaypath"', cwd=path)
    for relative in filter(None, listed.splitlines()):
        counterpart = main / relative
        if not (counterpart / '.git').exists():
            continue
        own = Path(git('rev-parse', '--path-format=absolute', '--git-common-dir', cwd=path / relative).strip())
        shared = Path(git('rev-parse', '--path-format=absolute', '--git-common-dir',
                          cwd=counterpart).strip()) / 'objects'
        alternates = own / 'objects' / 'info' / 'alternates'
        if own == shared.parent or not shared.is_dir() or alternates.exists():
            continue
        alternates.parent.mkdir(exist_ok=True)
        alternates.write_text(f'{shared}\n')
        git('--git-dir', str(own), 'repack', '-a', '-d', '-l', '-q', cwd=path)


def restat_lfs_files(path):
    """Record the real stat of LFS files whose index entry kept the pointer's size.

    `git lfs pull` and `git lfs checkout` write the files even when another git
    holds index.lock, but their index refresh then fails. Git never compares the
    content of an entry whose recorded size differs, so `update-index --refresh`
    cannot repair it, `git status` lists them as modified and every diff, merge
    and `add -A` runs the clean filter over them again. Re-adding only files whose content still matches the index
    stages nothing new; `--force` covers tracked files under ignored paths.
    """
    stat_only = (set(git('ls-files', '-m', '-z', cwd=path).split('\0'))
                 - set(git('diff', '--name-only', '-z', cwd=path).split('\0')) - {''})
    if stat_only:
        subprocess.run(['git', '--literal-pathspecs', 'add', '--force', '--pathspec-from-file=-',
                        '--pathspec-file-nul'], cwd=path, check=True, text=True,
                       input='\0'.join(sorted(stat_only)))


def prepare_checkout(path, *, offline=False):
    """Prepare ignored dependencies needed by builds and walkthroughs."""
    with environment(offline):
        _prepare_checkout(Path(path), offline=offline)


def _prepare_checkout(path, *, offline):
    path = Path(path)
    own_environment.require(path)
    main = main_checkout(path)
    link_shared_tools(path, main)
    ensure_firmware_cache(path)
    if not offline:
        share_firmware_cache(path, main)
    share_cargo_home(path, main)
    if offline:
        prepare_inputs(path, main)
        # Only once every input is there: a refused setup leaves git's configuration alone.
        git_maintenance.turn_off_everywhere(path)
        command('uv', 'sync', '--frozen', '--offline', '--no-python-downloads', cwd=path)
        return
    share_lfs_files(path, main)
    command('git', '-c', LFS_FILTER_PROCESS, 'lfs', 'pull',
            f'--include={LFS_INPUTS["."]}', cwd=path)
    command('git', '-c', LFS_FILTER_PROCESS, 'lfs', 'checkout', LFS_INPUTS['.'], cwd=path)
    restat_lfs_files(path)
    public = path / 'fujimod'
    if (public / '.git').exists():
        command('git', 'lfs', 'install', '--local', '--skip-smudge', cwd=public)
        common = Path(git('rev-parse', '--path-format=absolute', '--git-common-dir',
                          cwd=main / 'fujimod').strip())
        command('git', 'config', '--local', 'lfs.storage', str(common / 'lfs'), cwd=public)
        command('git', '-c', LFS_FILTER_PROCESS, 'lfs', 'pull',
                f'--include={LFS_INPUTS["fujimod"]}', cwd=public)
        command('git', '-c', LFS_FILTER_PROCESS, 'lfs', 'checkout',
                LFS_INPUTS['fujimod'], cwd=public)
        restat_lfs_files(public)
        # The docs site step formats its generated data with the web app's tools.
        command('pnpm', 'install', '--frozen-lockfile', cwd=public)
    git_maintenance.turn_off_everywhere(path)
    share_native_extension(path, main)
    command('uv', 'sync', '--frozen', cwd=path)


if __name__ == '__main__':
    import sys
    for checkout in sys.argv[1:]:
        restat_lfs_files(Path(checkout))
