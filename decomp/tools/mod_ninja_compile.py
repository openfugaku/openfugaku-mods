"""Prepare ARM32 compiler views and extract facts for the dynamic link planner."""

from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from decomp.tools import mod_elf, mod_port
from decomp.tools.ninja_graph import NinjaWorkspace, relocated_text, rooted_value, write_if_changed


def toolchain_path(path):
    """A toolchain path in the checkout's spelling, without resolving its link."""
    from decomp.tools.build_toolchain import visible_path
    return visible_path(path, mod_port.mod.build.NATIVE_ROOT)


@dataclass(frozen=True)
class ObjectEdge:
    """One freestanding GNU C or preprocessed assembly object.

    The source is compiled with the given compiler and explicit flags; ``inputs``
    adds non-header files such as toolchain pins that must trigger a rebuild.
    """

    compiler: Path
    source: Path
    flags: tuple[str, ...] = ()
    inputs: tuple[Path, ...] = ()


def build_object(edge: ObjectEdge, *, root: Path) -> Path:
    """Request a native object without firmware headers or hook interpretation."""
    from decomp.tools.ninja_toolchain import ensure_path
    ensure_path(edge.compiler, mod_port.mod.ROOT)
    scratch = Path(root).resolve()
    workspace = NinjaWorkspace(scratch / 'ninja' / 'c-objects',
                               build_root=scratch, working=Path(mod_port.mod.ROOT).resolve())
    with workspace.locked() as run:
        obj = register_object(run, edge, directory=workspace.directory)
        run.build(obj)
    return obj


def register_object(run, edge: ObjectEdge, *, directory: Path) -> Path:
    """Declare a freestanding GNU object in the caller's saved Ninja graph."""
    from decomp.tools import mod_ninja, mod_ninja_replay
    from tools.ctest.ninja import HostTool, register_tool

    directory = Path(directory)
    if (not directory.is_absolute() or not directory.is_relative_to(run.directory)
            or '..' in directory.parts):
        raise ValueError('Native objects must be inside their Ninja workspace')
    if any(not path.is_absolute() for path in (edge.compiler, edge.source, *edge.inputs)):
        raise ValueError('Native object inputs must be absolute paths')
    if edge.source.suffix not in ('.c', '.S'):
        raise ValueError('A native object needs one C or preprocessed assembly source')
    tools = [edge.compiler, toolchain_path(edge.compiler.resolve())]
    for component in ('cc1', 'as'):
        output = subprocess.check_output([edge.compiler, '-print-prog-name=' + component], text=True).strip()
        path = Path(output)
        if not path.is_absolute() or not path.is_file():
            raise ValueError(f'GNU compiler component is unavailable: {component}: {output}')
        visible = toolchain_path(path)
        # A copied GCC may still execute an existing tool at its original
        # install path. Normalize shared aliases, not separate binaries.
        tools.append(visible if visible.resolve() == path.resolve() else path)
    # PATH is not a compiler input: a saved edge inherits the caller's PATH,
    # as any Ninja build does.
    environment = {**mod_ninja_replay.compiler_environment()}
    settings = dict(compiler=str(edge.compiler), source=str(edge.source), flags=edge.flags,
                    inputs=list(map(str, edge.inputs)), tools=list(map(str, dict.fromkeys(tools))),
                    environment=environment)
    depfile = register_tool(run, mod_port.mod.ROOT, HostTool(
        'arm32-depfile', mod_ninja.HELPERS / 'mod_ninja_depfile.c', ('-std=c99', '-O2')))
    settings['depfile_tool'] = str(depfile)
    key = hashlib.sha256(relocated_text(json.dumps(settings, sort_keys=True)).encode()).hexdigest()[:24]
    work = directory / key
    obj = work / (edge.source.stem + '.o')
    obj.parent.mkdir(parents=True, exist_ok=True)
    # Saved Ninja edges use the configured compiler context even when
    # another request or a direct replay has different ambient includes.
    compiler_env = ('env', *(arg for name in mod_ninja_replay._COMPILER_ENV for arg in ('-u', name)),
                    *(name + '=' + value for name, value in environment.items()))
    graph = mod_ninja.native_compile_graph(obj, None, work,
        (*compiler_env, str(edge.compiler), *edge.flags, '-c', str(edge.source)), depfile,
        source=edge.source, implicit=[*dict.fromkeys(tools), *edge.inputs], order=())
    run.register('c-object-' + hashlib.sha256(relocated_text(os.fspath(obj)).encode()).hexdigest()[:24], graph)
    return obj


def stage_source_view(cwd, staged, owner, root):
    from decomp.tools.build_io import symlink

    # Manifest flags may refer to the traditional mod build view, for example
    # -Imodinc/../lib/microtar/private.
    for name, source in staged.items():
        symlink(source, cwd / name)
    # A build root restored into another checkout holds links to the old one.
    symlink(root, cwd / "src" / owner)


def write_facts(obj, facts, payload=None):
    from decomp.tools import mod_availability

    if payload is None:
        payload = obj.read_bytes()
    summary = mod_elf._parse_object_facts(payload)
    undefined, hooks = mod_port.object_inputs(obj, payload=payload)
    report = dict(facts=summary, needs=sorted(undefined), hooks=hooks,
                  references=mod_availability.undefined_by_section(mod_elf.load_elf(payload)))
    write_if_changed(facts, json.dumps(report, sort_keys=True, separators=(",", ":")) + "\n")


def write_object_facts(obj, facts):
    """Describe an ELF object without interpreting firmware hook records."""
    from decomp.tools import mod_availability

    payload = obj.read_bytes()
    summary = mod_elf._parse_object_facts(payload)
    report = dict(facts=summary, needs=summary['undefined'],
                  references=mod_availability.undefined_by_section(mod_elf.load_elf(payload)))
    write_if_changed(facts, json.dumps(report, sort_keys=True, separators=(",", ":")) + "\n")


def compile_inspection(out, facts, recipe, depfile_tool):
    from decomp.tools.mod_ninja_inspection import omitted_calls

    data = rooted_value(json.loads(recipe.read_text()))
    cwd = Path(data["cwd"])
    if "staged" in data:
        stage_source_view(cwd, data["staged"], data["owner"], data["root"])
    out.parent.mkdir(parents=True, exist_ok=True)
    depfile = out.with_suffix(out.suffix + ".d")
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        obj = Path(temporary) / out.name
        raw = Path(temporary) / "gcc.d"
        completed = subprocess.run(
            [*data["argv"], "-MD", "-MF", str(raw), "-MT", "object", "-o", str(obj)],
            cwd=cwd, env=dict(os.environ, **mod_port.mod.build.CCACHE_ENV),
            stderr=subprocess.PIPE)
        diagnostics = completed.stderr.decode(errors="replace")
        sys.stderr.write(diagnostics)
        if omitted := omitted_calls(diagnostics, Path(data["inspection_removed"])):
            raise ValueError("error: inspection omitted required API declarations: " + ", ".join(omitted))
        completed.check_returncode()
        if not obj.is_file():
            raise ValueError(f"GCC did not emit an object for {data['source']}")
        checked_depfile = Path(temporary) / "checked.d"
        subprocess.run([depfile_tool, raw, checked_depfile, out], cwd=cwd, check=True)

        payload = obj.read_bytes()
        # When repairing a missing companion, keep a byte-identical object at
        # its old mtime. Downstream edges that only use it stay clean.
        unchanged = not facts.is_file() and out.is_file() and out.read_bytes() == payload
        write_facts(obj, facts, payload)
        checked_depfile.replace(depfile)
        if not unchanged:
            obj.replace(out)


if __name__ == "__main__":
    try:
        action = {"inspect": compile_inspection, "facts": write_facts,
                  "object-facts": write_object_facts}[sys.argv[1]]
        action(*map(Path, sys.argv[2:]))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"ARM32 Ninja compile: {error}")
