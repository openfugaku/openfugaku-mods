"""Cheap metadata validation for graph reuse and unchanged --file reports."""
import hashlib
import json
import os
from pathlib import Path
from time import time_ns


def metadata(path):
    st = os.stat(path)
    return [st.st_size, st.st_mtime_ns, st.st_ctime_ns]


_DIGESTS = {}


def digest(path, st=None):
    """SHA-256 of a file's content, reused while this process sees the same file.

    Filesystems can give two writes the same change time even when stat exposes
    nanoseconds, so a digest recorded in the current second is hashed again.
    """
    st = os.stat(path) if st is None else st
    stats = (st.st_size, st.st_mtime_ns, st.st_ctime_ns)
    scan_second_ns = time_ns() // 1_000_000_000 * 1_000_000_000
    cached = _DIGESTS.get(os.fspath(path))
    if cached is not None and cached[0] == stats and st.st_ctime_ns < scan_second_ns:
        return cached[1]
    with open(path, "rb") as file:
        value = hashlib.file_digest(file, "sha256").hexdigest()
    _DIGESTS[os.fspath(path)] = (stats, value)
    return value


def signature(path, st=None):
    """A file's content identity: its size and SHA-256, not its timestamps.

    A build root inside the checkout is compared with another checkout's, so a
    recorded stat must not name a time either working tree happened to keep.
    """
    st = os.stat(path) if st is None else st
    return [st.st_size, digest(path, st)]


def index_directory(unit):
    from decomp.tools import build
    from decomp.tools.ninja_graph import relocated_text
    # Declarations are source facts, independent of curated byte extents and
    # transfer root ownership. Their graph config still carries the complete
    # current target, and build/probe verdicts retain its full cache identity.
    target = dict(build.TARGET.identity(unit))
    target.pop('function_ranges')
    target.pop('explicit_function_roots')
    checkout = build.ROOT.resolve()
    source = build.DECOMP.resolve()
    # A build root inside the checkout is already one source view, so its
    # index name must not hash the checkout's machine path.
    inside = source.is_relative_to(checkout) and build.build_root().is_relative_to(checkout)
    identity = [source.relative_to(checkout).as_posix() if inside else str(source), target]
    described = json.dumps(identity)
    if inside:
        described = relocated_text(described, checkout)
    token = hashlib.sha256(described.encode()).hexdigest()[:16]
    return build.build_root() / "indexes" / (unit + "-" + token)


def inventory(unit):
    """Stat inputs without constructing Path objects or parsing source text.

    C declarations anywhere in the unit can affect a selected file's API.
    ctime catches same-size edits with restored mtimes. New header names are
    included, since they can shadow a header already in a Ninja depfile.
    """
    from decomp.tools import build
    from decomp.tools.build_gc import directory_lock
    index_root = index_directory(unit)
    with directory_lock(index_root, name=".metadata-lock"):
        return _inventory(unit)


def _inventory(unit):
    from decomp.tools import build
    tree = str(build.DECOMP)
    config = build.UNITS[unit]
    entries, shape, tools = {}, [], {}
    def record(path, relative, st):
        entries[relative] = signature(path, st)

    def walk(directory, suffixes):
        try:
            children = sorted(os.scandir(directory), key=lambda entry: entry.name)
        except FileNotFoundError:
            return
        for entry in children:
            if entry.is_dir(follow_symlinks=False):
                walk(entry.path, suffixes)
            elif entry.name.endswith(suffixes):
                try:
                    # scandir keeps the supplied tree prefix; avoid two
                    # abspath calls and a component comparison per input.
                    relative = entry.path[len(tree) + 1:].replace("\\", "/")
                    st = entry.stat()
                    record(entry.path, relative, st)
                    shape.append(relative)
                except FileNotFoundError:
                    pass  # Concurrent deletion is represented by the next scan.

    walk(os.path.join(tree, config["sources"]), (".c", ".h", ".inc", ".def"))
    walk(os.path.join(tree, "include"), (".h", ".inc", ".def"))
    symbols = os.path.join(tree, config["symbols"])
    if os.path.isdir(symbols):
        walk(symbols, (".txt",))
    else:
        record(symbols, config["symbols"], os.stat(symbols))
        shape.append(config["symbols"])

    helpers = ("build.py", "build_graph.py", "build_io.py", "declaration_source.py",
               "ninja_graph.py", "ninja_audit.py", "build_step.py", "build_index.py", "build_deps.py",
               "build_candidates.py", "build_probes.py", "build_probe_cache.py", "build_gc.py", "input_metadata.py", "build_runtime.py", "build_scratch.py", "build_target.py",
               "headers.py", "cdefs.py", "rename.py", "build_elf.py", "build_toolchain.py", "build_cpu.py")
    for path in (build.DECOMP_TOOLS / name for name in helpers):
        tools[str(path)] = signature(path)
    from decomp.tools.build_toolchain import comparison_inputs
    for path in comparison_inputs(build.ROOT):
        tools[str(path)] = signature(path)
    if build.FUNCTION_RANGES_PATH:
        path = str(build.FUNCTION_RANGES_PATH)
        tools[path] = signature(path)
    for path in sorted({Path(build.CC), Path(build.LD), Path(build.OBJCOPY),
                        *build.NATIVE_ROOT.glob("gcc-*/bin/arm-linux-gnueabi-gcc")}):
        # The declaration index also serves card builds that use a different
        # compiler. Matching builds check their own tools before compiling.
        try:
            tools[str(path)] = signature(path)
        except FileNotFoundError:
            continue
    for stock in build.TARGET.unit(unit).stock:
        path = str(stock.path)
        st = os.stat(path)
        value = signature(path, st)
        if st.st_size != stock.size or value[1] != stock.sha256:
            raise ValueError(f"{build.TARGET.firmware_id}/{stock.unit_id}/{stock.section}: stock differs from registry manifest: {path}")
        tools[path] = value
    # Duplicate symbol names are resolved against the committed definitions.
    # Follow the live ref without invoking Git on the no-op path.
    repo = build.ROOT
    if not (repo / ".git").exists():
        repo = build.NATIVE_ROOT.parents[1]
    head = build.SYMBOL_HEAD or build._git_head_fast(repo)
    shape_token = hashlib.sha256(json.dumps(shape).encode()).hexdigest()
    stamp = hashlib.sha256(json.dumps([build.TARGET.identity(unit), entries, tools, head], separators=(",", ":")).encode()).hexdigest()
    return dict(stamp=stamp, shape=shape_token, entries=entries, tools=tools)


def directory(unit, sources):
    """A single-file graph has one identity, independent of probe/options."""
    from decomp.tools import build
    selection = str(sources[0].resolve().relative_to(build.DECOMP.resolve())) if len(sources) == 1 else "unit"
    key = json.dumps(["native-file-v4", str(build.DECOMP.resolve()), build.TARGET.cache_key(unit), unit, selection])
    return build.build_root() / (unit + "-file-" + hashlib.sha256(key.encode()).hexdigest()[:16])


def request(unit, sources, selection, cc, extra, diffs, probe, candidate=None):
    from decomp.tools import build
    result = dict(unit=unit, target=build.TARGET.identity(unit), tree=str(build.DECOMP), sources=[str(s) for s in sources],
                  selection=selection, cc=cc, extra=extra, diffs=sorted(diffs),
                  probe=sorted(probe), candidate=candidate, symbol_head=build.SYMBOL_HEAD,
                  compiler_identity=signature(cc))
    result["explicit_function_roots"] = {
        source: list(roots) for source, roots in build.UNITS[unit].get("explicit_function_roots", {}).items()}
    return result


def output_metadata(root):
    """Validate the report and compiler outputs a fast return relies on."""
    names = ["config.json", "sources.json", "diffs.json", "build.ninja", "report.json",
             "report.verbose", "report.brief", "report.stderr", "unit.elf", "symbols.sqlite",
             "declarations.sqlite", "state.json"]
    for subdirectory in ("obj", "meta", "prelink", "linked", "compare", "parameters", "generated/apis", "probe"):
        for parent, _, files in os.walk(root / subdirectory):
            names.extend(os.path.relpath(os.path.join(parent, name), root) for name in files)
    # Published SQLite versions are immutable hard links. Another graph
    # linking the same inode changes its ctime without changing our bytes.
    result = {}
    for name in names:
        st = os.stat(root / name)
        result[name] = [st.st_size, st.st_mtime_ns, st.st_ino]
    return result


def save_noop(opts, runtime):
    if not runtime.get("input_stamp") or len(opts["sources"]) != 1:
        return
    root = Path(opts["build_dir"])
    value = dict(request=opts["request"], input_stamp=runtime["input_stamp"],
                 outputs=output_metadata(root), keep=runtime.get("keep"),
                 index_root=str(Path(opts["shared_symbol_index"]).parent))
    if runtime.get("keep"):
        work = Path(runtime["keep"])
        value["keep_outputs"] = {name: metadata(work / name) for name in
                                 ("unit.elf", "unit.ld", "objects.txt", "prelink.sh", "cache-stats.json", "build-target.json")}
    from decomp.tools import build
    build.write_if_changed(root / "noop.json", json.dumps(value, separators=(",", ":")))


def no_op(root, invocation, inputs, keep):
    """Return a still-valid report, or None. The caller holds the root lock."""
    try:
        cache = json.loads((root / "noop.json").read_text())
        if cache["request"] != invocation or cache["input_stamp"] != inputs["stamp"]:
            return None
        if keep and cache["keep"] != str(keep.resolve()):
            return None
        if keep:
            retained = cache.get("keep_outputs")
            if not retained or any(metadata(keep / name) != before for name, before in retained.items()):
                return None
        for name, before in cache["outputs"].items():
            st = os.stat(root / name)
            if [st.st_size, st.st_mtime_ns, st.st_ino] != before:
                return None
        index = Path(cache["index_root"])
        # Touch use, rather than rewriting manifests/reports on every call.
        os.utime(index / ".lock", None)
        return json.loads((root / "report.json").read_text())
    except (OSError, ValueError, KeyError):
        return None
