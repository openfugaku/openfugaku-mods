"""Discover C check manifests and run the resulting executables."""

from __future__ import annotations

import json
import hashlib
import importlib.util
import os
import re
import subprocess
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Final, Sequence, TypedDict, cast


MANIFEST_NAME: Final = "c-tests.json"
PRUNED_DIRECTORIES: Final = frozenset(
    {".git", ".venv", "__pycache__", "node_modules", "out"}
)
# Every host check compiles and links with the sanitizers, including sources
# that override a check's flags, so a memory or undefined-behavior mistake
# stops the check instead of passing silently. Apple clang's ASan runtime
# deadlocks in AsanInitInternal on macOS 27, so tools/host-cc/cc runs Homebrew
# LLVM's clang when it is installed.
SANITIZER_FLAGS: Final = (
    "-fsanitize=address,undefined",
    "-fno-omit-frame-pointer",
    "-fno-sanitize-recover=undefined",
)
# Clang's capability analysis proves FOCAL_STATE/Focal_record stay inside a
# component block; the Focal manifests' -Werror makes a violation fail.
THREAD_SAFETY_FLAGS: Final = ("-Wthread-safety",)
# LLVM 23 enables this under -Wall; the existing checks keep a few test
# globals that are written but not read.
HOST_WARNING_FLAGS: Final = ("-Wno-unused-but-set-global",)


def default_cc() -> str:
    """The host C compiler: $CC, or tools/host-cc/cc (one toolchain for every
    host build; it picks a clang whose ASan runtime works)."""
    return os.environ.get("CC") or str(Path(__file__).resolve().parents[2] / "tools/host-cc/cc")


class CheckManifest(TypedDict, total=False):
    sources: list[str]
    includes: list[str]
    flags: list[str]
    libraries: list[str]
    source_flags: dict[str, list[str]]
    generated: list[dict[str, str]]
    platforms: list[str]


INPUT_ALIAS: Final = re.compile(r"^[A-Za-z_][A-Za-z0-9_-]*$")
INPUT_REFERENCE: Final = re.compile(r"^\$([A-Za-z_][A-Za-z0-9_-]*)(?:/(.+))?$")


@dataclass(frozen=True)
class Generated:
    """A target-aware asset generator run for one firmware before compiling;
    its output directory is on the include path."""
    script: Path
    firmware: str


@dataclass(frozen=True)
class Source:
    path: Path
    flags: tuple[str, ...]


@dataclass(frozen=True)
class Check:
    name: str
    manifest: Path
    directory: Path
    sources: tuple[Source, ...]
    includes: tuple[Path, ...]
    flags: tuple[str, ...]
    libraries: tuple[str, ...]
    generated: tuple[Generated, ...]
    # sys.platform values the check runs on; empty means every host.
    platforms: tuple[str, ...] = ()

    def runs_here(self) -> bool:
        return not self.platforms or sys.platform in self.platforms


@dataclass(frozen=True)
class CheckResult:
    check: Check
    ok: bool
    duration: float
    build_output: str = ""
    test_output: str = ""
    exit_code: int = 0


def repository_root() -> Path:
    result = subprocess.run(
        ["git", "--no-optional-locks", "rev-parse", "--show-toplevel"],
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode == 0:
        return Path(result.stdout.strip()).resolve()
    return Path.cwd().resolve()


def git_manifests(root: Path) -> list[Path] | None:
    result = subprocess.run(
        [
            "git",
            "--no-optional-locks",
            "-C",
            str(root),
            "ls-files",
            "--cached",
            "--others",
            "--exclude-standard",
            "-z",
            "--",
            f":(glob)**/{MANIFEST_NAME}",
        ],
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        return None
    candidates = (root / os.fsdecode(name) for name in result.stdout.split(b"\0") if name)
    # Tracked manifests can be deleted locally or outside a sparse checkout.
    return [path for path in candidates if path.is_file()]


def walk_manifests(target: Path) -> list[Path]:
    if target.is_file():
        if target.name != MANIFEST_NAME:
            raise SystemExit(f"not a {MANIFEST_NAME} manifest: {target}")
        return [target]
    if not target.is_dir():
        raise SystemExit(f"no such file or directory: {target}")

    manifests: list[Path] = []
    for current, directories, files in os.walk(target):
        directories[:] = sorted(
            name
            for name in directories
            if name not in PRUNED_DIRECTORIES and not name.startswith(".")
        )
        if MANIFEST_NAME in files:
            manifests.append(Path(current) / MANIFEST_NAME)
    return manifests


def discover_manifests(root: Path, paths: Sequence[str]) -> list[Path]:
    if not paths:
        manifests = git_manifests(root)
        if manifests is not None:
            return sorted({manifest.resolve() for manifest in manifests})
        return sorted({manifest.resolve() for manifest in walk_manifests(root)})

    manifests: set[Path] = set()
    for raw in paths:
        target = Path(raw)
        if not target.is_absolute():
            target = Path.cwd() / target
        manifests.update(manifest.resolve() for manifest in walk_manifests(target))
    return sorted(manifests)


def string_list(value: object, field: str) -> list[str]:
    if value is None:
        return []
    if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
        raise SystemExit(f"{field} must be a list of strings")
    return value


def relative_path(directory: Path, value: str, field: str) -> Path:
    path = Path(value)
    if path.is_absolute():
        raise SystemExit(f"{field} path must be relative to {directory}: {value}")
    return (directory / path).resolve()


def resolve_manifest_inputs(root: Path, manifest: Path, raw: object) -> dict[str, Path]:
    """Resolve each manifest's read-only generated input providers once."""
    if not isinstance(raw, dict):
        raise SystemExit(f"{manifest}: $inputs must map aliases to Python provider paths")

    resolved: dict[str, Path] = {}
    for alias, provider in raw.items():
        if not isinstance(alias, str) or not INPUT_ALIAS.fullmatch(alias):
            raise SystemExit(f"{manifest}: invalid $inputs alias: {alias!r}")
        if not isinstance(provider, str) or not provider:
            raise SystemExit(f"{manifest}: $inputs.{alias} must be a relative Python provider path")
        provider_path = Path(provider)
        if provider_path.is_absolute() or provider_path.suffix != ".py":
            raise SystemExit(f"{manifest}: $inputs.{alias} must be a relative Python provider path")
        provider_file = (manifest.parent / provider_path).resolve()
        if not provider_file.is_relative_to(root.resolve()) or not provider_file.is_file():
            raise SystemExit(f"{manifest}: $inputs.{alias} provider must be a Python file inside {root}")

        module_name = "_ctest_input_provider_" + hashlib.sha256(
            str(provider_file).encode("utf-8")
        ).hexdigest()
        spec = importlib.util.spec_from_file_location(module_name, provider_file)
        if spec is None or spec.loader is None:
            raise SystemExit(f"{manifest}: cannot load $inputs.{alias} provider {provider_file}")
        module = importlib.util.module_from_spec(spec)
        sys.modules[module_name] = module
        try:
            spec.loader.exec_module(module)
            request = getattr(module, "request", None)
            if not callable(request):
                raise SystemExit(f"{manifest}: $inputs.{alias} provider must define request()")
            output = request()
        except SystemExit:
            raise
        except Exception as error:
            raise SystemExit(f"{manifest}: $inputs.{alias} request() failed: {error}") from error
        finally:
            sys.modules.pop(module_name, None)
        if not isinstance(output, Path):
            raise SystemExit(f"{manifest}: $inputs.{alias} request() must return a pathlib.Path")
        output = output.resolve()
        if not output.is_dir():
            raise SystemExit(f"{manifest}: $inputs.{alias} request() must return an existing directory")
        resolved[alias] = output
    return resolved


def manifest_path(directory: Path, value: str, field: str,
                  inputs: dict[str, Path]) -> Path:
    """Resolve a normal manifest path or a contained generated-input reference."""
    if not value.startswith("$"):
        return relative_path(directory, value, field)
    match = INPUT_REFERENCE.fullmatch(value)
    if not match:
        raise SystemExit(f"{field} has an invalid generated input reference: {value}")
    alias, member = match.groups()
    if alias not in inputs:
        raise SystemExit(f"{field} references unknown generated input alias: {alias}")
    base = inputs[alias]
    if member is None:
        return base
    if "\\" in member or Path(member).is_absolute():
        raise SystemExit(f"{field} generated input path must be relative: {value}")
    path = (base / member).resolve()
    if not path.is_relative_to(base):
        raise SystemExit(f"{field} generated input path escapes provider directory: {value}")
    return path


def load_check(name: str, raw: object, manifest: Path, root: Path,
               inputs: dict[str, Path] | None = None) -> Check:
    if not isinstance(raw, dict):
        raise SystemExit(f"{manifest}: {name} must map to an object")
    config = cast(CheckManifest, raw)
    known = {"sources", "includes", "flags", "libraries", "source_flags", "generated", "platforms"}
    unknown = sorted(set(config) - known)
    if unknown:
        raise SystemExit(f"{manifest}: {name} has unknown keys: {', '.join(unknown)}")

    directory = manifest.parent
    inputs = inputs or {}
    sources = string_list(config.get("sources"), f"{name}.sources")
    includes = string_list(config.get("includes"), f"{name}.includes")
    flags = tuple(string_list(config.get("flags"), f"{name}.flags"))
    libraries = tuple(string_list(config.get("libraries"), f"{name}.libraries"))
    platforms = tuple(string_list(config.get("platforms"), f"{name}.platforms"))
    if not sources:
        raise SystemExit(f"{manifest}: {name} has no sources")

    raw_source_flags = config.get("source_flags", {})
    if not isinstance(raw_source_flags, dict):
        raise SystemExit(f"{manifest}: {name}.source_flags must be an object")
    source_flags: dict[str, tuple[str, ...]] = {}
    for source, values in raw_source_flags.items():
        if not isinstance(source, str):
            raise SystemExit(f"{manifest}: {name}.source_flags keys must be strings")
        source_flags[source] = tuple(
            string_list(values, f"{name}.source_flags[{source}]")
        )

    raw_generated = config.get("generated", [])
    if not isinstance(raw_generated, list) or not all(
            isinstance(item, dict) and isinstance(item.get("script"), str)
            and isinstance(item.get("firmware"), str) for item in raw_generated):
        raise SystemExit(f"{manifest}: {name}.generated must list {{script, firmware}} objects")
    generated = tuple(
        Generated(relative_path(directory, item["script"], f"{name}.generated"), item["firmware"])
        for item in raw_generated
    )

    if not directory.resolve().is_relative_to(root):
        raise SystemExit(f"{manifest}: manifest is outside {root}")
    return Check(
        name=name,
        manifest=manifest,
        directory=directory,
        sources=tuple(
            Source(
                manifest_path(directory, source, f"{name}.sources", inputs),
                source_flags.get(source, flags),
            )
            for source in sources
        ),
        includes=tuple(
            manifest_path(directory, include, f"{name}.includes", inputs)
            for include in includes
        ),
        flags=flags,
        libraries=libraries,
        generated=generated,
        platforms=platforms,
    )


def load_checks(root: Path, manifests: Sequence[Path]) -> list[Check]:
    checks: list[Check] = []
    for manifest in manifests:
        try:
            data = json.loads(manifest.read_text())
        except (OSError, json.JSONDecodeError) as error:
            raise SystemExit(f"{manifest}: {error}") from error
        if not isinstance(data, dict):
            raise SystemExit(f"{manifest}: top level must be an object")
        raw_inputs = data.get("$inputs", {})
        input_paths = resolve_manifest_inputs(root, manifest, raw_inputs)
        checks_data = {name: raw for name, raw in data.items() if name != "$inputs"}
        if not checks_data:
            raise SystemExit(f"{manifest}: no checks")
        for name, raw in checks_data.items():
            if not isinstance(name, str) or not name:
                raise SystemExit(f"{manifest}: check names must be nonempty strings")
            if "/" in name or "\\" in name or name in {".", ".."}:
                raise SystemExit(f"{manifest}: check name is not a file name: {name}")
            checks.append(load_check(name, raw, manifest, root, input_paths))
    return checks


# Manifests name the macOS linker's dead-code removal. Elsewhere LLD does the
# same: like ld64 it resolves symbols only in sections that stay live, where GNU
# ld also reports undefined references in the sections it then removes.
_PLATFORM_LINK_ARGUMENTS = {} if sys.platform == "darwin" else {
    # Mach-O keeps an event's subscriber records; lld drops a section reached only by its __start symbol.
    "-Wl,-dead_strip": ("-fuse-ld=lld", "-Wl,--gc-sections", "-Wl,-z,nostart-stop-gc")}


def platform_link_argument(argument: str) -> tuple[str, ...]:
    return _PLATFORM_LINK_ARGUMENTS.get(argument, (argument,))


def link_arguments(check: Check) -> list[str]:
    arguments: list[str] = []
    for library in check.libraries:
        if library.startswith("-"):
            arguments.extend(platform_link_argument(library))
            continue
        candidate = check.directory / library
        if candidate.suffix in {".a", ".dylib", ".o", ".so"} or "/" in library:
            arguments.append(str(candidate.resolve()))
        else:
            arguments.append(f"-l{library}")
    return arguments


# AddressSanitizer reports leaks only on Linux; checks judge the same errors on
# every host, and their fixtures keep allocations until the process exits.
def _check_environment() -> dict[str, str]:
    options = (os.environ.get("ASAN_OPTIONS"), "detect_leaks=0")
    return {**os.environ, "ASAN_OPTIONS": ":".join(option for option in options if option)}


def run_executable(check: Check, executable: Path, root: Path, timeout: float,
                   started: float) -> CheckResult:
    """Run a built check with the same cwd and timeout for every caller."""
    try:
        done = subprocess.run([executable], cwd=root, capture_output=True, text=True,
                              errors="replace", timeout=timeout, check=False, env=_check_environment())
    except subprocess.TimeoutExpired as error:
        output = ((error.stdout or b"") + (error.stderr or b"")).decode(errors="replace")
        message = f"Test timed out after {timeout:g} seconds."
        if output:
            message = f"{message}\n{output}"
        return CheckResult(check, False, time.monotonic() - started,
                           test_output=message, exit_code=-1)
    except OSError as error:
        return CheckResult(check, False, time.monotonic() - started,
                           test_output=str(error), exit_code=-1)
    return CheckResult(check, done.returncode == 0, time.monotonic() - started,
                       test_output=done.stdout + done.stderr, exit_code=done.returncode)
