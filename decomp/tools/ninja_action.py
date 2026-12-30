"""One checked-in runner for the steps a Ninja rule would otherwise write as shell.

Every invocation is a plain argument vector: the rule names a working directory,
the outputs its journal records, and the program to run. Temporary directories,
object-cache publication, compiler status capture, link staging and output
comparison live here, where they can be read and tested without a shell."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from decomp.tools import action_sandbox

ENV = "FUJIMOD_NINJA_AUDIT_DIR"
ROOT_VARIABLE = "FUJIMOD_NINJA_ROOT"
ROOT_TOKEN = "@FUJIMOD_ROOT@"
CHECK_ENV = "FUJIMOD_NINJA_ACTION_CHECK"

PATH_CHARACTERS = frozenset("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")


def relative_text(value, root):
    """Spell absolute paths under the execution root relative to it."""
    if root is None or str(root) == os.sep:
        return value
    prefix = os.fspath(root)
    placed = []
    index = 0
    while (found := value.find(prefix, index)) >= 0:
        following = value[found + len(prefix):found + len(prefix) + 1]
        placed.append(value[index:found])
        if following == "" or following not in PATH_CHARACTERS:
            placed.append(".")
            index = found + len(prefix)
        else:
            placed.append(value[found:found + len(prefix)])
            index = found + len(prefix)
    if not placed:
        return value
    placed.append(value[index:])
    return "".join(placed)


def inside(path, root):
    """Whether absolute `path` is `root` or below it, compared as strings.

    The lexical test `Path.is_relative_to` makes, without walking `parents`:
    graph construction asks it millions of times."""
    path, root = os.fspath(path), os.fspath(root)
    return path == root or path.startswith(root if root.endswith(os.sep) else root + os.sep)


def record(outputs):
    """Write this edge's completed outputs for the duplicate-build journal."""
    directory = os.environ.get(ENV)
    if not directory:
        return
    listing = json.dumps([os.fspath(path) for path in outputs], separators=(",", ":"))
    handle, name = tempfile.mkstemp(prefix="edge.", dir=directory)
    with os.fdopen(handle, "w") as stream:
        stream.write(listing)


def place(path, directory):
    """Resolve an action path the way the old `cd directory` made the shell."""
    path = Path(path)
    return path if path.is_absolute() else Path(directory) / path


def publish(source, target):
    """Install `source` at `target`; remove it when the bytes already agree."""
    source, target = Path(source), Path(target)
    if target.is_file() and source.is_file() and source.read_bytes() == target.read_bytes():
        source.unlink()
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    os.replace(source, target)


def copy_publish(source, target):
    """Copy through a sibling so a reader never sees a partial target."""
    source, target = Path(source), Path(target)
    target.parent.mkdir(parents=True, exist_ok=True)
    handle, name = tempfile.mkstemp(prefix=f".{target.name}.", dir=target.parent)
    os.close(handle)
    staged = Path(name)
    try:
        shutil.copyfile(source, staged)
        publish(staged, target)
    finally:
        staged.unlink(missing_ok=True)


def _command(arguments):
    return [os.fspath(argument) for argument in arguments]


def _run(arguments, *, cwd=None, stdout=None, stderr=None, input=None, preexec_fn=None, env=None):
    return subprocess.run(_command(arguments), cwd=cwd, stdout=stdout, stderr=stderr, input=input,
                          preexec_fn=preexec_fn, env=env)


def _own_step(command):
    """The step arguments when `command` runs this runner in this interpreter, else None.

    Most rules wrap a runner step (compile, facts, lint) in the outer `run`
    that applies the edge's directory, root and sandbox. Starting a second
    interpreter for it costs as much as the step itself, so the outer runner
    performs it in its own process."""
    if len(command) < 4 or command[1:3] != ["-m", "decomp.tools.ninja_action"]:
        return None
    try:
        if not os.path.samefile(command[0], sys.executable):
            return None
    except OSError:
        return None
    return command[3:]


def run_action(args, command):
    launch = Path.cwd()
    def expanded(value):
        return os.fspath(value).replace(ROOT_TOKEN, os.fspath(launch))
    directory = place(expanded(args.directory), launch) if args.directory else launch
    command = [expanded(argument) for argument in command]
    if args.root:
        os.environ[ROOT_VARIABLE] = os.fspath(launch)
    for path in args.remove:
        place(expanded(path), directory).unlink(missing_ok=True)
    declared = expanded(args.declared)
    confine = action_sandbox.preexec(declared, launch)
    audit = action_sandbox.audit_environment(declared, launch)
    if (step := _own_step(command)) is not None:
        # The step runs where a child would: in the edge's directory, under
        # the same sandbox or audit, which the programs it starts inherit.
        os.chdir(directory)
        if confine is not None:
            confine()
        if audit is not None:
            action_sandbox.audit_here(audit)
        status = main(step)
    else:
        status = _run(command, cwd=directory, preexec_fn=confine, env=audit).returncode
    if status:
        return status
    for path in args.chmod_readonly:
        path = place(expanded(path), directory)
        path.chmod(path.stat().st_mode & ~0o222)
    for source, target in args.move:
        os.replace(place(expanded(source), directory), place(expanded(target), directory))
    for path in args.touch:
        place(expanded(path), directory).touch()
    if args.output:
        record([os.path.abspath(place(expanded(path), directory)) for path in args.output])
    return 0


def stdout_output(args, command):
    launch = Path.cwd()
    directory = place(args.directory, launch) if args.directory else launch
    target = place(args.output, directory)
    target.parent.mkdir(parents=True, exist_ok=True)
    handle, name = tempfile.mkstemp(prefix=f".{target.name}.", dir=target.parent)
    staged = Path(name)
    try:
        with os.fdopen(handle, "wb") as stream:
            completed = _run(command, cwd=directory, stdout=stream)
        if completed.returncode:
            return completed.returncode
        if target.is_file() and staged.read_bytes() == target.read_bytes():
            return 0
        os.replace(staged, target)
        record([os.path.abspath(target)])
        return 0
    finally:
        staged.unlink(missing_ok=True)


def copy_action(args):
    launch = Path.cwd()
    directory = place(args.directory, launch) if args.directory else launch
    source = place(args.source, directory)
    target = place(args.output, directory)
    target.parent.mkdir(parents=True, exist_ok=True)
    handle, name = tempfile.mkstemp(prefix=f".{target.name}.", dir=target.parent)
    os.close(handle)
    staged = Path(name)
    try:
        shutil.copyfile(source, staged)
        publish(staged, target)
    finally:
        staged.unlink(missing_ok=True)
    return 0


def captured(args, command):
    """Run a tool with captured streams, then install its logs and outputs."""
    launch = Path.cwd()
    directory = place(args.directory, launch) if args.directory else launch
    stdout = place(args.stdout, directory)
    stderr = place(args.stderr, directory)
    out_tmp = stdout.with_name(stdout.name + ".tmp")
    err_tmp = stderr.with_name(stderr.name + ".tmp")
    pairs = [*((place(source, directory), place(target, directory)) for source, target in args.install),
             (out_tmp, stdout), (err_tmp, stderr)]
    for path in args.remove:
        place(path, directory).unlink(missing_ok=True)
    for source, _ in pairs:
        source.unlink(missing_ok=True)
    out_tmp.parent.mkdir(parents=True, exist_ok=True)
    err_tmp.parent.mkdir(parents=True, exist_ok=True)
    with out_tmp.open("wb") as out, err_tmp.open("wb") as err:
        completed = _run(command, cwd=directory, stdout=out, stderr=err)
    if completed.returncode:
        for path in (out_tmp, err_tmp):
            sys.stderr.buffer.write(path.read_bytes())
        sys.stderr.flush()
        return completed.returncode
    for source, target in pairs:
        publish(source, target)
    return 0


def shape(args):
    object_path = Path(args.object)
    normal = subprocess.run([os.fspath(args.normalizer), os.fspath(object_path)],
                            capture_output=True)
    if normal.returncode:
        sys.stderr.buffer.write(normal.stderr)
        return normal.returncode
    hashed = subprocess.run([os.fspath(args.openssl), "dgst", "-sha256", "-binary"],
                            input=normal.stdout, capture_output=True)
    if hashed.returncode:
        sys.stderr.buffer.write(hashed.stderr)
        return hashed.returncode
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    handle, name = tempfile.mkstemp(prefix=f".{output.name}.", dir=output.parent)
    staged = Path(name)
    try:
        with os.fdopen(handle, "wb") as stream:
            stream.write(hashed.stdout)
        publish(staged, output)
    finally:
        staged.unlink(missing_ok=True)
    return 0


def _fallback_depfile(source):
    dependency = re.sub(r"(\\*)([ \t])",
                        lambda match: "\\" * (2 * len(match[1]) + 1) + match[2], str(source))
    return "object: " + dependency.replace("#", "\\#") + "\n"


def _preprocess(compiler, temporary, dep_target):
    source_i = temporary / "source.i"
    depfile = temporary / "gcc.d"
    debug = any(argument.startswith("-g") and argument != "-g0" for argument in compiler[1:])
    dep_options = ["-MD", "-MF", os.fspath(depfile)]
    dep_options += ["-MT", "object"] if dep_target is None else ["-MQ", os.fspath(dep_target)]
    preprocess = ["-E"] + ([] if debug else ["-P"])
    completed = _run([*compiler, *dep_options, *preprocess, "-o", os.fspath(source_i)])
    if completed.returncode:
        return completed.returncode, source_i, depfile
    return 0, source_i, depfile


# Object cache: an object is keyed by what the compiler actually reads (its
# preprocessed text) and the flags that change code generation, never by the
# command line. Include paths, defines a file never tests, per-build generated
# header directories and the build directory itself then cannot force a
# recompile; any build of any request reuses an identical object.
OBJECT_CACHE_SCHEMA = "object-cache/3"
_PREPROCESSOR_ONLY_JOINED = ("-I", "-D", "-U")
_PREPROCESSOR_ONLY_SEPARATE = frozenset(("-I", "-D", "-U", "-iquote", "-idirafter", "-isystem", "-include",
                                         "-imacros"))
# GCC records where it compiled in debug information; the build maps the
# checkout away. Spelling that mapping relatively keeps both the object and
# the identity that names its cache entry the same in every checkout.
_DEBUG_PATH_ONLY = ("-fdebug-prefix-map=",)


def object_cache_identity(argv, *, root=None):
    """What, besides the preprocessed text, decides the object an argv compiles."""
    compiler, *arguments = map(str, argv)
    kept = []
    source = None
    arguments = iter(arguments)
    for argument in arguments:
        if argument == "-c":
            # GCC emits an ELF file symbol even without debug information.
            source = Path(next(arguments)).name
        elif argument.startswith(_DEBUG_PATH_ONLY):
            kept.append(relative_text(argument, root))
        elif argument in _PREPROCESSOR_ONLY_SEPARATE:
            next(arguments)
        elif not argument.startswith(_PREPROCESSOR_ONLY_JOINED):
            kept.append(argument)
    return json.dumps(dict(schema=OBJECT_CACHE_SCHEMA, compiler=relative_text(compiler, root),
                           source=source, flags=kept),
                      separators=(",", ":"))


def _cache_key(compiler, source_i, assembly_output):
    identity = object_cache_identity(compiler, root=os.environ.get(ROOT_VARIABLE)).encode() + b"\n"
    if assembly_output is not None:
        identity += ("assembler-output/" + assembly_output).encode() + b"\n"
    return hashlib.sha256(identity + source_i.read_bytes()).hexdigest()


STACK_USAGE = "-fstack-usage"


def stack_report(obj):
    """Where GCC writes an object's -fstack-usage report: beside it, as .su."""
    return Path(obj).with_suffix(".su")


def compile_object(compiler, cache, temporary, temporary_object, *, dep_target=None,
                   assembly_output=None):
    """Preprocess, then compile only when no identical object is cached.

    A compile with -fstack-usage caches its report beside the object; an
    entry without one is a miss."""
    status, source_i, depfile = _preprocess(compiler, temporary, dep_target)
    if status:
        return status, depfile
    if dep_target is not None:
        # The assembler reads these files after preprocessing, so its use of
        # them cannot be inferred from the preprocessed bytes or GCC depfile.
        if re.search(rb"\.(incbin|include)[ \t\n\r\f\v]", source_i.read_bytes()):
            dep_options = ["-MD", "-MF", os.fspath(depfile), "-MQ", os.fspath(dep_target)]
            return _run([*compiler, *dep_options, "-o", os.fspath(temporary_object)]).returncode, depfile
    key = _cache_key(compiler, source_i, assembly_output)
    entry = Path(cache) / key[:2] / (key + ".o")
    reports = STACK_USAGE in map(str, compiler)
    if entry.is_file() and (not reports or stack_report(entry).is_file()):
        try:
            if reports:
                shutil.copyfile(stack_report(entry), stack_report(temporary_object))
            shutil.copyfile(entry, temporary_object)
        except OSError:
            entry = None
        else:
            os.utime(entry)
            return 0, depfile
    status = _run([*compiler, "-o", os.fspath(temporary_object)]).returncode
    if status:
        return status, depfile
    if entry is not None:
        if reports:
            # A source without functions (assembly) leaves no report.
            if not stack_report(temporary_object).is_file():
                stack_report(temporary_object).write_bytes(b"")
            copy_publish(stack_report(temporary_object), stack_report(entry))
        copy_publish(temporary_object, entry)
    return 0, depfile


def compile_action(args, command):
    if os.environ.get(CHECK_ENV):
        args.cache = None
    output = Path(args.output)
    parent = Path(args.temporary_parent)
    parent.mkdir(parents=True, exist_ok=True)
    temporary = Path(tempfile.mkdtemp(dir=parent, prefix=".compile."))
    staged = temporary / output.name
    target_depfile = Path(args.depfile)
    try:
        if args.status is not None:
            error_file = temporary / "gcc.stderr"
            depfile = temporary / "gcc.d"
            dep_options = ["-MD", "-MF", os.fspath(depfile), "-MT", "object"]
            with error_file.open("wb") as error:
                completed = _run([*command, *dep_options, "-o", os.fspath(staged)], stderr=error)
            if completed.returncode:
                staged.write_bytes(b"")
            status_file = temporary / "compile.status"
            status_file.write_text("ok\n" if completed.returncode == 0 else "error\n")
            if not depfile.is_file() or depfile.stat().st_size == 0:
                depfile.write_text(_fallback_depfile(args.source))
            sys.stderr.buffer.write(error_file.read_bytes())
            sys.stderr.flush()
        else:
            if args.cache is None:
                depfile = temporary / "gcc.d"
                completed = _run([*command, "-MD", "-MF", os.fspath(depfile),
                                  "-MT", "object", "-o", os.fspath(staged)])
                code = completed.returncode
            else:
                code, depfile = compile_object(command, args.cache, temporary, staged,
                                               dep_target=args.dep_target,
                                               assembly_output=args.assembly_output)
            if code:
                return code
        if args.depfile_tool is not None:
            completed = _run([args.depfile_tool, depfile, target_depfile, output])
            if completed.returncode:
                return completed.returncode
            root = os.environ.get(ROOT_VARIABLE)
            if root:
                target_depfile.write_text(relative_text(target_depfile.read_text(), root))
        if args.source_inputs is not None:
            shutil.copyfile(target_depfile, args.source_inputs)
        if args.stack_usage is not None:
            report = stack_report(staged)
            if report.is_file():
                os.replace(report, args.stack_usage)
            else:
                Path(args.stack_usage).write_bytes(b"")
        if args.status is not None:
            publish(staged, output)
            publish(temporary / "gcc.stderr", args.diagnostics)
            publish(temporary / "compile.status", args.status)
        else:
            os.replace(staged, output)
        return 0
    finally:
        shutil.rmtree(temporary, ignore_errors=True)


def facts(args, command):
    if os.environ.get(CHECK_ENV):
        args.cache = None
    object_path = Path(args.object)
    key = hashlib.sha256(object_path.read_bytes()).hexdigest()
    entry = None
    if args.cache is not None:
        entry = Path(args.cache) / "facts" / key[:2] / f"{key}.{args.reader_hash}.json"
        if entry.is_file():
            staged = Path(str(args.output) + ".cached")
            try:
                shutil.copyfile(entry, staged)
            except OSError:
                pass
            else:
                os.utime(entry)
                publish(staged, args.output)
                return 0
    completed = _run(command, cwd=args.directory)
    if completed.returncode:
        return completed.returncode
    if entry is not None:
        copy_publish(args.output, entry)
    return 0


def _only_overflow(text, linker):
    try:
        resolved = linker.resolve()
    except OSError:
        resolved = linker
    prefixes = tuple(dict.fromkeys((str(linker), linker.name, str(resolved), resolved.name)))
    overflow = ("mod region overflow:", "mod spill region overflow:")
    informational = ("warning:", "removing unused section ", "Removing unused section ")
    for line in text.splitlines():
        if line == "":
            continue
        if any(line.startswith(f"{prefix}: {message}")
               for prefix in prefixes for message in (*overflow, *informational)):
            continue
        return False
    return True


def _show(text, trace_gc):
    if trace_gc:
        text = "\n".join(line for line in text.splitlines()
                         if not re.search(r": [Rr]emoving unused section ", line))
        if text:
            text += "\n"
    sys.stderr.write(text)
    sys.stderr.flush()


def link_action(args):
    outputs = [(name, Path(path)) for name, path in args.output]
    elf = outputs[0][1]
    stage = Path(tempfile.mkdtemp(dir=elf.parent, prefix=".arm-link."))
    try:
        linker = Path(args.linker)
        stderr_file = stage / "ld.stderr"
        with stderr_file.open("wb") as error:
            completed = subprocess.run([os.fspath(linker), "@" + os.fspath(args.response)],
                                       cwd=stage, env=dict(os.environ, LC_ALL="C"),
                                       stdout=2, stderr=error)
        text = stderr_file.read_text(errors="replace")
        if completed.returncode == 0:
            status = "ok"
        elif (completed.returncode == 1 and args.allow_overflow
              and _only_overflow(text, linker)):
            status = "overflow"
        elif args.capture_failure:
            status = "error"
        else:
            _show(text, args.trace_gc)
            return completed.returncode
        if status != "ok":
            for name, _ in outputs[:2]:
                (stage / name).write_bytes(b"")
        root = os.environ.get(ROOT_VARIABLE)
        if root:
            text = relative_text(text, root)
            for name, _ in outputs[:2]:
                if name.endswith(".map"):
                    path = stage / name
                    if path.is_file():
                        path.write_text(relative_text(path.read_text(errors="replace"), root))
        _show(text, args.trace_gc)
        if len(outputs) == 3:
            (stage / outputs[2][0]).write_text(status + "\n" + text)
        for name, target in outputs:
            source = stage / name
            if not source.is_file() or target.is_dir():
                raise RuntimeError(f"link output is unusable: {source} -> {target}")
        for name, target in outputs:
            publish(stage / name, target)
        return 0
    finally:
        shutil.rmtree(stage, ignore_errors=True)


def empty_object(args):
    directory = Path(args.directory)
    stage = Path(tempfile.mkdtemp(dir=directory, prefix=".empty-object."))
    try:
        staged = stage / "empty.o"
        completed = _run([args.compiler, "-c", Path(args.source).name, "-o", staged], cwd=directory)
        if completed.returncode:
            return completed.returncode
        publish(staged, args.output)
        return 0
    finally:
        shutil.rmtree(stage, ignore_errors=True)


def _split(argv):
    if "--" not in argv:
        raise SystemExit("ninja_action: the command must follow --")
    index = argv.index("--")
    return argv[:index], argv[index + 1:]


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv:
        raise SystemExit("ninja_action: a step is required")
    step, tail = argv[0], argv[1:]
    if step == "fail":
        parser = argparse.ArgumentParser()
        parser.add_argument("--message", required=True)
        args = parser.parse_args(tail)
        sys.stderr.write(args.message + "\n")
        return 1
    if step == "run":
        options, command = _split(tail)
        parser = argparse.ArgumentParser()
        parser.add_argument("--directory")
        parser.add_argument("--root", action="store_true")
        parser.add_argument("--output", nargs="+", action="extend", default=[])
        parser.add_argument("--touch", action="append", default=[])
        parser.add_argument("--remove", action="append", default=[])
        parser.add_argument("--move", nargs=2, action="append", default=[])
        parser.add_argument("--chmod-readonly", action="append", default=[])
        parser.add_argument("--declared", default="")
        return run_action(parser.parse_args(options), command)
    if step == "stdout-output":
        options, command = _split(tail)
        parser = argparse.ArgumentParser()
        parser.add_argument("--directory")
        parser.add_argument("--output", required=True)
        return stdout_output(parser.parse_args(options), command)
    if step == "copy":
        parser = argparse.ArgumentParser()
        parser.add_argument("--directory")
        parser.add_argument("--source", required=True)
        parser.add_argument("--output", required=True)
        return copy_action(parser.parse_args(tail))
    if step == "captured":
        options, command = _split(tail)
        parser = argparse.ArgumentParser()
        parser.add_argument("--directory")
        parser.add_argument("--stdout", required=True)
        parser.add_argument("--stderr", required=True)
        parser.add_argument("--remove", action="append", default=[])
        parser.add_argument("--install", nargs=2, action="append", default=[])
        return captured(parser.parse_args(options), command)
    if step == "shape":
        parser = argparse.ArgumentParser()
        parser.add_argument("--object", required=True)
        parser.add_argument("--output", required=True)
        parser.add_argument("--normalizer", required=True)
        parser.add_argument("--openssl", required=True)
        return shape(parser.parse_args(tail))
    if step == "compile":
        options, command = _split(tail)
        parser = argparse.ArgumentParser()
        parser.add_argument("--output", required=True)
        parser.add_argument("--temporary-parent", required=True)
        parser.add_argument("--depfile", required=True)
        parser.add_argument("--source-inputs")
        parser.add_argument("--source", required=True)
        parser.add_argument("--cache")
        parser.add_argument("--assembly-output")
        parser.add_argument("--dep-target")
        parser.add_argument("--depfile-tool")
        parser.add_argument("--status")
        parser.add_argument("--diagnostics")
        parser.add_argument("--stack-usage")
        return compile_action(parser.parse_args(options), command)
    if step == "facts":
        options, command = _split(tail)
        parser = argparse.ArgumentParser()
        parser.add_argument("--directory", required=True)
        parser.add_argument("--object", required=True)
        parser.add_argument("--output", required=True)
        parser.add_argument("--cache")
        parser.add_argument("--reader-hash")
        return facts(parser.parse_args(options), command)
    if step == "link":
        parser = argparse.ArgumentParser()
        parser.add_argument("--linker", required=True)
        parser.add_argument("--response", required=True)
        parser.add_argument("--output", nargs=2, action="append", default=[])
        parser.add_argument("--allow-overflow", action="store_true")
        parser.add_argument("--trace-gc", action="store_true")
        parser.add_argument("--capture-failure", action="store_true")
        return link_action(parser.parse_args(tail))
    if step == "empty-object":
        parser = argparse.ArgumentParser()
        parser.add_argument("--directory", required=True)
        parser.add_argument("--compiler", required=True)
        parser.add_argument("--source", required=True)
        parser.add_argument("--output", required=True)
        return empty_object(parser.parse_args(tail))
    raise SystemExit(f"ninja_action: unknown step {step}")


if __name__ == "__main__":
    sys.exit(main())
