#!/usr/bin/env python3
"""Build one link unit from C and compare every function with stock bytes.

usage: build.py UNIT [--firmware ID] [--area AREA] [--diff NAME ...] [--keep DIR]

Compiles run under host ninja and ccache with a native Linux or macOS toolchain.
Every source file reuses a firmware/stock-qualified graph in $TMPDIR/x70-build-native
(the checkout's Git directory when $TMPDIR is on another volume);
the shared compiler cache is $TMPDIR/x70-ccache-native. See areas/build-system.md.
Full shared-checkout results are saved for health.py --no-build.

Each C function is linked at the address that the unit's symbol file gives for
its name; every other symbol in that file is provided as an absolute address.
Stock bytes are kept for every function that does not match, so the image
always equals stock and grows in C coverage as functions match. Compilation
uses its processor profile unless a source names another release.

A source file may override the default flags with a first-line comment:
``/* flags: -O0 */``. A function whose C is known not to match yet carries a
comment on the line before its definition:
``/* NONMATCHING: short reason */``. The build fails for unmarked mismatches,
marked functions that now match, and X-M1 functions without pinned boundaries.

Explicit --function builds and target units configured to discard unreferenced
data compile separate data sections. The linker retains selected probe roots,
or explicit source roots and all definitions in sources without a root policy.
Owned sources export only proven roots; other function bodies remain source-local.
Explicit --function probes retain their selected-function policy.
Reachable initialized or zero-filled data requires a symbol or section placement.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from contextlib import contextmanager, nullcontext
from pathlib import Path

# A child process runs this file by its path; it needs the root first.
from tools import stock_facts
from decomp.tools import build_cpu
from decomp.tools import ninja_reuse
from decomp.tools import stock_symbols
from decomp.tools.build_io import write_if_changed
from decomp.tools.build_runtime import record_result
from decomp.tools.build_scratch import build_root
from tools.compute import cpu
from decomp.tools.build_target import FirmwareAddress, FirmwareId, FunctionMatch, FunctionName, UnitId, load_function_ranges, requested_firmware, resolve_target, verify_stock

# Every tool imports this module. Owners run tools through pipes, where
# Python would otherwise hold all output until exit: print as work completes.
for _stream in (sys.stdout, sys.stderr):
    try:
        _stream.reconfigure(line_buffering=True)
    except (AttributeError, ValueError):
        pass

DECOMP = Path(__file__).resolve().parents[1]
ROOT = DECOMP.parent
def native_toolchain_root():
    """Resolve the live checkout independently of the selected source tree."""
    override = os.environ.get("X70_NATIVE_TOOLCHAIN")
    if override:
        return Path(override).expanduser().absolute()
    # The shared venv remains in the repository even when tools are copied
    # into a sandbox or an --area snapshot. The original module location is
    # the anchor for system-Python callers.
    candidates = [Path(sys.prefix).resolve().parent, Path(__file__).resolve().parents[2]]
    for name in (".venv", "firmware", "research"):
        path = ROOT / name
        if path.is_symlink():
            candidates.append(path.resolve().parent)
    repositories = [p for p in candidates if (p / ".git").exists()]
    names = [".tools/camera-native-toolchain"]
    if sys.platform.startswith("linux"):
        names.insert(0, ".tools/camera-native-toolchain-linux")
    return next((p / name for p in repositories for name in names if (p / name).is_dir()),
                (repositories[0] if repositories else candidates[0]) / names[0]).absolute()


NATIVE_ROOT = native_toolchain_root()
EXR2_NATIVE_ROOT = NATIVE_ROOT
TOOLCHAIN = "native"
TOOLCHAIN_SETUP = "decomp/toolchain/linux/build.sh (Linux) or decomp/toolchain/macos/build.sh (macOS)"


def require_toolchain():
    if _explicit_external_toolchain():
        prepare_cache()
        return
    from decomp.tools import build_toolchain
    # Provisioning writes beside the installation, which a build step may not
    # do; it only verifies what configuration already prepared.
    installed = build_toolchain.resolve(TARGET.toolchain, ROOT, NATIVE_ROOT)
    if not all(path.is_file() for path in (installed.cc, installed.ld, installed.objcopy)):
        from decomp.tools.ninja_toolchain import ensure_compiler
        ensure_compiler(TARGET.toolchain, ROOT, NATIVE_ROOT)
    if not NATIVE_ROOT.is_dir():
        sys.exit(f"native toolchain is missing: {NATIVE_ROOT}; run {TOOLCHAIN_SETUP}")
    from decomp.tools.build_toolchain import verify_host_tools
    try:
        verify_host_tools(TARGET.toolchain, ROOT, NATIVE_ROOT)
    except ValueError as error:
        sys.exit(str(error))
    prepare_cache()


def _explicit_external_toolchain():
    """Honor a complete EXR2 compiler/linker override without provisioning GCC4."""
    if (TARGET.cpu != "exr2" or not os.environ.get("X70_DECOMP_CC")
            or not os.environ.get("X70_DECOMP_LD")):
        return False
    default = NATIVE_ROOT.resolve()
    selected = tuple(Path(command).resolve() for command in (CC, LD, OBJCOPY))
    if any(path.is_relative_to(default) for path in selected[:2]):
        return False
    missing = [path for path in selected if not path.is_file() or not os.access(path, os.X_OK)]
    if missing:
        joined = ", ".join(str(path) for path in missing)
        sys.exit(f"explicit EXR2 toolchain executables are missing or not executable: {joined}")
    return True


def tool_path(command):
    """A compiler release number or a native executable path."""
    command = str(command)
    if re.fullmatch(r"4\.\d+\.\d+", command):
        return str(NATIVE_ROOT / f"gcc-{command}/bin/arm-linux-gnueabi-gcc")
    return str(Path(command).expanduser().resolve())


def _entry_arguments():
    """Arguments of a decomp tool run as the program; another program's flags,
    such as an outer `--firmware`, never select the matching-build target."""
    if not sys.argv or not sys.argv[0]:
        return []
    entry = Path(sys.argv[0]).resolve()
    return sys.argv[1:] if entry.parent == Path(__file__).resolve().parent else []


TARGET = resolve_target(FirmwareId(requested_firmware(_entry_arguments(), os.environ)), ROOT)
from decomp.tools.build_toolchain import COMMON, common_flags, resolve as resolve_toolchain
_INITIAL_CPU = build_cpu.resolve(TARGET.cpu)
_INITIAL_TOOLS = resolve_toolchain(TARGET.toolchain, ROOT, EXR2_NATIVE_ROOT)
# Compiler-release sweeps are scoped to the EXR2 compiler fleet.
CC = (tool_path(os.environ["X70_DECOMP_CC"]) if TARGET.cpu == "exr2" and "X70_DECOMP_CC" in os.environ
      else str(_INITIAL_TOOLS.cc))
LD = (tool_path(os.environ["X70_DECOMP_LD"]) if TARGET.cpu == "exr2" and "X70_DECOMP_LD" in os.environ
      else str(_INITIAL_TOOLS.ld))
def _objcopy_for_ld(ld_path: str) -> str:
    p = Path(ld_path)
    name = p.name
    if name.endswith(".exe"):
        name_no_ext = name[:-4]
        if name_no_ext.endswith("ld"):
            name_no_ext = name_no_ext[:-2] + "objcopy"
        return str(p.with_name(name_no_ext + ".exe"))
    if name.endswith("ld"):
        return str(p.with_name(name[:-2] + "objcopy"))
    return str(p.with_name("arm-none-eabi-objcopy" + (".exe" if sys.platform == "win32" else "")))

OBJCOPY = _objcopy_for_ld(LD)
COMMON_FLAGS, DEFAULT_FLAGS = _INITIAL_CPU.flags + " " + common_flags(TARGET.toolchain), _INITIAL_CPU.defaults
NATIVE_ROOT = _INITIAL_TOOLS.root
TOOLCHAIN, TOOLCHAIN_SETUP = TARGET.toolchain, _INITIAL_TOOLS.setup

UNITS = {unit.name: unit.configuration() for unit in TARGET.units}
UNIT_ROOTS = {unit.name: unit.sources for unit in TARGET.units}
_CONFIGURED_TARGET = None
FUNCTION_RANGES_PATH = None


def configure_target(firmware_id: str):
    """Select one firmware's sources, bindings and registry stock per process."""
    global TARGET, _CONFIGURED_TARGET, FUNCTION_RANGES_PATH
    global CC, LD, OBJCOPY, COMMON_FLAGS, DEFAULT_FLAGS, NATIVE_ROOT, TOOLCHAIN, TOOLCHAIN_SETUP
    identifier = FirmwareId(firmware_id)
    if _CONFIGURED_TARGET is not None and identifier != _CONFIGURED_TARGET:
        raise ValueError(f"this process already selected firmware {_CONFIGURED_TARGET}")
    target = resolve_target(identifier, ROOT)
    ranges = stock_facts.ledger_file(identifier, "function-ranges.json")
    FUNCTION_RANGES_PATH = ranges.resolve() if ranges.is_file() else None
    if FUNCTION_RANGES_PATH:
        target = load_function_ranges(target, FUNCTION_RANGES_PATH)
    if TARGET.firmware_id != target.firmware_id:
        _SYMBOLS_MEMO.clear()
        _SYMBOL_INPUTS.clear()
        for symbols in BUILT_SYMBOLS.values():
            if hasattr(symbols, "close"):
                symbols.close()
        BUILT_SYMBOLS.clear()
        SELECTED_SOURCES.clear()
        SYMBOL_CONFLICTS.clear()
    from decomp.tools.build_toolchain import resolve as resolve_toolchain
    selected = resolve_toolchain(target.toolchain, ROOT, EXR2_NATIVE_ROOT)
    if target.architecture != selected.architecture:
        raise ValueError("target architecture differs from its explicit compiler profile")
    NATIVE_ROOT = selected.root
    CC, LD, OBJCOPY = map(str, (selected.cc, selected.ld, selected.objcopy))
    if target.cpu == "exr2":
        # Match startup's default path spelling. Resolving the installed Nix
        # symlinks only here gives a configured process a different graph.
        if "X70_DECOMP_CC" in os.environ:
            CC = tool_path(os.environ["X70_DECOMP_CC"])
        if "X70_DECOMP_LD" in os.environ:
            LD = tool_path(os.environ["X70_DECOMP_LD"])
            OBJCOPY = _objcopy_for_ld(LD)
    cpu = build_cpu.resolve(target.cpu)
    from decomp.tools.build_toolchain import common_flags
    COMMON_FLAGS, DEFAULT_FLAGS = cpu.flags + " " + common_flags(target.toolchain), cpu.defaults
    TOOLCHAIN, TOOLCHAIN_SETUP = target.toolchain, selected.setup
    CCACHE_ENV["DECOMP_FIRMWARE"] = identifier
    TARGET = target
    _CONFIGURED_TARGET = identifier
    UNITS.clear()
    UNITS.update((unit.name, unit.configuration()) for unit in target.units)
    UNIT_ROOTS.clear()
    UNIT_ROOTS.update((unit.name, unit.sources) for unit in target.units)
    return target


def configure_function_ranges(path: Path):
    global TARGET, FUNCTION_RANGES_PATH
    selected = Path(path).resolve()
    target = load_function_ranges(TARGET, selected)
    TARGET = target
    FUNCTION_RANGES_PATH = selected
    return target


def function_ranges_path() -> Path | None:
    return FUNCTION_RANGES_PATH

SELECTED_SOURCES = []  # the --file selection of the current build, if any


def nonmatching(unit):
    """Map function name to the reason given in its NONMATCHING comment,
    from the selected sources of a --file build (the only functions it
    scores) or from every source."""
    marked = {}
    for src in (SELECTED_SOURCES or (DECOMP / UNITS[unit]["sources"]).rglob("*.c")):
        for m in re.finditer(r"/\*\s*NONMATCHING:\s*(.*?)\s*\*/\s*\n[^\n(]*?\b(\w+)\(",
                             src.read_text(), re.S):
            marked[m.group(2)] = m.group(1)
            marked[f"{src.stem}:{m.group(2)}"] = m.group(1)
    return marked


SYMBOL_CONFLICTS = []
SYMBOL_HEAD = None
BUILT_SYMBOLS = {}  # (unit, tree) -> the symbol table build() linked against


BUILD_CHECKOUT_ENV = 'FUJIMOD_BUILD_CHECKOUT'


def repository_root(required=True):
    """Find the checkout directly or through a sandbox's read-only links."""
    overrides = ("GIT_DIR", "GIT_WORK_TREE", "GIT_COMMON_DIR")
    if (os.environ.get(BUILD_CHECKOUT_ENV) == str(ROOT)
            and not any(os.environ.get(name) for name in overrides)):
        return ROOT
    candidates = [ROOT]
    for name in ("research", "firmware"):
        path = ROOT / name
        if path.is_symlink():
            candidates.append(path.resolve().parent)
    for candidate in candidates:
        found = subprocess.run(["git", "-C", str(candidate), "rev-parse", "--show-toplevel"],
                               capture_output=True, text=True)
        if found.returncode == 0:
            return Path(found.stdout.strip())
    if required:
        sys.exit("this operation requires a Git checkout or tools/sandbox.py copy")
    return None


_SYMBOLS_MEMO = {}
_SYMBOL_INPUTS = {}


def symbol_root(unit):
    """What a unit's stock names are read from: its symbol files, or the
    selected published list (stock_facts.ENV)."""
    if stock_symbols.facts() is not None:
        return stock_symbols.path(str(TARGET.firmware_id))
    return DECOMP / UNITS[unit]["symbols"]


def symbol_files(unit):
    """symbol_root and every file under it, as build inputs."""
    root = symbol_root(unit)
    return [root, *sorted(root.glob("*.txt"))] if root.is_dir() else [root]


def _published_symbols(unit):
    """The selected list's names for one unit of the configured firmware; the application is its main unit."""
    from tools import firmware_registry

    return stock_symbols.names(firmware_registry.load(str(TARGET.firmware_id)), 'main' if unit == 'app' else unit)


def _symbol_inputs(unit):
    """Symbol files and their identities, read once per process."""
    key = (str(DECOMP), unit, UNITS[unit]["symbols"])
    found = _SYMBOL_INPUTS.get(key)
    if found is None:
        path = DECOMP / UNITS[unit]["symbols"]
        files = sorted(path.glob("*.txt")) if path.is_dir() else [path]
        rows = []
        for file in files:
            status = file.stat()
            rows.append(f"{file.name}|{status.st_size}|{status.st_mtime_ns}")
        found = tuple(rows)
        _SYMBOL_INPUTS[key] = found
    return found


def _git_head_fast(repo):
    """HEAD's commit id from the .git files (no subprocess)."""
    git = repo / ".git"
    try:
        if git.is_file():
            marker = git.read_text().strip()
            if not marker.startswith("gitdir: "):
                return None
            git = (repo / marker[8:]).resolve()
        common = git
        if (git / "commondir").is_file():
            common = (git / (git / "commondir").read_text().strip()).resolve()
        ref = (git / "HEAD").read_text().strip()
        if not ref.startswith("ref: "):
            return ref
        name = ref[5:]
        loose = common / name
        if loose.exists():
            return loose.read_text().strip()
        for line in (common / "packed-refs").read_text().splitlines():
            if line.endswith(" " + name):
                return line.split()[0]
    except OSError:
        pass
    return None


def read_symbols(unit, report=False):
    """read_symbols_uncached, cached by the symbol files' sizes and mtimes
    (and HEAD, only when duplicate names had to be resolved against it):
    parsing ~75 files and 124k entries cost seconds on every build."""
    if stock_symbols.facts() is not None:
        SYMBOL_CONFLICTS[:] = []
        return _published_symbols(unit)
    import hashlib
    import pickle
    import sqlite3
    stats = _symbol_inputs(unit)
    key = hashlib.sha256("\n".join([str(DECOMP), TARGET.cache_key(unit), unit] + list(stats)).encode()).hexdigest()
    head = SYMBOL_HEAD
    hit = _SYMBOLS_MEMO.get(key)
    db = None
    if hit is None:
        try:
            db = sqlite3.connect(Path(os.environ.get("TMPDIR", "/tmp")) / "x70-symbols-cache.sqlite", timeout=60)
            db.execute("PRAGMA journal_mode=WAL")
            db.execute("CREATE TABLE IF NOT EXISTS symbols (key TEXT PRIMARY KEY, used REAL, value BLOB)")
            row = db.execute("SELECT value FROM symbols WHERE key = ?", (key,)).fetchone()
            hit = pickle.loads(row[0]) if row else None
        except sqlite3.Error:
            hit = None
    try:
        if hit is not None and hit["conflicts"]:
            repo = repository_root(required=False)
            if (head or (repo and _git_head_fast(repo))) != hit["head"]:
                hit = None
        if hit is None:
            symbols = read_symbols_uncached(unit, report=False)
            repo = repository_root(required=False) if SYMBOL_CONFLICTS else None
            hit = dict(symbols=symbols, conflicts=list(SYMBOL_CONFLICTS),
                       head=(head or (repo and _git_head_fast(repo))) if SYMBOL_CONFLICTS else None)
            if db is not None:
                import time
                try:
                    with db:
                        db.execute("INSERT OR REPLACE INTO symbols VALUES (?, ?, ?)",
                                   (key, time.time(), pickle.dumps(hit)))
                        db.execute("DELETE FROM symbols WHERE key NOT IN "
                                   "(SELECT key FROM symbols ORDER BY used DESC LIMIT 32)")
                except sqlite3.Error:
                    pass
    finally:
        # An unclosed connection is finalized by a later garbage collection,
        # whose ResourceWarning adds __warningregistry__ to whichever module
        # is running then and can break code iterating that module's globals.
        if db is not None:
            db.close()
    _SYMBOLS_MEMO[key] = hit
    SYMBOL_CONFLICTS[:] = hit["conflicts"]
    if report:
        for conflict in hit["conflicts"]:
            print(f"SYMBOL CONFLICT {conflict['name']}: {conflict['kept']:08x} "
                  f"({conflict['kept_file']}) vs {conflict['ignored']:08x} ({conflict['ignored_file']})")
    return dict(hit["symbols"])


def read_symbols_uncached(unit, report=False):
    """Resolve one unit's symbols through an explicit-root parser."""
    if stock_symbols.facts() is not None:
        SYMBOL_CONFLICTS[:] = []
        return _published_symbols(unit)
    from decomp.tools import build_symbols

    symbols, conflicts = build_symbols.read(
        DECOMP / UNITS[unit]["symbols"], decomp_root=DECOMP,
        repository=repository_root(required=False), head=SYMBOL_HEAD)
    SYMBOL_CONFLICTS[:] = conflicts
    if report:
        for conflict in conflicts:
            print(f"SYMBOL CONFLICT {conflict['name']}: {conflict['kept']:08x} "
                  f"({conflict['kept_file']}) vs {conflict['ignored']:08x} ({conflict['ignored_file']})")
    return symbols


def git_blob_id(data):
    import hashlib
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def sync_snapshot(repo, head, area, tree):
    """Make tree/decomp equal to HEAD's app sources, symbols, include and
    docs/AREAS.md, overlaid with the working copy of one area (its directory,
    new and deleted files included, and its symbol file). Only files whose
    content differs are written, so ninja's build directory for the
    snapshot stays valid across --area builds."""
    import json
    paths = ["decomp/app", "decomp/include", "decomp/docs/AREAS.md"]
    listing = subprocess.run(["git", "-C", str(repo), "ls-tree", "-r", "-z", "--full-tree", head, "--", *paths],
                             check=True, capture_output=True).stdout.decode()
    # AREA is HEAD, a symbol file (app/symbols/AREA.txt) or a directory
    # under app/ (a subsystem path such as storage/fs); both may apply.
    own_dir = DECOMP / "app" / area
    own = f"decomp/app/{area}/" if area != "HEAD" and own_dir.is_dir() and area != "symbols" else "\0"
    own_symbols = f"decomp/app/symbols/{area}.txt" if area != "HEAD" else "\0"
    wanted, overlay = {}, {}
    for entry in filter(None, listing.split("\0")):
        meta, path = entry.split("\t", 1)
        if meta.split()[1] == "blob" and not path.startswith(own) and path != own_symbols:
            wanted[path] = meta.split()[2]
    working = [p for p in own_dir.rglob("*")
               if p.is_file() and "__pycache__" not in p.parts] if own != "\0" else []
    if area != "HEAD" and (DECOMP / "app/symbols" / f"{area}.txt").exists():
        working.append(DECOMP / "app/symbols" / f"{area}.txt")
    for path in working:
        data = path.read_bytes()
        rel = "decomp/" + str(path.relative_to(DECOMP))
        overlay[rel] = data
        wanted[rel] = git_blob_id(data)
    manifest_path = tree / "manifest.json"
    try:
        manifest = json.loads(manifest_path.read_text())
    except (OSError, ValueError):
        manifest = {}
    need = [rel for rel, blob in wanted.items()
            if manifest.get(rel) != blob or not (tree / rel).is_file()]
    fetch = [rel for rel in need if rel not in overlay]
    contents = dict((rel, overlay[rel]) for rel in need if rel in overlay)
    if fetch:
        batch = subprocess.run(["git", "-C", str(repo), "cat-file", "--batch"],
                               input="".join(wanted[rel] + "\n" for rel in fetch).encode(),
                               check=True, capture_output=True).stdout
        offset = 0
        for rel in fetch:
            header_end = batch.index(b"\n", offset)
            size = int(batch[offset:header_end].split()[2])
            contents[rel] = batch[header_end + 1:header_end + 1 + size]
            offset = header_end + 1 + size + 1
    # Remove before writing: a deleted directory may become a file's name.
    for rel in set(manifest) - set(wanted):
        (tree / rel).unlink(missing_ok=True)
    for rel, data in contents.items():
        target = tree / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        temporary = target.with_name(f".{target.name}.{os.getpid()}")
        temporary.write_bytes(data)
        os.replace(temporary, target)
    for directory in sorted({(tree / rel).parent for rel in set(manifest) - set(wanted)}, reverse=True):
        try:
            directory.rmdir()
        except OSError:
            pass
    manifest_path.write_text(json.dumps(wanted))
    return len(contents)


@contextmanager
def area_tree(area):
    """Full app inputs at one HEAD, overlaid only with the working area.

    Reads the pinned commit without checking out, staging or stashing
    anything. The snapshot is kept per repository and area in the build root
    and updated in place, so unchanged files keep their mtimes and ninja
    recompiles only what differs from the previous --area build. Generated
    API headers and comparison markers see the same snapshot as GCC.
    """
    global DECOMP, SYMBOL_HEAD
    import fcntl
    import hashlib
    import json
    from decomp.tools import headers
    repo = repository_root()
    head = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
    area_map = subprocess.check_output(["git", "-C", str(repo), "show", f"{head}:decomp/docs/AREAS.md"], text=True)
    valid = set(re.findall(r"^\| `([\w-]+)` \| app \|", area_map, re.M))
    # "HEAD" overlays nothing: the shared integration build of the commit.
    if area not in valid and area != "HEAD":
        sys.exit(f"unknown app area: {area}")
    tree = build_root() / "areas" / f"{hashlib.sha256(str(repo.resolve()).encode()).hexdigest()[:12]}-{area}"
    from decomp.tools.build_gc import directory_lock
    with directory_lock(tree, f"waiting for another --area {area} build") as lock:
        with timed("area snapshot"):
            sync_snapshot(repo, head, area, tree)
            (tree / "state.json").write_text(json.dumps(dict(tree=str(repo))))
        snapshot = tree / "decomp"
        original, original_headers, original_head = DECOMP, headers.DECOMP, SYMBOL_HEAD
        DECOMP = headers.DECOMP = snapshot
        SYMBOL_HEAD = head
        try:
            yield dict(area=area, head=head)
        finally:
            DECOMP, headers.DECOMP, SYMBOL_HEAD = original, original_headers, original_head


def file_flags(path):
    with path.open() as source:
        first = source.readline().rstrip("\n")
    m = re.match(r"/\*\s*flags:(.*)\*/", first)
    return m.group(1).strip() if m else DEFAULT_FLAGS


def file_cc(path, cc):
    """The compiler for one source: a "/* compiler: 4.4.7 */" comment in its
    first three lines selects the corresponding native GCC, unless the
    command line chose a compiler for every file. Paths resolving to the
    default compiler retain per-source selection."""
    cc = str(Path(tool_path(cc)).resolve())
    if cc != str(Path(tool_path(CC)).resolve()):
        return cc
    with path.open() as source:
        head = "".join(source.readline() for _ in range(3))
    m = re.search(r"/\*\s*compiler:\s*([\d.]+)\s*\*/", head)
    return tool_path(m.group(1) if m else cc)


COMPILE_FAILURES = []
# --function NAME: compile only these functions (and the static helpers they
# reach) of the selected sources; other bodies become prototypes.
PROBE = set()
EXPORT_LINK_INPUTS = False  # explicit diagnostic/replay export under --keep
# Wall-clock seconds per build phase; main() prints them to stderr.
TIMES = {}


@contextmanager
def timed(phase):
    import time
    start = time.monotonic()
    try:
        yield
    finally:
        TIMES[phase] = TIMES.get(phase, 0.0) + time.monotonic() - start
HIDDEN_REPORT_LINES = []


# --------------------------------------------------------------- toolchain
#
HOST_TMP = Path(tempfile.gettempdir())
CCACHE_DIR = str(Path(os.environ.get("X70_CCACHE_DIR") or os.environ.get("CCACHE_DIR")
                      or HOST_TMP / "x70-ccache-native").absolute())
def _make_tool_path():
    override = os.environ.get("X70_BUILD_TOOLS")
    paths = [str(Path(override).expanduser().resolve() if override else NATIVE_ROOT / "bin")]
    if sys.platform == "win32":
        try:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Environment") as key:
                paths.extend(winreg.QueryValueEx(key, "Path")[0].split(os.pathsep))
        except Exception:
            pass
        paths.extend([
            r"C:\Users\ezycloudx-admin\AppData\Local\Microsoft\WinGet\Packages\Ninja-build.Ninja_Microsoft.Winget.Source_8wekyb3d8bbwe",
            r"C:\Users\ezycloudx-admin\AppData\Local\Microsoft\WinGet\Packages\Ccache.Ccache_Microsoft.Winget.Source_8wekyb3d8bbwe\ccache-4.14.2-windows-x86_64",
            r"C:\Program Files (x86)\Arm GNU Toolchain arm-none-eabi\14.2 rel1\bin",
            r"C:\Program Files\Git\bin",
        ])
    paths.append(os.environ.get("PATH", os.defpath))
    seen = set()
    deduped = []
    for p in os.pathsep.join(paths).split(os.pathsep):
        p_clean = p.strip()
        if p_clean and p_clean.lower() not in seen:
            seen.add(p_clean.lower())
            deduped.append(p_clean)
    return os.pathsep.join(deduped)

_TOOL_PATH = _make_tool_path()
os.environ["PATH"] = _TOOL_PATH

CCACHE_ENV = {
    "CCACHE_DIR": CCACHE_DIR,
    "CCACHE_MAXSIZE": os.environ.get("X70_CCACHE_SIZE", "20G"),
    "CCACHE_NOHASHDIR": "1",
    "CCACHE_DEPEND": "1",
    "TMPDIR": tempfile.gettempdir(),
    "LC_ALL": "C",
    "PATH": _TOOL_PATH,
}
JOBS = int(os.environ.get("X70_BUILD_JOBS") or os.cpu_count() or 8)


DECOMP_TOOLS = Path(__file__).resolve().parent


def activate_unit(unit):
    verify_stock(TARGET, unit)
    CCACHE_ENV["CCACHE_NAMESPACE"] = f"{TARGET.firmware_id}-{TARGET.cache_key(unit)}"


def ELFFile(stream):
    """Keep the imported-tool API without loading pyelftools at startup."""
    from elftools.elf.elffile import ELFFile as parse
    return parse(stream)


def in_toolchain(commands, stdin=b"", check=True, cwd=None):
    """Run native shell commands; return stdout or (ok, stdout, stderr)."""
    require_toolchain()
    context = tempfile.TemporaryDirectory(prefix="camera-native-link-") if cwd is None else nullcontext(str(cwd))
    with context as scratch:
        environment = dict(os.environ, **CCACHE_ENV, d=scratch)
        script = "set -e\ncd \"$d\"\n" + "\n".join(commands)
        # Large mod builds exceed the host's per-argument limit with sh -c.
        # Keep stdin available for compiler input while the shell reads a file.
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", prefix="camera-native-commands-",
                                         suffix=".sh") as source:
            source.write(script)
            source.flush()
            done = subprocess.run(["/bin/sh", source.name], input=stdin,
                                  capture_output=True, env=environment,
                                  pass_fds=() if sys.platform == "win32" else tuple(lock.fileno() for lock in LOCKS))
    if not check:
        return done.returncode == 0, done.stdout, done.stderr.decode(errors="replace")
    sys.stderr.write(done.stderr.decode(errors="replace"))
    if done.returncode:
        sys.exit("native toolchain command failed")
    return done.stdout


def prepare_cache():
    global CCACHE_DIR
    from decomp.tools.build_scratch import directory, temporary_directory
    override = os.environ.get("X70_CCACHE_DIR") or os.environ.get("CCACHE_DIR")
    CCACHE_DIR = str(directory(override or HOST_TMP / "x70-ccache-native", default=not override))
    CCACHE_ENV["CCACHE_DIR"] = CCACHE_DIR
    CCACHE_ENV["TMPDIR"] = str(temporary_directory())


def guard_input_write(build_dir, path, parent_only=False):
    """Refuse a cache write through an alias outside the build directory."""
    boundary = Path(build_dir).resolve()
    path = Path(path)
    resolved = path.parent.resolve() / path.name if parent_only else path.resolve()
    if resolved != boundary and boundary not in resolved.parents:
        sys.exit(f"refusing build input write outside {boundary}: {path} -> {resolved}")


def stage_probe(path, text, store, build_dir):
    """Publish immutable reduced source once per hash, with a stable alias.

    The hash stamp makes switching back to an older cached source dirty to
    Ninja without touching that source's mtime or writing its bytes again.
    """
    path, store = Path(path), Path(store)
    stamp = Path(str(path) + ".sha256")
    guard_input_write(build_dir, path)
    guard_input_write(build_dir, stamp)
    guard_input_write(build_dir, stamp.with_name(f".{stamp.name}.{os.getpid()}"))
    guard_input_write(build_dir, store)
    data = text.encode()
    digest = hashlib.sha256(data).hexdigest()
    cached = store / (digest + ".c")
    guard_input_write(build_dir, cached)
    store.mkdir(parents=True, exist_ok=True)
    if not cached.exists():
        import time
        temporary = store / f".{digest}.{os.getpid()}.{time.time_ns()}"
        try:
            guard_input_write(build_dir, temporary)
            temporary.write_bytes(data)
            try:
                os.link(temporary, cached)
            except FileExistsError:
                pass
        finally:
            temporary.unlink(missing_ok=True)
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.is_symlink() or os.readlink(path) != str(cached):
        temporary = path.with_name(f".{path.name}.{os.getpid()}")
        guard_input_write(build_dir, temporary)
        temporary.unlink(missing_ok=True)
        temporary.symlink_to(cached)
        os.replace(temporary, path)
    write_if_changed(stamp, digest + "\n")
    return cached


def collect_garbage(root):
    from decomp.tools.build_gc import schedule
    schedule(root)


_TOKENS = {}   # path -> (size, mtime_ns, ctime_ns, identifiers, includes)


def _scan(path):
    """Identifiers and #include names, including restored-mtime edits."""
    try:
        st = os.stat(path)
    except OSError:
        return set(), []
    hit = _TOKENS.get(path)
    if hit and hit[:3] == (st.st_size, st.st_mtime_ns, st.st_ctime_ns):
        return hit[3], hit[4]
    with open(path, errors="replace") as file:
        text = file.read()
    words = set(re.findall(r"[A-Za-z_]\w*", text))
    includes = re.findall(r'^[ \t]*#[ \t]*include[ \t]*["<]([^">]+)[">]', text, re.M)
    _TOKENS[path] = (st.st_size, st.st_mtime_ns, st.st_ctime_ns, words, includes)
    return words, includes


def api_subsets(unit, sources, generated, stems, defs):
    """Write a per-source api.h holding only the declarations whose names occur
    in the source or in a header it includes (directly or not), and return
    {source: include directory} for the sources that include api.h. The
    generated api.h declares every function of the project and changes
    whenever anyone adds one; a source's subset changes only when a
    declaration it can use does. Each subset is rewritten only when its
    content changes, so ninja recompiles only the sources it affects.
    Unused declarations never change an object (no -g), only diagnostics."""
    import json
    lines, tags_of = {}, {}
    for ds in defs.values():
        for name, ret, params, tags in ds:
            sep = "" if ret.endswith("*") else " "
            lines[name] = f"{ret}{sep}{name}({params});"
            tags_of[name] = tags
    roots = [str(DECOMP / "include"), str(generated)]
    roots.append(str(DECOMP / UNIT_ROOTS.get(unit, UNITS[unit]["sources"])))   # unit-rooted includes ("storage/fs/fs.h")
    resolved = {}   # (directory, include name) -> file or None
    files = {}      # file -> (declared names it mentions, included files, includes api.h)

    def describe(path):
        if path not in files:
            words, includes = _scan(path)
            names = {w for w in words if w in lines}
            children, uses_api = [], False
            directory = os.path.dirname(path)
            for name in includes:
                if name == "api.h":
                    uses_api = True
                    continue
                key = (directory, name)
                if key not in resolved:
                    resolved[key] = next((os.path.realpath(os.path.join(base, name))
                                          for base in [directory] + roots
                                          if os.path.isfile(os.path.join(base, name))), None)
                if resolved[key]:
                    children.append(resolved[key])
            files[path] = (names, children, uses_api)
        return files[path]
    index_path = generated / "apis" / "index.json"
    try:
        index = json.loads(index_path.read_text())
    except (OSError, ValueError):
        index = {}
    result = {}
    for src in sources:
        names, seen, pending, uses_api = set(), set(), [str(src)], False
        while pending:
            path = pending.pop()
            if path in seen:
                continue
            seen.add(path)
            found, children, uses = describe(path)
            names |= found
            uses_api |= uses
            pending.extend(children)
        if not uses_api:
            continue
        names = sorted(names)
        tags = sorted({tag for n in names for tag in tags_of[n]})
        text = ("/* Per-source subset of generated api.h (build.py api_subsets). */\n"
                "#ifndef API_H\n#define API_H\n" + "".join(f"struct {tag};\n" for tag in tags)
                + "".join(lines[n] + "\n" for n in names) + "#endif\n")
        digest = hashlib.sha256(text.encode()).hexdigest()
        target = generated / "apis" / stems[src] / "api.h"
        if index.get(stems[src]) != digest or not target.exists():
            write_if_changed(target, text)
            index[stems[src]] = digest
        result[src] = f"src/generated/apis/{stems[src]}"
    write_if_changed(index_path, json.dumps(index, sort_keys=True))
    return result


def ninja_escape(text, path=False):
    text = text.replace("$", "$$")
    return text.replace(" ", "$ ").replace(":", "$:") if path else text


def header_closure(unit, sources, generated):
    """Headers reachable inside the checked source namespace through
    #include (quoted or angle; resolved against the including file's
    directory, include/, the generated headers and each source's -Isrc/
    flags), plus every header in the sources' own directories. Used to
    stage only what a --file build can read instead of every header."""
    tree = DECOMP / UNITS[unit]["sources"]
    roots = [str(DECOMP / "include"), str(generated)]
    roots.append(str(DECOMP / UNIT_ROOTS.get(unit, UNITS[unit]["sources"])))
    keep, seen = set(), set()
    pending, header_directories = [], set()
    for src in sources:
        extra = [str(DECOMP / a[len("-Isrc/"):]) for a in file_flags(src).split() if a.startswith("-Isrc/")]
        pending.append((str(src), extra))
        if src.parent not in header_directories:
            header_directories.add(src.parent)
            for header in src.parent.glob("*.h"):
                keep.add(os.path.realpath(header))
    while pending:
        path, extra = pending.pop()
        if path in seen:
            continue
        seen.add(path)
        keep.add(os.path.realpath(path))
        directory = os.path.dirname(path)
        for name in _scan(path)[1]:
            if name == "api.h":
                continue  # Generated declarations do not need source aliases.
            for base in [directory, *roots, *extra]:
                candidate = os.path.join(base, name)
                if os.path.isfile(candidate):
                    pending.append((candidate, extra))
                    break
    root, shared = DECOMP.resolve(), (DECOMP / "include").resolve()
    return {p for p in keep if Path(p).is_relative_to(root) and not Path(p).is_relative_to(shared)}





def native_inputs(build_dir, unit, sources, generated):
    """Link tree inputs and stage probes within a checked private namespace."""
    build_dir = Path(build_dir).resolve()
    root = build_dir / "src"
    # Check before mkdir, linking include/, or unlinking the unit alias.
    if root.resolve() != build_dir / "src":
        sys.exit(f"probe build dir {build_dir} resolves outside itself")
    root.mkdir(exist_ok=True)

    def symlink(source, target):
        if target.is_symlink() and os.readlink(target) == str(source):
            return
        guard_input_write(build_dir, target)
        target.parent.mkdir(parents=True, exist_ok=True)
        temporary = target.with_name(target.name + ".new")
        guard_input_write(build_dir, temporary)
        temporary.unlink(missing_ok=True)
        temporary.symlink_to(source)
        os.replace(temporary, target)

    top = UNITS[unit]["sources"].split("/")[0]
    if PROBE and (root / top).is_symlink():
        # Remove the owned directory entry, never its tree target.
        guard_input_write(build_dir, root / top, parent_only=True)
        (root / top).unlink()
    symlink(DECOMP / "include", root / "include")
    symlink(generated, root / "generated")
    if PROBE:
        from decomp.tools import cdefs
        tree = DECOMP / UNITS[unit]["sources"]
        selected = {str(source.resolve()) for source in sources}
        dependencies = set(tree.rglob("*.h"))
        dependencies.update(DECOMP / Path(path).relative_to(DECOMP.resolve())
                            for path in header_closure(unit, sources, generated) if path not in selected)
        for dependency in sorted(dependencies):
            symlink(dependency, root / dependency.relative_to(DECOMP))
        for source in sources:
            stage_probe(root / source.relative_to(DECOMP),
                        cdefs.reduce_to(source.read_text(errors="replace"), PROBE),
                        build_dir / "probe-sources", build_dir)
    else:
        target = root / top
        if target.is_dir() and not target.is_symlink():
            # Private probe ancestors may survive an older graph format.
            import shutil
            guard_input_write(build_dir, target)
            shutil.rmtree(target)
        symlink(DECOMP / top, target)


def changed_behind_ninja(build_dir, unit, sources, state, objects, closure=None, signatures=None):
    """Objects ninja would wrongly keep, removed so that ninja rebuilds them.

    ninja trusts mtimes. A file written with an old mtime (shutil.copy2, a
    recreated sandbox, a restored backup) changes without its mtime passing
    the last build. Each build records the size and content digest of every
    input; an input whose record differs is treated as changed. A new header
    named like one in include/ (or the reverse) can change which file an
    unchanged quoted #include finds: then every object is rebuilt without
    ccache's direct mode. Returns (input signatures, whether direct mode
    must be off)."""
    import itertools
    tree = DECOMP / UNITS[unit]["sources"]
    if signatures is None:
        from decomp.tools.input_metadata import signature
        signatures = {}
        unit_headers = tree.rglob("*.h") if closure is None else (tree / os.path.relpath(p, tree.resolve()) for p in sorted(closure))
        for path in itertools.chain((DECOMP / "include").rglob("*.h"), unit_headers, sources):
            try:
                st = os.stat(path)
            except OSError:
                continue
            signatures[str(path.relative_to(DECOMP))] = signature(path, st)
    if not state or "files" not in state:
        return signatures, False
    previous = state["files"]

    def suspicious(rel):
        now, before = signatures.get(rel), previous.get(rel)
        return now is not None and before is not None and now != before
    selected = {str(source.relative_to(DECOMP)) for source in sources}
    headers = [rel for rel in signatures if rel not in selected]
    new = [h for h in headers if h not in previous]
    names = {}
    for h in headers:
        names.setdefault(h.rsplit("/", 1)[-1], []).append(h)
    shadow = any(any(o.startswith("include/") != h.startswith("include/")
                     for o in names[h.rsplit("/", 1)[-1]]) for h in new)
    stale = [o for src, o in zip(sources, objects) if suspicious(str(src.relative_to(DECOMP)))]
    if shadow or any(suspicious(h) for h in headers):
        stale = objects
    for obj in stale:
        (build_dir / "obj" / obj).unlink(missing_ok=True)
    return signatures, shadow


def run_ninja(build_dir, environment, targets):
    """Run host Ninja within the CPU slots main() holds; print progress and
    diagnostics as they come. Returns (exit status, ninja's error lines, edges run)."""
    # Inputs that arrived after a CI restore with their recorded content keep the restored outputs.
    ninja_reuse.settle()
    with cpu.slots(JOBS, label="build jobs") as held:
        return _run_ninja(build_dir, environment, targets, held)


def _run_ninja(build_dir, environment, targets, jobs):
    import threading
    import time
    command = ["ninja", "-f", "build.ninja", "-j", str(jobs), "-k", "0", *targets]
    options = dict(cwd=build_dir, env=dict(os.environ, **environment),
                   pass_fds=() if sys.platform == "win32" else tuple(lock.fileno() for lock in LOCKS))
    process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, **options)
    errors = []

    def forward():
        for line in process.stderr:
            if line.startswith("ninja: error"):
                errors.append(line)
            else:
                sys.stderr.write(line)
    reader = threading.Thread(target=forward)
    reader.start()
    ran = total = 0
    last = time.monotonic()
    skip = False
    for line in process.stdout:
        m = re.match(r"\[(\d+)/(\d+)\] ", line)
        if m:
            ran, total = int(m.group(1)), int(m.group(2))
            skip = False
            if total > 50 and (time.monotonic() - last >= 5 or ran == total):
                sys.stderr.write(f"compiled {ran}/{total}\n")
                last = time.monotonic()
        elif line.startswith("FAILED: "):
            skip = True  # the command line follows; diagnostics are printed afterwards
        elif skip or line.startswith(("ninja: no work to do", "ninja: build stopped",
                                      "ninja: Entering directory")):
            skip = False
        elif line.startswith("ninja: error"):
            errors.append(line)
        elif line.strip():
            sys.stderr.write(line)
    process.wait()
    reader.join()
    return process.returncode, errors, total


def compile_objects(unit, sources, work, cc, extra, selection=None):
    """Compile sources with host Ninja, ccache and native GCC.

    Returns (object names, object directory); a missing object failed to
    compile. Each tree, unit, selection (the --file arguments) and compiler
    setting has its own build directory under build_root(), so a ninja state
    is never shared by concurrent builds, while ccache shares objects across
    all of them. The compiler runs in the build directory on
    src/<unit tree>/..., src/include and src/generated (see
    native_inputs), the paths the compiler has always seen, so objects,
    __FILE__ and ccache keys are the same for every tree. Diagnostics of
    every selected source are printed in source order, from its last compile
    (ccache replays them on hits)."""
    import fcntl
    import hashlib
    import json
    import time
    from decomp.tools import headers
    config = UNITS[unit]
    gc_sections = bool(PROBE) or config["discard_unreferenced_data"] or bool(config.get("explicit_function_roots"))
    tree = DECOMP / config["sources"]
    require_toolchain()
    import shutil
    missing = [p for p in (tool_path(cc), LD, OBJCOPY) if not Path(p).is_file()]
    missing += [p for p in ("ninja", "ccache") if not shutil.which(p, path=CCACHE_ENV["PATH"])]
    if missing:
        sys.exit("native toolchain is incomplete (" + ", ".join(missing)
                 + f"); run {TOOLCHAIN_SETUP}")
    prepare_cache()
    root = build_root()
    collect_garbage(root)
    from decomp.tools.input_metadata import directory as file_directory, metadata
    from decomp.tools.build_gc import directory_lock
    build_dir = file_directory(unit, sources)
    LOCKS.append(directory_lock(build_dir, "waiting for another build of the same source file"))
    lock = LOCKS[-1]
    (build_dir / "config.json").unlink(missing_ok=True)
    mode = build_dir / "native-mode.json"
    identity = dict(cc=cc, extra=extra, probe=sorted(PROBE),
                    gc_sections=gc_sections,
                    compilers={p: metadata(p) for p in sorted({file_cc(s, cc) for s in sources} | {LD, OBJCOPY})})
    write_if_changed(mode, json.dumps(identity, sort_keys=True))
    # Held until build() has linked: the link reads these objects.
    LOCKS.append(lock)
    # Host Ninja inherits the lock. Killing build.py must
    # not let another Ninja process race with its surviving compiler jobs.
    os.set_inheritable(lock.fileno(), True)
    stems = {s: s.relative_to(tree).with_suffix("").as_posix().replace("/", "__") for s in sources}
    objects = [stems[s] + ".o" for s in sources]
    generated = build_dir / "generated"
    with timed("api headers"):
        # Parse the definitions once; generate() would parse them again.
        defs = headers.definitions(unit)
        original = headers.definitions
        headers.definitions = lambda unit: defs
        try:
            headers.generate(unit, generated, quiet=True, with_api=False)
        finally:
            headers.definitions = original
        subsets = api_subsets(unit, sources, generated, stems, defs)
    with timed("prepare"):
        state_path = build_dir / "state.json"
        try:
            state = json.loads(state_path.read_text())
        except (OSError, ValueError):
            state = None
        # A --file build checks and stages only the headers its sources can
        # reach: thousands fewer stats, hard links and file-system events.
        closure = header_closure(unit, sources, generated) if selection else None
        signatures, shadow = changed_behind_ninja(build_dir, unit, sources, state, objects, closure)
        native_inputs(build_dir, unit, sources, generated)
        rules = ["ninja_required_version = 1.13", "",
                 "rule cc",
                 "  command = rm -f $out && ccache $cc $flags -MD -MF $out.d -c $in -o $out 2> $out.stderr",
                 "  depfile = $out.d", "  deps = gcc", "  description = CC $in", ""]
        for src, obj in zip(sources, objects):
            compiler = file_cc(src, cc)
            flags = f"{COMMON_FLAGS} {file_flags(src)} {config.get('defines', '')} {extra}"
            if gc_sections:
                flags += " -fdata-sections"
            if src in subsets:
                # Quoted includes search -iquote before -I: "api.h" is this subset.
                flags += f" -iquote {subsets[src]}"
            source_path = ninja_escape('src/' + str(src.relative_to(DECOMP)), True)
            probe_stamp = " | native-mode.json" + (f" {source_path}.sha256" if PROBE else "")
            rules += [f"build obj/{ninja_escape(obj, True)}: cc {source_path}{probe_stamp}",
                      f"  cc = {ninja_escape(compiler)}",
                      f"  flags = {ninja_escape(' '.join(flags.split()))}"]
        rules += ["", "build selected: phony " + " ".join(f"obj/{ninja_escape(o, True)}" for o in objects),
                  "default selected"]
        write_if_changed(build_dir / "build.ninja", "\n".join(rules) + "\n")
        stats = build_dir / "ccache-stats.log"
        stats.unlink(missing_ok=True)
    environment = dict(CCACHE_ENV, CCACHE_STATSLOG=str(stats))
    if shadow:
        environment["CCACHE_NODIRECT"] = "1"
    targets = ["selected"]
    started = time.time_ns()
    total = 0
    gone = set()
    with timed("compile"):
        for attempt in range(3):
            status, errors, ran = run_ninja(build_dir, environment, targets)
            total += ran
            # A source deleted or renamed by its owner after it was listed:
            # leave it out (it is reported as failed) and run again.
            missing = {m for e in errors for m in re.findall(r"needed by '(obj/[^']+)', missing", e)}
            if not missing or attempt == 2:
                break
            gone |= missing
            targets = [f"obj/{o}" for o in objects if f"obj/{o}" not in gone]
    if errors or status not in (0, 1):
        sys.stderr.write("".join(errors))
        sys.exit(f"ninja failed in {build_dir}")
    state_path.write_text(json.dumps(dict(tree=str(DECOMP), files=signatures)))
    objdir = build_dir / "obj"
    for obj in objects:
        try:
            sys.stderr.write((objdir / (obj + ".stderr")).read_text(errors="replace"))
        except OSError:
            pass
    hits = 0
    try:
        hits = sum(line.endswith("_cache_hit") for line in stats.read_text().splitlines())
    except OSError:
        pass
    TIMES["objects"] = (f"{len(sources)} sources: {len(sources) - total} unchanged, "
                        f"{hits} cache hits, {total - hits} compiled")
    (work / "cache-stats.json").write_text(json.dumps(dict(
        hits=hits, misses=total - hits, unchanged=len(sources) - total, sources=len(sources),
        build_dir=str(build_dir))))
    return objects, objdir


LOCKS = []  # build directory locks held until build() has linked


def link(work, objdir, objects, prelink, *, gc_sections):
    """Link native objects directly; cache successful and failed rounds."""
    import json
    import shlex
    build_dir = objdir.parent
    fingerprint = hashlib.sha256(json.dumps([
        "native-link-cache-v3", gc_sections, LD, Path(LD).stat().st_size, Path(LD).stat().st_mtime_ns,
        (work / "unit.ld").read_text(),
        [(o, (objdir / o).stat().st_size, (objdir / o).stat().st_mtime_ns, prelink.get(o))
         for o in objects],
    ]).encode()).hexdigest()
    cache = build_dir / "link-cache" / fingerprint
    try:
        status = json.loads((cache / "result.json").read_text())
        return status["ok"], (cache / "unit.elf").read_bytes(), status["errors"]
    except (OSError, ValueError, KeyError):
        pass
    paths = {}
    objcopy_cmd = f'"{OBJCOPY}"' if sys.platform == "win32" else shlex.quote(OBJCOPY)
    rules = ["ninja_required_version = 1.13", "builddir = prelink", "",
             "rule objcopy\n  command = " + objcopy_cmd
             + " $renames $in $out\n  description = OBJCOPY $out", ""]
    for obj in objects:
        if obj in prelink:
            renames = prelink[obj][len(OBJCOPY) + 1:].rsplit(" ", 1)[0]
            rules += [f"build prelink/{ninja_escape(obj, True)}: objcopy obj/{ninja_escape(obj, True)}",
                      f"  renames = {ninja_escape(renames)}"]
            paths[obj] = str(build_dir / "prelink" / obj).replace("\\", "/")
        else:
            paths[obj] = str(objdir / obj).replace("\\", "/")
    if prelink:
        manifest = build_dir / "prelink.ninja"
        write_if_changed(manifest, "\n".join(rules) + "\n")
        with cpu.slots(JOBS, label="build jobs") as held:
            renamed = subprocess.run(["ninja", "-f", str(manifest), "-j", str(held)], cwd=build_dir,
                                     env=dict(os.environ, **CCACHE_ENV), capture_output=True,
                                     pass_fds=() if sys.platform == "win32" else tuple(lock.fileno() for lock in LOCKS))
        sys.stderr.write(renamed.stderr.decode(errors="replace"))
        if renamed.returncode:
            return False, b"", renamed.stdout.decode(errors="replace")
    def exact(match):
        target = paths.get(match[2], "*" + match[2]).replace("\\", "/")
        return match[1] + target + "("
    script = re.sub(r"(\{ (?:KEEP\()?)\*([^ (]+)\(", exact, (work / "unit.ld").read_text())
    cache.mkdir(parents=True, exist_ok=True)
    write_if_changed(cache / "unit.ld", script)
    write_if_changed(cache / "objects.txt", "".join(paths[o].replace("\\", "/") + "\n" for o in objects))
    flags = ["--gc-sections"] if gc_sections else []
    done = subprocess.run([LD, "-T", "unit.ld", "--no-check-sections", *flags, "-o", "unit.elf", "@objects.txt"],
                          cwd=cache, env=dict(os.environ, **CCACHE_ENV), capture_output=True,
                          pass_fds=() if sys.platform == "win32" else tuple(lock.fileno() for lock in LOCKS))
    ok = done.returncode == 0
    errors = done.stderr.decode(errors="replace")
    data = (cache / "unit.elf").read_bytes() if ok else b""
    write_if_changed(cache / "unit.elf", data)
    write_if_changed(cache / "result.json", json.dumps(dict(ok=ok, errors=errors)))
    return ok, data, errors


class ObjectSymbol:
    """One .symtab entry with the pyelftools interface build() uses."""
    __slots__ = ("name", "fields")
    BINDS = {0: "STB_LOCAL", 1: "STB_GLOBAL", 2: "STB_WEAK"}
    TYPES = {0: "STT_NOTYPE", 1: "STT_OBJECT", 2: "STT_FUNC", 3: "STT_SECTION", 4: "STT_FILE"}
    SPECIAL = {0: "SHN_UNDEF", 0xFFF1: "SHN_ABS", 0xFFF2: "SHN_COMMON"}

    def __init__(self, name, value, info, shndx):
        self.name = name
        self.fields = {"st_value": value,
                       "st_info": {"bind": self.BINDS.get(info >> 4, info >> 4),
                                   "type": self.TYPES.get(info & 15, info & 15)},
                       "st_shndx": self.SPECIAL.get(shndx, shndx)}

    def __getitem__(self, key):
        return self.fields[key]


class ObjectInfo:
    """Section names and symbols of one ELF32 or ELF64 relocatable object."""
    __slots__ = ("sections", "symbols", "alloc_data_sections", "alloc_code_sections")

    def __init__(self, data):
        from decomp.tools.build_elf import Layout
        layout = Layout(data)
        headers = [layout.header(data, i) for i in range(layout.shnum)]

        def text(table, offset):
            start = headers[table][4] + offset
            return data[start:data.index(b"\0", start)].decode()
        self.sections = [text(layout.shstrndx, h[0]) for h in headers]
        self.alloc_data_sections = tuple(name for name, header in zip(self.sections, headers)
                                         if header[1] in (1, 8) and header[2] & 2 and not header[2] & 4)
        self.alloc_code_sections = tuple(name for name, header in zip(self.sections, headers)
                                         if header[2] & 2 and header[2] & 4)
        self.symbols = []
        for _, kind, _, _, offset, size, link, _, _, _ in headers:
            if kind == 2:
                for name, value, info, shndx in layout.symbols(data, offset, size):
                    self.symbols.append(ObjectSymbol(text(link, name), value, info, shndx))


_OBJECT_INFO = {}  # path -> (size, mtime_ns, ObjectInfo)


def object_info(path):
    """ObjectInfo of an object file, read once per content version (pyelftools
    took ~40 s for the full app's three passes)."""
    st = os.stat(path)
    hit = _OBJECT_INFO.get(path)
    if hit and hit[:2] == (st.st_size, st.st_mtime_ns):
        return hit[2]
    with open(path, "rb") as file:
        info = ObjectInfo(file.read())
    _OBJECT_INFO[path] = (st.st_size, st.st_mtime_ns, info)
    return info


def use_graph():
    setting = os.environ.get("X70_BUILD_GRAPH")
    return setting != "0"


def link_failures(errors, objects):
    """Attribute guest link errors to the selected objects that caused them."""
    blamed = {}
    for line in errors.splitlines():
        # Stock-placement assertions name an object rather than a C location.
        placement = re.search(r"\bunmapped referenced (?:data|code) ([\w.-]+\.o):\.[\w.-]+\b", line)
        if placement:
            for obj in objects:
                if Path(obj).name == placement.group(1):
                    blamed.setdefault(obj, placement.group(0))
        source = re.search(r"(?:^|:)([\w.-]+)\.c:\(.*?\): (.*)", line)
        if source and "first defined here" not in source[2]:
            for obj in objects:
                if Path(obj).stem.split("__")[-1] == source[1]:
                    blamed.setdefault(obj, source[2])
    return blamed


def explicit_object_roots(config):
    return {str(Path(source).with_suffix("")).replace("/", "__") + ".o": tuple(roots)
            for source, roots in config.get("explicit_function_roots", {}).items()}


def same_function_root(name, root):
    return FunctionName(name).c_name == FunctionName(root).c_name


def keep_function(name, roots, probe):
    if roots is not None:
        return any(same_function_root(name, root) for root in roots)
    return not probe or name in probe or FunctionName(name).c_name in probe


def build(unit, work, cc=None, extra="", only=None):
    """Compile (ninja), link at stock addresses (work/unit.elf); return the
    linked functions {name: (section, object)}. Objects stay in the build
    directory (work/cache-stats.json names it)."""
    cc = cc or CC
    try:
        activate_unit(unit)
        write_if_changed(Path(work) / "build-target.json", json.dumps(TARGET.identity(unit), sort_keys=True) + "\n")
        if use_graph() and not EXPORT_LINK_INPUTS:
            from decomp.tools.build_graph import library_build
            return library_build(unit, work, cc, extra, only)
        return _build(unit, work, cc, extra, only)
    finally:
        while LOCKS:
            LOCKS.pop().close()


def _build(unit, work, cc, extra, only):
    config = UNITS[unit]
    explicit_roots = {} if PROBE else explicit_object_roots(config)
    gc_sections = bool(PROBE) or config["discard_unreferenced_data"] or bool(explicit_roots)
    tree = DECOMP / config["sources"]
    selection = None
    if only:
        roots = [Path(f).resolve() for f in only]
        base = tree.resolve()
        found = set()
        for root in roots:
            # Expand only the named files and directories, not the whole tree.
            try:
                inside = tree / root.relative_to(base)
            except ValueError:
                continue
            if inside.is_dir():
                found.update(inside.rglob("*.c"))
            elif inside.suffix == ".c" and inside.exists():
                found.add(inside)
        sources = sorted(found)
        selection = sorted({str(r) for r in roots})
    else:
        sources = sorted(tree.rglob("*.c"))
    SELECTED_SOURCES[:] = sources if only else []
    if not sources:
        sys.exit(f"no matching sources in {config['sources']}")
    symbols = read_symbols(unit, report=True)
    BUILT_SYMBOLS[(unit, str(DECOMP))] = symbols
    objects, objdir = compile_objects(unit, sources, work, cc, extra, selection)
    failed = [o for o in objects if not (objdir / o).exists()]
    for o in failed:
        print(f"COMPILE FAILED: {o[:-2]}.c")
    # An object built for another ABI (EABI version 0, e.g. -mabi=apcs-gnu
    # without -Wa,-meabi=5) cannot be linked with the rest; drop it alone.
    for o in objects:
        path = objdir / o
        if o not in failed and path.exists():
            from decomp.tools.build_elf import validate_object
            try:
                validate_object(path.read_bytes(), TARGET.architecture)
            except ValueError as error:
                print(f"COMPILE FAILED: {o[:-2]}.c {error}")
                failed.append(o)
    objects = [o for o in objects if o not in failed]
    COMPILE_FAILURES[:] = [f"{o[:-2]}.c" for o in failed]
    COMPILE_FAILURES.extend(f"symbol conflict {c['name']}" for c in SYMBOL_CONFLICTS)
    if not objects:
        sys.exit("nothing compiled")

    def lookup(sym, obj):
        """Symbol-file key for a defined symbol: "<file stem>:<name>" for a
        static (file-local) symbol when the symbol files scope it, else its
        plain name; None when neither has an address."""
        if sym["st_info"]["bind"] == "STB_LOCAL":
            scoped = f"{Path(obj).stem.split('__')[-1]}:{sym.name}"
            if scoped in symbols:
                return scoped
        return sym.name if sym.name in symbols else None

    # A function or variable with no address drops its own file, not the
    # whole build (another owner's half-finished file must not stop yours).
    for obj in list(objects):
        for sym in object_info(objdir / obj).symbols:
            # Never place a losing area's definition at the committed address.
            # Otherwise ld could blame and drop the committed owner's object.
            owner = Path(obj).stem.split("__")[0] if "__" in obj else "lead"
            conflict = next((c for c in SYMBOL_CONFLICTS if c["name"] == sym.name
                             and Path(c["ignored_file"]).stem == owner), None)
            if conflict and sym["st_shndx"] not in ("SHN_UNDEF", "SHN_ABS", "SHN_COMMON"):
                print(f"COMPILE FAILED: {obj[:-2].replace('__', '/')}.c defines conflicted "
                      f"symbol {sym.name}; keeping {conflict['kept_file']}")
                COMPILE_FAILURES.append(f"{obj[:-2]}.c")
                objects.remove(obj)
                break
            if sym["st_shndx"] in ("SHN_UNDEF", "SHN_ABS", "SHN_COMMON") or lookup(sym, obj):
                continue
            kind = sym["st_info"]["type"]
            if (kind == "STT_FUNC" and obj not in explicit_roots and not config.get("skip_unmapped")) or \
                    (kind == "STT_OBJECT" and sym["st_info"]["bind"] != "STB_LOCAL"
                     and not (bool(PROBE) or config["discard_unreferenced_data"] or obj in explicit_roots)):
                print(f"COMPILE FAILED: {obj[:-2].replace('__', '/')}.c defines {sym.name}, "
                      "which has no address in the symbol files")
                COMPILE_FAILURES.append(f"{obj[:-2]}.c")
                objects.remove(obj)
                break
    if not objects:
        sys.exit("nothing compiled")

    defined = {}
    skipped = []
    data_sections = []      # (output name, object, input section, address, NOLOAD)
    data_symbols = {}       # defined data symbol -> expected address
    data_owner = {}         # defined data symbol -> object defining it
    unplaced_data = []
    unplaced_code = []
    for obj in objects:
        info = object_info(objdir / obj)
        roots = explicit_roots.get(obj)
        emitted_roots = set()
        placed_code = set()
        placements = {}     # input section -> set of implied start addresses
        for sym in info.symbols:
            if sym["st_shndx"] in ("SHN_UNDEF", "SHN_ABS", "SHN_COMMON"):
                continue
            kind = sym["st_info"]["type"]
            section = info.sections[sym["st_shndx"]]
            key = lookup(sym, obj)
            if kind == "STT_FUNC":
                if roots is not None and key is not None:
                    emitted_roots.update(root for root in roots if same_function_root(key, root))
                if roots is not None and not any(same_function_root(sym.name, root) for root in roots):
                    if key is not None:
                        scoped = f"{Path(obj).stem}:{sym.name}"
                        symbols[scoped] = symbols[key]
                        key = scoped
                if key is None:
                    if roots is not None:
                        continue
                    if config.get("skip_unmapped"):
                        skipped.append(section)
                        continue
                    sys.exit(f"{sym.name} ({obj}) has no address in the symbol file")
                defined[key] = (section, Path(obj).name)
                placed_code.add(section)
            elif kind == "STT_OBJECT":
                # A data section is placed so its defined variables land at
                # their symbol-file addresses; every variable must agree.
                # Unnamed local data (switch tables like CSWTCH.3, static
                # constants) needs no symbol entry; place its section with an
                # "@<file>:<section>" line instead.
                if key is None and (sym["st_info"]["bind"] == "STB_LOCAL" or gc_sections):
                    continue
                if key is None:
                    sys.exit(f"data {sym.name} ({obj}) has no address in the symbol file")
                if ":" not in key:
                    data_symbols[key] = symbols[key]
                    data_owner[key] = Path(obj).name
                placements.setdefault(section, set()).add(symbols[key] - sym["st_value"])
        # Sections without named variables (string literals, constant pools)
        # are placed by symbol-file entries of the form "@<file stem>:<section>".
        for section in info.sections:
            key = f"@{Path(obj).stem.split('__')[-1]}:{section}"
            if key in symbols and section not in placements:
                placements[section] = {symbols[key]}
        for section, starts in placements.items():
            if len(starts) != 1:
                sys.exit(f"{obj} {section}: variables imply different start addresses "
                         + ", ".join(f"{a:08x}" for a in sorted(starts)))
            output = f"{section}.{Path(obj).stem}"
            noload = section.startswith(".bss")
            data_sections.append((output, Path(obj).name, section, starts.pop(), noload))
        if gc_sections:
            unplaced_data.extend((Path(obj).name, section) for section in info.alloc_data_sections
                                 if section not in placements)
        if roots is not None:
            missing = set(roots) - emitted_roots
            if missing:
                sys.exit(f"{obj}: explicit roots lack binding or emission: {', '.join(sorted(missing))}")
            unplaced_code.extend((Path(obj).name, section) for section in info.alloc_code_sections
                                 if section not in placed_code)
    lines = ["SECTIONS {"]
    for name, (section, obj) in sorted(defined.items(), key=lambda kv: symbols[kv[0]]):
        # A file-scoped static gets its own output section name, since two
        # files may both have a static of that name.
        output = f"{section}..{name.split(':')[0]}" if ":" in name else section
        contents = f"*{obj}({section})"
        if gc_sections and keep_function(name, explicit_roots.get(obj), PROBE):
            contents = f"KEEP({contents})"
        lines.append(f"  {output} 0x{symbols[name]:08x} : {{ {contents} }}")
    for output, obj, section, address, noload in data_sections:
        kind = " (NOLOAD)" if noload else ""
        lines.append(f"  {output} 0x{address:08x}{kind} : {{ *{obj}({section}) }}")
    for index, (obj, section) in enumerate(unplaced_data):
        output = f".unmapped_data_{index}"
        lines.append(f"  {output} : {{ *{obj}({section}) }} "
                     f'ASSERT(SIZEOF({output}) == 0, "unmapped referenced data {obj}:{section}")')
    for index, (obj, section) in enumerate(unplaced_code):
        output = f".unmapped_code_{index}"
        lines.append(f"  {output} : {{ *{obj}({section}) }} "
                     f'ASSERT(SIZEOF({output}) == 0, "unmapped referenced code {obj}:{section}")')
    discard = " ".join(f"*({section})" for section in skipped)
    lines.append(f"  /DISCARD/ : {{ *(.comment) *(.note.GNU-stack) *(.ARM.attributes) {discard} }}")
    lines.append("}")
    # Placed data (strings, tables) is usually file-local in its defining TU,
    # yet stock code elsewhere loads the same address: provide the name too.
    # PROVIDE never overrides a global definition.
    lines += [f"PROVIDE({n} = 0x{a:08x});" for n, a in symbols.items()
              if n not in defined and not n.startswith("@") and ":" not in n]
    # A "<file stem>:<name>" entry also resolves that file's references to
    # <name>: stock gave each file its own static copy of some helpers, so one
    # name means a different address per file. Such references are renamed in
    # that object only (objcopy) and the new name is given the address.
    prelink = {}
    for obj in objects:
        stem = Path(obj).stem.split("__")[-1]
        renames = []
        for sym in object_info(objdir / obj).symbols:
            key = f"{stem}:{sym.name}"
            if sym["st_shndx"] == "SHN_UNDEF" and sym.name and key in symbols:
                renames.append(f"--redefine-sym {sym.name}={sym.name}..{stem}")
                lines.append(f"PROVIDE({sym.name}..{stem} = 0x{symbols[key]:08x});")
            elif (obj in explicit_roots and sym["st_info"]["type"] == "STT_FUNC"
                  and sym["st_shndx"] not in ("SHN_UNDEF", "SHN_ABS", "SHN_COMMON")
                  and not any(same_function_root(sym.name, root) for root in explicit_roots[obj])):
                renames.append(f"--redefine-sym {sym.name}={sym.name}..{Path(obj).stem}")
        if renames:
            prelink[obj] = f"{OBJCOPY} {' '.join(renames)} {obj}"
    (work / "unit.ld").write_text("\n".join(lines) + "\n")
    # Owners share one tree, so one area's half-finished file (a duplicate
    # definition, a call to a name with no address) must not stop everyone's
    # link: drop the objects ld blames, report them as failures and relink.
    while True:
        (work / "objects.txt").write_text("\n".join(objects) + "\n")
        # prelink.sh renames in place in a directory holding the objects
        # (tools/permuter.py relinks that way); link() does the same into
        # the native linker's working directory.
        (work / "prelink.sh").write_text("".join(f"{prelink[o]}\n" for o in objects if o in prelink))
        with timed("link"):
            ok, elf_bytes, errors = link(work, objdir, objects, prelink, gc_sections=gc_sections)
        if ok:
            break
        blamed = link_failures(errors, objects)
        if not blamed or len(blamed) == len(objects):
            sys.stderr.write(errors)
            sys.exit("link failed")
        for o, reason in blamed.items():
            print(f"LINK FAILED: {o[:-2].replace('__', '/')}.c ({reason}); relinking without it")
            COMPILE_FAILURES.append(f"{o[:-2]}.c")
        objects = [o for o in objects if o not in blamed]
        dropped = {Path(o).stem for o in blamed}
        lines = [l for l in lines if not any(f"*{d}.o(" in l for d in dropped)]
        (work / "unit.ld").write_text("\n".join(lines) + "\n")
        # A dropped object's functions and data fall back to their stock
        # addresses. Without these PROVIDEs every caller of a dropped file
        # failed with an undefined reference and was dropped in turn.
        for name, (section, obj) in defined.items():
            if obj in blamed and ":" not in name and not name.startswith("@"):
                lines.append(f"PROVIDE({name} = 0x{symbols[name]:08x});")
        for name, obj in list(data_owner.items()):
            if obj in blamed and name in data_symbols:
                lines.append(f"PROVIDE({name} = 0x{data_symbols.pop(name):08x});")
        (work / "unit.ld").write_text("\n".join(lines) + "\n")
        defined = {n: so for n, so in defined.items() if so[1] in objects}
    (work / "unit.elf").write_bytes(elf_bytes)
    if EXPORT_LINK_INPUTS:
        # Copy while the source build locks are held. A replay must not relink
        # mutable cache objects that another function probe can replace.
        inputs = work / "link-inputs"
        inputs.mkdir(exist_ok=True)
        paths = {}
        for obj in objects:
            original = objdir.parent / "prelink" / obj if obj in prelink else objdir / obj
            target = inputs / obj
            shutil.copyfile(original, target)
            paths[obj] = str(target.resolve())
        script = re.sub(r"\{ \*([^ (]+)\(",
                        lambda m: "{ " + json.dumps(paths[m[1]]) + "(", (work / "unit.ld").read_text())
        (work / "replay-link.ld").write_text(script)
        (work / "replay-objects.txt").write_text("".join(json.dumps(paths[o]) + "\n" for o in objects))
    for name, value in symbol_values(elf_bytes, data_symbols).items():
        if value != data_symbols[name]:
            sys.exit(f"{name} linked at {value:08x}, expected {data_symbols[name]:08x}")
    if EXPORT_LINK_INPUTS:
        # Capture the actual Ninja/GCC inputs while this build still holds its
        # directory locks. A function body alone omits file-level unions and
        # headers that can change the emitted code without editing that body.
        from decomp.tools import cdefs
        import hashlib
        dependency_paths = set()
        recipes = []
        environment = dict(os.environ, **CCACHE_ENV)
        for start in range(0, len(objects), 128):
            targets = ["obj/" + obj for obj in objects[start:start + 128]]
            deps = subprocess.run(["ninja", "-t", "deps", *targets], cwd=objdir.parent,
                                  capture_output=True, text=True, check=True, env=environment)
            dependency_paths.update((objdir.parent / line.strip()).resolve()
                                    for line in deps.stdout.splitlines() if line.startswith((" ", "\t")))
            commands = subprocess.run(["ninja", "-t", "commands", *targets], cwd=objdir.parent,
                                      capture_output=True, text=True, check=True, env=environment)
            recipes.extend(commands.stdout.splitlines())
        dependencies = []
        for path in sorted(dependency_paths):
            data = path.read_bytes()
            dependencies.append(dict(path=str(path), sha256=hashlib.sha256(data).hexdigest(),
                marker_digest=cdefs.source_digest(data.decode()) if path.suffix == ".c" else None))
        # --function compiles a reduced private C copy. Include its complete
        # original module as well, so a changed file-level declaration cannot
        # leave the marker fresh merely because the function body is unchanged.
        for source in sources:
            path = source.resolve()
            if path not in dependency_paths:
                data = path.read_bytes()
                dependencies.append(dict(path=str(path), sha256=hashlib.sha256(data).hexdigest(),
                                         marker_digest=cdefs.source_digest(data.decode())))
        (work / "build-receipt.json").write_text(json.dumps(dict(format=1,
            target=TARGET.identity(unit), elf_sha256=hashlib.sha256(elf_bytes).hexdigest(), dependencies=dependencies,
            commands=recipes, objects={obj:hashlib.sha256((inputs / obj).read_bytes()).hexdigest()
                                      for obj in objects}), indent=2) + "\n")
    return defined


def symbol_values(elf_bytes, names):
    """{name: st_value} from an ELF32/ELF64 little-endian .symtab, for wanted names,
    without another pyelftools pass over the linked unit."""
    if not names:
        return {}
    from decomp.tools.build_elf import Layout
    layout = Layout(elf_bytes)
    headers = [layout.header(elf_bytes, i) for i in range(layout.shnum)]
    found = {}
    for _, kind, _, _, offset, size, link, _, _, entsize in headers:
        if kind != 2:  # SHT_SYMTAB
            continue
        strings = headers[link][4]
        for name_offset, value, _, shndx in layout.symbols(elf_bytes, offset, size):
            if shndx == 0xfff1:
                # SHN_ABS: a PROVIDEd address, not where the data was placed.
                continue
            start = strings + name_offset
            name = elf_bytes[start:elf_bytes.index(b"\0", start)].decode()
            if name in names:
                found[name] = value
    return found


def disasm(code, address):
    import capstone
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN) if TARGET.architecture == "aarch64" else capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    out = []
    for offset in range(0, len(code) - 3, 4):
        insn = next(md.disasm(code[offset:offset + 4], address + offset), None)
        text = f"{insn.mnemonic} {insn.op_str}" if insn else ".word"
        out.append((code[offset:offset + 4].hex(), text))
    return out


def normalize(insn):
    """Instruction text with direct branch targets removed, for alignment."""
    _, text = insn
    mnemonic = text.split(" ", 1)[0]
    if re.match(r"^(b|bl|blx)(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?$", mnemonic) \
            and "#" in text:
        return mnemonic
    return text


def aligned(left, right):
    """Yield (ours, stock) pairs aligned on equal normalized instructions."""
    from fujimod.corpus import align_sequences
    a = [normalize(i) for i in left]
    b = [normalize(i) for i in right]
    for i, j in align_sequences(a, b):
        yield (left[i] if i is not None else None, right[j] if j is not None else None)


def extents(unit, stocks):
    """Map each symbol address to the next symbol address (end of its extent)."""
    ranges = [(base, base + len(data)) for base, data in stocks]
    symbols = BUILT_SYMBOLS.get((unit, str(DECOMP))) or read_symbols(unit)
    addresses = sorted({a for a in symbols.values()
                        if any(lo <= a < hi for lo, hi in ranges)})
    ends = {}
    for lo, hi in ranges:
        inside = [a for a in addresses if lo <= a < hi]
        ends.update(zip(inside, inside[1:] + [hi]))
    return ends


class DistanceCache:
    """Persistent aligned instruction distances keyed by target and both byte strings."""

    def __init__(self):
        import sqlite3
        from decomp.tools.build_toolchain import comparison_inputs
        implementation = hashlib.sha256()
        for source in [Path(__file__), *comparison_inputs(ROOT)]:
            with source.open("rb") as stream:
                implementation.update(hashlib.file_digest(stream, "sha256").digest())
        self.namespace = implementation.hexdigest() + ":"
        path = Path(os.environ.get("TMPDIR", "/tmp")) / "x70-compare-cache.sqlite"
        self.db = sqlite3.connect(path, timeout=60)
        try:
            self.db.execute("PRAGMA busy_timeout = 60000")
            self.db.execute("PRAGMA journal_mode=WAL")
        except sqlite3.Error:
            pass
        for attempt in range(10):
            try:
                self.db.execute("CREATE TABLE IF NOT EXISTS distance (key TEXT PRIMARY KEY, wrong INTEGER)")
                break
            except sqlite3.OperationalError:
                if attempt == 9:
                    raise
                import time
                time.sleep(0.05 * (attempt + 1))
        self.pending = {}

    def get(self, key):
        key = self.namespace + key
        if key in self.pending:
            return self.pending[key]
        row = self.db.execute("SELECT wrong FROM distance WHERE key = ?", (key,)).fetchone()
        return row[0] if row else None

    def put(self, key, wrong):
        self.pending[self.namespace + key] = wrong

    def flush(self):
        if self.pending:
            with self.db:
                self.db.executemany("INSERT OR REPLACE INTO distance VALUES (?, ?)", self.pending.items())
            self.pending = {}


_DISTANCE_CACHE = None


def distance_cache():
    global _DISTANCE_CACHE
    if _DISTANCE_CACHE is None:
        _DISTANCE_CACHE = DistanceCache()
    return _DISTANCE_CACHE


def compare(unit, work, diffs, verbose=True):
    config = UNITS[unit]
    verify_stock(TARGET, unit)
    stocks = [(base, (ROOT / path).read_bytes()) for base, path in config["binaries"]]
    images = {base: bytearray(data) for base, data in stocks}
    ends = extents(unit, stocks)
    elf = ELFFile(open(work / "unit.elf", "rb"))
    results = []
    unverified = set()
    for section in elf.iter_sections():
        if not section.name.startswith(".text.") or not section["sh_size"]:
            continue
        name = FunctionName.from_section(section.name)
        address = section["sh_addr"]
        ours = section.data()
        base, stock = next(((b, d) for b, d in stocks if b <= address < b + len(d)),
                           (None, None))
        if stock is None:
            sys.exit(f"{name} at {address:08x} is outside the unit's stock sections")
        image = images[base]
        offset = address - base
        theirs = stock[offset:ends.get(address, address + len(ours)) - base]
        evidence = TARGET.function_range(UnitId(unit), FirmwareAddress(address))
        if TARGET.requires_function_ranges and evidence is None:
            unverified.add(name)
            results.append((address, name, len(ours), False, None, 0))
            continue
        if evidence:
            theirs = stock[offset:offset + evidence.size]
        ok = ours == theirs if evidence else ours == theirs[:len(ours)]
        if ok:
            image[offset:offset + len(ours)] = ours
        show = name in diffs or name.c_name in diffs or (not ok and "all" in diffs)
        if ok and not show:
            results.append((address, name, len(ours), ok, 0, len(theirs)))
            continue
        if not show:
            # The distance depends only on our bytes and the stock extent:
            # reuse it across builds and owners instead of disassembling and
            # aligning ~12k NONMATCHING functions every time.
            key = f"{TARGET.cache_key(unit)}:{address:08x}:{hashlib.sha256(theirs).hexdigest()}:{hashlib.sha256(ours).hexdigest()}"
            wrong = distance_cache().get(key)
            if wrong is None:
                wrong = sum(a is None or b is None or a[0] != b[0]
                            for a, b in aligned(disasm(ours, address), disasm(theirs, address)))
                distance_cache().put(key, wrong)
            results.append((address, name, len(ours), ok, wrong, len(theirs)))
            continue
        left, right = disasm(ours, address), disasm(theirs, address)
        pairs = list(aligned(left, right))
        wrong = sum(a is None or b is None or a[0] != b[0] for a, b in pairs)
        if ok:
            wrong = 0
        results.append((address, name, len(ours), ok, wrong, len(theirs)))
        if name in diffs or name.c_name in diffs or (not ok and "all" in diffs):
            print(f"--- {name} @ {address:08x}: ours | stock (aligned)")
            for a, b in pairs:
                mark = "  " if a and b and a[0] == b[0] else "!="
                ta = f"{a[0]} {a[1]}" if a else ""
                tb = f"{b[0]} {b[1]}" if b else ""
                print(f"{mark} {ta:<46} {tb}")
    if _DISTANCE_CACHE is not None:
        _DISTANCE_CACHE.flush()
    marked = nonmatching(unit)
    failures = list(COMPILE_FAILURES)
    for section in elf.iter_sections():
        name = section.name
        if not section["sh_size"] or name.startswith((".text", ".bss")) or not section["sh_addr"]:
            continue
        if section["sh_type"] == "SHT_NOBITS":
            continue
        address = section["sh_addr"]
        base, stock = next(((b, d) for b, d in stocks if b <= address < b + len(d)), (None, None))
        if stock is None:
            continue
        ours = section.data()
        theirs = stock[address - base:address - base + len(ours)]
        if ours == theirs:
            if verbose:
                print(f"DATA  {address:08x} {len(ours):5d} {name} matches stock")
        else:
            first = next(i for i in range(len(ours)) if ours[i] != theirs[i])
            print(f"DATA  {address:08x} {len(ours):5d} {name} DIFFERS at +0x{first:x}: "
                  f"{ours[first:first + 16].hex()} vs {theirs[first:first + 16].hex()}")
            failures.append(name)
    for address, name, size, ok, wrong, extent in sorted(results):
        if name in unverified:
            tag, detail = FunctionMatch.UNVERIFIED, "  (unverified-boundary)"
            failures.append(name)
        elif ok and name in marked:
            tag, detail = FunctionMatch.NOW_MATCHING, "  (matches: remove its NONMATCHING comment)"
            failures.append(name)
        elif ok:
            tag = FunctionMatch.OK
            detail = f"  (+{extent - size} stock bytes follow before next symbol)" \
                if extent > size else ""
        elif name in marked:
            tag, detail = FunctionMatch.NONMATCHING, f"  ({wrong} instructions differ: {marked[name]})"
        else:
            tag, detail = FunctionMatch.DIFFERENT, f"  ({wrong} instructions differ)"
            failures.append(name)
        if verbose or tag in (FunctionMatch.DIFFERENT, FunctionMatch.NOW_MATCHING, FunctionMatch.UNVERIFIED):
            print(f"{tag:<5} {address:08x} {size:5d} {name}{detail}")
        elif tag == FunctionMatch.NONMATCHING:
            HIDDEN_REPORT_LINES.append(f"{tag:<5} {address:08x} {size:5d} {name}{detail}")
    record_distances(unit, [row for row in results if row[1] not in unverified], marked)
    matched = sum(r[2] for r in results if r[3])
    print(f"{sum(r[3] for r in results)}/{len(results)} functions match "
          f"({sum(1 for r in results if not r[3] and r[1] in marked and r[1] not in unverified)} marked "
          f"NONMATCHING), {matched} bytes; image "
          f"{'== stock' if all(images[b] == d for b, d in stocks) else '!= stock'} (sha256 "
          f"{', '.join(hashlib.sha256(images[b]).hexdigest()[:16] for b, _ in stocks)})")
    if not verbose:
        print("(OK, NONM and matching DATA lines hidden; use --file or --verbose to list them)")
    if failures:
        print("FAILED: " + ", ".join(failures))
    return not failures


DISTANCES = Path(os.environ.get("TMPDIR", "/tmp")) / "x70-distances.json"


def record_distances(unit, results, marked):
    """Merge this build's per-function results into a shared cache, so
    tools/rank.py can order NONMATCHING work by measured distance without a
    build of its own. Only builds of the shared worktree count: a sandbox
    (research/ is a symlink there) holds experiments, not the tree's state."""
    if (ROOT / "research").is_symlink():
        return
    import fcntl
    import json
    import time
    now = int(time.time())
    path = DISTANCES if TARGET.firmware_id == FirmwareId("x70-110") else DISTANCES.with_name(f"{TARGET.firmware_id}-distances.json")
    with open(path.with_suffix(".lock"), "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            table = json.loads(path.read_text())
        except (OSError, ValueError):
            table = {}
        identities = table.setdefault("_targets", {})
        identity = TARGET.identity(unit)
        if identities.get(unit) != identity:
            table[unit] = {}
        identities[unit] = identity
        cell = table.setdefault(unit, {})
        for address, name, size, ok, wrong, extent in results:
            cell[f"{address:08x}"] = [name, extent, wrong, bool(ok), name in marked, now]
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(table))
        tmp.replace(path)


def main():
    global STARTED, EXPORT_LINK_INPUTS
    import time
    STARTED = time.monotonic()
    for old in ("X70_DECOMP_OBJCACHE", "X70_DECOMP_OBJCACHE_FORCE", "X70_MAX_BUILDS"):
        if old in os.environ:
            sys.stderr.write(f"build.py: {old} no longer has any effect (ninja and ccache, "
                             "docs/areas/build-system.md); drop it from your commands and notes\n")
    parser = argparse.ArgumentParser()
    parser.add_argument("unit", help="build unit from the selected firmware target")
    parser.add_argument("--firmware", default="x70-110", help="registered firmware target (default: x70-110)")
    parser.add_argument("--function-ranges", type=Path, help="hash-checked complete function boundaries for matching verdicts")
    parser.add_argument("--diff", action="append", default=[],
                        help="function name to show side by side, or 'all'")
    parser.add_argument("--keep", type=Path, help="keep build files here")
    parser.add_argument("--export-link-inputs", action="store_true",
                        help="with --keep: preserve immutable objects and linker inputs for diagnostic relinking")
    parser.add_argument("--cc", help="native compiler release (e.g. 4.4.7) or executable path")
    parser.add_argument("--extra-flags", default="", help="flags appended for every file")
    parser.add_argument("--function", action="append", default=[],
                        help="with --file: compile only this function (repeatable) and the static helpers it reaches; a fast probe while iterating, confirm with a plain --file build before committing")
    parser.add_argument("--file", action="append", default=[],
                        help="build and score only this source file (repeatable)")
    parser.add_argument("--files-from", action="append", type=Path, default=[],
                        help="read selected source paths from a file, one path per line (repeatable)")
    parser.add_argument("--candidates", type=Path,
                        help="with one --file and --function: compile alternative definitions separated by //-- in one parallel Ninja run")
    parser.add_argument("--verbose", action="store_true",
                        help="list every function and data section (default with --file)")
    parser.add_argument("--area", help="full app build with only this area overlaid on HEAD (HEAD: no overlay, the shared integration build)")
    args = parser.parse_args()
    for selection in args.files_from:
        try:
            args.file.extend(line for line in selection.read_text().splitlines() if line)
        except (OSError, UnicodeError) as error:
            parser.error(str(error))
    if args.files_from and not args.file:
        parser.error("source selection files contain no paths")
    try:
        configure_target(args.firmware)
        TARGET.unit(args.unit)
        args.cc = args.cc or CC
        if args.function_ranges:
            configure_function_ranges(args.function_ranges)
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.error(str(error))
    if args.export_link_inputs and not args.keep:
        parser.error("--export-link-inputs requires --keep")
    EXPORT_LINK_INPUTS = args.export_link_inputs
    if args.function:
        if not args.file:
            parser.error("--function needs --file (the source that defines it)")
        PROBE.update(args.function)
    if args.area and args.unit != "app":
        parser.error("--area is only valid for app")
    if args.area and TARGET.firmware_id != FirmwareId("x70-110"):
        parser.error("--area snapshots are only available for x70-110")
    if args.area and args.file:
        parser.error("--area builds the full app; use --file without --area for individual sources")
    if args.candidates:
        if len(args.file) != 1 or len(args.function) != 1:
            parser.error("--candidates needs exactly one --file and one --function")
        from decomp.tools import build_candidates
        build_candidates.launch(args, STARTED)
    if use_graph() and not EXPORT_LINK_INPUTS:
        from decomp.tools import build_graph
        with area_tree(args.area) if args.area else nullcontext():
            build_graph.launch(args, STARTED)
    # A whole-unit build lists only problems: thousands of OK lines would
    # fill every owner's context before each commit.
    verbose = args.verbose or bool(args.file) or bool(args.diff)
    # Only full builds of the shared checkout describe its health. Private
    # draft/variant/rename copies and --area/--file checks cannot replace it.
    repository = repository_root(required=False)
    full = (repository is not None and DECOMP.resolve() == (repository / "decomp").resolve()
            and not args.file and not args.area)
    HIDDEN_REPORT_LINES.clear()
    recording = record_result(repository, args.unit,
                              dict(cc=args.cc, extra_flags=args.extra_flags,
                                   toolchain=TOOLCHAIN, target=TARGET.identity(args.unit)),
                              HIDDEN_REPORT_LINES) if full else nullcontext({})
    # CPU slots before any build directory lock: a slot holder can wait for a
    # build directory, so a directory holder never waits for slots.
    with (cpu.slots(JOBS, label="build jobs"), recording as status,
          area_tree(args.area) if args.area else nullcontext()):
        if args.keep:
            args.keep.mkdir(parents=True, exist_ok=True)
            work = args.keep.resolve()
            build(args.unit, work, args.cc, args.extra_flags, args.file)
            with timed("compare"):
                ok = compare(args.unit, work, set(args.diff), verbose)
        else:
            with tempfile.TemporaryDirectory() as tmp:
                build(args.unit, Path(tmp), args.cc, args.extra_flags, args.file)
                with timed("compare"):
                    ok = compare(args.unit, Path(tmp), set(args.diff), verbose)
        status["returncode"] = 0 if ok else 1
    import time
    total = time.monotonic() - STARTED
    parts = [f"{k} {v:.1f}s" if isinstance(v, float) else v for k, v in TIMES.items()]
    sys.stderr.write(f"build time {total:.1f}s ({TOOLCHAIN}): " + "; ".join(parts) + "\n")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    # The helpers import this module by name and must see the target, function
    # ranges and options main() sets here, not a second copy of the module.
    sys.modules["decomp.tools.build"] = sys.modules[__name__]
    main()
