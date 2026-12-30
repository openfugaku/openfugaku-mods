"""Host C build graph for manifest checks and typed host requests."""

from __future__ import annotations

import argparse
from collections.abc import Callable, Mapping, Sequence
from dataclasses import dataclass
from hashlib import sha256
import json
import os
from pathlib import Path
import runpy
import shlex
import shutil
import subprocess
import sys
import time

from decomp.tools import ninja_artifacts, ninja_graph
from decomp.tools.ninja_graph import Graph, NinjaWorkspace
from tools import stock_facts
from tools.compute.host_build_time import shared_host_build
from tools.ctest.ninja_actions import host_sdk
from tools.ctest import run as manifest


# Manifest checks use the Focalized sanitizer policy, including sources that
# override the manifest's flags. The resolved compiler supplies optional warnings.
_SANITIZERS = (
    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
    "-fno-sanitize-recover=undefined",
)
_WARNINGS = ("-Wthread-safety", "-Wno-unused-but-set-global")
_LLVM = (
    "/opt/homebrew/opt/llvm/bin/clang", "/usr/local/opt/llvm/bin/clang",
    "/home/linuxbrew/.linuxbrew/opt/llvm/bin/clang",
)
# Variables that change what a compiler produces. PATH is not one: the compiler
# is resolved to an absolute path and tracked as an input, and commands inherit
# the caller's PATH, as with any Ninja build.
_COMPILER_ENV = (
    "DEVELOPER_DIR", "SDKROOT", "MACOSX_DEPLOYMENT_TARGET",
    "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH",
    "COMPILER_PATH", "GCC_EXEC_PREFIX", "LIBRARY_PATH",
)
# An edge declares the action its command runs with every module that action
# can import (`ninja_python_inputs.command_inputs`).
_ACTION = Path(__file__).with_name("ninja_actions.py").resolve()
_GENERATE = Path(__file__).with_name("ninja_generate.py").resolve()
_ACTION_INPUTS = (_ACTION, ninja_graph.PYTHON)


def _id(*parts: object) -> str:
    description = json.dumps(parts, separators=(",", ":"), default=os.fspath)
    return sha256(ninja_graph.relocated_text(description).encode()).hexdigest()


def _relative_member(name: str) -> Path:
    path = Path(name)
    if path.is_absolute() or not path.parts or ".." in path.parts or str(path) != name:
        raise ValueError(f"invalid generated member: {name!r}")
    return path


@dataclass(frozen=True)
class HostHeader:
    """A named, generated header inserted at its position in the include path."""

    name: str
    text: str


@dataclass(frozen=True)
class HostGenerator:
    """A declared host generator, optionally given a checked firmware target."""

    script: Path
    firmware: str | None
    outputs: tuple[str, ...]
    inputs: tuple[Path, ...] = ()
    arguments: tuple[str, ...] = ()

    def __post_init__(self) -> None:
        if self.firmware is not None and (not isinstance(self.firmware, str) or not self.firmware):
            raise ValueError("a target-aware host generator requires a firmware id")


@dataclass(frozen=True)
class HostGeneratedSource:
    """A declared C or C++ translation unit produced by a host generator.

    List the generator in HostObject.includes when the compiler also needs
    its output directory on the include path.
    """

    generator: HostGenerator
    name: str

    def __post_init__(self) -> None:
        if _relative_member(self.name).suffix not in (".c", ".cc", ".cpp", ".cxx") or self.name not in self.generator.outputs:
            raise ValueError(f"{self.generator.script}: {self.name!r} is not a declared C/C++ output")


@dataclass(frozen=True)
class HostObject:
    source: Path | HostGeneratedSource
    flags: tuple[str, ...] = ()
    includes: tuple[Path | HostHeader | HostGenerator, ...] = ()
    optional_warnings: bool = True


@dataclass(frozen=True)
class HostLink:
    name: str
    # Paths name existing objects, retained at their exact position in the link.
    objects: tuple[HostObject | Path, ...]
    flags: tuple[str, ...] = ()
    # A concrete library is a Path so Ninja can track it. String arguments
    # are linker options (including -lfoo), passed in the order given;
    # -Wl,-dead_strip is mapped to the host linker's spelling.
    libraries: tuple[str | Path, ...] = ()


@dataclass(frozen=True)
class HostTool:
    """A small native tool built from one C translation unit.

    Typed paths are relative to the source root. Declare other first-run
    prerequisites in inputs; subsequent dependencies are supplied by the
    compiler's depfile. Use absolute paths for path arguments in flags.
    """

    name: str
    source: Path
    flags: tuple[str, ...] = ()
    includes: tuple[Path, ...] = ()
    inputs: tuple[Path, ...] = ()


class GeneratorPlans:
    """Load each generator's declared host inputs and outputs once per batch."""

    def __init__(self) -> None:
        self._plans: dict[Path, Callable[[Path, str], tuple[tuple[str, ...], tuple[Path, ...]]]] = {}
        self._generators: dict[tuple[Path, str], HostGenerator] = {}

    def get(self, generated: manifest.Generated) -> HostGenerator:
        script, firmware = generated.script, generated.firmware
        key = script, firmware
        if key in self._generators:
            return self._generators[key]
        sidecar = script.with_name("ctest_generators.py")
        if not sidecar.is_file():
            raise ValueError(f"{script}: declare host generator outputs in {sidecar}")
        if sidecar not in self._plans:
            operation = runpy.run_path(str(sidecar)).get("plan")
            if not callable(operation):
                raise ValueError(f"{sidecar}: expected plan(script, firmware)")
            self._plans[sidecar] = operation
        outputs, inputs = self._plans[sidecar](script, firmware)
        generator = HostGenerator(script, firmware, outputs, (sidecar, *inputs))
        self._generators[key] = generator
        return generator


def manifest_target(check: manifest.Check, *, plans: GeneratorPlans | None = None) -> HostLink:
    """Translate a parsed manifest, preserving the check's compile and link order."""
    if plans is None:
        plans = GeneratorPlans()
    includes = (*check.includes, *(plans.get(item) for item in check.generated))
    return HostLink(
        check.name,
        tuple(HostObject(source.path, (*source.flags, *_SANITIZERS), includes)
              for source in check.sources),
        (*check.flags, *_SANITIZERS),
        tuple(arg if arg.startswith("-") else Path(arg) for arg in manifest.link_arguments(check)),
    )


@dataclass(frozen=True)
class _Compiler:
    path: Path
    inputs: tuple[Path, ...]
    xcrun: str
    sdk: str = ""

    @classmethod
    def select(cls, root: Path, cc: str | None, sdk: str | None = None) -> _Compiler:
        wrapper = root / "tools/host-cc/cc"
        requested = cc or os.environ.get("CC") or str(wrapper)
        found = shutil.which(requested)
        xcrun = ""
        inputs: list[Path] = []
        if requested == str(wrapper) or (found and Path(found).absolute() == wrapper):
            if wrapper.is_file():
                inputs.append(wrapper)
            # The wrapper owns compiler and SDK selection; invoking it keeps
            # previews and checks on the same compiler policy.
            found = str(wrapper)
        if sdk is not None:
            if not sdk:
                raise ValueError("an explicit host SDK needs a name")
            lookup = shutil.which("xcrun")
            if lookup is None:
                raise FileNotFoundError("explicit host SDK selection requires xcrun")
            xcrun = str(Path(lookup).absolute())
            inputs.append(Path(xcrun))
            selected = requested if requested != str(wrapper) else found
            if selected is None:
                raise FileNotFoundError(f"host C compiler not found: {requested}")
            completed = subprocess.run([xcrun, "--sdk", sdk, "--find", selected],
                                       check=True, capture_output=True, text=True)
            found = completed.stdout.strip()
            if not Path(found).is_absolute() or not Path(found).is_file():
                raise FileNotFoundError(f"xcrun did not resolve the requested compiler: {selected}")
            selection = Path("/var/db/xcode_select_link")
            if selection.exists():
                inputs.extend((selection, selection.resolve()))
        if found is None:
            raise FileNotFoundError(f"host C compiler not found: {requested}")
        path = Path(found).absolute()
        if (sdk is None and sys.platform == "darwin" and path.parent == Path("/usr/bin")
                and path.name in {"cc", "c++", "gcc", "g++", "clang", "clang++"}):
            # The system launcher also supplies the implicit SDK. Retain its
            # invocation while tracking the selected Xcode compiler itself.
            lookup = shutil.which("xcrun")
            if lookup is None:
                raise FileNotFoundError("system host compiler selection requires xcrun")
            inputs.extend((path, path.resolve(), Path(lookup)))
            selected = subprocess.run([lookup, "--find", path.name], check=True,
                                      capture_output=True, text=True, timeout=10).stdout.strip()
            resolved = Path(selected)
            if not resolved.is_absolute() or not resolved.is_file():
                raise FileNotFoundError(f"xcrun did not resolve the system compiler: {selected}")
            inputs.extend((resolved, resolved.resolve()))
            selection = Path("/var/db/xcode_select_link")
            if selection.exists():
                inputs.extend((selection, selection.resolve()))
        inputs.extend((path, path.resolve()))
        return cls(path, tuple(dict.fromkeys(inputs)), xcrun, sdk or "")


def _command(*arguments: str | Path, environment) -> str:
    return shlex.join([*_environment_argv(environment), str(ninja_graph.PYTHON), *map(str, arguments)])


def _compiler_environment():
    return tuple((key, os.environ.get(key)) for key in _COMPILER_ENV)


def _environment_argv(environment):
    return ("env", *(argument for name, _ in environment for argument in ("-u", name)),
            *(name + "=" + value for name, value in environment if value is not None))


def _environment_values(environment):
    values = dict(os.environ)
    for name, value in environment:
        if value is None:
            values.pop(name, None)
        else:
            values[name] = value
    return values


def register_tool(run, root: Path, request: HostTool, *, cc: str | None = None) -> Path:
    """Register a tool in the caller's locked Ninja workspace without building it."""
    root = root.resolve()
    return _register_tool(run, root, request, _Compiler.select(root, cc))


def _register_tool(run, root: Path, request: HostTool, compiler: _Compiler, *, environment=None) -> Path:
    name = _relative_member(request.name)
    if len(name.parts) != 1 or request.source.suffix != ".c":
        raise ValueError("host tool requires a file name and one C source")
    source = (root / request.source).resolve()
    includes = tuple((root / directory).resolve() for directory in request.includes)
    inputs = tuple((root / path).resolve() for path in request.inputs)
    if environment is None:
        environment = _compiler_environment()
    sdk_args, sdk_inputs = host_sdk(compiler.xcrun, compiler.sdk, environment=_environment_values(environment))
    command = (str(compiler.path), *sdk_args, *request.flags, *(f"-I{path}" for path in includes))
    token = _id(root, source, name, command, compiler.inputs, inputs, environment)
    output = run.directory / "host-tools" / token / name
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_name(f".{output.name}.tmp")
    # Use the same cwd as Ninja for native relative depfile paths. Keeping the
    # compiler output on a separate inode lets a running consumer finish safely.
    def spelled(path):
        return os.path.relpath(path, run.cwd)

    compile_argv = [*_environment_argv(environment), *command, "-MD", "-MF", spelled(f"{output}.d"),
                    "-MQ", spelled(output), spelled(source), "-o", spelled(temporary)]
    action = ninja_graph.action_invocation(
        "run", "--remove", spelled(temporary), "--chmod-readonly", spelled(temporary),
        "--move", spelled(temporary), spelled(output), "--", *compile_argv)
    graph = Graph()
    graph.rule("host_native_tool", "$host_command", depfile=True, audit=True, runner=True)
    graph.edge([output], "host_native_tool", [source],
               implicit=tuple(dict.fromkeys((*compiler.inputs, *sdk_inputs, *inputs))),
               variables={"host_command": action})
    run.register(f"host-native-tool-{token}", graph)
    return output


@dataclass(frozen=True)
class HostCompilerIdentity:
    """The graph's checked compiler invocation, version, and selected SDK."""

    command: tuple[str, ...]
    version: str
    sdk_inputs: tuple[Path, ...]


@dataclass
class HostBuildFailure(Exception):
    """A failed Ninja request, with the compiler or linker diagnostics."""

    command: tuple[str, ...]
    output: str

    def __str__(self) -> str:
        return shlex.join(self.command) + "\n" + self.output if self.command else self.output


_IncludePaths = dict[Path | HostHeader | HostGenerator, tuple[Path, tuple[Path, ...]]]
_Toolchain = tuple[Path, tuple[str, ...], tuple[str, ...]]


# An undefined weak reference links as null on ELF; ld64 refuses it unless
# undefined symbols are left to dyld, which binds a missing weak import to null
# and still refuses a missing strong symbol when the check starts.
_WEAK_UNDEFINED = ("-Wl,-undefined,dynamic_lookup",) if sys.platform == "darwin" else ()


def _checkout(root: Path) -> Path:
    """The Git checkout holding ``root``, whose ignored ``out/`` takes build output; else ``root``."""
    for directory in (root, *root.parents):
        if (directory / ".git").exists():
            return directory
    return root


class HostBuilder:
    """Build against one live source view; all callers share its Ninja nodes."""

    def __init__(self, root: Path, *, build_root: Path | None = None,
                 cc: str | None = None, sdk: str | None = None, ninja: str | Path | None = None,
                 jobs: int | None = None):
        self.root = root.resolve()
        self.jobs = jobs
        self.environment = _compiler_environment()
        self.compiler = _Compiler.select(self.root, cc, sdk)
        scratch = Path(build_root or os.environ.get("X70_BUILD_ROOT") or _checkout(self.root) / "out")
        token = _id(self.compiler.path, self.compiler.inputs, self.compiler.sdk, self.environment)
        self.workspace = NinjaWorkspace(scratch / "ninja" / _id(self.root) / "host" / token, ninja)
        self.directory = self.workspace.directory

    def _command(self, action: str, *arguments: str | Path) -> str:
        return _command(_ACTION, action, *arguments, environment=self.environment)

    def _build(self, run, *targets: Path, keep_going: bool = False) -> None:
        try:
            with shared_host_build():
                run.build(*targets, jobs=self.jobs, capture_output=True, keep_going=keep_going)
        except subprocess.CalledProcessError as error:
            raise HostBuildFailure(tuple(error.cmd), error.stdout + error.stderr) from error

    def _build_targets(self, run, targets: Sequence[Path], *,
                       unconfirmed: _Toolchain | None = None) -> dict[Path, HostBuildFailure] | None:
        """Build one stage in parallel; isolate failures only when a batch fails.

        A batch that failed, or had nothing to build, leaves the `unconfirmed`
        toolchain answer unchecked. Check it before isolating targets: raise if
        the compiler is broken, and return None if its answer changed."""
        unique = tuple(dict.fromkeys(targets))
        failure = None
        if unique:
            try:
                self._build(run, *unique, keep_going=len(unique) > 1)
                return {}
            except HostBuildFailure as error:
                failure = error
        if unconfirmed is not None and self._toolchain(run) != unconfirmed:
            return None
        if len(unique) <= 1:
            return {unique[0]: failure} if failure else {}
        # Ninja keeps working on independent targets with keep_going. Asking it
        # for each target separately attributes diagnostics and lets it
        # confirm healthy results without accepting stale link products.
        failures = {}
        for target in unique:
            try:
                self._build(run, target)
            except HostBuildFailure as error:
                failures[target] = error
        return failures

    def _toolchain(self, run, *, recorded: bool = False) -> _Toolchain:
        """The checked compiler command. `recorded` takes the answer of the last
        check, if it is readable, for a caller whose own targets repeat it."""
        toolchain = self.directory / "toolchain.json"
        graph = Graph(self.root)
        graph.rule("host_toolchain", "$host_command", depfile=True, audit=True)
        graph.edge([toolchain], "host_toolchain",
                   (*self.compiler.inputs, *_ACTION_INPUTS),
                   variables={"host_command": self._command("toolchain", toolchain,
                                                 self.compiler.path, self.compiler.xcrun, self.compiler.sdk,
                                                 json.dumps(_WARNINGS))})
        run.register("toolchain", graph)
        try:
            answer = self._read_toolchain(toolchain)
        except (OSError, ValueError, KeyError, TypeError):
            toolchain.unlink(missing_ok=True)  # Ninja then runs the check again.
        else:
            if recorded:
                return answer
        self._build(run, toolchain)
        return self._read_toolchain(toolchain)

    @staticmethod
    def _read_toolchain(toolchain: Path) -> _Toolchain:
        data = json.loads(toolchain.read_text())
        return toolchain, tuple(data["command"]), tuple(data["warnings"])

    def compiler_identity(self) -> HostCompilerIdentity:
        """Return compiler provenance from its declared toolchain check."""
        with self.workspace.locked() as run:
            path, _, _ = self._toolchain(run)
            data = json.loads(path.read_text())
            return HostCompilerIdentity(tuple(data["command"]), data["version"],
                                        tuple(Path(name) for name in data["sdk"]))

    def _include(self, run, include: Path | HostHeader | HostGenerator) -> tuple[Path, tuple[Path, ...]]:
        if isinstance(include, Path):
            return (self.root / include).resolve(), ()
        graph = Graph(self.root)
        if isinstance(include, HostHeader):
            token = _id("header", include.name, include.text)
            directory = self.directory / "generated" / token
            header = directory / _relative_member(include.name)
            graph.rule("host_header", "$host_command", audit=True)
            graph.edge([header], "host_header", _ACTION_INPUTS,
                       variables={"host_command": self._command("header", header, json.dumps(include.text))})
            outputs = (header,)
        else:
            if not include.outputs or len(set(include.outputs)) != len(include.outputs):
                raise ValueError(f"declare unique outputs for {include.script}")
            script = (self.root / include.script).resolve()
            inputs = tuple((self.root / path).resolve() for path in include.inputs)
            token = _id("generator", script, include.firmware, include.outputs, inputs, include.arguments)
            directory = self.directory / "generated" / token
            receipt = directory / "inputs.json"
            outputs = tuple(directory / _relative_member(name) for name in include.outputs)
            if receipt in outputs:
                raise ValueError(f"inputs.json is reserved for the generator receipt: {script}")
            graph.rule("host_generate", "$host_command", depfile=True, audit=True)
            graph.edge([receipt], "host_generate",
                       (script, *((self.root / "tools/firmware_registry.py",) if include.firmware is not None else ()),
                        *inputs, _GENERATE, ninja_graph.PYTHON),
                       implicit_outputs=outputs,
                       variables={"host_command": _command(_GENERATE, receipt, script, include.firmware or "",
                                                     json.dumps(include.outputs), json.dumps(include.arguments),
                                                     environment=self.environment)})
        run.register(f"generated-{token}", graph)
        return directory, outputs

    def generate(self, request: HostGenerator) -> Path:
        """Request a generator's declared read-only members and return their directory."""
        with self.workspace.locked() as run:
            directory, outputs = self._include(run, request)
            self._build(run, *outputs)
            return directory

    def _translation_unit(self, run, request: HostObject,
                toolchain: _Toolchain, include_paths: _IncludePaths | None = None) -> tuple[Path, tuple[str, ...], tuple[Path, ...]]:
        resolved, compiler, warnings = toolchain
        if include_paths is None:
            include_paths = {}

        def resolve_include(include: Path | HostHeader | HostGenerator):
            if include not in include_paths:
                include_paths[include] = self._include(run, include)
            return include_paths[include]

        if isinstance(request.source, HostGeneratedSource):
            directory, _ = resolve_include(request.source.generator)
            source = directory / request.source.name
        else:
            source = (self.root / request.source).resolve()
        includes = [resolve_include(include) for include in request.includes]
        command = (*compiler, *request.flags, *(warnings if request.optional_warnings else ()),
                   *(f"-I{directory}" for directory, _ in includes),
                   *stock_facts.include_flags())
        prerequisites = tuple(dict.fromkeys(path for _, outputs in includes for path in outputs
                                             if path != source))
        return source, command, prerequisites

    def _object(self, run, request: HostObject,
                toolchain: _Toolchain, include_paths: _IncludePaths | None = None) -> Path:
        source, command, prerequisites = self._translation_unit(run, request, toolchain, include_paths)
        resolved, _, _ = toolchain
        token = _id(source, command)
        output = self.directory / "objects" / f"{token}.o"
        graph = Graph(self.root)
        graph.rule("host_compile", "$host_command", depfile=True, audit=True)
        graph.edge([output], "host_compile", [source],
                   implicit=(resolved, *self.compiler.inputs, *_ACTION_INPUTS),
                   order=prerequisites,
                   variables={"host_command": self._command("compile", output, source, *command)})
        run.register(f"object-{token}", graph)
        return output

    def check_syntax(self, request: HostObject) -> Path:
        """Check one translation unit and return its read-only success receipt.

        The request preserves the caller's flags. No object or executable is
        emitted, and a compiler refusal raises HostBuildFailure.
        """
        with self.workspace.locked() as run:
            toolchain = self._toolchain(run)
            source, command, prerequisites = self._translation_unit(run, request, toolchain)
            resolved, _, _ = toolchain
            token = _id("syntax", source, command)
            output = self.directory / "syntax" / f"{token}.ok"
            graph = Graph(self.root)
            graph.rule("host_syntax", "$host_command", depfile=True, audit=True)
            graph.edge([output], "host_syntax", [source],
                       implicit=(resolved, *self.compiler.inputs, *_ACTION_INPUTS),
                       order=prerequisites,
                       variables={"host_command": self._command("syntax", output, source, *command)})
            run.register(f"syntax-{token}", graph)
            self._build(run, output)
            return output

    def build_object(self, request: HostObject) -> Path:
        """Return a read-only object path. Later builds replace it atomically."""
        with self.workspace.locked() as run:
            output = self._object(run, request, self._toolchain(run))
            self._build(run, output)
            return output

    def build_tool(self, request: HostTool) -> Path:
        """Return a read-only executable path. Later builds replace it atomically."""
        with self.workspace.locked() as run:
            output = _register_tool(run, self.root, request, self.compiler, environment=self.environment)
            self._build(run, output)
            return output

    def build_check(self, request: HostLink | manifest.Check) -> Path:
        """Return a generation-specific executable path; do not run the check."""
        if isinstance(request, manifest.Check):
            request = manifest_target(request)
        return self._link(request, shared=False)

    def build_library(self, request: HostLink) -> Path:
        """Return a generation-specific library path suitable for loading."""
        return self._link(request, shared=True)

    def build_checks(self, requests: Sequence[HostLink]) -> tuple[Path | HostBuildFailure, ...]:
        """Build checks together and return one immutable path or failure per request."""
        return self._build_links(requests, shared=False)

    def _link(self, request: HostLink, *, shared: bool) -> Path:
        result, = self._build_links((request,), shared=shared)
        if isinstance(result, HostBuildFailure):
            raise result
        return result

    def _register_link(self, run, request: HostLink, *, shared: bool,
                       toolchain: _Toolchain, object_paths: dict[HostObject, Path],
                       include_paths: _IncludePaths) -> tuple[str, Path]:
        name = _relative_member(request.name)
        if len(name.parts) != 1 or not request.objects:
            raise ValueError("host link requires a file name and at least one object")
        filename = name.name
        if shared:
            filename += ".dylib" if sys.platform == "darwin" else ".so"
        resolved, compiler, _ = toolchain
        # Do not sort the object or library lists: link order is observable.
        objects = []
        for item in request.objects:
            if isinstance(item, Path):
                objects.append((self.root / item).resolve())
                continue
            if item not in object_paths:
                object_paths[item] = self._object(run, item, toolchain, include_paths)
            objects.append(object_paths[item])
        libraries = tuple(
            item for arg in request.libraries
            for item in (((self.root / arg).resolve(),) if isinstance(arg, Path)
                         else manifest.platform_link_argument(arg)))
        command = (*compiler, *(("-shared",) if shared else ()), *request.flags,
                   *objects, *libraries, *_WEAK_UNDEFINED)
        token = _id(filename, command)
        directory = self.directory / ("libraries" if shared else "checks") / token
        linked = directory / "link" / filename
        graph = Graph(self.root)
        graph.rule("host_link", "$host_command", audit=True)
        graph.edge([linked], "host_link",
                   tuple(dict.fromkeys((*objects, *(arg for arg in libraries if isinstance(arg, Path))))),
                   implicit=(resolved, *self.compiler.inputs, *_ACTION_INPUTS),
                   variables={"host_command": self._command("link", linked, *command)})
        run.register(f"link-{token}", graph)
        return token, linked

    def _register_publication(self, run, token: str, linked: Path) -> tuple[Path, Path]:
        directory = linked.parent.parent
        result = directory / "result.json"
        current = directory / "current" / linked.name
        graph = Graph(self.root)
        graph.rule("host_publish", "$host_command", audit=True)
        graph.edge([result], "host_publish", [linked], implicit_outputs=[current],
                   implicit=_ACTION_INPUTS,
                   variables={"host_command": self._command("publish", linked, result, current)})
        run.register(f"publish-{token}", graph)
        return result, current

    def _build_links(self, requests: Sequence[HostLink], *,
                     shared: bool) -> tuple[Path | HostBuildFailure, ...]:
        if not requests:
            return ()
        with self.workspace.locked() as run:
            try:
                # Every link depends on the toolchain check, so building the
                # links repeats it when one of its declared inputs changed. A
                # request of its own first would load the whole graph twice more.
                toolchain = self._toolchain(run, recorded=True)
                results = self._build_links_with(run, toolchain, requests, shared=shared, confirm=True)
                current = self._toolchain(run, recorded=True)
                if results is None or current != toolchain:
                    results = self._build_links_with(run, current, requests, shared=shared, confirm=False)
            except HostBuildFailure as error:
                return (error,) * len(requests)
            return results

    def _build_links_with(self, run, toolchain: _Toolchain, requests: Sequence[HostLink], *,
                          shared: bool, confirm: bool) -> tuple[Path | HostBuildFailure, ...] | None:
        """One result per request, or None when a `confirm` found another toolchain answer."""
        object_paths: dict[HostObject, Path] = {}
        include_paths: _IncludePaths = {}
        targets: list[tuple[Path, Path] | HostBuildFailure] = []
        for request in requests:
            try:
                token, linked = self._register_link(run, request, shared=shared, toolchain=toolchain,
                    object_paths=object_paths, include_paths=include_paths)
                targets.append(self._register_publication(run, token, linked))
            except (OSError, ValueError) as error:
                targets.append(HostBuildFailure((), str(error)))
        errors = self._build_targets(run, [target[0] for target in targets
                                           if not isinstance(target, HostBuildFailure)],
                                     unconfirmed=toolchain if confirm else None)
        if errors is None:
            return None
        results: list[Path | HostBuildFailure] = []
        for target in targets:
            if isinstance(target, HostBuildFailure):
                results.append(target)
                continue
            result, current = target
            if result in errors:
                results.append(errors[result])
                continue
            try:
                directory = ninja_artifacts.read_result(result)
                member = directory / current.name
                if directory.parent != result.parent / "generations" or current.resolve(strict=True) != member:
                    raise ValueError(f"wrong host artifact generation in {result}: {directory}")
            except (OSError, ValueError, KeyError) as error:
                results.append(HostBuildFailure((), str(error)))
            else:
                results.append(member)
        return tuple(results)

    def run_check(self, check: manifest.Check, timeout: float) -> manifest.CheckResult:
        """Build and run one manifest check."""
        started = time.monotonic()
        try:
            executable = self.build_check(check)
        except (HostBuildFailure, OSError, ValueError) as error:
            return manifest.CheckResult(check, False, time.monotonic() - started,
                                        build_output=str(error))
        return manifest.run_executable(check, executable, self.root, timeout, started)


def main(argv: Sequence[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("check")
    parser.add_argument("--cc", help="host compiler (default: $CC or host compiler policy)")
    parser.add_argument("--jobs", type=int, help="Ninja compiler and linker jobs")
    parser.add_argument("--timeout", type=float, default=60.0, help="check runtime in seconds")
    args = parser.parse_args(argv)
    root = manifest.repository_root()
    checks = manifest.load_checks(root, [args.manifest.resolve()])
    check = next((check for check in checks if check.name == args.check), None)
    if check is None:
        parser.error(f"{args.manifest}: no check named {args.check!r}")
    try:
        result = HostBuilder(root, cc=args.cc, jobs=args.jobs).run_check(check, args.timeout)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    print(f"{'PASS' if result.ok else 'FAIL'} {check.name} ({result.duration:.2f}s)")
    if not result.ok:
        print(result.build_output or result.test_output, file=sys.stderr)
    return 0 if result.ok else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
