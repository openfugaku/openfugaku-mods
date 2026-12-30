"""Ninja edges for compiling and verifying checked Cortex-A7 SD card artifacts."""

from collections import defaultdict
from hashlib import sha256
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zlib
import tarfile
import tempfile
from uuid import uuid4
import zlib

from decomp.tools import (
    mod, mod_memory_plan, mod_menu_manifest_xpp, mod_package, mod_region_room, mod_sd_card_a7, mod_stock_package, mod_xpp,
)
from decomp.tools.ninja_artifacts import point_result, publish_generation
from decomp.tools.ninja_graph import write_if_changed
from tools.workspace.file_clone import clone_file


CODE_RODATA_RESERVE = 24 * 1024
RODATA_MAP_INPUT = re.compile(
    r"^ (\.rodata(?:\.\S+)?)[ \t\n]+0x[0-9a-f]+[ \t]+0x[0-9a-f]+[ \t]+([^\n]+)$",
    re.MULTILINE,
)


def live_card_rodata(link_map, objects):
    """Read live input names from the map and their unmerged sizes and alignments from ELF."""
    from elftools.elf.elffile import ELFFile

    output = re.search(r"^\.x70mod\.data_region\s+[^\n]+\n(.*?)(?=^\S|\Z)",
                       link_map, re.MULTILINE | re.DOTALL)
    if output is None:
        return []
    inputs = defaultdict(set)
    for name, path in RODATA_MAP_INPUT.findall(output[1]):
        inputs[path].add(name)
    sections = []
    for path in map(str, objects):
        if path not in inputs:
            continue
        with Path(path).open("rb") as stream:
            for section in ELFFile(stream).iter_sections():
                # SHF_ALLOC, without SHF_WRITE or SHF_EXECINSTR.
                if (section.name in inputs[path] and section["sh_type"] == "SHT_PROGBITS"
                        and section["sh_flags"] & 7 == 2 and section["sh_size"]):
                    sections.append((path, section.name, section["sh_size"],
                                     max(1, section["sh_addralign"])))
    return sections


def align_up(value, alignment):
    return (value + alignment - 1) & -alignment


def pack_card_rodata(sections, rodata_start, rodata_size, tail_alignment, budget, *,
                     conservative=False):
    """Pack whole inputs largest first, charging for input and output alignment."""
    ranked = sorted(sections, key=lambda item: (-item[2], item[1]))
    selected = []
    original_end = rodata_start + rodata_size
    end, alignment = original_end, 1
    for candidate in ranked:
        _, _, size, section_alignment = candidate
        next_alignment = max(alignment, section_alignment)
        next_end = end
        if conservative and next_alignment > alignment:
            # A larger section alignment can move the start of .rodata.
            next_end = align_up(rodata_start, next_alignment) + rodata_size
            for _, _, previous_size, previous_alignment in selected:
                next_end = align_up(next_end, previous_alignment) + previous_size
        next_end = align_up(next_end, section_alignment) + size
        shift = 0 if conservative else align_up(rodata_start, next_alignment) - rodata_start
        # Round up to account for later writable outputs and final alignment.
        growth = align_up(next_end - original_end + shift, tail_alignment)
        if growth <= budget:
            selected.append(candidate)
            end, alignment = next_end, next_alignment
    return [(path, name) for path, name, _, _ in selected]


# Bytes left free by the later selections of card_code_rodata: ld can align an output section more strictly once
# input sections are added to it, by more than the selection charged for.
PACK_SPARES = (0, 64, 1024)


def card_code_rodata(elf_path, map_path, objects, limit):
    """Selections of read-only inputs for the code region, the fullest first: the caller links the first that fits."""
    from elftools.elf.elffile import ELFFile

    with elf_path.open("rb") as stream:
        elf = ELFFile(stream)
        end = elf.get_section_by_name(".symtab").get_symbol_by_name("__x70mod_region_end")[0]["st_value"]
        if end >= limit:
            return [[]]
        rodata = elf.get_section_by_name(".rodata")
        text = elf.get_section_by_name(".text")
        if rodata is None and text is None:
            return [[]]
        start, size = ((rodata["sh_addr"], rodata["sh_size"]) if rodata is not None else
                       (text["sh_addr"] + text["sh_size"], 0))
        tail_alignment = max([32, *(section["sh_addralign"] for section in elf.iter_sections()
                                    if section.name in (".data", ".bss", ".x70mod.shared"))])
        sections = live_card_rodata(map_path.read_text(), objects)
        args = (sections, start, size, tail_alignment)
        return [pack_card_rodata(*args, limit - end),
                *(pack_card_rodata(*args, limit - end - spare, conservative=True) for spare in PACK_SPARES)]


def link_first_fit(selections, link_with):
    """Link the selections in turn and return the first one that fits; the last one's overflow is the caller's."""
    for selected in selections:
        try:
            link_with(selected)
            return selected
        except ValueError as error:
            # The link itself checks the region's end and its reserve.
            if selected is selections[-1] or "mod region overflow" not in str(error):
                raise


def read(path):
    return json.loads(Path(path).read_text())


def zero_shared_budget(target):
    """Return the XPP target's shared-zero byte budget; None means unlimited."""
    if "shared_zero_to_data_region_max" in target:
        value = target["shared_zero_to_data_region_max"]
    else:
        value = target.get("card_zero_shared_in_data_region", False)
    if isinstance(value, bool):
        return None if value else 0
    if isinstance(value, int) and value >= 0:
        return value
    raise ValueError("shared zero data-region budget must be a nonnegative integer or boolean")


def audit_library_map(body, dependencies, specifications, target_name=None):
    """Reconstitute body-scoped library audit declarations from a link plan.

    The plan stores the selected dependency graph separately from raw library metadata, in
    matching dependency order. Keep each library's exact stock-read declarations when rebuilding
    that graph for audit resolution.
    """
    dependencies, specifications = list(dependencies), list(specifications)
    if len(dependencies) != len(specifications):
        raise ValueError("link plan library dependencies and metadata differ in length")
    libraries = {}
    for (name, deps), specification in zip(dependencies, specifications, strict=True):
        libraries[name] = dict(libs=list(deps))
        section = mod_sd_card_a7.section_for_target(body, specification, target_name,
                                                    owner=f'library {name}')
        audit = section.get("audit", specification.get("audit", {}))
        if not isinstance(audit, dict):
            raise ValueError(f"library {name}: audit must be an object")
        libraries[name]["audit"] = audit
    return libraries


def write(path, value):
    write_if_changed(path, json.dumps(value, sort_keys=True, separators=(",", ":")) + "\n")


def toolchain(out, identifier, pins, root):
    from decomp.tools import build_toolchain

    build_toolchain.verify_host_tools(str(identifier), mod_sd_card_a7.ROOT, root)
    write(out, read(pins))


def header(out, target_file):
    from decomp.tools import mod_layout

    target = read(target_file)
    identity, fields = mod_layout.load(target)
    text = mod_layout.header(identity, fields)
    # A file-scope assembler directive makes GCC restore Thumb mode before
    # its first function. GAS records that transition on the current section,
    # preserving halfword alignment when a string pool precedes the function.
    text = ('#if defined(__thumb__) && !defined(__ASSEMBLER__) && !defined(X70MOD_TARGET_H)\n'
            '__asm__(".syntax unified");\n'
            '#endif\n' + text)
    if processor := target.get("settings_processor"):
        text = f"#define X70_SETTINGS_PROCESSOR {json.dumps(processor)}\n" + text
    write_if_changed(out, text)
    write(out.with_name("layout.json"), dict(identity=identity, fields=fields))


def trace(out, action, *arguments):
    """Reuse the shared input observer for proof-dependent Ninja actions."""
    from decomp.tools.mod_ninja_assets import _depfile, _trace_script

    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        observation = Path(temporary) / "inputs.json"
        _trace_script(Path(__file__), observation, out.parent,
                      [str(action), str(out), *map(str, arguments)])
        _depfile(out, list(map(Path, read(observation))))


def trace_legacy(out, directory, script, *arguments):
    """Observe a legacy command's real inputs and the files it generates."""
    from decomp.tools.mod_ninja_assets import _trace_script

    written = set()

    def audit(event, args):
        paths = ()
        if event == "open" and args[2] & (os.O_WRONLY | os.O_RDWR | os.O_CREAT | os.O_TRUNC | os.O_APPEND):
            paths = args[:1]
        elif event == "os.rename":
            paths = args[:2]
        for value in paths:
            if not isinstance(value, (str, bytes, os.PathLike)):
                continue
            path = Path(os.path.abspath(os.fsdecode(value)))
            if path.is_relative_to(directory) and "__pycache__" not in path.parts:
                written.add(path)

    sys.addaudithook(audit)
    inputs = out.with_name("inputs.json")
    try:
        _trace_script(script, inputs, out.parent, list(map(str, arguments)))
    except SystemExit as error:
        if error.code not in (None, 0):
            raise ValueError(f"asset script exited with status {error.code}") from error
    write(out, dict(inputs=read(inputs), outputs=sorted(str(path) for path in written if path.is_file())))


def legacy_assets(out, payload, recipe):
    from decomp.tools.mod_ninja_assets import _depfile

    request = read(recipe)
    directory = Path(request["directory"])
    script, *arguments = request["command"]
    with tempfile.TemporaryDirectory(dir=out.parent) as temporary:
        observation = Path(temporary) / "observed.json"
        result = subprocess.run([sys.executable, "-m", "decomp.tools.mod_ninja_xpp_steps", "trace-legacy",
            str(observation), str(directory), str(directory / script), *arguments], cwd=directory,
            env=dict(os.environ, PYTHONPATH=str(mod_sd_card_a7.ROOT)), capture_output=True, text=True)
        if result.returncode:
            raise ValueError(f'{directory.name} asset step failed:\n{result.stderr.strip()}')
        observed = read(observation)
        packed = io.BytesIO()
        with tarfile.open(fileobj=packed, mode="w") as archive:
            for index, name in enumerate(observed["outputs"]):
                path = Path(name)
                member = tarfile.TarInfo(str(index))
                member.size = path.stat().st_size
                with path.open("rb") as stream:
                    archive.addfile(member, stream)
        write_if_changed(payload, packed.getvalue())
        _depfile(out, list(map(Path, observed["inputs"])))
        write(out, observed["outputs"])


def legacy_materialize(out, report, payload):
    """Restore declared members without repeating the source generator."""
    outputs = read(report)
    with tarfile.open(payload) as archive:
        members = archive.getmembers()
        if [member.name for member in members] != [str(index) for index in range(len(outputs))]:
            raise ValueError("legacy asset payload differs from its declared outputs")
        for name, member in zip(outputs, members, strict=True):
            if not member.isfile():
                raise ValueError("legacy asset payload has a non-file member")
            with archive.extractfile(member) as stream:
                write_if_changed(Path(name), stream.read())
    write(out, outputs)


def stock_image(out, firmware_id, device_selector=None, stock_card=None):
    """The unmodified SD card RAM image that hook words are planned against and stock words read."""
    from decomp.tools.mod_sd_card_a7 import body_for_target

    firmware_id = str(firmware_id)
    if device_selector is None:
        if stock_card is not None:
            raise ValueError("The stock card requires an explicit device selector")
        image = body_for_target(firmware_id).card().stock_image(firmware_id)
    else:
        from tools.sd_boot import xpp_mods

        image = xpp_mods.stock_image(firmware_id, device_selector=int(str(device_selector)),
                                     stock_card=stock_card)
    write_if_changed(out, image)


def stock_words(out, recipe, stock):
    """The header of the stock words a source uses: preprocess it as compiled, take the symbols
    it names through FM_STOCK_WORD and read each word from the target's stock image."""
    import mmap

    from tools import firmware_registry as registry

    data = read(recipe)
    deps = out.with_suffix(".h.d")
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        staged = Path(directory) / "deps.d"
        preprocessed = mod_sd_card_a7._run([*data["argv"], "-E", "-P", "-MD", "-MF", staged, "-MQ", out,
                                         data["source"]], out.parent)
        staged.replace(deps)
    names = mod_sd_card_a7.stock_word_names(preprocessed)
    target = read(data["target"])
    symbols = stock_symbols(target)
    entry = registry.load(target["firmware"])
    with Path(stock).open("rb") as stream:
        image = mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) if names else b""
        try:
            mod_sd_card_a7.stock_word_header(
                out, names, symbols, image,
                lambda missing: mod_sd_card_a7.symbol_map_addresses(target, entry, symbols, missing))
        finally:
            if names:
                image.close()


def compile_source(out, facts, recipe, cache=None):
    from decomp.tools.mod_ninja import compile_backend_object, object_cache_debug

    data = read(recipe)
    source = Path(data["source"])
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        obj = Path(directory) / out.name
        deps = Path(directory) / "object.d"
        words = ["-include", data["stock_words"]] if "stock_words" in data else []
        # All input paths are absolute. GCC can name the final output in the
        # depfile even though it compiles to a temporary object.
        argv = [*data["argv"], *words, "-c", source]
        if cache is None or object_cache_debug(argv):
            mod_sd_card_a7._run([*argv, "-MD", "-MF", deps, "-MQ", out, "-o", obj], out.parent)
        else:
            deps = compile_backend_object(argv, obj, out, cache, cwd=out.parent,
                                          run=mod_sd_card_a7._run, assembly=source.suffix != ".c")
        info = mod_sd_card_a7.hook_object_info(obj)
        report = dict(hooks=info['hook_bytes'], defined=info['defined'], audit_defined=info['audit_defined'],
                      audit_sizes=info['audit_sizes'],
                      undefined=sorted(info['undefined']), active_imports=sorted(info['active_imports']),
                      icons=mod_sd_card_a7.icon_names([obj]),
                      source=dict(file=data["relative"], sha256=sha256(source.read_bytes()).hexdigest()))
        # Ninja consumes the depfile; the receipt keeps the inputs for the shipped image's SBOM.
        shutil.copyfile(deps, out.with_suffix(".source-inputs"))
        deps.replace(out.with_suffix(".o.d"))
        write(facts, report)
        obj.replace(out)


def source_inputs(out, receipts):
    """List the compiler inputs of the linked objects, as the ARM32 image's source-inputs.json does."""
    import shlex

    inputs = set()
    listed = read(receipts)
    for receipt in listed["receipts"]:
        rule = shlex.split(Path(receipt).read_text().replace("\\\n", " "))
        if len(rule) < 2 or not rule[0].endswith(":"):
            raise ValueError(f"Invalid compiler input receipt: {receipt}")
        inputs.update(path.replace("$$", "$") for path in rule[1:])
    root = mod.ROOT.resolve()
    generated = {path for path in inputs if not Path(path).resolve().is_relative_to(root)}
    write_if_changed(out, json.dumps({
        "compiler": listed["compiler"], "archives": listed["archives"], "sources": sorted(inputs - generated), "generated": sorted(generated),
    }) + "\n")


def stock_symbols(target):
    declared = target.get("symbols")
    if declared is None:
        declared = mod_stock_package.address_declarations(mod_sd_card_a7.ROOT, target)
    return {name: mod_sd_card_a7.number(value) for name, value in declared.items()
            if ":" not in name}


def link_symbol_arguments(symbols):
    """GNU ld --defsym assignments for the resolved symbols whose names are identifiers.

    A target document can name a stock symbol by its call site, such as
    ``supplicant_events:wpa_supplicant_event_disassoc``. GNU ld reads the colon
    as an operator and rejects the expression, so only identifiers it accepts as
    symbols are assigned.
    """
    return tuple(f"--defsym={name}={value:#x}" for name, value in sorted(symbols.items())
                 if name.isidentifier())


def link(out, linked, link_map, script, plan):
    number = mod_sd_card_a7.number
    data = read(plan)
    declared = read(data["target"])
    device_selector = data.get("device_selector")
    body = mod_sd_card_a7.body_for_target(declared["name"], device_selector=device_selector)
    # The card loader applies a draft-region switch for local compile checks; without it the
    # target document is used exactly as before.
    import os
    target = (mod_sd_card_a7.load_card_target(body, declared["name"], device_selector)
              if device_selector is not None or os.environ.get('XPP_UNQUALIFIED_DRAFT_REGIONS') == declared["name"]
              else declared)
    objects = [Path(entry["object"]) for entry in data["objects"]]
    symbols = stock_symbols(target)
    runtime = data["mode"] == "runtime"
    cold_objects = data.get("cold_objects", ())
    data_text_objects = data.get("data_text_objects", ())
    if runtime:
        cold_objects = ()
        data_text_objects = ()
    ranges = mod.event_ranges(data.get("events", []))
    grouped = defaultdict(list)
    undefined_by, defined = defaultdict(set), set()
    for entry in data["objects"]:
        grouped[entry["owner"]].append(Path(entry["object"]))
        facts = read(entry["facts"])
        undefined_by[entry["owner"]].update(facts["undefined"])
        defined.update(facts["defined"])
    zero_shared = []
    pack_rodata = False
    text_objects = ()
    thumb_entries = () if data.get("thumb") else None
    if runtime:
        from tools.sd_boot import xpp_runtime

        profile = xpp_runtime.runtime_profile(target, target["firmware"])
        text = xpp_runtime.linker_script(profile["address"], profile["capacity"], profile["page"], ranges)
    else:
        from tools import firmware_registry as registry

        firmware = registry.load(target["firmware"])
        symbols.update(mod_sd_card_a7.map_symbols(target, firmware, symbols, grouped.items()))
        extension_objects = [(item["owner"], [Path(item["object"])])
                             for item in data.get("extension_objects", ())]
        if extension_objects:
            # The extension imports resident definitions through --just-symbols.
            # A stock fallback must not replace those definitions in the resident link.
            extension_stock = mod_sd_card_a7.map_symbols(target, firmware, symbols, extension_objects)
            symbols.update((name, address) for name, address in extension_stock.items() if name not in defined)
        chosen = mod_sd_card_a7.card_region(target, data["region"])
        extension_bytes = (number(chosen.get("extension_bytes", 0))
                           if any(name == "extension" for name, _ in data["libraries"]) else 0)
        extent = mod_sd_card_a7.card_extension_region(target, chosen)
        if not chosen.get("cold_text", False):
            cold_objects = ()
        extension = extent if extension_bytes or cold_objects else None
        text_region = mod_sd_card_a7.card_text_region(target, chosen)
        if text_region is not None:
            text_objects = tuple(str(path) for path in mod_sd_card_a7.text_region_objects(
                text_region, [(entry["owner"], Path(entry["object"])) for entry in data["objects"]]))
        data_region = mod_sd_card_a7.card_data_region(target, chosen, with_extension=bool(extension))
        cold_in_data = bool(cold_objects and data_region and data_region.get("executable"))
        if cold_objects and extent is None and not cold_in_data:
            raise ValueError("cold text requires a declared second executable extent"
                             " or an executable data region")
        if data_text_objects:
            mod_sd_card_a7.require_executable_data_region(target, chosen)
        if set(cold_objects) & set(data_text_objects):
            raise ValueError("a source cannot be both cold text and data text")
        bulk = mod_sd_card_a7.card_bulk_region(target, chosen)
        bulk_region = None if bulk is None else (number(bulk["address"]), number(bulk["size"]))
        bulk_retained = bulk is not None and bulk.get("retained", False)
        writable = bool(data_region and data_region.get("writable"))
        if data_region is not None and not writable:
            budget = zero_shared_budget(target)
            if budget is None or budget:
                sections = [entry for entry in mod.object_zero_storage_sections(
                    (item["owner"], item["object"]) for item in data["objects"])
                            if entry["shared"]]
                zero_shared = [(entry["object"], entry["section"])
                               for entry in mod.select_budgeted_sections(sections, budget)]
        icons = sorted({name for entry in data["objects"] for name in read(entry["facts"])["icons"]})
        # The OTA pack binds the resident code and data prefixes separately.
        # Keep read-only inputs in the data region for extension images.
        declarations_in_data = mod_sd_card_a7.paired_region_option(chosen, data_region, "declarations_in_data")
        pack_rodata = (not extension_bytes
                       and mod_sd_card_a7.paired_region_option(chosen, data_region, "pack_rodata_into_code"))
        icon_aliases = mod_sd_card_a7.selected_icon_id_aliases(target, icons)

        def card_script(entries, *, hooks=(), data_bss=False, code_rodata=(), probe_data_size=False):
            data_bounds = None if data_region is None else (number(data_region["address"]), number(data_region["size"]))
            extension_bounds = None if extension is None else (number(extension["address"]), number(extension["size"]))
            text_bounds = None if text_region is None else (number(text_region["address"]), number(text_region["size"]))
            return mod_sd_card_a7.linker_script(
                number(chosen["address"]), number(chosen["size"]), icons, body.late_start_symbols, ranges,
                data_region=data_bounds, data_region_writable=writable, data_bss=data_bss,
                zero_shared=zero_shared, thumb_entries=entries, code_rodata=code_rodata,
                code_reserve=CODE_RODATA_RESERVE if code_rodata else 0,
                probe_data_size=probe_data_size, bulk_region=bulk_region, bulk_retained=bulk_retained,
                declarations_in_data=declarations_in_data, icon_id_aliases=icon_aliases,
                extension_bytes=extension_bytes, extension_region=extension_bounds, hook_entries=hooks,
                cold_objects=cold_objects, cold_in_data=cold_in_data, data_text_objects=data_text_objects,
                text_region=text_bounds, text_objects=text_objects)

        text = card_script(thumb_entries, data_bss=bool(extension), probe_data_size=pack_rodata)
    link_error = None
    runtime_archive = None
    if data.get("runtime_archive") is not None:
        from decomp.tools.build_toolchain import arm_runtime_archive

        runtime_archive = arm_runtime_archive()
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        stage = Path(directory)

        def run_link():
            (stage / "mods.ld").write_text(text)
            # List the objects before a script that names individual files. If
            # the script introduces them first, ld reorders .text and can put
            # direct branches to stock outside their permitted reach.
            explicit_inputs = zero_shared or pack_rodata or cold_objects or text_objects or data_text_objects
            mod_sd_card_a7._run([data["ld"], *(objects if explicit_inputs else ()), "-T", "mods.ld",
                          "--gc-sections", "--no-undefined", "--orphan-handling=error",
                          *(["--emit-relocs"] if runtime or cold_objects or data_text_objects else []),
                          *link_symbol_arguments(symbols),
                          *([f"@{data['extension_imports']}"] if data.get("extension_imports") else []),
                          "-Map=mods.map", "-o", "mods.elf", *(() if explicit_inputs else objects),
                          *((str(runtime_archive),) if runtime_archive is not None else ())], stage)

        def link_card_or_runtime(*, data_bss=False):
            nonlocal text
            run_link()
            elf = stage / "mods.elf"

            def stock_entries():
                return mod_sd_card_a7.thumb_stock_entries(elf.read_bytes())

            entries = None if thumb_entries is None else stock_entries()
            hook_entries = ()
            if entries and extension:
                hook_entries = mod_sd_card_a7.thumb_hook_entries(elf.read_bytes(), mod, entries)
            if entries:
                # Stock's one-word ARM call sites must reach the veneers
                # even when the linked mod text nearly fills the region.
                # Reserve the table before the text and resolve its targets
                # after read-only data packing has fixed the layout.
                entries = [0] * len(entries)
                text = card_script(entries, hooks=[0] * len(hook_entries), data_bss=data_bss, probe_data_size=pack_rodata)
                run_link()

            selected = ()
            if pack_rodata:
                headroom = chosen.get("code_headroom_bytes", 0)
                if type(headroom) is not int or headroom < 0:
                    raise ValueError(f'{chosen["name"]}: code_headroom_bytes must be a nonnegative integer')
                # Read-only data stays in the data region rather than fill the code region's last bytes.
                limit = (number(chosen["address"]) + number(chosen["size"]) - extension_bytes
                         - CODE_RODATA_RESERVE - headroom)
                def link_with(rodata):
                    nonlocal text
                    text = card_script(entries, hooks=[0] * len(hook_entries), data_bss=data_bss,
                                       code_rodata=rodata)
                    run_link()

                selected = link_first_fit(card_code_rodata(elf, stage / "mods.map", objects, limit), link_with)

            if entries:
                resolved = stock_entries()
                if len(resolved) != len(entries):
                    raise ValueError("XPP stock veneer count changed during layout")
                hooks = mod_sd_card_a7.thumb_hook_entries(elf.read_bytes(), mod, resolved) if extension else ()
                if len(hooks) != len(hook_entries):
                    raise ValueError("XPP hook veneer count changed during layout")
                text = card_script(resolved, hooks=hooks, data_bss=data_bss, code_rodata=selected)
                run_link()
                if stock_entries() != resolved or (extension and
                        mod_sd_card_a7.thumb_hook_entries(elf.read_bytes(), mod, resolved) != hooks):
                    raise ValueError("XPP stock veneers changed Thumb function addresses")

        try:
            link_card_or_runtime(data_bss=not runtime and bool(extension))
        except ValueError as error:
            # Zero-initialized storage fits the data region when the executable
            # region is full; small builds keep it beside their code. A writable
            # data region already holds it.
            if (not runtime and data_region is not None and not writable
                    and "mod region overflow" in str(error)):
                text = card_script(thumb_entries, data_bss=True, probe_data_size=pack_rodata)
                try:
                    link_card_or_runtime(data_bss=True)
                except ValueError as retry:
                    link_error = retry
            else:
                link_error = error
        if (link_error is not None and not runtime and extension is None and extent is not None
                and thumb_entries is not None and "mod region overflow" in str(link_error)):
            # Keep the original layout when it fits. A full callback table can
            # otherwise occupy the target's second executable extent without
            # reserving an updater arena in builds that ship no extension.
            extension = extent
            data_region = mod_sd_card_a7.card_data_region(target, chosen, with_extension=True)
            writable = bool(data_region and data_region.get("writable"))
            pack_rodata = False
            text = card_script(thumb_entries, data_bss=True)
            try:
                link_card_or_runtime(data_bss=True)
            except ValueError as retry:
                link_error = retry
            else:
                link_error = None
        def rooms():
            made = stage / "mods.map"
            if runtime or not made.is_file():
                return []
            return mod_region_room.region_rooms(text, made.read_text(), target["card_regions"],
                                                {str(entry["object"]): entry["owner"] for entry in data["objects"]})

        if link_error is not None:
            names = mod_sd_card_a7.link_undefined(str(link_error))
            full = "" if names else mod_region_room.overflow_report(rooms())
            owners = {name: sorted(owner for owner, unresolved in undefined_by.items()
                                  if name in unresolved - defined - symbols.keys())
                      for name in names}
            write_if_changed(linked, b"")
            write_if_changed(link_map, "")
            write_if_changed(script, text)
            write(out, dict(kind="undefined" if names else "error", message=str(link_error) + (full and "\n" + full), names=names,
                            owners=owners))
            return
        elf = stage / "mods.elf"
        if stubs := mod_sd_card_a7.linker_stubs(elf.read_bytes()):
            kind = "runtime images" if runtime else "mod regions"
            raise ValueError(f"The linker inserted branch stubs, which {kind} do not allow: " + ", ".join(stubs))
        still = mod_memory_plan.still_memory(elf.read_bytes())
        if still and (refusal := mod_memory_plan.still_refusal(still)):
            raise ValueError(refusal)
        if "-mfloat-abi=soft" in data["flags"]:
            # A soft-float build (no -mfpu) links no VFP or NEON instruction, including from a
            # library whose own flags select an FPU.
            if found := mod_sd_card_a7.fpu_instructions(str(data["ld"])[:-2] + "objdump", elf):
                raise ValueError("VFP/NEON instructions linked into a soft-float build: " + ", ".join(
                    f"{function} {address:#x} {mnemonic}" for function, address, mnemonic in found[:12]))
        if data_text_objects:
            # Data text is reachable on any stack alignment (its callers are ordinary
            # functions); VFP/NEON code placed there could fault on a 4 mod 8 stack.
            from elftools.elf.elffile import ELFFile
            with open(stage / "mods.elf", "rb") as stream:
                section = ELFFile(stream).get_section_by_name(mod_sd_card_a7.DATA_TEXT_SECTION)
                low = section["sh_addr"] if section else 0
                high = low + (section["sh_size"] if section else 0)
            found = [(fn, addr, mn) for fn, addr, mn in
                     mod_sd_card_a7.fpu_instructions(str(data["ld"])[:-2] + "objdump", elf)
                     if low <= addr < high]
            if found:
                raise ValueError("VFP/NEON instructions linked into data text: " + ", ".join(
                    f"{function} {address:#x} {mnemonic}" for function, address, mnemonic in found[:12]))
        write_if_changed(script, text)
        room = rooms()
        (stage / "mods.map").replace(link_map)
        elf.replace(linked)
        # Duplicate-address aliases use the target's declaration precedence.
        write(out, dict(kind="success", symbols=list(symbols.items()), rooms=room))


def verify_packages(data, objects, resolved=None, *, extension=False):
    """`resolved` names the stock symbols the link resolved: a body whose stock symbols are a located
    map (not inline addresses) checks its generated stock package against them."""
    if not (packages := data.get("packages")):
        return
    # GCC lowers 64-bit division to these AAPCS32 helpers even in freestanding
    # code. Card images can resolve them through the checked stock map.
    abi = {"__aeabi_ldivmod", "__aeabi_uldivmod"}
    if extension:
        # The card linker defines these bounds, which verify_image checks
        # against the selected executable reservation.
        abi.update(("__xpp_extension_start", "__xpp_extension_end"))
    if archive := data.get("runtime_archive"):
        nm = str(Path(data["ld"]).with_name(Path(data["ld"]).name.removesuffix("ld") + "nm"))
        output = subprocess.check_output([nm, "-g", "--defined-only", archive], text=True)
        abi.update(parts[-1] for line in output.splitlines() if len(parts := line.split()) >= 3)
    abi.update(("__x70_stock_display_filters_start", "__x70_stock_display_filters_end"))
    abi.update(name for item in packages if item["name"] == mod.LIB_PREFIX + mod.COMPILER_RUNTIME
               for name in item["meta"].get("local_symbols", ()))
    stock_names = {
        name: mod_package.stock_package_names(mod.MODS, Path(data["target"]), name, resolved=resolved)
        for name in {item["meta"].get(mod_stock_package.REFERENCE) for item in packages
                     if item["meta"].get("layer") == "implementation"} - {None}
    }
    mod_package.verify_objects(mod.MODS, packages, objects, abi_symbols=abi, stock_symbols=stock_names)


def verify(out, region, data_region, extension_region, text_region, elf, plan, status, stock, extension_plan=None,
           pack=None):
    from tools import firmware_registry as registry

    data = read(plan)
    name = Path(data["target"]).stem
    device_selector = data.get("device_selector")
    body = mod_sd_card_a7.body_for_target(name, device_selector=device_selector)
    target = mod_sd_card_a7.load_card_target(body, name, device_selector)
    chosen = mod_sd_card_a7.card_region(target, data["region"])
    build_cpu, _, mod = mod_sd_card_a7.toolchain_modules()
    firmware = registry.load(target["firmware"])
    cpu = (mod_xpp.mod_cpu(build_cpu, firmware, target=target) if device_selector is not None
           else body.cpu(build_cpu, firmware))
    raws = [read(path) for path in data["specs"]]
    specs = [{**mod_sd_card_a7.mod_specification(body, raw, Path(data["target"]).stem), "libs": libs}
             for raw, libs in zip(raws, data["spec_libraries"], strict=True)]
    libraries = audit_library_map(body, data["libraries"], data["events"], Path(data["target"]).stem)
    owners = list(dict.fromkeys(
        ["lib-" + name for name in libraries]
        + [spec["name"] for spec in specs]
        + [entry["owner"] for entry in data["objects"]]))
    symbols = dict(read(status)["symbols"])
    reports = defaultdict(list)
    for entry in data["objects"]:
        reports[entry["owner"]].append(read(entry["facts"]))
    record_owners, imported_by, defined_by, audit_defined_by, selection = [], {}, {}, {}, []
    for owner in owners:
        unit = reports[owner]
        record_owners.append((owner, sum(report["hooks"] for report in unit)))
        imported_by[owner] = {name for report in unit for name in report["active_imports"]} & symbols.keys()
        defined_by[owner] = {name: kind for report in unit for name, kind in report["defined"].items()}
        audit_defined_by[owner] = {
            name: kind for report in unit for name, kind in report["audit_defined"].items()}
        selection.append(dict(name=owner, sources=[dict(file=report["source"],
                                                        sha256=report.get("sha256"))
                                                   if isinstance(report["source"], str)
                                                   else report["source"] for report in unit]))
    # Each mod's resolved libraries, as on arm32 manifests: the walkthrough scorecard requires of a mod only the
    # library guides of the libraries it links (tools/walkthroughs/grading.py).
    by_name = {spec["name"]: spec for spec in specs}
    for entry in selection:
        if entry["name"] in by_name:
            entry["library_closure"] = sorted(
                mod_sd_card_a7.library_closure(libraries, by_name[entry["name"]].get("libs", [])))
    image = stock.read_bytes()
    if device_selector is not None:
        from tools.sd_boot.xpp_mods import check_stock_ffboot

        stock_digest = check_stock_ffboot(name, device_selector, image)
    objects = [(entry["owner"], Path(entry["object"])) for entry in data["objects"]]
    verify_packages(data, objects, symbols, extension=extension_plan is not None)
    elf_bytes = elf.read_bytes()
    boot_inits = mod.boot_subscriptions(elf_bytes, mod.summarize_objects(objects), 4)
    payloads, manifest = mod_sd_card_a7.verify_image(
        body, elf_bytes, image=image, target=target, chosen=chosen, cpu=cpu, flags=data["flags"],
        symbols=symbols, record_owners=record_owners, boot_inits=boot_inits,
        specs=specs, libraries=libraries, library_specs=data["events"],
        imported_by=imported_by, defined_by=audit_defined_by, selection=selection, mod=mod,
        object_infos=[report for unit in reports.values() for report in unit],
        packages=data.get("packages", []),
    )
    elf_bytes = payloads["mods.elf"]
    manifest["availability"] = mod.xpp_availability(raws, manifest, target["firmware"],
                                                    dict(data.get("unavailable", ())))
    if device_selector is not None:
        manifest.update(device_selector=device_selector, stock_ffboot_sha256=stock_digest)
    if extension_plan is not None:
        from decomp.tools import mod_extension

        identities = mod_extension.resident_ranges(
            {name: symbol["value"] for name, symbol in mod.read_elf(elf_bytes)["symbols"].items()})
        regions = [(int(entry["address"], 16), payloads[entry["file"]])
                   for entry in manifest["regions"] if entry.get("file") in payloads]
        crc = length = 0
        for start, end in identities:
            chunk = next((body[start - address:end - address] for address, body in regions
                          if address <= start <= end <= address + len(body)), None)
            if chunk is None:
                raise ValueError("extension resident CRC range falls outside the verified card payload")
            crc = zlib.crc32(chunk, crc)
            length += len(chunk)
        images = {identifier: Path(file).read_bytes() for identifier, file in read(extension_plan)}
        capacity = mod_sd_card_a7.number(chosen["extension_bytes"])
        if any(mod_extension.memory_bytes(image) > capacity for image in images.values()):
            raise ValueError("extension image exceeds the executable card reservation")
        pack_bytes = mod_extension.pack(images, crc, length)
        write_if_changed(pack, pack_bytes)
        manifest["extensions"] = dict(file=pack.name, sha256=sha256(pack_bytes).hexdigest())
        manifest["extension_libs"] = data["extension_libraries"]
    write_if_changed(region, payloads["region.bin"])
    write_if_changed(Path(out).with_name("mods.elf"), elf_bytes)
    write_if_changed(data_region, payloads[mod_sd_card_a7.DATA_REGION_FILE])
    write_if_changed(extension_region, payloads.get(mod_sd_card_a7.EXTENSION_REGION_FILE, b""))
    write_if_changed(text_region, payloads.get(mod_sd_card_a7.TEXT_REGION_FILE, b""))
    owners = {name: owner for owner, names in defined_by.items() for name in names}
    include_values = target.get("walkthrough_static_choice_values", False)
    if type(include_values) is not bool:
        raise ValueError("walkthrough_static_choice_values must be a boolean")
    declarations = data.get("menu_declarations")
    mod_menu_manifest_xpp.write(Path(out).parent, manifest, elf_bytes, owners, include_values=include_values,
                                declarations=read(declarations)["assets"] if declarations else None)
    write_if_changed(out, json.dumps(manifest, indent=2) + "\n")


def verify_runtime(out, region, elf, runtime_image, linked, plan):
    from tools import firmware_registry as registry
    from tools.sd_boot import xpp_runtime
    from tools.runtime_install.xpp_hook import HookProfile

    data = read(plan)
    target = mod_xpp.BODY.card().load_target(Path(data["target"]).stem)
    profile = xpp_runtime.runtime_profile(target, target["firmware"])
    build_cpu, _, mod = mod_sd_card_a7.toolchain_modules()
    cpu = mod_xpp.BODY.cpu(build_cpu, registry.load(target["firmware"]))
    specs = [mod_sd_card_a7.mod_specification(mod_xpp.BODY, read(path), Path(data["target"]).stem)
             for path in data["specs"]]
    objects = [(entry["owner"], Path(entry["object"])) for entry in data["objects"]]
    verify_packages(data, objects)
    reports = [(entry["owner"], read(entry["facts"])) for entry in data["objects"]]
    selection = [dict(name=spec["name"], sources=[report["source"] for owner, report in reports
                                                 if owner == spec["name"]]) for spec in specs]
    payload, elf_bytes, manifest = xpp_runtime.verify_linked_runtime(
        linked.read_bytes(), target=target, profile=profile, cpu=cpu, flags=data["flags"],
        nonce=data["nonce"], selection=selection, libraries=dict(data["libraries"]),
        owners=xpp_runtime._owner_by_symbol(mod, objects),
        record_owners=[(owner, report["hooks"]) for owner, report in reports],
        object_summaries=mod.summarize_objects(objects), mod=mod,
        hook_profile=(HookProfile(**data["hook_profile"]) if data.get("hook_profile") else None),
    )
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        stage = Path(directory)
        xpp_runtime.write_runtime_artifact(stage, payload, elf_bytes, manifest)
        for path in (region, elf, runtime_image, out):
            write_if_changed(path, (stage / path.name).read_bytes())


def publish(out, generations, current, *members):
    generations.mkdir(parents=True, exist_ok=True)
    current.mkdir(parents=True, exist_ok=True)
    token = uuid4().hex
    staged = Path(tempfile.mkdtemp(prefix=".staged-", dir=generations))
    pointer = out.with_name(f".result-{token}.json")
    pending = current / f".member-{token}"
    try:
        for member in members:
            clone_file(member, staged / member.name)
        published = publish_generation(staged, generations / token, pointer)
        for member in members:
            pending.symlink_to(published / member.name)
            pending.replace(current / member.name)
        point_result(published, out)
    finally:
        shutil.rmtree(staged, ignore_errors=True)
        pending.unlink(missing_ok=True)
        pointer.unlink(missing_ok=True)


if __name__ == "__main__":
    step, *args = sys.argv[1:]
    actions = {"toolchain": toolchain, "header": header, "compile": compile_source, "link": link,
               "stock-image": stock_image, "stock-words": stock_words,
               "trace": trace, "legacy-assets": legacy_assets, "trace-legacy": trace_legacy,
               "legacy-materialize": legacy_materialize,
               "verify": verify, "verify-runtime": verify_runtime, "publish": publish,
               "source-inputs": source_inputs}
    mod_error = mod_sd_card_a7.toolchain_modules()[2].ModError
    try:
        actions[step](*map(Path, args))
    except (OSError, ValueError, mod_error) as error:
        sys.exit(f"XPP Ninja {step}: {error}")
