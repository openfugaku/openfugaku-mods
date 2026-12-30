#!/usr/bin/env python3
"""Build the FujiMod Python extension and publish it atomically.

The extension builds with FujiMod's release profile, which every optimized
local build shares, so this reuses what `cargo build --release` already
compiled. Run it through `mise exec --`.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]

from tools.disk_usage.clean import prune_stale_incremental
from tools.disk_usage.rust_targets import schedule as schedule_cargo_sweep

PACKAGE = ROOT / 'fujimod/bindings/python/python/fujimod'
NAME = '_native.pyd' if sys.platform == 'win32' else '_native.abi3.so'
SHEBANG_FILES = (
    'tools/rust_build_log.py',
    'tools/host-cc/cc',
    'tools/host-cc/c++',
    'fujimod/crates/emulator-cpu-unicorn/vendor/unicorn/qemu/configure',
    'fujimod/crates/emulator-cpu-unicorn/vendor/unicorn/qemu/scripts/create_config',
)


def check_native_preflight(root):
    """Refuse when the checkout has known native-build blockers.

    Runs before Cargo so unsupported
    checkouts fail fast with an actionable message. Returns a list of
    problem strings; empty means no known blockers were detected.
    """
    root = Path(root)
    problems = []
    unicorn = root / 'fujimod/crates/emulator-cpu-unicorn/vendor/unicorn'
    for relative in SHEBANG_FILES:
        target = root / relative
        if target.is_file():
            content = target.read_bytes()
            if b'\r\n' in content:
                problems.append(
                    f'{relative} contains CRLF line endings; qemu/configure and '
                    f'shebang scripts reject them. Preserve local edits and repair '
                    f'the file to LF, or use a fresh LF checkout. See native/README.md.')
    version_file = unicorn / 'qemu/VERSION'
    if version_file.is_file():
        version_bytes = version_file.read_bytes()
        if b'\r' in version_bytes:
            problems.append(
                'fujimod/crates/emulator-cpu-unicorn/vendor/unicorn/qemu/VERSION '
                'contains CRLF line endings; the generated QEMU_VERSION header will be '
                'malformed. Preserve local edits and repair the file to LF, or use a '
                'fresh LF checkout. See native/README.md.')
    if not (unicorn / 'qemu/configure').is_file():
        problems.append(
            'Unicorn vendor sources are missing; run '
            "'git submodule update --init --recursive -- fujimod' from the repository root.")
    elif (root / 'fujimod/.git').exists():
        # A nested pin left behind (Unicorn's fork) builds an extension missing the symbols FujiMod calls.
        status = subprocess.run(['git', 'submodule', 'status', '--recursive'], cwd=root / 'fujimod',
                                capture_output=True, text=True)
        moved = [line.split()[1] for line in status.stdout.splitlines() if line[:1] in ('+', 'U')]
        if moved:
            problems.append(
                f'FujiMod submodules are not at their pinned commits ({", ".join(moved)}); run '
                "'git submodule update --init --recursive -- fujimod' from the repository root.")
    return problems


def find_llvm_profdata():
    """Locate rustc-matching llvm-profdata across macOS, Windows, and Linux."""
    def _sysroot_profdata():
        if not shutil.which('rustc'):
            return None
        sr = subprocess.run(['rustc', '--print', 'sysroot'], capture_output=True, text=True)
        if sr.returncode != 0:
            return None
        exe = 'llvm-profdata.exe' if sys.platform == 'win32' else 'llvm-profdata'
        for hit in (Path(sr.stdout.strip()) / 'lib/rustlib').glob(f'*/bin/{exe}'):
            if hit.is_file():
                return str(hit)
        return None
    if path := _sysroot_profdata():
        return path
    if shutil.which('rustup'):
        print('Installing rustup llvm-tools for PGO (matches rustc LLVM version)...', flush=True)
        if subprocess.run(['rustup', 'component', 'add', 'llvm-tools']).returncode == 0:
            if path := _sysroot_profdata():
                return path
    if path := shutil.which('llvm-profdata'):
        return path
    if sys.platform == 'darwin' and shutil.which('xcrun'):
        res = subprocess.run(['xcrun', '--find', 'llvm-profdata'], capture_output=True, text=True)
        if res.returncode == 0 and res.stdout.strip():
            return res.stdout.strip()
    return None


def build(extra_rustflags=None):
    """Compile the extension library and return its path."""
    env = os.environ.copy()
    if extra_rustflags:
        prev = env.get('RUSTFLAGS', '').strip()
        env['RUSTFLAGS'] = f'{prev} {extra_rustflags}'.strip() if prev else extra_rustflags
    cmd = [
        'cargo', 'build', '--release', '--locked',
        '--manifest-path', str(ROOT/'fujimod/bindings/python/module/Cargo.toml'),
        '--lib', '--message-format=json-render-diagnostics',
    ]
    if sys.platform == 'win32':
        cmd.extend(['--config', 'build.rustc-wrapper=""'])
    built = subprocess.run(cmd, cwd=ROOT, env=env, check=True, stdout=subprocess.PIPE, text=True)
    for line in built.stdout.splitlines():
        message = json.loads(line)
        if (message.get('reason') == 'compiler-artifact'
                and 'cdylib' in message['target']['crate_types']):
            return Path(next(f for f in message['filenames'] if f.endswith(('.dylib', '.so', '.dll'))))
    raise RuntimeError('cargo built no extension library')


def publish_extension(library):
    # Stage on the destination filesystem so replace is atomic. Never
    # truncate or rename away the extension used by camera processes.
    with tempfile.TemporaryDirectory(prefix='.native-publish-', dir=PACKAGE) as directory:
        staged = Path(directory)/NAME
        shutil.copyfile(library, staged)
        staged.chmod(0o755)
        for dll in PACKAGE.glob('*.dll'):
            shutil.copyfile(dll, Path(directory)/dll.name)
        subprocess.run([sys.executable, '-c',
            'import os, sys, importlib.util; '
            'getattr(os, "add_dll_directory", lambda p: None)(sys.argv[2]); '
            'getattr(os, "add_dll_directory", lambda p: None)(r"C:\\libjpeg-turbo64\\bin"); '
            'spec=importlib.util.spec_from_file_location("fujimod._native",sys.argv[1]); '
            'module=importlib.util.module_from_spec(spec); spec.loader.exec_module(module); '
            'assert module.usb.Session; assert module.emulator.Board', str(staged), str(PACKAGE)],
            cwd=ROOT, check=True)
        staged.replace(PACKAGE/NAME)


def record_source():
    """Record the native input identity used by local and remote cache consumers."""
    from tools.workspace.checkout_setup import EXTENSION_SOURCE, native_input_fingerprint
    record = ROOT / EXTENSION_SOURCE
    record.parent.mkdir(parents=True, exist_ok=True)
    record.write_text(native_input_fingerprint(ROOT) + '\n')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pgo', action='store_true',
                        help='Use 2-step Profile-Guided Optimization (cross-platform; falls back if unavailable)')
    args = parser.parse_args(argv)
    if shutil.which('cargo') is None:
        parser.error('Rust is required; run mise install, then run this through mise exec')
    if problems := check_native_preflight(ROOT):
        print('Native build preflight refused:', file=sys.stderr)
        for problem in problems:
            print(f'  {problem}', file=sys.stderr)
        return 1
    profdata_tool = find_llvm_profdata() if args.pgo else None
    if args.pgo and not profdata_tool:
        print('Warning: llvm-profdata not found; falling back to the standard release build.',
              file=sys.stderr, flush=True)
    if profdata_tool:
        with tempfile.TemporaryDirectory(prefix='fujimod-pgo-') as pgo_dir:
            print('[PGO 1/3] Building instrumented extension...', flush=True)
            publish_extension(build(extra_rustflags=f'-Cprofile-generate={pgo_dir}'))
            print('[PGO 2/3] Running training workload (boot + menu + XT5_SCENE live view)...', flush=True)
            train_env = os.environ.copy()
            train_env['PYTHONPATH'] = str(ROOT)
            train_env['FUJIMOD_CPU_DYNARMIC'] = '1'
            subprocess.run([sys.executable, str(ROOT / 'tools/verify_shooting_menu.py')],
                           cwd=ROOT, env=train_env, check=True)
            scene_env = dict(train_env, XT5_SCENE='bars')
            subprocess.run([
                sys.executable, '-c',
                'import tools.emulator.prepare.armv7a as armv7a; '
                'from emulator.boards.boot_profile import resolve_boot; '
                'p = resolve_boot("xt3-511", configuration_id="xt3-511"); '
                'b = armv7a.RustApplicationBoard(firmware_profile=p, storage_profile="profile", '
                'camera_settings={"setup": "done", "language": "en"}, quantum=10000); '
                'b.run(1_600_000_000)',
            ], cwd=ROOT, env=scene_env, check=True)
            profraws = [str(p) for p in Path(pgo_dir).glob('*.profraw')]
            if not profraws:
                raise RuntimeError('PGO training produced no .profraw files')
            merged = str(Path(pgo_dir) / 'merged.profdata')
            subprocess.run([profdata_tool, 'merge', '-o', merged, *profraws], check=True)
            print('[PGO 3/3] Rebuilding with merged profile data...', flush=True)
            publish_extension(build(extra_rustflags=f'-Cprofile-use={merged}'))
    else:
        publish_extension(build())
    record_source()
    if sys.platform != 'win32':
        # Release builds keep a cache per crate hash and nothing prunes abandoned ones.
        prune_stale_incremental(ROOT)
        # Schedule size-based Cargo cleanup once per build, outside the rustc wrapper.
        schedule_cargo_sweep(ROOT)
    # Verify the published extension with the interpreter running this script.
    subprocess.run([sys.executable, '-c',
                    'import fujimod._native as native; '
                    'assert native.emulator.Board; print(native.__file__)'],
                   cwd=ROOT, check=True)
    print('Published and verified the native extension atomically', flush=True)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
