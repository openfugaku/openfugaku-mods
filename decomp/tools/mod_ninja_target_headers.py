"""Declare library target constants and their shared generated include roots."""

import hashlib
import json
from pathlib import Path
import shlex
import sys

from decomp.tools import mod, mod_compile, mod_library_dependencies
from decomp.tools.ninja_graph import Graph, PYTHON, relocated_text, rooted_value, write_if_changed


def _target_header(item, target, generation):
    if generation is not None:
        meta = item["meta"]
        section = mod_library_dependencies.section_for_target(meta, generation, target["firmware"])
        item = {**item, "meta": {**meta, **section}}
    return mod.library_target_header(item, target)


def register_headers(run, root, items, target, checked, generated, members, configuration_inputs,
                     *, generation=None):
    """Add checked target headers to each library's existing generated inputs.

    A combined root owns copies of every existing generated member, so sources
    can keep using gen-relative includes alongside the target constants. Each
    copied member has the same Ninja producer as the target header.
    """
    root = Path(root).resolve()
    if not root.is_relative_to(run.directory):
        raise ValueError("library target headers must stay under their Ninja workspace")
    headers = [(item, _target_header(item, target, generation)) for item in items]
    for item, header in headers:
        if header is None:
            continue
        header_name, _ = header
        owner = item["name"]
        previous = generated.get(owner)
        existing = tuple(dict.fromkeys([
            *members.get(owner, ()),
            *(previous.sources if previous else ()),
            *(previous.headers if previous else ()),
        ]))
        relative = [path.relative_to(previous.directory) for path in existing] if previous else []
        if any(path == Path() or ".." in path.parts for path in relative):
            raise mod.ModError(f"{owner}: generated member escapes its include root")
        if Path(header_name) in relative:
            raise mod.ModError(f"{owner}: generated target header collides with {header_name}")
        plan = dict(owner=owner, library=item["library"],
                    manifest=str(item["directory"] / "lib.json"), header=header_name,
                    members=[(str(source), str(name)) for source, name in zip(existing, relative, strict=True)])
        if generation is not None:
            plan["generation"] = generation
        serialized = json.dumps(plan, sort_keys=True, separators=(",", ":")) + "\n"
        key = hashlib.sha256(relocated_text(serialized).encode()).hexdigest()[:24]
        directory = root / key
        plan_file = directory.with_suffix(".json")
        write_if_changed(plan_file, serialized)
        output = directory / header_name
        forwarded = tuple(directory / name for name in relative)
        graph = Graph(mod.ROOT)
        graph.rule("arm32_library_target_headers", "$action", audit=True, runner=True)
        command = [str(PYTHON), "-m", "decomp.tools.mod_ninja_target_headers",
                   str(output), str(checked), str(plan_file)]
        graph.edge([output], "arm32_library_target_headers", [checked, plan_file, plan["manifest"], *existing],
                   implicit=[PYTHON, Path(__file__), Path(mod.__file__), Path(mod_library_dependencies.__file__)],
                   implicit_outputs=forwarded,
                   variables={"action": shlex.join(command)})
        run.register(f"arm-library-target-headers-{key}", graph)
        generated[owner] = mod_compile.GeneratedInputs(
            directory,
            tuple(directory / source.relative_to(previous.directory) for source in previous.sources)
            if previous else (),
            (*tuple(directory / path.relative_to(previous.directory) for path in previous.headers), output)
            if previous else (output,),
        )
        members[owner] = (*forwarded, output)
        configuration_inputs.update([Path(__file__), plan_file, output, *forwarded])


def emit(out, checked_file, plan_file):
    """Produce one library's declared constants and forwarded generated files."""
    plan = rooted_value(json.loads(plan_file.read_text()))
    item = dict(name=plan["owner"], library=plan["library"],
                meta=json.loads(Path(plan["manifest"]).read_text()))
    checked = json.loads(checked_file.read_text())
    target = {**checked["target"], **checked.get("target_fields", {})}
    header = _target_header(item, target, plan.get("generation"))
    if header is None or header[0] != plan["header"] or out.name != plan["header"]:
        raise mod.ModError(f"{item['name']}: generated target header declaration changed")
    for source, relative in plan["members"]:
        destination = out.parent / relative
        if not destination.is_relative_to(out.parent) or ".." in Path(relative).parts:
            raise mod.ModError(f"{item['name']}: generated member escapes its include root")
        write_if_changed(destination, Path(source).read_bytes())
    write_if_changed(out, header[1])


if __name__ == "__main__":
    try:
        emit(*map(Path, sys.argv[1:]))
    except (OSError, ValueError, mod.ModError) as error:
        sys.exit(f"ARM32 library target headers: {error}")
