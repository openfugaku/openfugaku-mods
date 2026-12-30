"""Find library headers a host check includes but gives no include path for.

A manifest lists its include directories by hand. When a library header gains
an include of another library's header, every check that reaches it needs that
library's directory too. A header one of the check's generators declares as an
output is provided, whatever library has another of that name. This reads the
sources instead of compiling them, so all such checks are named before a build
starts.

The same reading finds a check that uses a macro its header leaves out on
AArch64, as fm_hook.h does with the ARM32 entry hooks. Such a check compiles on
an x86 host and fails on an ARM one, so every host refuses it.
"""

from __future__ import annotations

from collections.abc import Iterator, Sequence
from dataclasses import dataclass
from functools import lru_cache
import os
from pathlib import Path
import re

from tools import stock_facts
from tools.ctest.ninja import GeneratorPlans
from tools.ctest.run import Check


_COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
_DIRECTIVE = re.compile(r"^[ \t]*#[ \t]*(\w+)[ \t]*(.*?)[ \t]*$", re.M)
_MACRO = re.compile(r"\w+")
_QUOTED = re.compile(r'"([^"]+)"')
_LITERAL = re.compile(r'"(?:\\.|[^"\\\n])*"')
_CALL = re.compile(r"\b([A-Z]\w*)\s*\(")


@dataclass(frozen=True)
class MissingInclude:
    check: Check
    includer: Path
    header: str
    directories: tuple[Path, ...]

    def describe(self, root: Path) -> str:
        def name(path: Path) -> str:
            return os.path.relpath(path, root)

        return (f"{name(self.check.manifest)}::{self.check.name}: {name(self.includer)} includes "
                f"\"{self.header}\"; add {' or '.join(map(name, self.directories))} to its includes")


@dataclass(frozen=True)
class ProcessorMacro:
    check: Check
    user: Path
    macro: str
    header: Path

    def describe(self, root: Path) -> str:
        def name(path: Path) -> str:
            return os.path.relpath(path, root)

        return (f"{name(self.check.manifest)}::{self.check.name}: {name(self.user)} uses {self.macro}, which "
                f"{name(self.header)} does not define on an AArch64 host; give the check its own host "
                f"{self.header.name}")


@dataclass(frozen=True)
class _Text:
    guard: str | None
    # ("include", quoted name), ("define" or "undef", macro) and ("call", capitalized name), in order.
    steps: tuple[tuple[str, str], ...]
    # Macros defined only where __aarch64__ is not.
    not_aarch64: frozenset[str]


@lru_cache(maxsize=None)
def _unconditional(path: Path) -> _Text:
    """The directives no #if can leave out; an include guard is not a condition."""
    text = _COMMENT.sub(" ", path.read_text(errors="replace").replace("\\\n", ""))
    directives = _DIRECTIVE.findall(text)
    guard = None
    if (len(directives) > 1 and directives[0][0] == "ifndef" and directives[1][0] == "define"
            and _MACRO.findall(directives[1][1])[:1] == [directives[0][1]]):
        guard = directives[0][1]
    depth = -1 if guard else 0
    steps = []
    branches: list[bool | None] = []        # for each open #if: compiled for AArch64, or None where unknown
    defined: dict[bool, set[str]] = {True: set(), False: set()}
    position = 0
    for match in _DIRECTIVE.finditer(text):
        word, argument = match.groups()
        if depth == 0:
            steps += [("call", name) for name in _CALL.findall(_LITERAL.sub("", text[position:match.start()]))]
        position = match.end()
        if word in ("if", "ifdef", "ifndef"):
            depth += 1
            branches.append(word == "ifdef" if word != "if" and argument == "__aarch64__" else None)
        elif word == "endif":
            depth -= 1
            if branches:
                branches.pop()
        elif word == "else" and branches and branches[-1] is not None:
            branches[-1] = not branches[-1]
        elif word == "elif" and branches:
            branches[-1] = None
        elif depth == 0 and word == "include" and (quoted := _QUOTED.match(argument)):
            steps.append((word, quoted.group(1)))
        elif word in ("define", "undef") and (macro := _MACRO.match(argument)):
            if depth == 0:
                steps.append((word, macro.group()))
            if word == "define":
                defined[False not in branches].add(macro.group())
    if depth == 0:
        steps += [("call", name) for name in _CALL.findall(_LITERAL.sub("", text[position:]))]
    return _Text(guard, tuple(steps), frozenset(defined[False] - defined[True]))


@lru_cache(maxsize=None)
def _file(path: Path) -> Path | None:
    return path.resolve() if path.is_file() else None


def _search(includer: Path, check: Check) -> tuple[Path, ...]:
    """Where the compiler looks for a quoted header: the stock declarations come last (ninja.HostBuilder)."""
    return (includer.parent, *check.includes, *stock_facts.include_roots())


def library_header_directories(root: Path) -> dict[str, tuple[Path, ...]]:
    """Each library's public header, by the name its include directory gives it."""
    found: dict[str, tuple[Path, ...]] = {}
    for current, directories, files in os.walk(root / "decomp/mods/lib"):
        directories[:] = sorted(set(directories) - {"tests"})
        path = Path(current)
        if path.name != "include":
            continue
        directories.clear()
        for header in sorted(path.rglob("*.h")):
            name = header.relative_to(path).as_posix()
            found[name] = (*found.get(name, ()), path)
    return found


def missing_includes(root: Path, checks: Sequence[Check], *,
                     plans: GeneratorPlans | None = None) -> Iterator[MissingInclude]:
    if plans is None:
        plans = GeneratorPlans()
    libraries = library_header_directories(root)
    for check in checks:
        generated = {name for item in check.generated for name in plans.get(item).outputs}
        found: dict[tuple[Path, str], MissingInclude] = {}

        def visit(path: Path, macros: set[str], open_files: tuple[Path, ...]) -> None:
            text = _unconditional(path)
            # A check may define a header's guard to put its own declarations in its place.
            if path in open_files or text.guard in macros:
                return
            for word, name in text.steps:
                if word == "define":
                    macros.add(name)
                elif word == "undef":
                    macros.discard(name)
                elif word == "include":
                    for directory in _search(path, check):
                        if (header := _file(directory / name)) is not None:
                            visit(header, macros, (*open_files, path))
                            break
                    else:
                        # Generated directories follow the manifest's own (ninja.manifest_target).
                        if name in libraries and name not in generated:
                            found[path, name] = MissingInclude(check, path, name, libraries[name])

        for source in check.sources:
            if source.path.is_file():
                visit(source.path, {flag[2:].split("=")[0] for flag in source.flags
                                    if flag.startswith("-D")}, ())
        yield from found.values()


def processor_macros(checks: Sequence[Check]) -> Iterator[ProcessorMacro]:
    """Uses of a macro that a header the check includes defines only on other processors than AArch64."""
    for check in checks:
        found: dict[tuple[Path, str], ProcessorMacro] = {}

        def visit(path: Path, macros: set[str], missing: dict[str, Path], open_files: tuple[Path, ...]) -> None:
            text = _unconditional(path)
            if path in open_files or text.guard in macros:
                return
            missing.update({macro: path for macro in text.not_aarch64 if macro not in macros})
            for word, name in text.steps:
                if word == "define":
                    macros.add(name)
                    missing.pop(name, None)
                elif word == "undef":
                    macros.discard(name)
                elif word == "call":
                    if name in missing:
                        found.setdefault((path, name), ProcessorMacro(check, path, name, missing[name]))
                else:
                    for directory in _search(path, check):
                        if (header := _file(directory / name)) is not None:
                            visit(header, macros, missing, (*open_files, path))
                            break

        for source in check.sources:
            if source.path.is_file():
                visit(source.path, {flag[2:].split("=")[0] for flag in source.flags
                                    if flag.startswith("-D")}, {}, ())
        yield from found.values()
