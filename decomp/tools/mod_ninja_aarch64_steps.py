"""Bounded compiler, stock proof, linker, verifier, and publisher actions."""

import hashlib
from functools import partial
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from decomp.tools import mod, mod_aarch64 as policy, mod_footprint, mod_menu_manifest_aarch64, mod_package, mod_stock_package, mod_xp5_memory
from decomp.tools.mod_ninja_aarch64 import (FOOTPRINT, LINK_MAP, STACK_DIRECTORY, STACK_USAGE, encode, file_stamp, read,
                                            stock_inputs)
from decomp.tools.ninja_artifacts import point_result, publish_generation
from decomp.tools.ninja_graph import write_if_changed
from tools import firmware_registry as registry
from tools.workspace.file_clone import clone_file


def compile_object(out, clang, source, *flags, cache=None):
    from decomp.tools.mod_ninja import compile_backend_object, object_cache_debug

    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        stage = Path(temporary) / out.name
        depfile = stage.with_suffix(".d")
        argv = [clang, *flags, "-c", source]
        if cache is None or STACK_USAGE in flags or object_cache_debug(argv):
            subprocess.run([*argv, "-MD", "-MF", depfile, "-MQ", out, "-o", stage], check=True)
        else:
            depfile = compile_backend_object(argv, stage, out, cache, cwd=mod.ROOT,
                                             run=partial(subprocess.run, check=True),
                                             assembly=source.suffix != ".c" and "-fno-integrated-as" in flags)
        # Track a new file that could shadow the current quoted API header.
        dependency = depfile.read_text().rstrip()
        escaped = str(source.parent).replace("\\", "\\\\").replace(" ", "\\ ").replace("#", "\\#").replace("$", "$$")
        write_if_changed(Path(str(out) + ".d"), f"{dependency} {escaped}\n")
        if STACK_USAGE in flags:
            # clang names the report after the object; a source without
            # functions (assembly) records an empty one.
            report = stage.with_suffix(".su")
            write_if_changed(out.with_suffix(".su"), report.read_bytes() if report.is_file() else b"")
        write_if_changed(out, stage.read_bytes())


def copy_stack_usage(out, report):
    """Publish one object's stack report under its owner-based name."""
    write_if_changed(out, report.read_bytes())


def stock_reader(stocks):
    def stock_bytes(address, size):
        for stock in stocks:
            offset = address - stock["base"]
            if 0 <= offset and offset + size <= stock["size"]:
                with (mod.ROOT / stock["file"]).open("rb") as stream:
                    if file_stamp(os.fstat(stream.fileno())) != stock["stamp"]:
                        raise mod.ModError(f"stock mapping changed since qualification: {stock['name']}")
                    stream.seek(offset)
                    data = stream.read(size)
                    if file_stamp(os.fstat(stream.fileno())) != stock["stamp"]:
                        raise mod.ModError(f"stock mapping changed during proof: {stock['name']}")
                if len(data) == size:
                    return data
                break
        raise mod.ModError(f"stock range {address:#x}+{size:#x} not mapped")
    return stock_bytes


def qualify_stock(out, target_file):
    target = read(target_file)
    entry = registry.load(target["firmware"])
    _, sections = stock_inputs(entry, target)
    stocks = []
    for section in sections:
        with (mod.ROOT / section["file"]).open("rb") as stream:
            stamp = file_stamp(os.fstat(stream.fileno()))
            if hashlib.file_digest(stream, "sha256").hexdigest() != section["sha256"]:
                raise mod.ModError(f"stock region hash mismatch: {section['name']}")
            if file_stamp(os.fstat(stream.fileno())) != stamp:
                raise mod.ModError(f"stock mapping changed during qualification: {section['name']}")
        stocks.append(dict(base=section["address"], size=section["size"], file=section["file"],
                           name=section["name"], stamp=stamp))
    write_if_changed(out, encode(stocks))


def locate_imports(out, target_file, facts, provider_dir):
    from decomp.tools.mod_xp5_imports import providers
    from tools.bringup.locators.firmware_image import FirmwareImage

    provider = provider_dir.relative_to(mod.LIBS).as_posix()
    image = FirmwareImage(read(target_file)["firmware"])
    rows = providers()[provider].imports(image, read(facts)["facts"])
    write_if_changed(out, encode(dict(provider=provider, rows=rows)))


def stock_rows(ledger, libs, located):
    from decomp.tools.mod_xp5_imports import bind, providers

    rows = policy.read_ledger(ledger, mod)
    proofs = {proof["provider"]: proof["rows"] for proof in map(read, located)}
    expected = {lib["library"] for lib in libs} & providers().keys()
    if proofs.keys() != expected or len(proofs) != len(located):
        raise mod.ModError("wrong XP5 stock import proofs for selected providers")
    for lib in libs:
        if lib["library"] in proofs:
            lib.setdefault("aliases", {}).update(bind(rows, proofs[lib["library"]]))
    return rows


def plan_link(out, script, stock, ledger, recipe, target_file, *located):
    request = read(recipe)
    mode = request["mode"]
    target = read(target_file)
    stocks = read(stock)
    stock_bytes = stock_reader(stocks)
    memory = None
    region = request["region"]
    if mod_xp5_memory.windows(target, mode, region):
        memory = mod_xp5_memory.link_memory(registry.load(target["firmware"]), target, mode, stock_bytes, region)
        # All candidates share a base. Capacity affects only the linker
        # assertion. Link once and narrow the reservation after measuring.
        region = mod.target_regions(memory["value"])[-1][:2]
    placement = policy.place(target, stocks, stock_bytes, region,
                             request["replace_stock_region_sha256"], mode, mod)
    mods, libs = policy.load_items(request["specs"], target, request["target"], mod, mode=request["mode"])
    rows = stock_rows(ledger, libs, located)
    items = mod.configure([*libs, *mods], request.get("options", ()))
    caller_stack = policy.init_uses_caller_stack(target, mod)
    if mode == "runtime":
        items.insert(0, policy.runtime_item(request["nonce"], mod, caller_stack=caller_stack))
    objects = [(owner, Path(obj)) for owner, _, obj in request["objects"]]
    plan = policy.plan_link(items, libs, objects, placement, rows, stock_bytes,
                            mode == "runtime", mod, stocks=stocks,
                            bss=policy.registered_bss(registry.load(target["firmware"]), mod),
                            caller_stack=caller_stack)
    write_if_changed(script, plan.pop("script"))
    document = dict(plan, mode=mode, placement=placement)
    if memory is not None:
        document["mod_memory"] = memory
    write_if_changed(out, encode(json.loads(json.dumps(document, default=str))))


def link_elf(out, linker, script, plan_file, *objects):
    plan = read(plan_file)
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        stage = Path(temporary) / out.name
        arguments = policy.link_arguments(script, stage, objects, plan, plan["placement"], plan["mode"] == "runtime")
        link_map = stage.with_name(LINK_MAP)
        subprocess.run([linker, *arguments, f"-Map={link_map}"], check=True)
        write_if_changed(out, stage.read_bytes())
        write_if_changed(out.with_name(LINK_MAP), link_map.read_bytes())


def verify(out, linked, plan_file, stock, ledger, recipe, target_file, *located):
    plan = read(plan_file)
    request = read(recipe)
    runtime = request["mode"] == "runtime"
    placement = plan["placement"]
    target = read(target_file)
    mods, libs = policy.load_items(request["specs"], target, request["target"], mod, mode=request["mode"])
    rows = stock_rows(ledger, libs, located)
    items = mod.configure([*libs, *mods], request.get("options", ()))
    refs = {item["meta"][mod_stock_package.REFERENCE] for item in libs
            if item["meta"].get("layer") == "implementation" and mod_stock_package.REFERENCE in item["meta"]}
    resolved = frozenset(rows).union(*(lib.get("aliases", {}) for lib in libs))
    stock_names = {ref: mod_package.stock_package_names(mod.MODS, target_file, ref, resolved=resolved)
                   for ref in refs}
    # The link script bounds the stock-display filter table (policy.LINKER_SYMBOLS); its
    # provider walks the table from the start and a collecting run copies it to its end.
    mod_package.verify_objects(mod.MODS, items, ((owner, obj) for owner, _, obj in request["objects"]),
                               abi_symbols=("__x70_stock_display_filters_start", "__x70_stock_display_filters_end",
                                            *policy.STARTUP_ABI_SYMBOLS),
                               stock_symbols=stock_names)
    for item in items:
        if item["name"] in request["assets"]:
            item["assets"] = request["assets"][item["name"]]
    if runtime:
        items.insert(0, policy.runtime_item(
            request["nonce"], mod, caller_stack=policy.init_uses_caller_stack(target, mod)))
    firmware = registry.load(target["firmware"])
    raw = linked.read_bytes()
    elf = mod.read_elf(raw)
    plan["objects"] = [Path(path) for path in plan["objects"]]
    stocks = read(stock)
    stock_bytes = stock_reader(stocks)
    proof = policy.verify_elf(elf, raw, firmware, libs, plan, items, rows,
                              stock_bytes, placement, runtime, mod)
    if "mod_memory" in plan:
        candidates = mod.target_regions(plan["mod_memory"]["value"])
        extent = max(proof["used"], elf["symbols"]["__mod_end"]["value"] - placement["base"])
        for address, size, _ in candidates:
            if address == placement["base"] and extent <= size <= placement["capacity"]:
                placement = policy.place(target, stocks, stock_bytes,
                                         (address, size), None, request["mode"], mod)
                break
        else:
            raise mod.ModError("linked image exceeds every checked XP5 region")
    sources = [Path(source) for _, source, _ in request["objects"]]
    hashes = {str(source.relative_to(mod.ROOT) if source.is_relative_to(mod.ROOT) else source):
              mod.sha256(source.read_bytes()) for source in sources}
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        stage = Path(temporary)
        # Patch the published copy. The linker output is an immutable input.
        (stage / "mods.elf").write_bytes(mod.patch_elf_many(raw, proof["entry_patches"]))
        manifest = policy.write_artifacts(stage, request["target"], target, firmware, mods, libs, hashes, plan, elf,
                                          proof, placement, request["mode"], request["build_mode"], request["nonce"],
                                          mod, availability=request.get("availability"))
        # The catalog menu manifest reads the published ELF and the regions just written.
        mod_menu_manifest_aarch64.write(stage, manifest, (stage / "mods.elf").read_bytes())
        (stage / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
        # Fixed private outputs let Ninja repair deleted members. Publication
        # includes only the payload files named by the verified manifest.
        for name in ("region.bin", "veneers.bin"):
            if not (stage / name).exists():
                (stage / name).write_bytes(b"")
        link_map = linked.with_name(LINK_MAP).read_text()
        footprint = mod_footprint.footprint(link_map, [(owner, obj) for owner, _, obj in request["objects"]],
                                            (stage / "mods.elf").read_bytes())
        (stage / FOOTPRINT).write_text(json.dumps(mod_footprint.as_json(footprint), indent=1) + "\n")
        (stage / LINK_MAP).write_text(link_map)
        members = ("region.bin", "veneers.bin", "mods.elf", FOOTPRINT, LINK_MAP, mod_menu_manifest_aarch64.FILE,
                   *(("runtime-image.json",) if runtime else ()),
                   *(("ram-patches.json",) if request["mode"] == "card" else ()))
        for name in (*members, out.name):
            write_if_changed(out.with_name(name), (stage / name).read_bytes())


def publish(out, generation, *files):
    members = {file.name for file in files}
    manifest = next((file for file in files if file.name == "manifest.json"), None)
    if manifest is None:
        raise ValueError("Incomplete AArch64 publication inputs")
    verified = read(manifest)
    expected = {"manifest.json", "mods.elf", "mods.ld", FOOTPRINT, LINK_MAP,
                *(entry["file"] for entry in verified["regions"])}
    if "menu_manifest" in verified:
        expected.add(verified["menu_manifest"]["file"])
    if verified["mode"] == "runtime":
        expected.add("runtime-image.json")
    if "ram_patches" in verified:
        expected.add(verified["ram_patches"])
    # Stack reports come only from this request's own stack-usage directory.
    expected.update(file.name for file in files
                    if file.suffix == ".su" and file.parent == manifest.parent.parent / STACK_DIRECTORY)
    if len(members) != len(files) or members != expected:
        raise ValueError("Incomplete AArch64 publication inputs")
    if generation.is_dir():
        if all((generation / name).is_file() for name in members):
            point_result(generation, out)
            return
        # Ninja prepares an empty parent directory for declared member outputs.
        # rmdir will refuse to discard a generation that still has members.
        if not generation.stat().st_mode & 0o222:
            raise ValueError("Incomplete immutable AArch64 generation")
        generation.rmdir()
    generation.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(dir=generation.parent, prefix=".staged-"))
    try:
        for file in files:
            clone_file(file, stage / file.name)
        publish_generation(stage, generation, out)
    finally:
        if stage.exists():
            shutil.rmtree(stage)


if __name__ == "__main__":
    name, output, *args = sys.argv[1:]
    try:
        if name == "compile":
            cache = Path(args.pop(0).split("=", 1)[1]) if args[0].startswith("--object-cache=") else None
            compile_object(Path(output), *map(Path, args[:2]), *args[2:], cache=cache)
        else:
            action = {"stock": qualify_stock, "imports": locate_imports,
                      "plan": plan_link, "link": link_elf, "verify": verify,
                      "stack": copy_stack_usage, "publish": publish}[name]
            action(Path(output), *map(Path, args))
    except (OSError, ValueError, mod.ModError, subprocess.CalledProcessError) as error:
        sys.exit(f"AArch64 Ninja {name}: {error}")
