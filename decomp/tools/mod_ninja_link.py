"""Register direct GNU ld edges for checked native ARM mod link plans."""

from collections.abc import Mapping
from dataclasses import dataclass, field, replace
import hashlib
import json
import os
from pathlib import Path
import shlex

from decomp.tools.ninja_graph import (Graph, NinjaWorkspace, action_invocation, execution_root,
                                      relocated_text, write_if_changed)


@dataclass(frozen=True)
class ScriptSpelling:
    """How a link script names its inputs, so the response file can match it.

    `mod.linker_script` writes a caller's `naming` spelling into its KEEP
    selectors, which GNU ld also treats as inputs. A second spelling of the
    same file in the response links it twice, so the two must agree. Names
    outside the checkout keep their absolute form: only paths the graph
    writes relative stay portable.
    """

    directory: Path
    levels: int = 1
    # A caller outside a Ninja workspace can supply the root explicitly.
    root: Path | None = None

    def __call__(self, path) -> str:
        candidate = Path(path)
        root = self.root if self.root is not None else execution_root()
        if not candidate.is_absolute() or root is None:
            return os.fspath(candidate)
        # /tmp and /private/tmp can name one checkout; a relative path that
        # climbs between the spellings does not name it from the directory ld
        # runs in. Spell both sides from the root's spelling of the tree.
        root = Path(os.path.normpath(root))
        real_root = Path(os.path.realpath(root))

        def in_root(entry):
            entry = Path(os.path.normpath(entry))
            if entry.is_relative_to(root):
                return entry
            real = Path(os.path.realpath(entry))
            return root / real.relative_to(real_root) if real.is_relative_to(real_root) else None

        target = in_root(candidate)
        if target is None:
            return os.fspath(candidate)
        directory = in_root(self.directory) or self.directory
        return os.path.join(*(("..",) * self.levels), os.path.relpath(target, directory))


@dataclass(frozen=True)
class LinkEdge:
    """The selected target's linker, script, and ordered native inputs."""

    linker: Path
    script: Path
    objects: tuple[Path, ...]
    archive: Path | None = None
    symbols: Mapping[str, int] = field(default_factory=dict)
    inputs: tuple[Path, ...] = ()
    symbols_file: Path | None = None
    flags: tuple[str, ...] = ("--gc-sections", "--emit-relocs")
    # One shape per object, when the build makes them. A planning link (a
    # diagnostic or rejected layout attempt) can reuse its result when only
    # ordinary code bytes change, so it is keyed on the shapes; a link whose
    # bytes will ship is keyed on the objects. Both declare objects and shapes:
    # a placement candidate becomes a planning link after it overflows once,
    # and its command, which names the declared inputs, must not change then.
    planning_inputs: tuple[Path, ...] | None = None
    planning: bool = False
    # The spelling the caller wrote into the script; None keeps absolute names.
    spelling: ScriptSpelling | None = None


@dataclass(frozen=True)
class LinkResult:
    """Paths to one native link's outputs, owned by its Ninja workspace."""

    elf: Path
    map_file: Path
    diagnostics: Path


def build(edge: LinkEdge, *, root: Path, empty_compiler: Path | None = None,
          allow_overflow: bool = False, trace_gc: bool = False,
          capture_failure: bool = False) -> LinkResult:
    """Configure and request a standalone native link, returning output paths.

    Edge identities describe commands and input paths. Ninja tracks changes
    to the script, objects, assignments, archive, and tools themselves.
    """
    if not edge.objects and empty_compiler is None:
        raise ValueError('An empty native link needs an explicit compiler')
    settings = dict(linker=str(edge.linker), script=str(edge.script),
        objects=list(map(str, edge.objects)), archive=str(edge.archive) if edge.archive else None,
        symbols=list(edge.symbols.items()), inputs=list(map(str, edge.inputs)),
        symbols_file=str(edge.symbols_file) if edge.symbols_file else None,
        planning_inputs=list(map(str, edge.planning_inputs)) if edge.planning_inputs is not None else None,
        planning=edge.planning,
        spelling=(dict(directory=str(edge.spelling.directory), levels=edge.spelling.levels)
                  if edge.spelling is not None else None),
        empty_compiler=str(empty_compiler) if empty_compiler else None,
        flags=edge.flags, allow_overflow=allow_overflow, trace_gc=trace_gc,
        capture_failure=capture_failure)
    from decomp.tools import mod_port
    scratch = Path(root).resolve()
    workspace = NinjaWorkspace(scratch / 'ninja' / 'gnu-link',
                               build_root=scratch, working=Path(mod_port.mod.ROOT).resolve())
    key = hashlib.sha256(relocated_text(json.dumps(settings, sort_keys=True),
                                        workspace.context_root).encode()).hexdigest()[:24]
    work = workspace.directory / 'requests' / key
    result = LinkResult(work / 'mods.elf', work / 'mods.map', work / 'diagnostics.txt')
    with workspace.locked() as run:
        if not edge.objects:
            compiler_key = hashlib.sha256(relocated_text(os.fspath(empty_compiler)).encode()).hexdigest()[:24]
            obj = register_empty_object(run, empty_compiler, directory=workspace.directory / 'shared/empty' / compiler_key)
            edge = replace(edge, objects=(obj,))
        register_link(run, edge, elf=result.elf, map_file=result.map_file,
            diagnostics=result.diagnostics, allow_overflow=allow_overflow, trace_gc=trace_gc,
            capture_failure=capture_failure)
        run.build(result.elf, capture_output=True)
    return result


def toolchain_path(path):
    """A toolchain path in the checkout's spelling, without resolving its link."""
    from decomp.tools import mod_port
    from decomp.tools.build_toolchain import visible_path
    return visible_path(path, mod_port.mod.build.NATIVE_ROOT)


def _definitions(symbols: Mapping[str, int]) -> tuple[str, ...]:
    return tuple(f"--defsym={name}=0x{address:08x}"
                 for name, address in sorted(symbols.items(), key=lambda item: item[1])
                 if name.isidentifier())


def _arguments(edge: LinkEdge, trace_gc: bool) -> tuple[str, ...]:
    # GNU ld's input-file selectors depend on the original object spelling.
    # Keep object order and do not resolve aliases or relative segments.
    spell = os.fspath if edge.spelling is None else edge.spelling

    def spell_flag(flag: str) -> str:
        if flag.startswith("@"):
            return "@" + spell(flag[1:])
        if flag.startswith("--just-symbols="):
            return "--just-symbols=" + spell(flag[len("--just-symbols="):])
        return flag

    definitions = ((f"@{spell(edge.symbols_file)}",) if edge.symbols_file is not None
                   else _definitions(edge.symbols))
    trace = ("--print-gc-sections",) if trace_gc else ()
    return ("-T", spell(edge.script), *definitions, *map(spell_flag, edge.flags), *trace, "-Map=mods.map",
            "-o", "mods.elf", *map(spell, edge.objects),
            *((spell(edge.archive),) if edge.archive is not None else ()))


def _script_names_objects(edge: LinkEdge) -> bool:
    """Whether a script on disk names one of the edge's objects absolutely."""
    try:
        text = edge.script.read_text()
    except (FileNotFoundError, UnicodeDecodeError):
        return False
    return any(f'"{os.fspath(path)}"' in text for path in edge.objects)


def _response(arguments: tuple[str, ...]) -> str:
    # GNU's response-file reader handles double quotes and backslash escapes;
    # these are ld arguments, not shell words.
    if any("\n" in arg or "\r" in arg or "\0" in arg for arg in arguments):
        raise ValueError("GNU ld response arguments must be single-line strings")
    return "".join('"' + arg.replace('\\', '\\\\').replace('"', '\\"') + '"\n' for arg in arguments)


def write_link_symbols(path: Path, symbols: Mapping[str, int]) -> None:
    """Write the resolved stock assignments in their native link order."""
    write_if_changed(path, _response(_definitions(symbols)))


def placement_refusal(path: Path) -> str | None:
    """Read the native link's qualified outcome without parsing its warnings."""
    with path.open(errors="replace") as receipt:
        status = receipt.readline()
        if status in ("overflow\n", "error\n"):
            return "link failed:\n" + receipt.read()
        if status != "ok\n":
            raise ValueError(f"Invalid linker status in {path}")
    return None


def _command(linker: Path, response: Path, outputs: tuple[tuple[str, Path], ...], *,
             allow_overflow: bool, trace_gc: bool, capture_failure: bool = False) -> str:
    """A plain invocation of the link stage; ld runs in its own scratch view."""
    arguments = ["link", "--linker", linker, "--response", response]
    for name, path in outputs:
        arguments += ["--output", name, path]
    if allow_overflow:
        arguments.append("--allow-overflow")
    if trace_gc:
        arguments.append("--trace-gc")
    if capture_failure:
        arguments.append("--capture-failure")
    return action_invocation(*arguments)


def register_empty_object(run, compiler: Path, *, directory: Path) -> Path:
    """Declare the header-free input needed by an otherwise empty GNU link."""
    compiler, directory = Path(compiler), Path(directory)
    if (not compiler.is_absolute() or not directory.is_absolute()
            or not directory.is_relative_to(run.directory) or '..' in directory.parts):
        raise ValueError('The empty GNU object must be inside its Ninja workspace')
    source, obj = directory / 'empty.c', directory / 'empty.o'
    write_if_changed(source, 'typedef int empty_translation_unit;\n')
    command = action_invocation('empty-object', '--directory', directory,
                                '--compiler', compiler, '--source', source, '--output', obj)
    graph = Graph()
    graph.rule('arm32_empty_link_object', '$action', audit=True, runner=True)
    graph.edge([obj], 'arm32_empty_link_object', [source],
               implicit=tuple(dict.fromkeys((compiler, toolchain_path(compiler.resolve())))),
               variables={'action': command})
    key = hashlib.sha256(relocated_text(os.fspath(obj)).encode()).hexdigest()[:24]
    run.register(f'arm32-empty-link-object-{key}', graph)
    return obj


def register_link(run, edge: LinkEdge, *, elf: Path, map_file: Path, diagnostics: Path | None = None,
                  allow_overflow: bool = False, trace_gc: bool = False, capture_failure: bool = False) -> None:
    """Declare a native link, optionally saving status and the linker's stderr."""
    if not edge.objects:
        raise ValueError("A native ARM link needs at least one declared object")
    if (allow_overflow or trace_gc or capture_failure) and diagnostics is None:
        raise ValueError("Native ARM link overflow and GC tracing require a diagnostics output")
    if edge.symbols and edge.symbols_file is not None:
        raise ValueError("Supply native ARM link assignments or a symbols response file")
    if edge.planning_inputs is not None and len(edge.planning_inputs) != len(edge.objects):
        raise ValueError("Native ARM planning links need one shape input per object")
    outputs = (("mods.elf", elf), ("mods.map", map_file))
    if diagnostics is not None:
        outputs += (("mods.diagnostics", diagnostics),)
    paths = tuple(path for _, path in outputs)
    if edge.spelling is None and execution_root() is not None and not _script_names_objects(edge):
        # The link action stages one temporary directory below the output's
        # parent, so spell every input from there. The response and map then
        # name no checkout path in any checkout. A script that already names
        # an object absolutely keeps that spelling: a second spelling of the
        # same file would link it twice.
        edge = replace(edge, spelling=ScriptSpelling(elf.parent, 1))
    if (len(set(paths)) != len(paths) or not elf.is_relative_to(run.directory)
            or any(path.parent != elf.parent or ".." in path.parts for path in paths)):
        raise ValueError("Native ARM link outputs must be distinct siblings inside the Ninja workspace")
    sidecars = tuple(path for path in (edge.archive, edge.symbols_file) if path is not None)
    keyed = edge.planning_inputs if edge.planning and edge.planning_inputs is not None else edge.objects
    inputs = (edge.script, *keyed, *sidecars, *edge.inputs)
    order = tuple(path for path in dict.fromkeys((*edge.objects, *(edge.planning_inputs or ())))
                  if path not in inputs)
    if any(not path.is_absolute() for path in (*inputs, *order, edge.linker)):
        raise ValueError("Native ARM linker inputs must be absolute paths")
    response = elf.with_suffix(elf.suffix + ".rsp")
    tools = (edge.linker, toolchain_path(edge.linker.resolve()))
    if set((*paths, response)).intersection((*inputs, *order, *tools)) or response in paths:
        raise ValueError("Native ARM linker input and output paths must be distinct")
    graph = Graph()
    graph.rule("arm32_native_link", "$action", audit=True, runner=True)
    graph.edge([elf], "arm32_native_link", tuple(dict.fromkeys((response, *inputs))),
               implicit=tuple(dict.fromkeys(tools)), order=order, implicit_outputs=paths[1:],
               variables={"action": _command(edge.linker, response, outputs,
                                              allow_overflow=allow_overflow, trace_gc=trace_gc,
                                              capture_failure=capture_failure)})
    # Without a spelling the script names objects absolutely, and ld reads
    # the response from its stage directory: keep the names verbatim.
    write_if_changed(response, _response(_arguments(edge, trace_gc)), relocate=edge.spelling is not None)
    key = hashlib.sha256(relocated_text(os.fspath(elf)).encode()).hexdigest()[:24]
    run.register(f"arm32-native-link-{key}", graph)
