"""Ninja producers for loadable extensions (decomp/mods/lib/extension/DESIGN.md, "Build").

A selected mod with an "extension" block in its mod.json, or a selected
library with an extension/ folder, contributes, beside its resident part:

- the extension objects, compiled with -mword-relocations: the block's
  sources and every library of its closure that the resident image does not
  link (the resident ones are called, not copied);
- an ld response file of --undefined arguments, one per symbol the extension
  uses from outside itself, which the resident link reads so that
  --gc-sections keeps every resident function an extension calls;
- the extension link against the linked resident ELF (--just-symbols), its
  image (decomp/tools/mod_extension.py), and the build's pack, written into
  the verified tree as extensions.bin.
"""
from __future__ import annotations

from dataclasses import dataclass, field
import hashlib
import importlib.util
import json
import shlex
from pathlib import Path

from decomp.tools import mod, mod_extension, mod_package_layout
from decomp.tools.mod_ninja_link import LinkEdge, register_link
from decomp.tools.ninja_graph import Graph, PYTHON, relocated_text, write_if_changed

TOOL = Path(mod_extension.__file__)
GENERATOR = mod.LIBS / "extension" / "generate.py"
RULE = "arm32_extension_step"


def _generator():
    spec = importlib.util.spec_from_file_location("fm_extension_generate", GENERATOR)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _identifiers(names) -> dict[str, int]:
    """The ids the C code compiles with, for these extensions."""
    names = list(names)
    generator = _generator()
    known = generator.identifiers()
    missing = sorted(name for name in names if generator.constant(name) not in known)
    if missing:
        raise mod.ModError(f"extension {', '.join(missing)} has no id: run {GENERATOR}")
    return {name: known[generator.constant(name)] for name in names}


def extension_item(item: dict) -> dict:
    """The compile item for a mod's "extension" block."""
    block = item["meta"]["extension"]
    directory = item["directory"]
    sources = [directory / name for name in block["sources"]]
    for source in sources:
        if source.suffix not in (".c", ".S") or not source.is_file():
            raise mod.ModError(f"mod {item['name']}: extension source {source} is missing or not .c/.S")
    meta = dict(block, name=f"{item['name']}-extension")
    return dict(name=meta["name"], directory=directory, meta=meta, sources=sources, debug_sources=[],
                flags=" ".join(filter(None, [block.get("flags", ""), "-mword-relocations"])),
                allow_raw=item["allow_raw"], libs=list(block.get("libs", [])), lib_includes=[], aliases={},
                extension=block["name"], resident_owner=item["name"], safe=bool(block.get("safe")))


def library_extension_item(library: dict) -> dict | None:
    """The compile item for the extension/ folder of a selected library, if it
    has one: its units, with the libraries their includes name."""
    sources = mod_package_layout.extension_sources(library["directory"])
    if not sources:
        return None
    package = library["library"]
    name = _generator().library_extension_name(package)
    meta = dict(name=f"{library['name']}-extension", flags=library["meta"].get("flags", ""))
    return dict(name=meta["name"], directory=library["directory"], meta=meta, sources=sources, debug_sources=[],
                flags=" ".join(filter(None, [library.get("flags", ""), "-mword-relocations"])),
                allow_raw=library["allow_raw"], libs=[], layout=True, infer_libs=True, lib_includes=[],
                aliases={}, extension=name, resident_owner=library["name"], safe=False)


@dataclass
class Extensions:
    """Every extension of one request, compiled; linked per placement."""
    items: list[dict]
    objects: dict[str, tuple[Path, ...]]   # extension name -> objects
    imports: Path | None                   # --undefined response for the resident link
    owned: list[dict] = field(default_factory=list)   # compiled objects, each with its mod

    def __bool__(self):
        return bool(self.items)


def _graph():
    graph = Graph(mod.ROOT)
    graph.rule(RULE, "$action", audit=True, runner=True)
    return graph


def _edge(run, name, outputs, argv, inputs, implicit_outputs=()):
    graph = _graph()
    graph.edge(list(outputs), RULE, list(inputs), implicit=[TOOL], implicit_outputs=list(implicit_outputs),
               variables={"action": shlex.join(map(str, argv))})
    run.register(name, graph)


def prepare(run, shared, work, projected, resident_libraries, *, target, compile_items) -> Extensions:
    """Compile the extensions of the selected mods. compile_items(items) is
    mod_ninja.compile_items, bound, and also generates the assets of the
    extension-only libraries."""
    from decomp.tools import mod_ninja

    # A block's "targets" limits its extension to those bodies; the resident
    # part of the mod builds everywhere it is selected.
    owners = [(owner, extension_item(owner)) for owner in projected if "extension" in owner["meta"]
              and target["name"] in owner["meta"]["extension"].get("targets", (target["name"],))]
    owners += [(library, item) for library in resident_libraries
               if (item := library_extension_item(library)) is not None]
    if not owners:
        return Extensions([], {}, work / "extension-imports.rsp")
    _identifiers(item["extension"] for _, item in owners)
    resident = {library["name"] for library in resident_libraries}
    library_target = {**target, **mod_ninja.boot_patch_target_fields(target), **mod_ninja.flash_target_fields(target)}
    items, objects, every, owned = [], {}, [], []
    for owner, item in owners:
        libraries = []
        for library in mod.resolve_libs([item], target=library_target):
            if library["name"] in resident:
                continue
            library = dict(library, flags=" ".join(filter(None, [library.get("flags", ""), "-mword-relocations"])))
            libraries.append(library)
        compiled = compile_items([*libraries, item])
        owned.extend(dict(obj, mod=owner["name"]) for obj in compiled)
        paths = tuple(Path(obj["object"]) for obj in compiled)
        items.append(item)
        objects[item["extension"]] = paths
        every.extend(paths)
    return Extensions(items, objects, register_imports(run, work, every), owned)


def _token(path: Path) -> str:
    return hashlib.sha256(relocated_text(str(path)).encode()).hexdigest()[:24]


def register_imports(run, work, objects) -> Path:
    imports = work / "extension-imports.rsp"
    _edge(run, f"arm-extension-imports-{_token(work)}", [imports],
          [PYTHON, "-m", "decomp.tools.mod_extension", "imports", imports, *objects], objects)
    return imports


def register_images(run, placement, extensions: Extensions, *, checked: Path, resident_elf: Path,
                    archive: Path | None, linker: Path | None = None,
                    uncached_alias: int = mod_extension.UNCACHED) -> tuple[Path, tuple[Path, ...]]:
    """Link and image each extension against one placement's resident ELF.

    The verifier writes the pack from these images and the final resident
    region bytes, then copies it into the verified tree."""
    identifiers = _identifiers(item["extension"] for item in extensions.items)
    script = placement / "extension.ld"
    write_if_changed(script, mod_extension.linker_script(uncached_alias))
    linker = linker if linker is not None else Path(mod.build.LD)
    # Keep the checkout spelling: the runtime archive may be reached through
    # a .tools symlink in one checkout and be real in another.
    if archive is not None:
        from decomp.tools.build_toolchain import visible_path
        archive = visible_path(archive, mod.ROOT / '.tools')
    archive_inputs = (archive,) if archive is not None else ()
    images = []
    for item in extensions.items:
        name = item["extension"]
        directory = placement / "extensions" / name
        elf = directory / "mods.elf"
        objects = extensions.objects[name]
        safe = item.get("safe", False)
        if safe:
            symbols = None
            edge = LinkEdge(linker, script, objects, archive=archive,
                                inputs=archive_inputs, flags=mod_extension.link_flags(safe=True))
        else:
            symbols = directory / "stock-symbols.rsp"
            _edge(run, f"arm-extension-stock-{_token(placement)}-{name}", [symbols],
                  [PYTHON, "-m", "decomp.tools.mod_extension", "stock-symbols", checked, resident_elf, symbols,
                   *objects], [checked, resident_elf, *objects])
            edge = LinkEdge(linker, script, objects, archive=archive,
                                inputs=(resident_elf, *archive_inputs), symbols_file=symbols,
                                flags=(*mod_extension.link_flags(), f"--just-symbols={resident_elf}"))
        register_link(run, edge, elf=elf, map_file=directory / "mods.map")
        image = directory / f"{name}.img"
        _edge(run, f"arm-extension-image-{_token(placement)}-{name}", [image],
              [PYTHON, "-m", "decomp.tools.mod_extension", "image", *(('--safe',) if safe else ()),
               elf, identifiers[name], image], [elf])
        images.append((identifiers[name], image))
    manifest = placement / "extensions" / "images.json"
    write_if_changed(manifest, json.dumps([[identifier, str(image)]
                                           for identifier, image in images], indent=1) + "\n")
    return manifest, tuple(image for _, image in images)
