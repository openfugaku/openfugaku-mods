"""Use Ninja's manifest regeneration gate to protect a configured mod request."""

import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

from decomp.tools import build_progress
from decomp.tools.ninja_graph import (Graph, PYTHON, action_invocation, escape, relocated_path,
                                       write_if_changed)


_STALE = "Saved mod build needs configuration; rerun without --replay."
_COMPILER_ENV = ("CPATH", "C_INCLUDE_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX")


def _output_text(value: str | bytes | None) -> str:
    if isinstance(value, bytes):
        return value.decode(errors="replace")
    return value or ""


class NeedsConfiguration(ValueError):
    """The saved graph cannot satisfy this request; configure it first."""


def compiler_environment():
    return {key: os.environ[key] for key in _COMPILER_ENV if key in os.environ}


def register(path: Path, inputs, environment_plans, qualified_at: int, *,
             configured: Path | None = None) -> None:
    """Save an entry manifest for a successfully configured and checked graph.

    Ninja checks its entry manifest before any requested build targets. Its
    usual restat behavior lets it update a compiler object and find the same
    link shape without invoking the refusal rule. A changed configuration
    input makes it refuse, before reaching verification or publication.
    """
    graph = Graph()
    reconfigure = (f"{shlex.quote(os.fspath(relocated_path(PYTHON)))}"
                   " -m decomp.tools.ninja_action fail --message " + shlex.quote(_STALE))
    graph.rule("arm32_reconfigure", reconfigure,
               generator=True, runner=True)
    graph.edge([path], "arm32_reconfigure", sorted(set(inputs)))
    if configured is None:
        configured = path.parent / "build.ninja"
        if not configured.is_file():
            configured = path.parent.parent / "build.ninja"
    # Ninja resolves an include from its working directory, which is the
    # checkout, so name the configured graph the same way as its entry.
    graph.lines.append("subninja " + escape(os.fspath(relocated_path(configured)), path=True))
    context = dict(environment=compiler_environment(), planners=list(environment_plans),
                   inputs=sorted(str(Path(item)) for item in inputs))
    write_if_changed(path.with_suffix(".json"), json.dumps(context, sort_keys=True) + "\n")
    # Ninja keeps its log and dependency record in `builddir`, which only the
    # root manifest sets. This entry manifest is a root of its own, so name the
    # configured graph's directory: otherwise a build started from the checkout
    # writes `.ninja_log` and `.ninja_deps` beside the checkout's other files.
    build_directory = os.fspath(relocated_path(configured.parent)) or "."
    graph.lines.insert(1, "builddir = " + escape(build_directory, path=True))
    graph.write(path)
    # Publish this manifest only after the configured build succeeds. Use the
    # qualification boundary so edits during verification still dirty it.
    os.utime(path, ns=(qualified_at, qualified_at))


def build(run, path: Path, result: Path, *, jobs: int | None, quiet: bool) -> None:
    if not path.is_file():
        raise NeedsConfiguration(f"No saved mod build at {path}; run without --replay first.")
    from decomp.tools import mod_ninja_assets, modassets

    try:
        context = json.loads(path.with_suffix(".json").read_text())
        if context["environment"] != compiler_environment() or not all(
            mod_ninja_assets.check_plan_environment(plan) for plan in context["planners"]
        ):
            raise NeedsConfiguration(_STALE)
        qualified_at = path.stat().st_mtime_ns
        for item in context["inputs"]:
            try:
                if Path(item).stat().st_mtime_ns > qualified_at:
                    raise NeedsConfiguration(_STALE)
            except FileNotFoundError as error:
                raise NeedsConfiguration(_STALE) from error
    except (KeyError, OSError, modassets.AssetError, json.JSONDecodeError) as error:
        raise NeedsConfiguration(_STALE) from error
    live = bool(os.environ.get(build_progress.ENV))
    try:
        built = run.build(result, manifest=path, jobs=jobs, capture_output=True, live=live)
    except subprocess.CalledProcessError as error:
        stdout, stderr = _output_text(error.stdout), _output_text(error.stderr)
        detail = (stdout + stderr).strip()
        missing = f"rebuilding '{path}'" in detail and "missing and no known rule to make it" in detail
        members = "Ninja publication: verified directory does not match declared members" in detail
        if _STALE in detail or missing or members:
            raise NeedsConfiguration(_STALE) from error
        if quiet:
            raise ValueError(f"Saved mod build failed:\n{detail}") from error
        if not live:
            sys.stdout.write(stdout)
        sys.stderr.write(stderr)
        raise
    if not quiet:
        if not live:
            sys.stdout.write(_output_text(built.stdout))
        sys.stderr.write(_output_text(built.stderr))


def git_symbol_inputs(root: Path) -> dict[str, Path] | None:
    """Name the checkout's Git metadata under stable aliases.

    HEAD and the ref a commit advances are differently placed in a main
    checkout, a linked worktree and a detached checkout. Each is watched
    through a symlink whose name and directory are the same in every
    checkout, so the manifest does not name a checkout-specific path.
    """
    pointer = root / ".git"
    worktree = pointer
    if pointer.is_file():
        marker = pointer.read_text().strip()
        if not marker.startswith("gitdir: "):
            return None
        worktree = (root / marker[8:]).resolve()
    head = worktree / "HEAD"
    if not head.is_file():
        return None
    commit = head
    ref = head.read_text().strip()
    if ref.startswith("ref: "):
        common = worktree
        commondir = worktree / "commondir"
        if commondir.is_file():
            common = (worktree / commondir.read_text().strip()).resolve()
        loose = common / ref[5:]
        if loose.is_file():
            commit = loose
        elif (packed := common / "packed-refs").is_file():
            commit = packed
        else:
            # A newly written loose ref takes precedence over packed-refs.
            commit = loose.parent
            while not commit.is_dir() and commit != common:
                commit = commit.parent
    return {".git-pointer": pointer.absolute(), ".git-head": head.absolute(),
            ".git-commit": commit.absolute()}


def register_symbol_baseline(run, output: Path, repository: Path, relative: Path):
    """Track the committed symbol tree rather than the whole repository revision.

    A branch switch or an advance runs only this Git query unless the
    committed symbol path actually changed.
    """
    targets = git_symbol_inputs(repository)
    output.parent.mkdir(parents=True, exist_ok=True)
    if targets is None:
        return None, set()
    configuration = set()
    revision = set()
    for name, target in targets.items():
        alias = output.parent / name
        if not alias.is_symlink() or os.readlink(alias) != str(target):
            alias.unlink(missing_ok=True)
            os.symlink(target, alias)
        if name == ".git-head":
            configuration.add(alias)
        else:
            revision.add(alias)
    argv = ["git", "--literal-pathspecs", "ls-tree", "--full-tree", "HEAD", "--", str(relative)]
    command = action_invocation('stdout-output', '--directory', repository,
                                '--output', output, '--', *argv)
    graph = Graph(repository)
    graph.rule("committed_symbol_tree", "$action", runner=True)
    graph.edge([output], "committed_symbol_tree", sorted(configuration | revision),
               variables={"action": command})
    run.register("arm-committed-symbol-tree", graph)
    return output, configuration
