"""Standalone LP64 objects and ELF files for probes and boot code.

These graphs have explicit inputs and a caller-owned scratch directory.
They never request the mod image workspace or its prepared inputs.
"""

from pathlib import Path

from decomp.tools import mod, mod_aarch64
from decomp.tools.mod_ninja_aarch64 import _edge, _graph, _tool, identity
from decomp.tools.ninja_graph import NinjaWorkspace


def compile_objects(sources: tuple[Path, ...], *, root: Path,
                    compile_flags: tuple[str, ...]) -> tuple[Path, ...]:
    """Compile each AArch64 C or assembly source to its own object under root."""
    clang = _tool(mod_aarch64.toolchain(mod)[0])
    sources = tuple(source.resolve() for source in sources)
    workspace = NinjaWorkspace(root.resolve() / "ninja" / "aarch64-freestanding")
    key = identity([str(clang), list(map(str, sources)), compile_flags])
    with workspace.locked() as run:
        directory = workspace.directory / "objects" / key
        objects = tuple(directory / f"{index}-{source.stem}.o" for index, source in enumerate(sources))
        graph = _graph()
        for obj, source in zip(objects, sources, strict=True):
            _edge(graph, "compile", obj, clang, source, *compile_flags, inputs=(source,),
                  implicit=(clang, clang.resolve()), compile=True)
        run.register(f"aarch64-freestanding-objects-{key}", graph)
        run.build(*objects)
    return objects


def link_elf(objects: tuple[Path, ...], script: Path, *, root: Path,
             link_flags: tuple[str, ...]) -> Path:
    """Link objects from compile_objects with a linker script and return the ELF."""
    from decomp.tools.mod_ninja_link import LinkEdge, register_link

    linker = _tool(mod_aarch64.toolchain(mod)[1])
    script = script.resolve()
    workspace = NinjaWorkspace(root.resolve() / "ninja" / "aarch64-freestanding")
    key = identity([list(map(str, objects)), str(linker), str(script), link_flags])
    with workspace.locked() as run:
        work = workspace.directory / "links" / key
        elf = work / f"{script.stem}.elf"
        register_link(run, LinkEdge(linker, script, tuple(objects), flags=link_flags),
                      elf=elf, map_file=work / "link.map")
        run.build(elf)
    return elf
