"""Emit Ninja graphs and serialize updates to one Ninja state directory."""

from collections import deque
from contextlib import ExitStack, contextmanager
from contextvars import ContextVar
from functools import lru_cache
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import threading

if __package__:
    from . import build_progress, ninja_audit, ninja_reuse
    from .build_gc import directory_lock
    from .ninja_audit import attributed, audit_value, audited_command
else:
    from decomp.tools import build_progress
    from decomp.tools import ninja_audit
    from decomp.tools import ninja_reuse
    from decomp.tools.build_gc import directory_lock
    from decomp.tools.ninja_audit import attributed, audit_value, audited_command
from tools.compute import cpu
from decomp.tools.build_timing import timed
from decomp.tools import ninja_python_inputs, workspace_readers
from decomp.tools.ninja_action import PATH_CHARACTERS, ROOT_TOKEN, ROOT_VARIABLE, inside, relative_text


# Resolve a checkout's virtualenv directory alias, while retaining the
# executable inside the virtualenv (its final symlink can name base Python).
PYTHON = Path(sys.executable).parent.resolve() / Path(sys.executable).name


# Ninja quotes the two names without escaping apostrophes inside them.
MISSING_INPUT = re.compile(
    r"^ninja: error: (?:rebuilding '[^\r\n]+': )?"
    r"'([^\r\n]+)', needed by '[^\r\n]+', missing and no known rule to make it\r?$",
    re.MULTILINE)
MISSING_INPUT_PHONY = re.compile(r"^build (.*): phony$", re.MULTILINE)
SNAPSHOT_TARGETS = "FUJIMOD_NINJA_SNAPSHOT_TARGETS"


# The checkout whose working directory every path and argument is written
# relative to, while a mod build's root is inside it. None writes absolute
# paths, as a build root outside the checkout requires.
_RELATIVE_ROOT: ContextVar[Path | None] = ContextVar("ninja_relative_root", default=None)


@contextmanager
def relative_paths(root):
    """Write paths relative to `root` for the graphs configured inside."""
    token = _RELATIVE_ROOT.set(None if root is None else Path(root).resolve())
    try:
        yield
    finally:
        _RELATIVE_ROOT.reset(token)


def current_root():
    """The checkout root paths are written relative to, or None."""
    return _RELATIVE_ROOT.get()


def execution_root():
    """The root an action writes its paths relative to.

    A step runs in its own process, where the graph's context is gone; the
    rule exports the same root as FUJIMOD_NINJA_ROOT for it."""
    root = current_root()
    if root is None and (value := os.environ.get(ROOT_VARIABLE)):
        return Path(value).resolve()
    return root


def relocated_text(value, root=None):
    """Rewrite every absolute path under `root` as its root-relative form.

    Commands embed paths inside shell quoting, option arguments and JSON, so
    the rewrite is textual; `./` keeps a quoted or bare path a relative one.
    """
    root = current_root() if root is None else Path(root).resolve()
    return relative_text(value, root)


def relocated_path(path, root=None):
    """`path` relative to `root` when it is inside it, else unchanged."""
    root = current_root() if root is None else Path(root).resolve()
    return _relative_to_root(Path(path), root)


@lru_cache(maxsize=None)
def _resolved(directory):
    """Whether `directory` is already its own resolved spelling."""
    return Path(directory) == Path(directory).resolve()


@lru_cache(maxsize=1 << 20)
def _placed_text(directory, path, root):
    """The escaped spelling an edge writes for `path`: joined to the graph's
    directory, then relocated against the root. Edges repeat the same module
    closures, so the spelling is cached."""
    placed = Path(path)
    if directory is not None and not placed.is_absolute():
        placed = Path(directory) / placed
    return escape(_relative_to_root(placed, root), path=True)


# root -> {absolute path inside it: the spelling an edge writes for it}.
_PLACED_INSIDE = {}


def _placed_inside(paths, root):
    """The spellings edges write for absolute `paths` inside `root`, joined.
    A step names about 1,000 module files and every graph names the same
    ones, so each is spelled once for a root, not once for every graph."""
    known = _PLACED_INSIDE.setdefault(root, {})
    try:
        return " ".join(map(known.__getitem__, paths))
    except KeyError:
        for path in paths:
            if path not in known:
                known[path] = _placed_text(None, path, root)
        return " ".join(map(known.__getitem__, paths))


@lru_cache(maxsize=None)
def _all_inside(paths, root):
    return all(inside(path, root) for path in paths)


def _relative_to_root(path, root):
    if root is None or not path.is_absolute():
        return path
    normalized = os.path.normpath(path)
    if normalized == os.fspath(root):
        return Path(".")
    if inside(normalized, root):
        return Path(os.path.relpath(normalized, root))
    return path


def rooted_value(value, root=None):
    """Expand path strings a build file wrote relative to its checkout."""
    root = execution_root() if root is None else Path(root).resolve()
    if root is None:
        return value

    def rewrite(item):
        if isinstance(item, str):
            if item.startswith("./"):
                return os.path.normpath(os.path.join(os.fspath(root), item))
            if item.startswith("@./"):
                return "@" + os.path.normpath(os.path.join(os.fspath(root), item[1:]))
            if item.startswith("-I./"):
                return "-I" + os.path.normpath(os.path.join(os.fspath(root), item[2:]))
            return item
        if isinstance(item, dict):
            return {rewrite(key): rewrite(child) for key, child in item.items()}
        if isinstance(item, (list, tuple)):
            return type(item)(rewrite(child) for child in item)
        return item

    return rewrite(value)


def rebase_paths(value, recorded, execution):
    """Rewrite the paths a configuration recorded in one root to another root.

    A graph that lives inside the checkout spells the checkout's own files
    relative to it, but a configuration the graph writes at build time records
    them absolutely. An action that runs the configuration over a different
    root reads the same files there."""
    recorded, execution = Path(recorded).resolve(), Path(execution)
    prefix = os.fspath(recorded)
    if prefix == os.sep:
        return value

    def rewrite(item):
        if isinstance(item, str):
            if item == prefix or item.startswith(prefix + os.sep):
                return os.path.normpath(os.fspath(execution)) + item[len(prefix):]
            return item
        if isinstance(item, dict):
            return {key: rewrite(child) for key, child in item.items()}
        if isinstance(item, (list, tuple)):
            return type(item)(rewrite(child) for child in item)
        return item

    return rewrite(value)


NINJA_AUDIT_VARIABLE = "$ninja_audit_outputs"
NINJA_AUDIT_PATHS = "$ninja_audit_paths"
# A runner edge's declared inputs, as a file the action runner can confine
# the command to. Empty for an edge that declares none.
NINJA_DECLARED = "$ninja_declared"
DECLARED_DIRECTORY = ".ninja-declared"


def declared_list(paths, directory):
    """Write `paths` once, named by their checkout-relative spelling.

    The list names every input an edge declares, so the action runner can
    refuse a read outside it. Lists are shared between edges that declare the
    same inputs, and the name is the same in every checkout."""
    root = current_root()
    listing = json.dumps(sorted({os.path.normpath(os.fspath(path)) for path in paths}),
                         separators=(",", ":"))
    named = relative_text(listing, root) if root is not None else listing
    path = Path(directory) / (hashlib.sha256(named.encode()).hexdigest()[:32] + ".json")
    if not path.is_file():
        write_if_changed(path, listing)
    return path


def audit_list(paths):
    """A shell word list of absolute paths under the checkout.

    The checkout prefix stays `$FUJIMOD_NINJA_ROOT`, so the manifest reads the
    same in every checkout while each action receives absolute paths for its
    journal. Quoting is done here instead of relying on a later text rewrite."""
    root = current_root()
    words = []
    for path in paths:
        path = Path(os.path.abspath(path))
        if root is not None and path.is_relative_to(root):
            words.append('"' + ROOT_TOKEN + '"/' + shlex.quote(path.relative_to(root).as_posix()))
        else:
            words.append(shlex.quote(os.fspath(path)))
    return " ".join(words)


def runner_command(command, *, directory=None, root=False, audit=False):
    """Invoke the checked-in action runner with a plain argument vector.

    The rule keeps its Ninja variables (`$action`, `$ninja_audit_outputs`) so
    an edge can name the program and outputs it runs with; the runner expands
    them to one argv at execution time. `command` stays unquoted so Ninja
    substitutes it before the shell splits the runner's tail."""
    parts = [os.fspath(relocated_path(PYTHON)), "-m", "decomp.tools.ninja_action", "run"]
    if directory is not None:
        parts += ["--directory", os.fspath(relocated_path(directory))]
    if root:
        parts.append("--root")
    if audit:
        parts += ["--output", NINJA_AUDIT_PATHS]
    parts.append("--declared=" + NINJA_DECLARED)
    words = [part if part in (NINJA_AUDIT_PATHS, "--declared=" + NINJA_DECLARED) else shlex.quote(part)
             for part in parts]
    return " ".join(words) + " -- " + command


def action_invocation(*arguments):
    """A plain argv that runs one step of the checked-in action runner.

    An action may change directory before it runs another program, so the
    interpreter keeps the checkout's absolute spelling; the manifest rewrites
    it to `$FUJIMOD_NINJA_ROOT/.venv/bin/python`."""
    return shlex.join([os.fspath(PYTHON), "-m", "decomp.tools.ninja_action",
                       *map(os.fspath, arguments)])


def shell_relocated(value, root=None):
    """Rewrite absolute paths under `root` as `$FUJIMOD_NINJA_ROOT` references.

    A command may change directory before using an embedded path, so the
    checkout root it started in stays a shell variable. The manifest is the
    same in every checkout; the value is set before the rule's own `cd`.
    """
    root = current_root() if root is None else Path(root).resolve()
    if root is None or str(root) == os.sep:
        return value
    prefix = os.fspath(root)
    rewritten = []
    quoted = None
    index = 0
    while index < len(value):
        character = value[index]
        if character == "\\" and quoted != "'" and index + 1 < len(value):
            rewritten.append(value[index:index + 2])
            index += 2
            continue
        if quoted is None and character in "'\"":
            quoted = character
        elif quoted == character:
            quoted = None
        if value.startswith(prefix, index):
            following = value[index + len(prefix):index + len(prefix) + 1]
            if following == "" or following not in PATH_CHARACTERS:
                if quoted == "'":
                    rewritten.append("'\"$" + ROOT_VARIABLE + "\"'")
                elif quoted == '"':
                    rewritten.append("$" + ROOT_VARIABLE)
                else:
                    rewritten.append('"$' + ROOT_VARIABLE + '"')
                index += len(prefix)
                continue
        rewritten.append(character)
        index += 1
    return "".join(rewritten)


def workspace_manifest(subninjas, *, builddir=".", prefix="subninjas/"):
    lines = ["ninja_required_version = 1.13", "builddir = " + escape(builddir, path=True), ""]
    lines.extend("subninja " + escape(prefix + name, path=True) for name in sorted(subninjas))
    return "\n".join(lines) + "\n"


def workspace_manifest_from(directory, cwd, subninjas):
    """The root manifest of the workspace in `directory` when Ninja runs in `cwd`.

    A workspace inside a checkout-relative build root runs in the checkout,
    so its build directory and subninjas are spelled from there."""
    directory, cwd = Path(directory), Path(cwd)
    if cwd == directory:
        return workspace_manifest(subninjas)
    relative = os.path.relpath(directory, cwd)
    return workspace_manifest(subninjas, builddir=relative, prefix=relative + "/subninjas/")


def workspace_cwd(directory):
    """The directory Ninja runs the workspace in `directory` from.

    The inverse of `workspace_manifest_from`: the root manifest's build
    directory names the workspace relative to where Ninja runs. A manifest
    without one, or with `.`, runs in its own directory."""
    directory = Path(directory)
    for line in (directory / "build.ninja").read_text().splitlines():
        if line.startswith("builddir = "):
            builddir = Path(re.sub(r"\$(.)", r"\1", line.removeprefix("builddir = ")))
            break
    else:
        return directory
    depth = len(builddir.parts) if builddir != Path(".") else 0
    if depth and not builddir.is_absolute() and ".." not in builddir.parts \
            and directory.parts[-depth:] == builddir.parts:
        return directory.parents[depth - 1]
    return directory


def escape(value, *, path=False):
    """Escape a literal Ninja value; commands may intentionally use variables."""
    value = str(value)
    if '\r' in value or '\n' in value or (path and ('|' in value or '\t' in value)):
        raise ValueError(f"value cannot be represented in a Ninja manifest: {value!r}")
    value = value.replace("$", "$$")
    return value.replace(" ", "$ ").replace(":", "$:") if path else value


def write_if_changed(path, text, *, relocate=True):
    """Atomically replace a graph input, preserving its mtime for restat.

    `relocate=False` keeps absolute paths, for a file whose consumer runs in
    another directory and must match names written elsewhere verbatim."""
    path = Path(path)
    # A build root inside the checkout spells every path it writes relative to
    # that checkout, just as the Ninja manifests do. The file is consumed from
    # the same working directory the checkout's actions run in.
    if isinstance(text, str):
        data = text.encode()
        if relocate and (root := execution_root()) is not None:
            data = relative_text(text, root).encode()
    else:
        data = text
        if relocate and (root := execution_root()) is not None and b"\0" not in data:
            try:
                data = relative_text(data.decode(), root).encode()
            except UnicodeDecodeError:
                pass
    try:
        if path.read_bytes() == data:
            return False
    except FileNotFoundError:
        pass
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False) as stream:
        temporary = Path(stream.name)
        try:
            stream.write(data)
            stream.close()
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)
    return True


class Graph:
    def __init__(self, directory=None, *, command_directory=None):
        self.directory = Path(directory) if directory else None
        self.command_directory = Path(command_directory).resolve() if command_directory else None
        self.lines = ["ninja_required_version = 1.13", ""]
        self._rule_commands = {}
        self._audited_rules = set()
        self._runner_audited = set()
        self._runner_rules = set()

    def rule(self, name, command, depfile=False, console=False, *, restat=True, generator=False, audit=False,
             runner=False, python_inputs=True):
        """Add a rule. `python_inputs=False` keeps the modules a Python command
        imports out of its edges' inputs, for an edge that names them itself."""
        if runner:
            command = runner_command(command, directory=self.directory,
                                     root=current_root() is not None, audit=audit)
            self._runner_rules.add(name)
        else:
            if self.directory:
                command = "cd " + escape(shlex.quote(os.fspath(relocated_path(self.directory)))) + " && " + command
            if current_root() is not None:
                # Step actions run in their own process and address the same root,
                # so export it rather than only setting a shell variable.
                command = ROOT_VARIABLE + "=$$(pwd) && export " + ROOT_VARIABLE + " && " + command
            if audit:
                command = audited_command(command)
        if audit:
            self._audited_rules.add(name)
            if runner:
                self._runner_audited.add(name)
        if python_inputs:
            self._rule_commands[name] = command
        self.lines += [f"rule {name}", "  command = " + command,
                       f"  description = {name.replace('_', ' ')} $out"]
        if restat:
            self.lines.append("  restat = 1")
        if depfile:
            self.lines += ["  depfile = " + ("$out.d" if depfile is True else depfile), "  deps = gcc"]
        if console:
            self.lines.append("  pool = console")
        if generator:
            self.lines.append("  generator = 1")

    def edge(self, outputs, rule, inputs=(), implicit=(), order=(), variables=None, *, implicit_outputs=()):
        def physical(p):
            return Path(self.directory / p if self.directory and not Path(p).is_absolute() else p)

        directory, root = (os.fspath(self.directory) if self.directory else None), current_root()

        def paths(items):
            return " ".join(_placed_text(directory, os.fspath(p), root) for p in items)

        if rule in self._audited_rules:
            if variables and {"command", "ninja_audit_outputs", "ninja_audit_paths"} & variables.keys():
                raise ValueError("audited Ninja edges must not override the rule command or audit outputs")
            outputs, implicit_outputs = tuple(outputs), tuple(implicit_outputs)
            if rule in self._runner_audited:
                variables = dict(variables or {}, ninja_audit_paths=audit_list(
                    [physical(path) for path in (*outputs, *implicit_outputs)]))
            else:
                first = physical(outputs[0] if outputs else implicit_outputs[0])
                variables = dict(variables or {}, ninja_audit_outputs=audit_value(
                    [physical(path) for path in (*outputs, *implicit_outputs)],
                    sidecar_directory=first.parent.parent / ".ninja-audit-outputs",
                    relative_to=current_root()))
        # A cache keys the edge on its declared inputs. A repository Python
        # tool also reads its source and every repository module it imports,
        # so those files are part of what the command reads.
        placed_implicit = None
        if (template := self._rule_commands.get(rule)) is not None:
            values = dict(variables or {}, out=" ".join(map(os.fspath, outputs)),
                          in_newline="\n".join(map(os.fspath, inputs)))
            values.setdefault("in", " ".join(map(os.fspath, inputs)))
            command = ninja_python_inputs.expanded_command(template, values)
            # A command's relative paths are relative to Ninja's directory,
            # not to the directory the graph writes its inputs against.
            command_directory = (self.command_directory or current_root()
                                 or (self.directory if self.directory else ROOT))
            spell_base = self.directory or command_directory
            explicit = []
            for path in inputs:
                path = Path(path)
                explicit.append(os.path.normpath(path if path.is_absolute() else spell_base / path))
            absolute = list(explicit)
            for path in implicit:
                path = Path(path)
                absolute.append(os.path.normpath(path if path.is_absolute() else spell_base / path))
            relocate = self.directory is not None or self.command_directory is not None
            same_directory = relocate and _resolved(spell_base) and Path(command_directory) == Path(spell_base)
            if (self.directory is not None and root is not None and os.path.isabs(directory)
                    and _resolved(spell_base) and _resolved(command_directory)):
                # Neither directory is reached through a link, so a spelling
                # relative to one of them, joined to it again, is the file's
                # absolute path, and a file inside the root is written by that
                # path alone. Keep the module closures absolute: thousands of
                # them per edge would otherwise be respelled for every graph.
                closures = (
                    tuple(ninja_python_inputs.script_inputs(explicit, directory=spell_base, absolute=True)),
                    tuple(ninja_python_inputs.command_inputs(command, directory=command_directory, absolute=True)),
                    tuple(ninja_python_inputs.file_inputs(command, directory=command_directory, absolute=True)))
                within = os.fspath(root)
                if all(inside(path, within) for path in absolute) and all(
                        _all_inside(closure, within) for closure in closures):
                    placed_implicit = tuple(dict.fromkeys(
                        (*absolute, *closures[0], *closures[1], *closures[2])))
            if placed_implicit is not None:
                implicit = placed_implicit
            elif same_directory:
                found = ninja_python_inputs.command_inputs(command, directory=command_directory)
                named = ninja_python_inputs.file_inputs(command, directory=command_directory)
                scripts = ninja_python_inputs.script_inputs(explicit, directory=spell_base)
                # The module closures are already normalized and relative to
                # this directory; respelling thousands of them per edge would
                # dominate graph construction.
                implicit = tuple(dict.fromkeys((*(os.path.relpath(path, spell_base) for path in absolute),
                                                *scripts, *found, *named)))
            else:
                found = ninja_python_inputs.command_inputs(command, directory=command_directory)
                named = ninja_python_inputs.file_inputs(command, directory=command_directory)
                scripts = ninja_python_inputs.script_inputs(explicit, directory=spell_base)
                absolute += [os.path.normpath(spell_base / path) for path in scripts]
                absolute += [os.path.normpath(command_directory / path) for path in (*found, *named)]
                # A graph with no fixed command directory can be registered in a
                # workspace outside the checkout. Keep these paths absolute until
                # paths() applies the workspace's relocation context.
                implicit = tuple(dict.fromkeys(absolute))
                if relocate:
                    implicit = tuple(os.path.relpath(path, spell_base) for path in implicit)
        if rule in self._runner_rules:
            base = os.fspath(self.command_directory or current_root() or self.directory or ROOT)

            def absolute(p):
                # Strings, not Paths: a Python step declares about 1,000 files.
                p = os.fspath(p)
                if directory is not None and not os.path.isabs(p):
                    p = os.path.join(directory, p)
                return os.path.normpath(os.path.join(base, p))

            if placed_implicit is None:
                declared = [absolute(p) for p in (*inputs, *implicit, *order)]
            else:
                declared = [*map(absolute, inputs), *placed_implicit, *map(absolute, order)]
            if declared:
                first = Path(absolute(outputs[0] if outputs else implicit_outputs[0]))
                variables = dict(variables or {}, ninja_declared=audit_list(
                    [declared_list(declared, first.parent.parent / DECLARED_DIRECTORY)]))
        line = "build " + paths(outputs)
        if implicit_outputs:
            line += " | " + paths(implicit_outputs)
        line += ": " + rule
        if inputs:
            line += " " + paths(inputs)
        if implicit:
            line += " | " + (paths(implicit) if placed_implicit is None else _placed_inside(placed_implicit, root))
        if order:
            line += " || " + paths(order)
        self.lines.append(line)
        if variables:
            for key, value in variables.items():
                text = escape(shell_relocated(value))
                if rule in self._runner_rules:
                    text = text.replace("$$" + ROOT_VARIABLE, ROOT_TOKEN)
                self.lines.append(f"  {key} = {text}")

    def text(self):
        return "\n".join(self.lines) + "\n"

    def write(self, path):
        return write_if_changed(path, self.text())


ROOT = Path(__file__).resolve().parents[2]
MINIMUM_NINJA = (1, 13)


def _ninja_version(path):
    try:
        info = path.stat()
    except OSError:
        return None
    return _probe_ninja_version(path, (info.st_dev, info.st_ino, info.st_size, info.st_ctime_ns))


@lru_cache(maxsize=32)
def _probe_ninja_version(path, _file_identity):
    try:
        completed = subprocess.run([os.fspath(path), '--version'], cwd=ROOT,
                                   capture_output=True, text=True)
    except OSError:
        return None
    match = re.match(r'(\d+)\.(\d+)', completed.stdout.strip())
    return (int(match[1]), int(match[2])) if completed.returncode == 0 and match else None


def _mise_ninja():
    """The checkout's pinned Ninja, even when PATH prefers an older system one."""
    mise = shutil.which('mise')
    if mise is None:
        return None
    completed = subprocess.run([str(Path(mise).resolve()), 'which', 'ninja'], cwd=ROOT,
                               env=dict(os.environ, MISE_OFFLINE='1'), capture_output=True, text=True)
    if completed.returncode:
        return None
    selected = Path(completed.stdout.strip())
    return selected if selected.is_absolute() and selected.is_file() and os.access(selected, os.X_OK) else None


def find_ninja(ninja=None):
    """The Ninja executable a graph uses; a PATH Ninja older than 1.13 falls back to the mise pin."""
    discovered = ninja is None
    found = shutil.which(os.fspath(ninja) if ninja is not None else "ninja")
    if found is None:
        raise FileNotFoundError("Ninja 1.13 or later is required")
    selected = Path(found).absolute()
    if selected.resolve().name == "mise":
        selected = _mise_ninja()
        if selected is None:
            raise FileNotFoundError('mise did not resolve an installed Ninja executable')
    elif discovered:
        version = _ninja_version(selected)
        if version is None or version < MINIMUM_NINJA:
            pinned = _mise_ninja()
            if pinned is not None and (_ninja_version(pinned) or (0, 0)) >= MINIMUM_NINJA:
                selected = pinned
            else:
                shown = '.'.join(map(str, version)) if version else 'an unknown version'
                raise FileNotFoundError(f'Ninja 1.13 or later is required; PATH has {shown}')
    return selected


class NinjaWorkspace:
    """One owner for Ninja's log, dependency database and registered subninjas."""

    def __init__(self, directory, ninja=None, *, build_root=None, working=None, read_after_build=True):
        """`read_after_build=False` says no path into the workspace is used once its lock is
        released, so a collector may take its files as soon as no build holds that lock."""
        self.directory = Path(directory).resolve()
        self.read_after_build = read_after_build
        self.build_root = self.directory if build_root is None else Path(build_root).resolve()
        self.working = None if working is None else Path(working).resolve()
        self.ninja = find_ninja(ninja)

    @property
    def context_root(self):
        """The checkout root the graphs are written relative to, or None.

        Ninja's working directory is the checkout when its build root is
        inside that checkout, so sources, tools and outputs share it.
        """
        if (self.working is None or not self.build_root.is_relative_to(self.working)
                or not self.directory.is_relative_to(self.working)):
            return None
        return self.working

    @property
    def cwd(self):
        """The directory Ninja runs in: the checkout, or the state directory."""
        return self.context_root or self.directory

    @contextmanager
    def _writer(self):
        """Hold the workspace's lock, and its files for as long as this process may read them."""
        with directory_lock(self.directory) as lock:
            if self.read_after_build:
                workspace_readers.hold(self.directory)
            yield lock

    @contextmanager
    def locked(self, *, batchable=False):
        """Keep the lease across every stage of a request.

        The lease takes its CPU slots before the workspace lock: a slot holder
        can wait for a workspace (a Ninja edge that runs another request), so a
        workspace holder never waits for slots.

        A request whose graph several requests extend together asks for a
        `batchable` lease: inside `run_batch` it shares the workspace with the
        other requests of the batch, and its builds are merged with theirs.
        Any other lease is exclusive and its builds run at once, so an edge
        that needs another workspace never waits for one a paused request holds."""
        with relative_paths(self.context_root):
            if batchable and (batch := getattr(_BATCHED, "batch", None)) is not None:
                yield batch.lease(self)
                return
            try:
                with cpu.slots(1, label="build jobs"), self._writer() as lock:
                    yield _LockedWorkspace(self, lock)
            finally:
                try:
                    from . import build_gc, build_scratch

                    build_gc.schedule(build_scratch.build_root(), repo_root=ROOT)
                except (ImportError, OSError):
                    pass


class _LockedWorkspace:
    def __init__(self, workspace, lock):
        self.directory = workspace.directory
        self.build_root = workspace.build_root
        self.cwd = workspace.cwd
        self.context_root = workspace.context_root
        self.subninjas = self.directory / "subninjas"
        self.ninja = workspace.ninja
        self._lock = lock
        self._registered = None
        self._manifest_dirty = True

    def register(self, name, graph):
        """Add or update a subninja without changing the mtime of identical text."""
        self._lock.fileno()
        if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]*", name):
            raise ValueError(f"invalid Ninja subninja name: {name!r}")
        filename = name if name.endswith(".ninja") else name + ".ninja"
        path = self.subninjas / filename
        write_if_changed(path, graph.text() if isinstance(graph, Graph) else graph)
        if self._registered is not None and filename not in self._registered:
            self._registered.add(filename)
            self._manifest_dirty = True
        return path

    def _write_manifest(self):
        # Ninja discards recorded dependencies for edges absent during log
        # compaction. Keep every registered subninja in the root, including
        # unrelated requests whose outputs are retained.
        text = workspace_manifest_from(self.directory, self.cwd, self._registered)
        write_if_changed(self.directory / "build.ninja", text)
        self._manifest_dirty = False

    def _path_exists(self, path):
        candidate = Path(path)
        if not candidate.is_absolute():
            candidate = self.cwd / candidate
        return candidate.exists()

    def _node(self, path):
        """The one name Ninja has for `path`, however the caller spells it.

        Ninja drops `./` and `..`, and a manifest names files in the checkout it
        runs from relative to that checkout. Anywhere else an absolute and a
        relative name stay two nodes."""
        path = os.path.normpath(path)
        root = self.context_root
        return os.path.relpath(path, root) if root is not None and inside(path, root) else path

    def register_missing_inputs(self, paths):
        """Give absent input paths phony edges in the one missing-inputs subninja (absent ones only, each once).
        Returns whether the subninja changed."""
        subninja = self.subninjas / "missing-inputs.ninja"
        try:
            content = subninja.read_text()
        except FileNotFoundError:
            content = ""

        recorded = [re.sub(r"\$(.)", r"\1", encoded) for encoded in MISSING_INPUT_PHONY.findall(content)]
        nodes = dict.fromkeys(self._node(path) for path in (*recorded, *paths))
        updated = "".join(f"build {escape(node, path=True)}: phony\n"
                          for node in nodes if not self._path_exists(node))
        if not subninja.exists() and not updated:
            return False
        if subninja.exists() and content == updated:
            return False
        self.register("missing-inputs", updated)
        return True

    @timed
    def build(self, *targets, manifest=None, verbose=False, jobs=None, env=None,
              capture_output=False, live=False, keep_going=False):
        """Ask Ninja to update only the requested targets under the held lease. With
        `keep_going`, Ninja runs every edge whose inputs are ready before it reports failure."""
        lock_fd = self._lock.fileno()
        if not targets:
            raise ValueError("a Ninja request must name at least one target")
        if jobs is not None and jobs < 1:
            raise ValueError("Ninja job count must be positive")
        if self._registered is None:
            self.subninjas.mkdir(exist_ok=True)
            self._registered = {path.name for path in self.subninjas.glob("*.ninja")}
        if self._manifest_dirty:
            self._write_manifest()
        if journal := os.environ.get(SNAPSHOT_TARGETS):
            # Include warm requests. The Ninja log only records executed edges.
            entry = json.dumps([str(self.directory), *map(os.fspath, targets)]).encode() + b"\n"
            with open(journal, 'ab', buffering=0) as stream:
                stream.write(entry)
        # A tracked LFS pointer exists as far as Ninja is concerned. Resolve the
        # requested targets' source closure before timestamp checks or execution.
        # Ask Ninja for reachability rather than maintaining a second input graph.
        from tools.workspace import lfs

        def spelled(path):
            path = Path(path)
            if self.cwd == self.directory or not path.is_absolute():
                return os.fspath(path)
            return os.path.relpath(path, self.cwd)

        entrypoint = ['-f', spelled(self.directory / "build.ninja" if manifest is None else manifest)]
        requested = [spelled(target) for target in targets]
        declared = subprocess.run([os.fspath(self.ninja), *entrypoint, '-t', 'inputs', '-0', '-E',
                                   *requested], cwd=self.cwd,
                                  capture_output=True, check=True).stdout
        sources = [(self.cwd / os.fsdecode(path)).resolve() if not os.path.isabs(os.fsdecode(path))
                   else Path(os.fsdecode(path))
                   for path in declared.split(b'\0') if path]
        environment = os.environ if env is None else env
        lfs.resolve_inputs(sources, ROOT, offline=environment.get('GIT_ALLOW_PROTOCOL') == '', env=env)
        # Inputs that arrived after a CI restore with their recorded content keep the restored outputs.
        ninja_reuse.settle(environment)
        # The lease holds one slot, Ninja's implicit job. Its jobserver adds
        # free slots while Ninja keeps every job busy and gives back the ones
        # it leaves idle. An edge that starts its own Ninja joins the
        # jobserver it inherits through MAKEFLAGS.
        base = dict(os.environ if env is None else env, **{cpu.HELD: os.environ.get(cpu.HELD, "1")})
        # Commands that name the checkout as `$FUJIMOD_NINJA_ROOT` are expanded
        # by Ninja's shell before any action runner starts.
        if self.context_root is not None:
            base[ROOT_VARIABLE] = os.fspath(self.cwd)
        else:
            # A build root outside the checkout spells every path absolutely.
            # Actions must keep that spelling: a relative depfile names the
            # same file as a different Ninja node, so changes do not reach its
            # consumers.
            base.pop(ROOT_VARIABLE, None)
        with ExitStack() as serving:
            if cpu.inherited_jobserver(base):
                environment = base
            else:
                makeflags = serving.enter_context(cpu.jobserver(jobs or cpu.available(), label="build jobs"))
                environment = dict(base, MAKEFLAGS=makeflags)
            # An audited session learns which test asked for each build, and
            # why Ninja ran each edge of it.
            environment = attributed(environment, targets)
            reasons = ninja_audit.reasons(environment)

            def run(*, dry_run=False, capture=capture_output, live_output=live, check=True):
                command = [os.fspath(self.ninja)]
                command.extend(entrypoint)
                if dry_run:
                    command.append("-n")
                elif reasons is not None:
                    command.extend(("-d", "explain"))
                if verbose:
                    command.append("-v")
                command.extend(("-k", "0") if keep_going else ())
                command.extend(requested)
                return build_progress.ninja(command, cwd=self.cwd, env=environment,
                                            pass_fds=(lock_fd,), capture_output=capture,
                                            live=live_output, check=check,
                                            reasons=None if dry_run else reasons)

            try:
                return run()
            except subprocess.CalledProcessError:
                # Ninja stops at the first missing input, so a dry run names
                # one removed path at a time. Give each a phony edge until the
                # plan is whole; every round adds a path, so the loop ends.
                repaired = False
                while True:
                    preview = run(dry_run=True, capture=True, live_output=False, check=False)
                    output = (preview.stdout or "") + (preview.stderr or "")
                    missing = dict.fromkeys(MISSING_INPUT.findall(output))
                    if not missing or not self.register_missing_inputs(missing):
                        break
                    repaired = True
                    if self._manifest_dirty:
                        self._write_manifest()
                if not repaired:
                    raise
                return run()


_BATCHED = threading.local()


class SubninjaConflict(RuntimeError):
    """Two requests of one batch registered different graphs under one subninja name."""


class _BatchedWorkspace:
    """One request's view of a workspace its batch holds the lease on.

    Registering subninjas writes through to the lease. A build waits for the
    batch, which asks Ninja for every waiting request's targets at once."""

    def __init__(self, batch, base):
        self._batch = batch
        self._base = base
        self.directory = base.directory
        self.build_root = base.build_root
        self.cwd = base.cwd
        self.context_root = base.context_root
        self.subninjas = base.subninjas
        self.ninja = base.ninja

    def register(self, name, graph):
        text = graph.text() if isinstance(graph, Graph) else graph
        owner = self._batch.subninjas.get(name)
        if owner is not None and owner[1] != text and owner[0] is not _BATCHED.job and not owner[0].done:
            # Another request in this batch still needs the subninja as it is.
            raise SubninjaConflict(f"Ninja subninja {name} is registered with different graphs by requests in one batch")
        self._batch.subninjas[name] = _BATCHED.job, text
        return self._base.register(name, text)

    def register_missing_inputs(self, paths):
        return self._base.register_missing_inputs(paths)

    def build(self, *targets, manifest=None, verbose=False, jobs=None, env=None,
              capture_output=False, live=False, keep_going=False):
        if not targets:
            raise ValueError("a Ninja request must name at least one target")
        if jobs is not None and jobs < 1:
            raise ValueError("Ninja job count must be positive")
        return self._batch.build(self._base, targets, dict(
            manifest=manifest, verbose=verbose, jobs=jobs, env=env,
            capture_output=capture_output, live=live, keep_going=keep_going))


class _Job:
    def __init__(self, function):
        self.function = function
        self.resume = threading.Event()
        self.blocked = None  # (lease, targets, options) while the request waits for Ninja
        self.answer = None   # what the waiting build returns, or the exception it raises
        self.done = False
        self.value = None
        self.error = None


class _Batch:
    """Runs requests one at a time, each until its next Ninja build.

    Only one request executes Python at any moment, so shared state sees the
    same sequence of calls a serial run makes, only interleaved at builds. When
    every request is waiting on a build, the batch makes one Ninja call per
    workspace for all their targets, so Ninja schedules edges across requests."""

    def __init__(self, stack):
        self._stack = stack
        self._leases = {}
        self.subninjas = {}  # subninja name -> (the request that registered it, its text)
        self._yielded = threading.Event()

    def lease(self, workspace):
        base = self._leases.get(workspace.directory)
        if base is None:
            lock = self._stack.enter_context(workspace._writer())
            base = self._leases[workspace.directory] = _LockedWorkspace(workspace, lock)
        return _BatchedWorkspace(self, base)

    def build(self, base, targets, options):
        job = _BATCHED.job
        job.blocked = (base, targets, options)
        self._yielded.set()
        job.resume.wait()
        job.resume.clear()
        answer, job.answer = job.answer, None
        if isinstance(answer, BaseException):
            raise answer
        return answer

    def _main(self, job):
        _BATCHED.batch, _BATCHED.job = self, job
        try:
            job.value = job.function()
        except BaseException as error:  # noqa: BLE001 - reported to the caller of run_batch
            job.error = error
        job.done = True
        self._yielded.set()

    def advance(self, job, *, start=False):
        if start:
            threading.Thread(target=self._main, args=(job,), daemon=True).start()
        else:
            job.resume.set()
        self._yielded.wait()
        self._yielded.clear()

    def execute(self, waiting):
        """Answer every waiting build, with one Ninja call for each workspace."""
        groups = {}
        for job in waiting:
            groups.setdefault(id(job.blocked[0]), []).append(job)
        for jobs in groups.values():
            base = jobs[0].blocked[0]
            # A build that sets its own environment or streams its output is not merged.
            first = next((job.blocked[2] for job in jobs
                          if job.blocked[2]["env"] is None and not job.blocked[2]["live"]), None)
            merging = [job for job in jobs if first is not None and
                       job.blocked[2]["env"] is None and not job.blocked[2]["live"] and
                       job.blocked[2]["manifest"] == first["manifest"] and
                       job.blocked[2]["verbose"] == first["verbose"]]
            separate = jobs
            if len(merging) > 1:
                targets = list(dict.fromkeys(target for job in merging for target in job.blocked[1]))
                options = [job.blocked[2] for job in merging]
                capture = any(option["capture_output"] for option in options)
                limits = [option["jobs"] for option in options if option["jobs"] is not None]
                try:
                    merged = base.build(*targets, manifest=first["manifest"], verbose=first["verbose"],
                                        jobs=max(limits) if limits else None,
                                        capture_output=capture, keep_going=True)
                except Exception:  # noqa: BLE001 - each request repeats its own build, for its own diagnostics
                    pass
                else:
                    for index, job in enumerate(merging):
                        job.answer = merged if index == 0 else subprocess.CompletedProcess(
                            merged.args, merged.returncode, "" if capture else None, "" if capture else None)
                    separate = [job for job in jobs if job not in merging]
            for job in separate:
                _, targets, options = job.blocked
                try:
                    job.answer = base.build(*targets, **options)
                except BaseException as error:  # noqa: BLE001 - raised in the request that asked
                    job.answer = error
        for job in waiting:
            job.blocked = None


def run_batch(functions, *, limit=12):
    """Call each function (a request's build) and return its value or exception, in order.

    `limit` requests are in flight at once. A function that takes a
    `NinjaWorkspace.locked()` lease shares it with the others in the batch;
    the batch holds the lease and the CPU slots until it is done."""
    functions = list(functions)
    jobs = [_Job(function) for function in functions]
    queue, active = deque(jobs), []
    with cpu.slots(1, label="build jobs"), ExitStack() as stack:
        batch = _Batch(stack)
        while queue or active:
            while queue and len(active) < limit:
                job = queue.popleft()
                active.append(job)
                batch.advance(job, start=True)
            active = [job for job in active if not job.done]
            waiting = [job for job in active if job.blocked is not None]
            if not waiting:
                continue
            batch.execute(waiting)
            for job in waiting:
                batch.advance(job)
    try:
        from . import build_gc, build_scratch

        build_gc.schedule(build_scratch.build_root(), repo_root=ROOT)
    except (ImportError, OSError):
        pass
    return [job.error if job.error is not None else job.value for job in jobs]
