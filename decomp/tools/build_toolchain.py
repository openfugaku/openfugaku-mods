"""Explicit compiler profiles consumed by the existing matching build graph."""
from dataclasses import dataclass
import functools
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path


@dataclass(frozen=True)
class Toolchain:
    architecture: str
    root: Path
    cc: Path
    ld: Path
    objcopy: Path
    setup: str
    automatic_setup: bool = False


COMMON = "-fno-common -ffunction-sections -fno-asynchronous-unwind-tables -Isrc/include -Isrc/generated"

# Profiles decomp.toolchain.ensure provisions into the profile's resolved root.
# arm-gnu-13.2-armv7a installs its pinned release instead (arm-gnu-13/setup.py).
ENSURE_FAMILIES = {'gnu-4.6.4-arm': 'gcc4', 'arm-embedded-7.3.1-armv7a': 'gcc7',
                   'arm-gnu-9.2.1-aarch64': 'gcc9'}


def common_flags(toolchain):
    """Return baseline compiler flags compatible with the selected toolchain."""
    if toolchain == "arm-embedded-7.3.1-armv7a":
        return COMMON + " -Wno-error=int-conversion -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration"
    return COMMON


def comparison_inputs(repository):
    """Track both the installed Rust comparator and its maintained sources."""
    from fujimod import _native
    sources = ("crates/corpus/src/alignment.rs", "crates/corpus/src/matching.rs",
               "bindings/python/src/corpus.rs", "bindings/python/python/fujimod/corpus.py")
    return [Path(_native.__file__), *[path for relative in sources
            if (path := Path(repository) / "fujimod" / relative).is_file()]]


def native_root(repository):
    override = os.environ.get("X70_NATIVE_TOOLCHAIN")
    if override:
        return Path(override).expanduser().absolute()
    names = [".tools/camera-native-toolchain"]
    if sys.platform.startswith("linux"):
        names.insert(0, ".tools/camera-native-toolchain-linux")
    return next((Path(repository) / name for name in names if (Path(repository) / name).is_dir()),
                Path(repository) / names[0])


def visible_path(path, root):
    """A toolchain path in the checkout's spelling, symlinks left unresolved.

    `.tools/<toolchain>` may link to a shared installation, and a compiler
    reports the prefix it was installed at. Naming that resolved path would
    make a saved graph depend on where the shared installation lives, so a
    path under the resolved root is named under the root the checkout sees.
    A compiler whose installation moved still reports the prefix it was built
    at; the first matching component names the same file here.
    """
    path, root = Path(path), Path(root)
    try:
        return root / Path(os.path.realpath(path)).relative_to(Path(os.path.realpath(root)))
    except ValueError:
        parts = Path(os.path.realpath(path)).parts
        if root.name in parts:
            index = len(parts) - 1 - parts[::-1].index(root.name)
            candidate = root.joinpath(*parts[index + 1:])
            if candidate.exists():
                return candidate
        return path


def arm_runtime_archive():
    """The verified ARM runtime archive in the checkout's spelling.

    `toolchains/arm_runtime.py` is a compiler recipe input and returns the
    resolved path; a saved graph names the archive under the checkout's
    `.tools/arm-runtime` instead, wherever that link points.
    """
    from toolchains import arm_runtime
    return visible_path(arm_runtime.archive(), arm_runtime.ROOT / '.tools/arm-runtime')


def _arm_gnu():
    from toolchains import arm_gnu
    return arm_gnu


def resolve(identifier, repository, native_root):
    if identifier == "gnu-4.6.4-arm":
        return Toolchain("arm32", native_root,
                         native_root / "gcc-4.6.4/bin/arm-linux-gnueabi-gcc",
                         native_root / "binutils/bin/arm-linux-gnueabi-ld",
                         native_root / "binutils/bin/arm-linux-gnueabi-objcopy",
                         "decomp/toolchain/linux/build.sh" if sys.platform.startswith("linux") else "decomp/toolchain/macos/build.sh")
    if identifier == "arm-gnu-9.2.1-aarch64":
        root = Path(repository) / ".tools/toolchains/aarch64/native"
        return Toolchain("aarch64", root,
                         root / "gcc-9.2.1/bin/aarch64-none-elf-gcc",
                         root / "binutils/bin/aarch64-none-elf-ld",
                         root / "binutils/bin/aarch64-none-elf-objcopy",
                         ".venv/bin/python decomp/toolchain/native/gcc9.py", True)
    if identifier == "arm-embedded-7.3.1-armv7a":
        if sys.platform == "win32":
            win_root = (Path(repository) / ".tools/arm-none-eabi-windows").resolve()
            bin_dir = win_root / "bin"
            prefix = bin_dir / "arm-none-eabi-"
            return Toolchain("arm32", win_root, Path(str(prefix) + "gcc.exe"), Path(str(prefix) + "ld.exe"),
                             Path(str(prefix) + "objcopy.exe"),
                             "", True)
        root = Path(repository) / ".tools/arm-embedded-7.3.1-native"
        return Toolchain("arm32", root,
                         root / "gcc-7.3.1/bin/arm-none-eabi-gcc",
                         root / "binutils/bin/arm-none-eabi-ld",
                         root / "binutils/bin/arm-none-eabi-objcopy",
                         ".venv/bin/python decomp/toolchain/native/gcc7.py", True)
    if identifier == "arm-gnu-13.2-armv7a":
        # Arm GNU 13.2.Rel1 where toolchains/arm_gnu.py finds it (shared with the SD loader);
        # decomp/toolchain/arm-gnu-13/setup.py installs the host's pinned release there.
        directory = _arm_gnu().bin_directory(repository) or _arm_gnu().install_directory(repository) / "bin"
        prefix = directory / "arm-none-eabi-"
        return Toolchain("arm32", directory.parent, Path(str(prefix) + "gcc"), Path(str(prefix) + "ld"),
                         Path(str(prefix) + "objcopy"),
                         ".venv/bin/python decomp/toolchain/arm-gnu-13/setup.py")
    raise ValueError(f"unknown decomp toolchain profile: {identifier}")


def mise_install(name, executable):
    """The newest mise install of `name` providing `executable`, or None."""
    data = Path(os.environ.get('MISE_DATA_DIR') or Path.home() / '.local/share/mise')
    found = [path for path in sorted((data / 'installs' / name).glob(f'*/bin/{executable}'))
             if path.is_file() and os.access(path, os.X_OK)]
    return str(found[-1]) if found else None


def _clang_targets(clang, triple):
    """Whether this clang can compile for `triple` (Emscripten's clang, for one, targets only Wasm)."""
    completed = subprocess.run([clang, f'--target={triple}', '-c', '-x', 'c', os.devnull, '-o', os.devnull],
                               capture_output=True, text=True)
    return completed.returncode == 0


def _path_executables(name):
    """Every `name` on PATH, in PATH order (shutil.which returns only the first)."""
    found = []
    for directory in os.environ.get('PATH', '').split(os.pathsep):
        path = Path(directory or '.') / name
        if path.is_file() and os.access(path, os.X_OK) and str(path) not in found:
            found.append(str(path))
    return found


def cross_clang(triple, cc_variable):
    """Select a clang with a working backend for the requested target."""
    explicit = os.environ.get(cc_variable)
    candidates = [explicit] if explicit else list(dict.fromkeys(
        filter(None, (mise_install('conda-clang', 'clang'), *_path_executables('clang')))))
    tried = []
    for candidate in candidates:
        if _clang_targets(candidate, triple):
            return candidate
        tried.append(candidate)
    raise ValueError(f'no clang can build for {triple}; tried: {", ".join(tried) or "none found"}'
                     f' (set {cc_variable} to one that can)')


@functools.cache
def cross_tools(triple, cc_variable, ld_variable, ld_fallbacks=()):
    """Select the target-capable compiler and its linker, honoring explicit overrides."""
    cc = cross_clang(triple, cc_variable)
    ld = (os.environ.get(ld_variable) or mise_install('conda-lld', 'ld.lld')
          or shutil.which('ld.lld') or shutil.which('rust-lld')
          or next((str(path) for path in ld_fallbacks if Path(path).is_file()), None))
    if not ld:
        raise ValueError(f'no ld.lld for {triple} (set {ld_variable})')
    return cc, ld


def aarch64_mod_tools():
    """The AArch64 mod compiler and linker paths, None for one not found.

    Under mise, Emscripten's clang (Wasm only, no AArch64 target) comes first
    on PATH; the pinned conda-forge clang and lld (mise.toml) build AArch64, so
    they are preferred by path, after the AARCH64_CLANG/AARCH64_LD overrides.
    """
    clang = (os.environ.get('AARCH64_CLANG') or mise_install('conda-clang', 'clang')
             or shutil.which('clang'))
    ld = (os.environ.get('AARCH64_LD') or mise_install('conda-lld', 'ld.lld')
          or shutil.which('ld.lld'))
    return clang, ld


def emulator_tools(identifier):
    """Resolve cached tools only; never provision a compiler implicitly."""
    if identifier != 'clang-armv7a-elf':
        raise ValueError('unknown emulator compiler recipe')
    # Under mise, Emscripten's clang (Wasm only) comes first on PATH; the pinned
    # conda-forge clang and lld (mise.toml) build ARM, so prefer them by path.
    selected_cc = (os.environ.get('ARM32_MOD_CLANG') or mise_install('conda-clang', 'clang')
                   or shutil.which('clang'))
    selected_ld = (os.environ.get('ARM32_MOD_LLD') or mise_install('conda-lld', 'ld.lld')
                   or shutil.which('ld.lld') or shutil.which('rust-lld'))
    if not selected_cc or not selected_ld:
        raise ValueError('select cached ARM32_MOD_CLANG/ARM32_MOD_LLD or provide tools on PATH')
    # Preserve argv[0]: compiler shims and lld select their role by symlink name.
    cc, ld = Path(selected_cc).absolute(), Path(selected_ld).absolute()
    if not cc.is_file() or not ld.is_file():
        raise ValueError('cached ARM32 emulator compiler/linker unavailable')
    return cc, ld


def verify_host_tools(identifier, repository, root):
    if identifier == "arm-gnu-13.2-armv7a":
        # The host's Linux release tools (pins-<host>.json) or the macOS release toolchains/arm_gnu.py pins.
        pins = json.loads(_arm_gnu().pins_file(repository).read_text())
        try:
            _arm_gnu().verified_files(Path(root) / "bin", pins)
        except ValueError as error:
            raise ValueError(f"{error}; run decomp/toolchain/arm-gnu-13/setup.py") from error
        return
    if identifier == "arm-embedded-7.3.1-armv7a":
        if sys.platform == "win32":
            return
        try:
            receipt = json.loads((root / "installed.json").read_text())
            required = {"gcc-7.3.1/bin/arm-none-eabi-gcc", "gcc-7.3.1/bin/arm-none-eabi-g++",
                        "gcc-7.3.1/libexec/gcc/arm-none-eabi/7.3.1/cc1",
                        "gcc-7.3.1/libexec/gcc/arm-none-eabi/7.3.1/cc1plus",
                        *["binutils/bin/arm-none-eabi-" + name for name in ("as", "ld", "objcopy", "readelf")]}
            if set(receipt) != required:
                raise ValueError("incomplete native GCC 7 installation receipt")
            for name in required:
                with (root / name).open("rb") as stream:
                    if hashlib.file_digest(stream, "sha256").hexdigest() != receipt[name]["sha256"]:
                        raise ValueError(f"native GCC 7 installed tool changed: {name}")
        except (OSError, KeyError, TypeError, json.JSONDecodeError) as error:
            raise ValueError(f"native GCC 7 installation missing or incomplete; run decomp/toolchain/native/gcc7.py") from error
        return
    if identifier != "arm-gnu-9.2.1-aarch64":
        return
    if sys.platform != "win32":
        try:
            receipt = json.loads((root / "installed.json").read_text())
            required = {"gcc-9.2.1/bin/aarch64-none-elf-" + name for name in ("gcc", "g++")}
            required.update("gcc-9.2.1/libexec/gcc/aarch64-none-elf/9.2.1/" + name for name in ("cc1", "cc1plus"))
            required.update("binutils/bin/aarch64-none-elf-" + name for name in ("as", "ld", "objcopy", "readelf"))
            if set(receipt) != required:
                raise ValueError("incomplete native GCC 9 installation receipt")
            recipe = json.loads((root / "recipe.json").read_text())
            builder = Path(repository) / "decomp/toolchain/native/gcc9.py"
            if recipe["builder_sha256"] != hashlib.sha256(builder.read_bytes()).hexdigest():
                raise ValueError("native GCC 9 recipe changed; rebuild in a fresh prefix")
            for name in required:
                with (root / name).open("rb") as stream:
                    if hashlib.file_digest(stream, "sha256").hexdigest() != receipt[name]["sha256"]:
                        raise ValueError(f"native GCC 9 installed tool changed: {name}")
        except (OSError, KeyError, TypeError, json.JSONDecodeError) as error:
            raise ValueError("native GCC 9 installation missing or incomplete; run decomp/toolchain/native/gcc9.py") from error
        return
