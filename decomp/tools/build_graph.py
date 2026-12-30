"""Configure the matching build, then replace the CLI frontend with Ninja.

One shared input graph per tree/unit maintains declarations and symbols.
Each selection has a small compile/link/compare graph. The shared graph exits
before compilation, so a waiting --file build retains only its small Ninja
graph and compiler processes. Tools importing build.py can run the same graph
without exec and inspect the retained ELF/metadata.
"""
import fcntl
import hashlib
import json
import os
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

# Ensure decomp/tools is on sys.path when invoked directly by child processes

from decomp.tools import build_toolchain
from decomp.tools import build_progress
from decomp.tools.build_io import symlink
from decomp.tools.mod_source_files import record_directory
from decomp.tools.ninja_graph import Graph, PYTHON, relocated_path


def quote(value):
    s = str(value)
    if sys.platform == "win32":
        s = s.replace("\\", "/")
    return shlex.quote(s)


def select(unit, only):
    from decomp.tools import build
    tree = build.DECOMP / build.UNITS[unit]["sources"]
    if not only:
        from decomp.tools import headers
        # Match Path.rglob's component ordering ("area/" precedes "area-b/")
        # rather than the scandir helper's ordering of whole path strings.
        return sorted(Path(p) for p, *_ in headers._walk_sources(tree)), None
    roots = sorted({Path(p).resolve() for p in only})
    found = set()
    for root in roots:
        try:
            path = tree / root.relative_to(tree.resolve())
        except ValueError:
            continue
        if path.is_dir():
            found.update(path.rglob("*.c"))
        elif path.suffix == ".c" and path.exists():
            found.add(path)
    return sorted(found), [str(r) for r in roots]


def source_links(root, tree, unit, sources, probe):
    from decomp.tools import build
    build.guard_input_write(root, root / "src")
    top = build.UNITS[unit]["sources"].split("/")[0]
    symlink(tree / "include", root / "src/include", tree=build.DECOMP)
    symlink(root / "generated", root / "src/generated", tree=build.DECOMP)
    target = root / "src" / top
    if not probe:
        symlink(tree / top, target, tree=build.DECOMP)
        return
    # Preserve canonical src/... names for __FILE__, while linking only the
    # headers reachable from these sources instead of every area/C sibling.
    if target.is_symlink():
        target.unlink()
    selected = set(sources)
    paths = {tree / Path(p).relative_to(tree.resolve()) for p in build.header_closure(unit, sources, root / "generated")}
    paths.update(selected)
    expected = set()
    for path in paths:
        relative = path.relative_to(tree)
        alias = root / "src" / relative
        parent = root / "src"
        for part in relative.parts[:-1]:
            parent = parent / part
            if parent.is_symlink():
                parent.unlink()
            parent.mkdir(exist_ok=True)
        expected.add(str(alias))
        symlink(root / "probe" / relative if path in selected else path, alias, tree=build.DECOMP)
    for parent, directories, files in os.walk(target, topdown=False):
        for name in files + [name for name in directories if Path(parent, name).is_symlink()]:
            alias = Path(parent, name)
            if str(alias) not in expected:
                alias.unlink()
        try:
            Path(parent).rmdir()
        except OSError:
            pass


def recover_inputs(directory, unit, sources, index_root, defaults, inputs=None):
    """Preserve mtime restoration and include-shadow handling using stats only."""
    from decomp.tools import build
    source_root = build.DECOMP / build.UNITS[unit]["sources"]
    stems = {source: source.relative_to(source_root).with_suffix("").as_posix().replace("/", "__") for source in sources}
    try:
        previous = json.loads((directory / "state.json").read_text())
    except (OSError, ValueError):
        previous = None
    selected = {s.relative_to(build.DECOMP).as_posix() for s in sources}
    closure = build.header_closure(unit, sources, directory / "generated")
    reached = {Path(path).relative_to(build.DECOMP.resolve()).as_posix() for path in closure}
    signatures = ({p: value for p, value in inputs["entries"].items()
                   if p.endswith((".h", ".inc", ".def")) or p in selected or p in reached} if inputs else None)
    signatures, shadow = build.changed_behind_ninja(directory, unit, sources, previous,
                                                   [stems[s] + ".o" for s in sources], signatures=signatures)
    if previous and "files" in previous:
        changed = {rel for rel, now in signatures.items() if rel in previous["files"]
                   and now != previous["files"][rel]}
        headers_changed = shadow or any(p not in selected for p in changed)
        from decomp.tools.build_gc import directory_lock
        with directory_lock(index_root) as lock:
            for source in sources:
                relative = source.relative_to(build.DECOMP)
                if str(relative) in changed:
                    (index_root / "declarations" / (stems[source] + ".json")).unlink(missing_ok=True)
                    defaults[source].unlink(missing_ok=True)
                    (directory / "probe" / relative).unlink(missing_ok=True)
                if headers_changed or str(relative) in changed:
                    (directory / "generated/apis" / stems[source] / "api.h").unlink(missing_ok=True)
    build.write_if_changed(directory / "inputs.json", json.dumps(signatures))
    return shadow


INDEX_PATH_KEYS = ("tree", "root", "function_ranges", "symbol_index", "declaration_index",
                   "declaration_manifest", "function_index", "definition_manifest", "global_headers")
INDEX_PATH_LISTS = ("symbol_files", "step_modules")


def relative_paths(common, index_root):
    """Spell an index configuration's paths from its own directory.

    An action in another root reads the configuration and must not resolve a
    path back to the checkout it was written in."""
    index_root = Path(index_root)
    # The configuration records the checkout it was written in. Reading it here
    # keeps this module out of the build frontend's import closure.
    recorded = common.get("root")
    if not isinstance(recorded, str) or not Path(recorded).is_absolute():
        return dict(common)
    checkout = Path(recorded).resolve()
    if not index_root.is_relative_to(checkout):
        return dict(common)

    def spell(value):
        path = Path(value)
        if not path.is_absolute():
            return value
        if not path.is_relative_to(checkout):
            return value
        return os.path.relpath(path, index_root)

    spelled = dict(common)
    for key in INDEX_PATH_KEYS:
        if isinstance(common.get(key), str):
            spelled[key] = spell(common[key])
    for key in INDEX_PATH_LISTS:
        if isinstance(common.get(key), list):
            spelled[key] = [spell(value) for value in common[key]]
    if isinstance(common.get("graph_tools"), dict):
        spelled["graph_tools"] = {spell(path): value for path, value in common["graph_tools"].items()}
    return spelled


def resolved_paths(common, index_root):
    """Read an index configuration with every path resolved against its directory."""
    index_root = Path(index_root)

    def resolve(value):
        # The exact spelling relative_paths() was given: callers compare these
        # paths and look for files under them.
        return os.path.normpath(index_root / value)

    resolved = dict(common)
    for key in INDEX_PATH_KEYS:
        if isinstance(common.get(key), str):
            resolved[key] = resolve(common[key])
    for key in INDEX_PATH_LISTS:
        if isinstance(common.get(key), list):
            resolved[key] = [resolve(value) for value in common[key]]
    if isinstance(common.get("graph_tools"), dict):
        resolved["graph_tools"] = {resolve(path): value for path, value in common["graph_tools"].items()}
    return resolved


def shared_inputs(unit, sources, inputs, helpers):
    """Rewrite the shared graph only when its membership or tools change."""
    from decomp.tools import build
    from decomp.tools.input_metadata import index_directory
    from decomp.tools.build_gc import directory_lock
    tree = build.DECOMP
    config = build.UNITS[unit]
    source_root = tree / config["sources"]
    index_root = index_directory(unit)
    index_config = index_root / "config.json"
    # Ninja runs this graph from the index directory. An index directory inside
    # the checkout keeps the same place in every checkout, so every path the
    # graph names is spelled from there; a build root outside the checkout
    # keeps absolute spellings.
    relative = index_root.is_relative_to(Path(build.ROOT).resolve())

    def spelled(path):
        path = Path(path)
        if not relative or not path.is_absolute():
            return path
        return Path(os.path.relpath(path, index_root))

    step = f"{quote(spelled(PYTHON))} {quote(spelled(build.DECOMP_TOOLS / 'build_step.py'))}"
    with directory_lock(index_root):
        try:
            common = resolved_paths(json.loads(index_config.read_text()), index_root)
        except (OSError, ValueError):
            common = {}
        # Build garbage collection may remove a shared manifest while the
        # graph that names it survives. Rebuild the graph rather than leaving
        # Ninja with an input that no rule can produce.
        shared_missing = any(not Path(common[key]).is_file() for key in
                             ("declaration_manifest", "definition_manifest")
                             if common.get(key))
        # Every edge also names the repository modules its step imports. A
        # deleted module would leave Ninja with an input no rule produces.
        step_missing = any(not os.path.isfile(path) for path in common.get("step_modules", ()))
        if (common.get("input_shape") != inputs["shape"] or common.get("graph_tools") != inputs["tools"]
                or common.get("symbol_head") != build.SYMBOL_HEAD or common.get("target") != build.TARGET.identity(unit)
                or "api_areas" not in common or "step_modules" not in common
                or not (index_root / "build.ninja").exists() or shared_missing or step_missing):
            symbol_path = tree / config["symbols"]
            symbol_files = sorted(symbol_path.glob("*.txt")) if symbol_path.is_dir() else [symbol_path]
            common = dict(tree=str(tree), root=str(build.ROOT), unit=unit, firmware=build.TARGET.firmware_id,
                          target=build.TARGET.identity(unit), symbol_head=build.SYMBOL_HEAD,
                          function_ranges=str(build.FUNCTION_RANGES_PATH) if build.FUNCTION_RANGES_PATH else None,
                          symbol_files=[str(p) for p in symbol_files], symbol_index=str(index_root / "symbols.sqlite"),
                          declaration_index=str(index_root / "declarations.sqlite"),
                          declaration_manifest=str(index_root / "declarations.json"),
                          function_index=str(index_root / "functions.sqlite"),
                          definition_manifest=str(index_root / "definitions.json"),
                          global_headers=str(index_root / "generated"), input_shape=inputs["shape"], graph_tools=inputs["tools"])
            graph = Graph(command_directory=index_root)
            builddir = os.path.relpath(index_root, build.ROOT) if relative else str(index_root)
            graph.lines.insert(2, "builddir = " + builddir)
            graph.rule("declarations", step + " declaration-batch " + quote(spelled(index_config)) + " $manifest")
            graph.rule("api_index", step + " api-index " + quote(spelled(index_config)) + " $out")
            graph.rule("symbols", step + " symbols " + quote(spelled(index_config)) + " $out")
            graph.rule("functions", step + " functions " + quote(spelled(index_config)) + " $out")
            fragments, definitions, groups = [], [], {}
            for relative in inputs["entries"]:
                if not relative.startswith(config["sources"] + "/") or not relative.endswith(".c"):
                    continue
                path = tree / relative
                rel = path.relative_to(source_root)
                stem = rel.with_suffix("").as_posix().replace("/", "__")
                declaration = index_root / "declarations" / (stem + ".json")
                default = index_root / "defaults" / (stem + ".json")
                definition = index_root / "definitions" / (stem + ".json")
                area = rel.parts[0] if len(rel.parts) > 1 else "lead"
                # The action reads these from the index directory, so its
                # manifests name them the same way its graph does.
                fragments.append((str(spelled(declaration)), area))
                definitions.append((str(spelled(definition)), relative))
                graph.edge([spelled(path)], "phony")
                groups.setdefault(rel.parent.as_posix().replace("/", "__"), []).append(
                    [str(spelled(path)), str(spelled(declaration)), str(spelled(default)), str(spelled(definition))])
            for area, members in sorted(groups.items()):
                manifest = index_root / "groups" / (area + ".json")
                build.write_if_changed(manifest, json.dumps(members))
                declaration_helpers = helpers + [build.DECOMP_TOOLS / name for name in (
                    "build_cpu.py", "build_io.py", "build_target.py", "cdefs.py", "declaration_source.py")]
                graph.edge([spelled(output) for member in members for output in member[1:]], "declarations",
                           [spelled(member[0]) for member in members],
                           implicit=[*map(spelled, declaration_helpers), spelled(manifest)],
                           variables=dict(manifest=quote(spelled(manifest))))
            common["api_areas"] = sorted({area for _, area in fragments})
            from decomp.tools import ninja_python_inputs
            common["step_modules"] = list(ninja_python_inputs.command_inputs(step, directory=index_root, absolute=True))
            generated = Path(common["global_headers"])
            graph.edge([spelled(common["declaration_index"])], "api_index",
                       [spelled(index_config), spelled(common["declaration_manifest"]),
                        *[spelled(p) for p, _ in fragments]],
                       implicit=[*map(spelled, helpers), spelled(build.DECOMP_TOOLS / "headers.py")],
                       implicit_outputs=[spelled(generated / "api.h"),
                                         *(spelled(generated / "api" / f"{area}.h")
                                           for area in common["api_areas"])])
            graph.edge([spelled(common["symbol_index"])], "symbols",
                       [spelled(index_config), *map(spelled, symbol_files)],
                       implicit=[*map(spelled, helpers), spelled(build.DECOMP_TOOLS / "build.py")])
            graph.edge([spelled(common["function_index"])], "functions",
                       [spelled(index_config), spelled(common["definition_manifest"]),
                        spelled(common["symbol_index"]), *[spelled(p) for p, _ in definitions]],
                       implicit=list(map(spelled, helpers)))
            graph.lines.append("default " + " ".join(
                build.ninja_escape(str(spelled(common[p])), True)
                for p in ("declaration_index", "symbol_index", "function_index")))
            build.write_if_changed(index_config, json.dumps(relative_paths(common, index_root), sort_keys=True))
            build.write_if_changed(Path(common["declaration_manifest"]), json.dumps(fragments))
            build.write_if_changed(Path(common["definition_manifest"]), json.dumps(definitions))
            build.write_if_changed(index_root / "build.ninja", graph.text())
        state_path = index_root / "inputs.json"
        try:
            previous = json.loads(state_path.read_text())
        except (OSError, ValueError):
            previous = {}
        old = previous.get("files", {})
        for relative, now in inputs["entries"].items():
            if relative.endswith(".c") and relative in old and now != old[relative]:
                stem = relative[len(config["sources"]) + 1:-2].replace("/", "__").replace("\\", "__")
                (index_root / "declarations" / (stem + ".json")).unlink(missing_ok=True)
                (index_root / "defaults" / (stem + ".json")).unlink(missing_ok=True)
        if old != inputs["entries"]:
            build.write_if_changed(state_path, json.dumps(dict(files=inputs["entries"])))
    defaults = {path: index_root / "defaults" / (path.relative_to(source_root).with_suffix("").as_posix().replace("/", "__") + ".json") for path in sources}
    return dict(index_root=index_root, common=common, defaults=defaults)


def configure(unit, only=(), cc=None, extra="", diffs=(), probe=(), candidate=None, shared=None, directory=None, inputs=None, held=False):
    from decomp.tools import build
    from decomp.tools import input_metadata
    from decomp.tools.build_gc import directory_lock
    started = time.monotonic()
    tree = build.DECOMP
    config = build.UNITS[unit]
    build.activate_unit(unit)
    cc = build.tool_path(cc or build.CC)
    build.require_toolchain()
    sources, selection = select(unit, only)
    if not sources:
        raise SystemExit(f"no matching sources in {config['sources']}")
    ninja = shutil.which("ninja", path=build.CCACHE_ENV["PATH"])
    ccache = shutil.which("ccache", path=build.CCACHE_ENV["PATH"])
    if not ninja or not ccache:
        raise SystemExit("host ninja and ccache are required (docs/areas/build-system.md)")
    try:
        inputs = inputs or input_metadata.inventory(unit)
        compiler = input_metadata.metadata(cc)
    except FileNotFoundError as error:
        raise SystemExit(f"native build input is missing ({error.filename}); run {build.TOOLCHAIN_SETUP} if the prefix is incomplete") from error
    directory = Path(directory) if directory else input_metadata.directory(unit, sources)
    build.collect_garbage(build.build_root())
    if not held:
        build.LOCKS.append(directory_lock(directory, "waiting for another build of the same sources"))
    source_root = tree / config["sources"]
    helpers = [build.DECOMP_TOOLS / p for p in ("build_step.py", "build_index.py")]
    shared = shared or shared_inputs(unit, sources, inputs, helpers)
    index_root, common, defaults = shared["index_root"], shared["common"], shared["defaults"]
    shadow = recover_inputs(directory, unit, sources, index_root, defaults, inputs)
    invocation = input_metadata.request(unit, sources, selection, cc, extra, diffs, probe, candidate)
    try:
        opts = json.loads((directory / "config.json").read_text())
        if (opts.get("request") == invocation and opts.get("graph_tools") == inputs["tools"]
                and opts.get("compiler_identity") == compiler and (directory / "build.ninja").exists()):
            if probe:
                source_links(directory, tree, unit, sources, probe)
            return dict(directory=directory, index_root=index_root, sources=sources, ninja=ninja,
                        prepare=time.monotonic() - started, opts=opts, shared=shared, shadow=shadow, inputs=inputs)
    except (OSError, ValueError):
        pass
    for name in ("obj", "meta", "prelink", "parameters", "linked", "compare", "generated/apis", "groups"):
        (directory / name).mkdir(parents=True, exist_ok=True)
    symlink(index_root / "generated/api", directory / "generated/api", tree=build.DECOMP)
    symlink(index_root / "generated/api.h", directory / "generated/api.h", tree=build.DECOMP)
    source_links(directory, tree, unit, sources, probe)
    manifest = []
    opts = dict(common, build_dir=str(directory), cc=cc, extra=extra,
                defines=config.get("defines", ""), skip_unmapped=config.get("skip_unmapped", False),
                gc_sections=bool(probe) or config["discard_unreferenced_data"] or bool(config.get("explicit_function_roots")),
                native_gc_sections=bool(probe) or config["discard_unreferenced_data"],
                explicit_function_roots=config.get("explicit_function_roots", {}),
                probe=sorted(probe), selection=selection, generated=str(directory / "generated"),
                candidate=candidate, request=invocation, compiler_identity=compiler,
                source_manifest=str(directory / "sources.json"), diff_manifest=str(directory / "diffs.json"),
                binaries=[(b, str(build.ROOT / p)) for b, p in config["binaries"]])
    opts["shared_symbol_index"] = common["symbol_index"]
    opts["symbol_index"] = str(directory / "symbols.sqlite")
    opts["shared_declaration_index"] = common["declaration_index"]
    opts["declaration_index"] = str(directory / "declarations.sqlite")
    own_config = directory / "config.json"
    cmd = f"{quote(PYTHON)} {quote(build.DECOMP_TOOLS / 'build_step.py')} $action {quote(own_config)} $args"
    graph = Graph(directory)
    graph.rule("step", cmd)
    graph.rule("api", cmd)
    graph.lines += ["  depfile = $groupdeps", "  deps = gcc"]
    graph.rule("publish", cmd, console=True)
    # A failed compiler emits a durable status and empty object, allowing
    # unrelated sources to link and avoiding repeated no-op failed compiles.
    # GCC writes no -MD depfile when compilation fails, so the failure path
    # writes one with -M -MG (preprocessing only, missing headers allowed):
    # otherwise ninja records no headers and replays the stale failure after
    # the header that caused it is fixed.
    normalize = ("; " + quote(PYTHON) + " " + quote(build.DECOMP_TOOLS / "build_deps.py") + ' "${object}.d" ' + quote(directory)) if candidate else ""
    graph.rule("cc", 'rm -f "$object"; env CCACHE_COMPILERCHECK="$$(cat "${parameters}.check")" ccache "$$(cat "${parameters}.cc")" @"$parameters" -MD -MF "${object}.d" -c "$source" -o "$object" 2> "${object}.stderr"; status=$$?; if [ "$$status" != 0 ]; then : > "$object"; "$$(cat "${parameters}.cc")" @"$parameters" -M -MG -MT "$object" -MF "${object}.d" "$source" 2>/dev/null || printf "%s: %s\\n" "$object" "$source" > "${object}.d"; fi; printf "%s\\n" "$$status" > "${object}.status"' + normalize, depfile=False)
    # GCC's depfile belongs to the object, not the multiple output list.
    graph.lines += ["  depfile = ${object}.d", "  deps = gcc"]
    for source in sources:
        relative = source.relative_to(tree).as_posix()
        stem = source.relative_to(source_root).with_suffix("").as_posix().replace("/", "__")
        api = directory / "generated/apis" / stem / "api.h"
        compile_source = directory / "probe" / relative if probe else source
        probe_stamp = Path(str(compile_source) + ".sha256") if probe else None
        manifest.append(dict(source=str(source), compile_source=str(compile_source), relative=relative,
                             stem=stem, api=str(api), probe_stamp=str(probe_stamp) if probe else None))
        if not candidate:
            graph.edge([source], "phony")
        if probe:
            graph.edge([compile_source, probe_stamp], "step", [source, own_config, *([candidate["file"]] if candidate else [])], implicit=helpers + [build.DECOMP_TOOLS / "cdefs.py"],
                       variables=dict(action="probe", args=quote(source) + " " + quote(compile_source)))
        rsp = "parameters/" + stem + ".rsp"
        obj = "obj/" + stem + ".o"
        graph.edge([obj, obj + ".status", obj + ".stderr"], "cc", [compile_source, api, rsp, rsp + ".cc", rsp + ".check"] + ([probe_stamp] if probe else []),
                   implicit=[own_config, cc, *([build.DECOMP_TOOLS / "build_deps.py"] if candidate else [])],
                   variables=dict(object=str(directory / obj), parameters=str(directory / rsp), source="src/" + relative))
    for number, begin in enumerate(range(0, len(manifest), 50)):
        group = manifest[begin:begin + 50]
        group_path = directory / "groups" / f"{number}.json"
        members = [dict(s, alias=str(directory / "src" / s["relative"]),
                        defaults=str(defaults[Path(s["source"])]),
                        parameters=str(directory / "parameters" / (s["stem"] + ".rsp"))) for s in group]
        build.write_if_changed(group_path, json.dumps(members))
        prepared = [path for s in members for path in (s["api"], s["parameters"], s["parameters"] + ".cc", s["parameters"] + ".check")]
        graph.edge(prepared, "api", [s["compile_source"] for s in members] + [s["probe_stamp"] for s in members if s["probe_stamp"]] + [s["defaults"] for s in members] + [opts["declaration_index"], own_config, group_path],
                   implicit=helpers, variables=dict(action="prepare-group", args=quote(group_path), groupdeps=prepared[0] + ".d"))
        graph.edge([path for s in group for path in ("meta/" + s["stem"] + ".json", "prelink/" + s["stem"] + ".o")], "step",
                   [path for s in group for path in ("obj/" + s["stem"] + ".o", "obj/" + s["stem"] + ".o.status")] + [opts["symbol_index"], group_path],
                   implicit=helpers,
                   variables=dict(action="object-group", args=quote(group_path)))
        graph.edge(["compare/" + s["stem"] + ".json" for s in group], "step",
                   ["linked/" + s["stem"] + ".o.pack" for s in group] + [s["source"] for s in group] + [opts["symbol_index"], opts["diff_manifest"], group_path] + [p for _, p in opts["binaries"]],
                   implicit=helpers + [build.DECOMP_TOOLS / "build.py"] + build_toolchain.comparison_inputs(build.ROOT),
                   variables=dict(action="compare-group", args=quote(group_path)))
    graph.edge(["unit.initial.ld", "link-plan.sqlite"], "step", ["meta/" + s["stem"] + ".json" for s in manifest],
               implicit=helpers + [opts["source_manifest"], opts["symbol_index"]],
               variables=dict(action="script", args=quote("unit.initial.ld")))
    graph.edge(["link.json", "unit.elf", "unit.ld", "objects.txt", "prelink.sh"], "step",
               ["unit.initial.ld", "link-plan.sqlite", *["prelink/" + s["stem"] + ".o" for s in manifest]],
               implicit=helpers + [build.DECOMP_TOOLS / "build.py"], variables=dict(action="link", args=quote("link.json")))
    graph.edge(["extract.stamp", "linked/orphan.pack", *["linked/" + s["stem"] + ".o.pack" for s in manifest]], "step",
               ["unit.elf", "link.json", "link-plan.sqlite"], implicit=helpers,
               variables=dict(action="extract", args=quote("extract.stamp")))
    graph.edge(["compare/orphan.json"], "step", ["linked/orphan.pack", opts["symbol_index"], opts["diff_manifest"], *[p for _, p in opts["binaries"]]],
               implicit=helpers, variables=dict(action="compare", args="orphan '' compare/orphan.json"))
    graph.edge(["report.json", "report.verbose", "report.brief", "report.hidden", "report.stderr", "report.prefix"], "step",
               ["link.json", *["compare/" + s["stem"] + ".json" for s in manifest], "compare/orphan.json", *["obj/" + s["stem"] + ".o.stderr" for s in manifest]],
               implicit=helpers + [opts["source_manifest"]], variables=dict(action="report", args=quote("report.json")))
    graph.edge(["always"], "phony")
    graph.edge(["published"], "publish", ["report.json", "always", "runtime.json"], implicit=helpers,
               variables=dict(action="publish", args=quote("runtime.json")))
    graph.lines.append("default " + build.ninja_escape(str(directory / ("report.json" if candidate else "published")), True))
    build.write_if_changed(own_config, json.dumps(opts, sort_keys=True))
    build.write_if_changed(Path(opts["source_manifest"]), json.dumps(manifest))
    build.write_if_changed(Path(opts["diff_manifest"]), json.dumps(sorted(diffs)))
    build.write_if_changed(directory / "build.ninja", graph.text())
    return dict(directory=directory, index_root=index_root, sources=sources, ninja=ninja,
                prepare=time.monotonic() - started, opts=opts, shared=shared, shadow=shadow, inputs=inputs)


def index_command(configured):
    from decomp.tools import build
    ninja_bin = shutil.which(configured["ninja"], path=build.CCACHE_ENV["PATH"]) or configured["ninja"]
    return [sys.executable, str(build.DECOMP_TOOLS / "build_graph.py"), "--indexes",
            str(configured["index_root"]), str(build.JOBS), ninja_bin]


def indexes(directory, jobs, ninja):
    directory = Path(directory)
    from decomp.tools.build_gc import directory_lock
    lock = directory_lock(directory, "waiting for another declaration/symbol index update")
    os.chdir(directory)
    command = [ninja, "--quiet", "-j", jobs, "-k", "0"]
    if os.environ.get(build_progress.ENV):
        status = build_progress.ninja(command, pass_fds=(lock.fileno(),), check=False,
                                      label="Updating declaration and symbol indexes")
        raise SystemExit(status.returncode)
    os.execvp(ninja, command)


def global_api(unit, *, ninja, jobs=None, configuration_inputs=None):
    """The global declaration headers, updated without building any stock objects,
    or the selected published ones (stock_facts.ENV)."""
    from decomp.tools import build
    from decomp.tools import stock_symbols
    from decomp.tools import input_metadata
    from decomp.tools.build_gc import directory_lock

    if stock_symbols.facts() is not None:
        directory, files = stock_symbols.declarations(str(build.TARGET.firmware_id))
        if configuration_inputs is not None:
            configuration_inputs.update(files)
        return directory
    helpers = [build.DECOMP_TOOLS / name for name in ("build_step.py", "build_index.py")]
    inputs = input_metadata.inventory(unit)
    shared = shared_inputs(unit, [], inputs, helpers)
    headers = Path(shared["common"]["global_headers"])
    target = str(relocated_path(headers / "api.h", shared["index_root"]))
    with directory_lock(shared["index_root"], "waiting for another declaration index update") as lock:
        build_progress.ninja([ninja, "--quiet", "-j", str(jobs or build.JOBS), target],
                             cwd=shared["index_root"], pass_fds=(lock.fileno(),), label="Updating API headers")
    if configuration_inputs is not None:
        # The saved mod graph does not drive the matching graph. Changes to
        # any input which could change its API require configuration first.
        configuration_inputs.update(build.DECOMP / relative for relative in inputs["entries"])
        configuration_inputs.update(Path(path) for path in inputs["tools"])
        for root in (build.DECOMP / build.UNITS[unit]["sources"], build.DECOMP / "include"):
            # Bytecode and repository metadata appear between checkouts; a
            # source-include shadowing decision never depends on them.
            for parent, dirs, names in os.walk(root):
                dirs[:] = sorted(name for name in dirs if name not in ("__pycache__", ".git"))
                record_directory(configuration_inputs, parent, names, root=root)
        # The index configuration can be rewritten by a matching build
        # without changing the source inventory or any generated API header.
        # Callers track the real headers separately.
    return headers



def function_index(unit="app"):
    """Update the shared definition index through Ninja and return its path.

    Builds refresh it with the other shared indexes; lookups
    (tools/arm_corpus.py) also request it. Needs host ninja only, not the
    compiler toolchain.
    """
    from decomp.tools import build
    from decomp.tools import input_metadata
    from decomp.tools.build_gc import directory_lock
    ninja = shutil.which("ninja", path=build.CCACHE_ENV["PATH"])
    if not ninja:
        raise SystemExit("host ninja is required (docs/areas/build-system.md)")
    # A build holding the index lock can take minutes; a lookup then reads the
    # last published index rather than waiting.
    index_root = input_metadata.index_directory(unit)
    existing = index_root / "functions.sqlite"
    if existing.exists():
        with open(index_root / ".lock", "a") as probe:
            try:
                fcntl.flock(probe, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                sys.stderr.write("decomp index busy (a build is updating it); using the last published "
                                 f"index from {time.strftime('%H:%M:%S', time.localtime(existing.stat().st_mtime))}\n")
                return existing
    helpers = [build.DECOMP_TOOLS / p for p in ("build_step.py", "build_index.py")]
    shared = shared_inputs(unit, [], input_metadata.inventory(unit), helpers)
    target = shared["common"]["function_index"]
    with directory_lock(shared["index_root"], "waiting for another declaration/symbol index update"):
        result = subprocess.run([ninja, "--quiet", "-j", str(build.JOBS), "-k", "0",
                                 str(relocated_path(target, shared["index_root"]))],
                                cwd=shared["index_root"], capture_output=True, text=True)
    if result.returncode:
        raise SystemExit("function index update failed:\n" + result.stdout + result.stderr)
    return Path(target)


def shared_indexes(unit="app"):
    """Bring a unit's shared declaration, symbol and function indexes up to date.

    Every mod build updates them under one lock, so parallel builds that find
    them stale wait for whichever started first. CI updates them once before
    its parallel steps, which then find them current."""
    from decomp.tools import build
    from decomp.tools import input_metadata
    from decomp.tools.build_gc import directory_lock
    ninja = shutil.which("ninja", path=build.CCACHE_ENV["PATH"])
    if not ninja:
        raise SystemExit("host ninja is required (docs/areas/build-system.md)")
    helpers = [build.DECOMP_TOOLS / p for p in ("build_step.py", "build_index.py")]
    shared = shared_inputs(unit, [], input_metadata.inventory(unit), helpers)
    with directory_lock(shared["index_root"], "waiting for another declaration/symbol index update") as lock:
        build_progress.ninja([ninja, "-j", str(build.JOBS)], cwd=shared["index_root"],
                             pass_fds=(lock.fileno(),), label="Updating declaration and symbol indexes")
    return shared["index_root"]


def pin_indexes(configs):
    """Keep atomically published symbol/declaration versions during a build."""
    for path in configs:
        opts = json.loads(Path(path).read_text())
        for index in ("symbol_index", "declaration_index"):
            if "shared_" + index not in opts:
                continue  # A frontend configured before this helper update.
            source, target = Path(opts["shared_" + index]), Path(opts[index])
            try:
                if source.samefile(target):
                    continue
            except FileNotFoundError:
                pass
            temporary = target.with_name(f".{target.name}.{os.getpid()}")
            temporary.unlink(missing_ok=True)
            try:
                os.link(source, temporary)
            except OSError:
                shutil.copyfile(source, temporary)
            os.replace(temporary, target)


def pin_command(configured):
    from decomp.tools import build
    return [sys.executable, str(build.DECOMP_TOOLS / "build_graph.py"), "--pin",
            *(str(c["directory"] / "config.json") for c in configured)]


def library_build(unit, work, cc, extra, only):
    """Run the CLI graph without retaining parsed sources while Ninja works."""
    from decomp.tools import build
    from decomp.tools.build_index import SymbolIndex, readonly
    from decomp.tools.build_step import retain
    configured = configure(unit, only, cc, extra, probe=build.PROBE)
    root = configured["directory"]
    runtime = dict(times=dict(build.TIMES, prepare=configured["prepare"]), keep=str(work),
                   log_offset=(root / ".ninja_log").stat().st_size if (root / ".ninja_log").exists() else 0)
    (root / "ccache-stats.log").unlink(missing_ok=True)
    environment = dict(os.environ, **build.CCACHE_ENV, CCACHE_STATSLOG=str(root / "ccache-stats.log"))
    if configured["shadow"]:
        environment["CCACHE_NODIRECT"] = "1"
    build.prepare_cache()
    for command, cwd in ((index_command(configured), None),
                         ([configured["ninja"], "--quiet", "-j", str(build.JOBS), "-k", "0", str(root / "report.json")], root)):
        result = subprocess.run(command, cwd=cwd, env=environment, capture_output=True, text=True,
                                pass_fds=() if sys.platform == "win32" else tuple(lock.fileno() for lock in build.LOCKS))
        sys.stdout.write(result.stdout)
        sys.stderr.write(result.stderr)
        if result.returncode:
            raise SystemExit(result.returncode)
        if cwd is None:
            pin_indexes([root / "config.json"])
    opts = dict(configured["opts"], sources=json.loads((root / "sources.json").read_text()))
    _, times = retain(opts, runtime)
    build.TIMES.update(times)
    build.SELECTED_SOURCES[:] = configured["sources"] if only else []
    index = SymbolIndex(opts["symbol_index"])
    key = (unit, str(build.DECOMP))
    previous = build.BUILT_SYMBOLS.get(key)
    if isinstance(previous, SymbolIndex):
        previous.close()
    build.BUILT_SYMBOLS[key] = index
    build.SYMBOL_CONFLICTS[:] = index.conflicts()
    plan = readonly(root / "link-plan.sqlite")
    try:
        defined = dict((name, (section, obj)) for name, section, obj in
                       plan.execute("SELECT name,section,object FROM function ORDER BY position"))
        build.COMPILE_FAILURES[:] = [r[0] for r in plan.execute("SELECT name FROM failure ORDER BY rowid")]
    finally:
        plan.close()
    build.COMPILE_FAILURES.extend(f"symbol conflict {c['name']}" for c in build.SYMBOL_CONFLICTS)
    linked = json.loads((root / "link.json").read_text())
    build.COMPILE_FAILURES.extend(linked["failures"])
    sys.stdout.write((root / "report.prefix").read_text())
    diagnostics = (root / "report.stderr").read_text()
    if linked["fatal"]:
        diagnostics = diagnostics.removesuffix(linked["fatal"] + "\n")
    sys.stderr.write(diagnostics)
    if linked["fatal"]:
        raise SystemExit(linked["fatal"])
    return defined


def launch(args, started):
    from decomp.tools import build

    with build_progress.session(build.repository_root(required=False), f"matching {args.firmware} {args.unit} build"):
        _launch(args, started)


def _launch(args, started):
    from decomp.tools import build
    if len(args.file) == 1 and Path(args.file[0]).suffix == ".c":
        from decomp.tools import input_metadata
        from decomp.tools.build_gc import directory_lock
        sources, selection = select(args.unit, args.file)
        if len(sources) == 1:
            try:
                configured_inputs = input_metadata.inventory(args.unit)
                invocation = input_metadata.request(args.unit, sources, selection, build.tool_path(args.cc),
                                                  args.extra_flags, args.diff, args.function)
            except FileNotFoundError:
                # Configure provisions missing compiler inputs before checking the graph.
                pass
            else:
                root = input_metadata.directory(args.unit, sources)
                build.collect_garbage(build.build_root())
                with directory_lock(root, "waiting for another build of the same source file"):
                    report = input_metadata.no_op(root, invocation, configured_inputs, args.keep)
                    if report is not None:
                        sys.stdout.write((root / "report.verbose").read_text())
                        sys.stderr.write((root / "report.stderr").read_text())
                        elapsed = time.monotonic() - started
                        sys.stderr.write(f"build time {elapsed:.2f}s (native): prepare {elapsed:.2f}s; api headers 0.0s; compile 0.0s; 1 sources: 1 unchanged, 0 cache hits, 0 compiled; link 0.0s; compare 0.0s\n")
                        raise SystemExit(report["returncode"])
    repo = build.repository_root(required=False)
    full = (repo is not None and build.DECOMP.resolve() == (repo / "decomp").resolve() and not args.file and not args.area)
    configuration = dict(cc=args.cc, extra_flags=args.extra_flags, toolchain=build.TOOLCHAIN,
                         target=build.TARGET.identity(args.unit))
    try:
        configured = configure(args.unit, args.file, args.cc, args.extra_flags, args.diff, args.function)
    except BaseException:
        from decomp.tools.build_runtime import record_result
        from contextlib import nullcontext
        with record_result(repo, args.unit, configuration, []) if full else nullcontext():
            raise
    root = configured["directory"]
    runtime = dict(started=started, wall_started=time.time_ns(), repository=str(repo) if repo else None,
                   full=full, verbose=bool(args.verbose or args.file or args.diff), keep=str(args.keep.resolve()) if args.keep else None,
                   times=dict(build.TIMES, prepare=configured["prepare"]),
                   log_offset=(root / ".ninja_log").stat().st_size if (root / ".ninja_log").exists() else 0,
                   configuration=configuration)
    runtime["input_stamp"] = configured["inputs"]["stamp"]
    build.write_if_changed(root / "runtime.json", json.dumps(runtime))
    (root / "ccache-stats.log").unlink(missing_ok=True)
    failure = " ".join(quote(p) for p in (sys.executable, build.DECOMP_TOOLS / "build_step.py", "early-failure", root / "config.json", root / "runtime.json")) + ' "$status"'
    command = " ".join(quote(p) for p in index_command(configured)) + " > ninja.stdout 2> ninja.stderr\n"
    command += 'status=$?\nif [ "$status" != 0 ]; then ' + failure + '; exit "$status"; fi\n'
    command += " ".join(quote(p) for p in pin_command([configured])) + " > ninja.stdout 2> ninja.stderr\n"
    command += 'status=$?\nif [ "$status" != 0 ]; then ' + failure + '; exit "$status"; fi\n'
    ninja_command = [configured["ninja"], "--quiet", "-j", str(build.JOBS), "-k", "0", str(root / "report.json")]
    if os.environ.get(build_progress.ENV):
        ninja_command[:0] = [sys.executable, Path(build_progress.__file__).resolve(), "Compiling and comparing stock code"]
        # The shell outlives the configuration process, so it closes the
        # progress record after Ninja and the matching report both finish.
        command = ('''trap 'status=$?; if [ "$status" = 0 ]; then result="Finished"; else result="Failed (exit $status)"; fi; '''
                   '''printf "%s %s\\n" "$(date +%H:%M:%S)" "$result" >> "$FUJIMOD_BUILD_PROGRESS_LOG"' EXIT\n'''
                   + command)
    command += " ".join(quote(p) for p in ninja_command) + " > ninja.stdout 2> ninja.stderr\n"
    command += 'status=$?\nif [ "$status" != 0 ]; then ' + failure + '; exit "$status"; fi\n'
    # A final short-lived publisher keeps the successful report on the
    # caller's streams while failed Ninja logs remain available to health.
    command += " ".join(quote(p) for p in (sys.executable, build.DECOMP_TOOLS / "build_step.py", "publish", root / "config.json", root / "runtime.json")) + " || exit $?\n"
    command += 'read status < returncode\nexit "$status"\n'
    environment = dict(os.environ, **build.CCACHE_ENV, CCACHE_STATSLOG=str(root / "ccache-stats.log"))
    if configured["shadow"]:
        environment["CCACHE_NODIRECT"] = "1"
    build.prepare_cache()
    os.chdir(root)
    sh_bin = shutil.which("sh") or r"C:\Program Files\Git\bin\sh.exe"
    if sys.platform == "win32":
        sys.exit(subprocess.call([sh_bin, "-c", command], env=environment))
    os.execvpe(sh_bin, ["sh", "-c", command], environment)


if __name__ == "__main__":
    if sys.argv[1] == "--pin":
        pin_indexes(sys.argv[2:])
    elif sys.argv[1] == "--indexes":
        indexes(*sys.argv[2:])
    elif sys.argv[1] == "--functions":
        print(function_index(*sys.argv[2:]))
    elif sys.argv[1] == "--shared-indexes":
        print(shared_indexes(*sys.argv[2:]))
    else:
        raise SystemExit("build_graph.py is a build.py helper")
