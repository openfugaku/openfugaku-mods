"""Leaf actions for the opt-in host C graph."""

from __future__ import annotations

from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile

# Every host C edge declares the modules this file can import, as its inputs.
# Keep them to what these actions run: importing the graph or the firmware
# registry here gives each object about 1,000 inputs that cannot change it.
from decomp.tools.build_io import write_if_changed


def _readonly(path: Path) -> None:
    path.chmod(stat.S_IMODE(path.stat().st_mode) & ~0o222)


def write_member(path: Path, data: str | bytes) -> None:
    if write_if_changed(path, data):
        _readonly(path)


def write_depfile(output: Path, paths: list[Path]) -> None:
    def quote(path: Path) -> str:
        return (str(path).replace("\\", "\\\\").replace("$", "$$")
                .replace("#", r"\#").replace(" ", r"\ "))

    write_if_changed(output.with_suffix(output.suffix + ".d"),
                     f"{quote(output)}: {' '.join(map(quote, dict.fromkeys(paths)))}\n")


def host_sdk(xcrun: str, sdk_name: str = "", *, environment=None) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if xcrun:
        command = [xcrun, *(("--sdk", sdk_name) if sdk_name else ()), "--show-sdk-path"]
        completed = subprocess.run(command, capture_output=True, text=True, check=False, timeout=10, env=environment)
        found = completed.stdout.strip()
        if sdk_name and (completed.returncode or not Path(found).is_absolute() or not Path(found).is_dir()):
            raise ValueError(f"requested host SDK is unavailable: {sdk_name}")
        if found:
            sdk = Path(found)
            # Track the SDK alias as well as the settings of its destination.
            return ("-isysroot", str(sdk)), tuple(path for path in (
                sdk, sdk.parent, sdk / "SDKSettings.json", sdk / "SDKSettings.plist",
            ) if path.exists())
    return (), ()


def toolchain(args: list[str]) -> None:
    output, compiler, xcrun, sdk_name, flags_json = args
    output = Path(output)
    sdk_args, sdk_inputs = host_sdk(xcrun, sdk_name)
    command = [compiler, *sdk_args]
    accepted = []
    for flag in json.loads(flags_json):
        result = subprocess.run(
            [*command, "-Werror", flag, "-x", "c", "-fsyntax-only", "-"],
            input="", capture_output=True, text=True, check=False, timeout=10,
        )
        if result.returncode == 0:
            accepted.append(flag)
    version = subprocess.run([*command, "--version"], check=True,
                             capture_output=True, text=True, timeout=10)
    write_member(output, json.dumps({
        "command": command, "warnings": accepted, "version": version.stdout,
        "sdk": [str(path.resolve()) for path in sdk_inputs],
    }) + "\n")
    write_depfile(output, list(sdk_inputs))


def _reached(path: str | os.PathLike[str]) -> Path:
    """The file or directory a compiler reaches through a path it was given or wrote.

    A compiler found through a symlinked directory names its own headers
    through that link and back out of it: `/bin/../lib/gcc/...` where `/bin`
    links to `/usr/bin`. Removing the `..` textually names `/lib/...` beside
    the link instead of beside its target. Ninja rebuilds an object on every
    request while a dependency it recorded does not exist.
    """
    return Path(path).resolve()


def _compiler_dependencies(depfile: Path) -> list[Path]:
    _, separator, names = depfile.read_text().replace("\\\n", " ").partition(": ")
    if not separator:
        raise ValueError(f"invalid compiler depfile: {depfile}")

    def path(token: str) -> Path:
        unescaped = re.sub(r"\\(.)", r"\1", token).replace("$$", "$")
        return _reached(unescaped)

    return [path(token) for token in re.findall(r"(?:\\.|[^\s\\])+", names)]


def _include_roots(command: list[str]) -> list[Path]:
    """Read the directory flags from the actual argv, including source overrides."""
    directories = []
    arguments = iter(command[1:])
    for argument in arguments:
        for flag in ("-I", "-iquote", "-isystem", "-idirafter"):
            if not argument.startswith(flag):
                continue
            value = argument[len(flag):] or next(arguments, "")
            if value and not value.startswith(("-", "=", "$SYSROOT")):
                directories.append(_reached(value))
            break
    for variable in ("CPATH", "C_INCLUDE_PATH"):
        if value := os.environ.get(variable):
            directories.extend(_reached(part) for part in value.split(os.pathsep))
    return directories


def _shadow_directories(source: Path, dependencies: list[Path], command: list[str],
                        generated: Path) -> list[Path]:
    """Watch names that could win include search ahead of the recorded headers.

    A depfile names winners only. Derive plausible spellings from those
    files and watch the parents of other possible matches. A directory entry
    change may rebuild more than one object, but Ninja can check it with stat
    alone; no source or directory enumeration is needed on a warm request.
    """
    roots = tuple(dict.fromkeys([source.parent, *_include_roots(command)]))
    search = set(roots)
    names: set[Path] = set()
    for header in dependencies:
        if header == source:
            continue
        names.add(Path(header.name))
        for root in roots:
            if header.is_relative_to(root):
                names.add(header.relative_to(root))
                search.add(header.parent)
    reached = set(dependencies)
    parents = {
        candidate.parent for root in search for name in names
        if not (candidate := root / name).is_relative_to(generated)
        and candidate not in reached
    }
    # A missing prefix cannot be a Ninja input. Adding its first missing
    # component changes the nearest existing directory; the next depfile
    # will watch the new prefix if the rest of the name is still absent.
    watched = set()
    for parent in parents:
        while not parent.is_dir():
            parent = parent.parent
        watched.add(parent)
    return sorted(watched)


def _compiler(command: list[str]) -> tuple[list[str], dict[str, str] | None]:
    """The compile command under ccache, which the camera builds share, when it
    is installed. A build whose action command changed but whose compile did
    not (a new runner flag, a cold checkout) then reuses the object."""
    ccache = shutil.which("ccache")
    if ccache is None:
        return command, None
    directory = (os.environ.get("X70_CCACHE_DIR") or os.environ.get("CCACHE_DIR")
                 or os.path.join(tempfile.gettempdir(), "x70-ccache-native"))
    # Preprocessor mode: a header added earlier on the include path changes
    # the preprocessed source, which direct and depend modes cannot see.
    return [ccache, *command], dict(os.environ, CCACHE_DIR=directory, CCACHE_NOHASHDIR="1", CCACHE_NODIRECT="1",
                                    CCACHE_MAXSIZE=os.environ.get("X70_CCACHE_SIZE", "20G"))


def compile_source(args: list[str]) -> None:
    output, source, *command = args
    output = Path(output)
    temporary = output.with_name(f".{output.name}.tmp")
    depfile = output.with_suffix(".o.d")
    output.parent.mkdir(parents=True, exist_ok=True)
    try:
        compiler, environment = _compiler(command)
        subprocess.run([*compiler, "-MD", "-MF", str(depfile), "-MQ", str(output),
                        "-c", source, "-o", str(temporary)], check=True, env=environment)
        dependencies = _compiler_dependencies(depfile)
        generated = _reached(output.parent.parent / "generated")
        write_depfile(output, dependencies + _shadow_directories(
            _reached(source), dependencies, command, generated,
        ))
        _readonly(temporary)
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)


def check_syntax(args: list[str]) -> None:
    output, source, *command = args
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    depfile = output.with_suffix(output.suffix + ".d")
    subprocess.run([*command, "-MD", "-MF", str(depfile), "-MQ", str(output),
                    "-fsyntax-only", source], check=True)
    dependencies = _compiler_dependencies(depfile)
    generated = _reached(output.parent.parent / "generated")
    write_depfile(output, dependencies + _shadow_directories(_reached(source), dependencies, command, generated))
    write_member(output, "ok\n")


_DYNAMIC_LOOKUP = re.compile(r"\(undefined\) (?:weak )?external (\S+) \(dynamically looked up\)$")
_REQUIRED_UNDEFINED = re.compile(r"\(undefined\) external (\S+)$")


def _symbols(path: Path | str) -> list[str]:
    return subprocess.run(["nm", "-m", str(path)], check=True, capture_output=True,
                          text=True).stdout.splitlines()


def _refuse_required_lookups(executable: Path, command: list[str]) -> None:
    """Refuse what an ELF link refuses: an undefined symbol an input requires.

    macOS host links leave undefined symbols to dyld so that a weak reference
    binds to null, as on ELF. ld64 then also leaves a symbol one object
    requires and another declares weak, which GNU ld rejects at link time.
    """
    looked_up = {match[1] for line in _symbols(executable)
                 if (match := _DYNAMIC_LOOKUP.search(line.strip()))}
    if not looked_up:
        return
    inputs = [arg for arg in command if arg.endswith((".o", ".a")) and Path(arg).is_file()]
    required = {match[1] for path in inputs for line in _symbols(path)
                if (match := _REQUIRED_UNDEFINED.search(line.strip()))}
    missing = sorted(looked_up & required)
    if missing:
        names = ", ".join(name.removeprefix("_") for name in missing)
        raise SystemExit(f"{executable.name}: undefined reference to {names}; an ELF link refuses it")


def link(args: list[str]) -> None:
    output, *command = args
    output = Path(output)
    temporary = output.with_name(f".{output.name}")
    output.parent.mkdir(parents=True, exist_ok=True)
    try:
        subprocess.run([*command, "-o", str(temporary)], check=True)
        if sys.platform == "darwin" and "-shared" not in command:
            _refuse_required_lookups(temporary, command)
        _readonly(temporary)
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)


def write_header(args: list[str]) -> None:
    output, text = args
    write_member(Path(output), json.loads(text))


def publish(args: list[str]) -> None:
    from decomp.tools.ninja_artifacts import point_result, publish_generation

    linked, result, current = map(Path, args)
    status = linked.stat()
    # Name the generation from the link this edge actually receives. A saved
    # graph can relink before reaching here without a Python configurator.
    token = sha256(json.dumps((status.st_ino, status.st_mtime_ns, status.st_size),
                              separators=(",", ":")).encode()).hexdigest()
    generation = result.parent / "generations" / token
    member = generation / linked.name
    generation.parent.mkdir(parents=True, exist_ok=True)
    current.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="publish-", dir=generation.parent) as temporary:
        temporary = Path(temporary)
        # The pointer records its generation relative to its own directory, so
        # stage it beside the result it will replace.
        pointer = result.with_name(f".result-{token}.json")
        try:
            if member.is_file():
                # The same link can reach publication again when its pointer or
                # alias was lost after the generation had already been sealed.
                point_result(generation, pointer)
            else:
                if generation.is_dir():
                    generation.rmdir()
                staged = temporary / "generation"
                staged.mkdir()
                shutil.copy2(linked, staged / member.name)
                publish_generation(staged, generation, pointer)
            alias = temporary / "member"
            alias.symlink_to(member)
            alias.replace(current)
            pointer.replace(result)
        finally:
            pointer.unlink(missing_ok=True)


_ACTIONS = {
    "compile": compile_source,
    "header": write_header,
    "link": link,
    "publish": publish,
    "syntax": check_syntax,
    "toolchain": toolchain,
}


def run(action, args: list[str]) -> None:
    try:
        action(args)
    except subprocess.CalledProcessError as error:
        if error.stderr:
            sys.stderr.write(error.stderr)
        raise SystemExit(error.returncode) from None


if __name__ == "__main__":
    run(_ACTIONS[sys.argv[1]], sys.argv[2:])
