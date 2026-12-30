"""AArch64 target backend for mod.py; no independent mod build interface."""
import csv
import functools
import io
import json
import re
import shlex
import struct
from subprocess import CalledProcessError
from pathlib import Path

from elftools.elf.elffile import ELFFile

from decomp.tools import mod_entry
from decomp.tools.mod_pinned_firmware import pinned_firmware
from tools import stock_facts

RECORD = struct.Struct("<IIQQQQ")

# Mods can run before the MMU is enabled. Byte-aligned C buffers must not
# acquire unaligned wider accesses under those Device-memory semantics.
COMPILE_FLAGS = (
    "--target=aarch64-none-elf", "-march=armv8-a", "-ffixed-x18", "-O1",
    "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-pic",
    "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-mno-outline-atomics",
    "-ffp-contract=off", "-ffunction-sections", "-fdata-sections", "-mstrict-align",
)


def runtime_arena(target):
    """The runtime region a target without `runtime_region` defaults to: the checked executable
    arena of its firmware's runtime-install facts as (address, size), or None."""
    from decomp.tools import mod_xp5_memory
    arena = mod_xp5_memory.checked_arena(target)
    return None if arena is None else (int(arena["address"], 0), int(arena["size"]))


def entry_roots(items, functions):
    """Explicit diagnostic exports must be functions owned by their declaring mod."""
    roots = []
    for item in items:
        names = item['meta'].get('entrypoints', [])
        if not isinstance(names, list):
            raise ValueError('entrypoints must be a list of function names')
        for name in names:
            if not isinstance(name, str) or not re.fullmatch(r'[A-Za-z_]\w*', name):
                raise ValueError('entrypoint must be a C identifier')
            if name in roots or functions.get(name) != item['name']:
                raise ValueError(f'entrypoint {name} must name one function owned by {item["name"]}')
            roots.append(name)
    return roots


def branch(site, destination, link=False):
    delta = destination - site
    if site % 4 or destination % 4 or not -(1 << 27) <= delta < (1 << 27):
        raise ValueError(f"branch {site:#x}->{destination:#x} out of range/alignment")
    return (0x94000000 if link else 0x14000000) | ((delta // 4) & 0x3ffffff)


def direct_call_target(word, site):
    """The destination of an A64 direct BL word, else None."""
    if word & 0xfc000000 != 0x94000000:
        return None
    offset = word & 0x3ffffff
    return site + 4 * (offset - (1 << 26) if offset & (1 << 25) else offset)


def resolve_call(record, rows, stock_bytes, m):
    """Select FM_HOOK_CALL's Nth direct BL from caller to callee in the target body.

    The record holds caller + ordinal and the callee entry. Both must be ledger
    functions; the caller's whole hashed extent is the reviewed instruction range
    and its direct BLs to the callee, in address order, give the count. Extents
    are disjoint, and a body with k such calls spans at least 4k bytes, so at
    most one caller can own an ordinal; ambiguity still refuses. Aliases, ledger
    rows that name the same extent, are one function under their first name.
    """
    functions = {}
    for name, row in rows.items():
        if row["kind"] == "function" and row["end"]:
            functions.setdefault((int(row["address"], 0), int(row["end"], 0)), (name, row))
    callees = [name for (start, _), (name, _) in functions.items() if start == record["expected"]]
    if len(callees) != 1:
        raise m.ModError(f"CALL {record['name']}: callee {record['expected']:#x} is not one ledger function entry")
    callee = callees[0]
    candidates = []
    for (start, end), (name, row) in functions.items():
        ordinal = record["address"] - start
        if not 1 <= ordinal <= (end - start) // 4:
            continue
        body = stock_bytes(start, end - start)
        if m.sha256(body) != row["sha256"]:
            raise m.ModError(f"CALL {record['name']}: unverified ledger extent {name}")
        sites = [start + offset for offset in range(0, len(body) - 3, 4)
                 if direct_call_target(int.from_bytes(body[offset:offset + 4], "little"),
                                       start + offset) == record["expected"]]
        if ordinal <= len(sites):
            candidates.append(dict(caller=name, callee=callee, ordinal=ordinal,
                                   count=len(sites), address=hex(sites[ordinal - 1])))
    if len(candidates) != 1:
        raise m.ModError(f"CALL {record['name']}: no single ledger caller has direct BL "
                         f"{record['address']:#x} to {callee}")
    return candidates[0]


def veneer(site, destination):
    """ADRP/ADD/BR x16, preserving the call site's LR."""
    pages = (destination // 4096) - (site // 4096)
    if destination % 4 or not -(1 << 20) <= pages < (1 << 20):
        raise ValueError("veneer destination beyond ADRP range/alignment")
    immediate = pages & 0x1fffff
    return struct.pack("<3I", 0x90000010 | ((immediate & 3) << 29)
                       | ((immediate >> 2) << 5),
                       0x91000210 | ((destination & 4095) << 10), 0xd61f0200)


def registered_bss(firmware, m):
    """Zero-filled RAM ranges of the resident units in this update's load map.

    A ledger row of kind "bss" names a variable there: it has no image bytes,
    so its extent is checked against these ranges instead of a hash."""
    document = json.loads(stock_facts.firmware_file(firmware, "update-load-map.json").read_text())
    if (document["format_version"] != 2 or document["firmware_id"] != firmware["id"]
            or document["firmware_sha256"] != firmware["source"]["sha256"]):
        raise m.ModError(f"{firmware['id']}: update load map identifies different firmware")
    units = document["facts"]["load_map"]["value"]["units"]
    return sorted({(unit["bss"], unit["bss"] + unit["bss_size"]) for unit in units
                   if unit["role"] in ("resident", "resident-module") and unit.get("bss_size")})


def bss_extent(name, row, bss, stocks, m):
    """A hash-free ledger extent inside registered BSS and outside mapped stock."""
    address, end = int(row["address"], 0), int(row["end"], 0) if row["end"] else 0
    if row["sha256"] or end <= address:
        raise m.ModError(f"bss ledger row {name} needs an extent and no sha256")
    if not any(low <= address and end <= high for low, high in bss):
        raise m.ModError(f"bss ledger row {name} is outside the registered BSS ranges")
    for stock in stocks:
        if address < stock["base"] + stock["size"] and stock["base"] < end:
            raise m.ModError(f"bss ledger row {name} overlaps mapped stock {stock['name']}")
    return address, end


def runtime_address(name, row, bss, stocks, m):
    """An address-only "data" row naming memory with no image bytes or zero fill.

    Runtime heaps and DMA buffers have nothing to hash, so such a row links by
    address alone. Mapped stock still needs a hashed extent and registered BSS
    a "bss" extent; the row is refused inside either."""
    address = int(row["address"], 0)
    if any(low <= address < high for low, high in bss):
        raise m.ModError(f"data ledger row {name} is inside registered BSS; give it a bss extent")
    for stock in stocks:
        if stock["base"] <= address < stock["base"] + stock["size"]:
            raise m.ModError(f"unverified ledger extent {name} (inside mapped stock {stock['name']})")
    return address


def read_ledger(ledger, m):
    """Read the registered stock symbols, refusing ambiguous names."""
    rows = {}
    with ledger.open() as stream:
        for row in csv.DictReader(stream, delimiter="\t"):
            if row["name"] in rows:
                raise m.ModError(f"duplicate ledger name {row['name']}")
            rows[row["name"]] = row
    return rows


def place(target, stocks, stock_bytes, region, replace_stock_region_sha256, mode, m):
    """Check the selected arena and veneer reservations against mapped stock.

    Card mode has no veneer island. A payload's island is stock zero padding
    within branch range of stock code (the target's payload_island): it is not
    reserved, because the payload writes its veneers there at run time."""
    replacement = None
    card_bss = None
    island = island_capacity = 0
    if mode == "payload":
        # A payload is linked at the target's free-memory payload region, or
        # an explicit one, and loaded there at run time by a card mod, which
        # checks the memory it overwrites; it patches no stock words.
        region_info = target["payload_region"]
        base, capacity = region or (int(region_info["address"], 0), int(region_info["size"], 0))
        if base % 0x1000 or capacity <= 0 or capacity % 0x1000:
            raise m.ModError("Payload region must be 4 KiB aligned")
        island_info = target.get("payload_island")
        if island_info:
            island, island_capacity = (int(island_info[k], 0) for k in ("address", "size"))
            if island % 16 or island_capacity <= 0 or island_capacity % 16 or any(stock_bytes(island, island_capacity)):
                raise m.ModError("Payload island must be 16-byte aligned stock zero padding")
    elif mode == "card":
        # A card image replaces a stock routine the boot never calls (the
        # target's pinned donor) and branches to it directly; no island.
        donor = target["card_region"]
        base, capacity = int(donor["address"], 0), int(donor["size"], 0)
        if base % 16 or capacity <= 0 or capacity % 4:
            raise m.ModError("Card region must be 16-byte aligned")
        if m.sha256(stock_bytes(base, capacity)) != donor["sha256"]:
            raise m.ModError("Card region stock hash mismatch")
        replacement = dict(address=hex(base), size=capacity, sha256=donor["sha256"])
        bss = target.get("card_bss")
        card_bss = (int(bss["address"], 0), int(bss["size"], 0)) if bss else None
    else:
        selected_region = target.get('runtime_region' if mode == 'runtime' else 'region')
        if region is None and selected_region is None and mode == 'runtime':
            region = runtime_arena(target)
        if region is None and selected_region is None:
            raise m.ModError(f'{mode} mode needs an explicit region or a target region')
        base, capacity = region or (int(selected_region['address'], 0), int(selected_region['size'], 0))
        island_info = target.get('island')
        if island_info:
            island, island_capacity = (int(island_info[k], 0) for k in ("address", "size"))
        if base % 0x4000 or capacity <= 0 or capacity % 0x4000:
            raise m.ModError("AArch64 arena must be 16 KiB aligned")
    if replace_stock_region_sha256 is not None:
        if region is None or not re.fullmatch(r'[0-9a-f]{64}', replace_stock_region_sha256):
            raise m.ModError('Stock-region replacement needs an explicit region and SHA-256')
        if m.sha256(stock_bytes(base, capacity)) != replace_stock_region_sha256:
            raise m.ModError('Stock-region replacement source hash mismatch')
        replacement = dict(address=hex(base), size=capacity,
                           sha256=replace_stock_region_sha256)
    runtime = mode == "runtime"
    if runtime and replacement is not None:
        raise m.ModError("Runtime mode cannot replace a stock region")
    reservations = [(base, capacity)] + ([(island, island_capacity)]
                                         if island_capacity and mode not in ("runtime", "payload") else [])
    if base < island + island_capacity and island < base + capacity:
        raise m.ModError("arena overlaps veneer island")
    for address, size in reservations:
        for stock in stocks:
            if address < stock["base"] + stock["size"] and stock["base"] < address + size:
                if replacement is None or address != base:
                    raise m.ModError(f"mod reservation overlaps {stock['name']}")
    return dict(base=base, capacity=capacity, island=island, island_capacity=island_capacity,
                reservations=reservations, replacement=replacement, card_bss=card_bss)


STARTUP_XP5_FIELDS = (
    "startup_settings_call_site",
    "startup_settings_callee",
    "startup_flashloader_call_site",
    "startup_flashloader_callee",
)

STARTUP_ABI_SYMBOLS = (
    "__x70_stock_display_filters_start",
    "__fm_late_hooks_start",
    "__fm_late_hooks_end",
    "__start_fm_ev_FM_BootSettings",
    "__stop_fm_ev_FM_BootSettings",
    "__start_fm_ev_FM_BootScreenOn",
    "__stop_fm_ev_FM_BootScreenOn",
    "__start_fm_ev_FM_BootBackground",
    "__stop_fm_ev_FM_BootBackground",
    "x70mod_init_stack_end",
)


def has_startup_xp5(target):
    return all(field in target for field in STARTUP_XP5_FIELDS)


def supports_target(item, target_name):
    pinned = pinned_firmware(item["meta"])
    if pinned is not None and pinned != target_name:
        return False
    return (item.get("layout") or "aarch64" in item["meta"].get("architectures", ())
            or target_name in item["meta"].get("targets", ()))


def _feature(spec, target_name, mode, m):
    """A target's boot-dependent add-ons need the runtime startup events."""
    item = m.select_architecture(m.load_mod(spec), "aarch64")
    meta = item["meta"]
    if mode != "runtime" and target_name in meta.get("boot_event_targets", ()):
        # Neither half of the extension belongs in a profile-only build.
        item["meta"] = {key: value for key, value in meta.items()
                        if key not in ("target_sources", "target_libs")}
        return item
    return m._target_sources(item, target_name)


def load_items(specs, target, target_name, m, *, mode="runtime"):
    """Resolve the AAPCS64 library closure and enforce source admission."""
    mods = [_feature(spec, target_name, mode, m) for spec in specs]
    if len({item["name"] for item in mods}) != len(mods):
        raise m.ModError("a mod is listed twice")
    seeds = (
        [*mods, dict(name="_startup_xp5_seed", libs=["startup/xp5"], meta={})]
        if mode == "image" and has_startup_xp5(target)
        and any(item["meta"].get("boot_events", True) for item in mods)
        else mods
    )
    # A32's implicit __aeabi runtime is not an AAPCS64 dependency.
    libs = m.resolve_libs(seeds, target=target, compiler_runtime=None, architecture="aarch64",
                          boot_events=mode == "runtime")
    for feature in mods:
        if feature["layout"] and not feature["sources"] and not feature["direct_libs"]:
            raise m.ModError(f"{feature['name']} has no AArch64 sources or dependencies")
    # A feature that requests a platform service directly needs its provider.
    # Transitive includes can be types alone (e.g. stock menu IDs). A shared
    # implementation or a true header-only interface needs no platform part.
    direct = {dep for feature in mods for dep in feature["direct_libs"]}
    # A declared feature owns at most one visibility row. The linker
    # registry remains authoritative for which rows exist and their order.
    feature_count = sum(bool(item["meta"].get("feature")) and
                        item["meta"].get("aarch64", {}).get("feature") is not False
                        for item in mods)
    for lib in libs:
        if lib["name"] == "lib-features":
            lib["flags"] += f" -DFM_FEATURE_DECLARATIONS={feature_count}"
        if (lib["name"] in direct and lib["meta"].get("layer") == "interface"
                and not lib["sources"] and not lib["providers"]
                and any(json.loads(path.read_text()).get("layer") == "implementation"
                        for path in lib["directory"].glob("*/lib.json"))):
            raise m.ModError(f"{lib['library']} has no provider selected for {target_name}")
    items = [*libs, *mods]
    for item in items:
        if not supports_target(item, target_name):
            raise m.ModError(f"{item['name']} has not opted into {target_name}")
        errors = m.lint_mod(item)
        if errors:
            raise m.ModError("\n".join(errors))
    return mods, libs


@functools.cache
def _layer_tree(mods):
    from decomp.tools import mod_layers
    return mod_layers.Tree(mods=mods)


def missing_providers(item, target, target_name, m):
    """The interfaces a mod depends on directly that need a platform provider and have
    none for the target: {generation, missing}, or None when every one has one.
    Such a mod would otherwise reach the link with the interface's functions
    unresolved. An interface another library brings in is left to that
    library's own selection: a mod may link without calling it."""
    from decomp.tools import mod_layers
    tree = _layer_tree(Path(m.MODS))
    if not (tree.mods / mod_layers.PLAN).is_file() and any(
            component.layer == "interface" for component in tree.components.values()):
        raise m.ModError(f"{mod_layers.PLAN} is missing: it says which interfaces need a provider")
    component = tree.components.get(item["name"])
    if component is None:
        return None
    bindings = mod_layers.target_bindings(tree, component, target.get("firmware", target_name))
    try:
        named = {"lib/" + lib for lib in tree.libs_for(component, target.get("firmware", target_name))}
    except mod_layers.mod_library_dependencies.SelectionError:
        return bindings
    missing = [interface for interface in bindings["missing"] if interface in named]
    return dict(bindings, missing=missing) if missing else None


def admit(selected, target, target_name, mode, m):
    """Split a resolved selection into the mods this target admits and availability rows.

    A mod is unavailable when it is emulator-only outside emulator mode, when its
    `unported` record names the target, when an interface in its closure has no
    provider for the target's platform, when it or a library in its closure has
    not opted into the target, when it fails lint, or when a mod it requires is
    unavailable. Rows follow the resolved selection order."""
    admitted, rows, refused = [], [], set()
    for item in selected:
        name, reasons = item["name"], []
        missing = [dependency for dependency in m.mod_dependencies(item["meta"], name, target_name)
                   if dependency in refused]
        # The ARM32 compiler check in target_incompatibilities is not this compiler's.
        unported = [reason for reason in m.target_incompatibilities(item, target_name)
                    if reason["kind"] == "port"]
        if missing:
            reasons.append(dict(kind="architecture", message="requires unavailable " + ", ".join(missing)))
        elif mode != "emulator" and item["meta"].get("emulator_only", False):
            reasons.append(dict(kind="architecture", message="emulator-only mod"))
        elif unported:
            reasons.extend(dict(kind=reason["kind"], message=reason["message"]) for reason in unported)
        elif unprovided := missing_providers(item, target, target_name, m):
            reasons.append(dict(kind="port", message=f"mod {name} has no {unprovided['generation']} provider for "
                                + ", ".join(unprovided["missing"])))
        else:
            try:
                load_items([str(item["directory"])], target, target_name, m, mode=mode)
            except m.ModError as error:
                reasons.append(dict(kind="architecture", message=str(error)))
        if reasons:
            refused.add(name)
            rows.append(dict(name=name, available=False, status="unavailable", reasons=reasons))
        else:
            admitted.append(item)
            rows.append(dict(name=name, available=True, status="available", reasons=[]))
    return admitted, rows


def toolchain(m):
    """The clang that can target AArch64 and its lld (AARCH64_CLANG/AARCH64_LD override)."""
    from decomp.tools.build_toolchain import cross_tools
    # The repository-local Rust toolchain bundles ld.lld under its versioned name.
    local_ld = sorted((m.ROOT / ".tools/rust-native/rustup/toolchains").glob(
        "*/lib/rustlib/*/bin/gcc-ld/ld.lld"), reverse=True)
    try:
        return cross_tools("aarch64-none-elf", "AARCH64_CLANG", "AARCH64_LD", tuple(map(str, local_ld)))
    except ValueError as error:
        raise m.ModError(str(error)) from error


# Defined by the link script (plan_link, event_rodata), never by the ledger.
LINKER_SYMBOLS = ("__x70mod_region_start", "__x70mod_region_end", "__x70mod_shared_start",
                  "__x70mod_shared_end", "__x70mod_rodata_end", "__mod_end", "__card_bss_end",
                  "__x70_stock_display_filters_start", "__x70_stock_display_filters_end",
                  "__fm_action_artwork_start", "__fm_action_artwork_end",
                  "__fm_late_hooks_start", "__fm_late_hooks_end",
                  "__fm_feature_registry_start", "__fm_feature_registry_end",
                  "__start_fm_movie_rows", "__stop_fm_movie_rows")


def event_rodata(m, libraries):
    """The AArch64 linker's read-only section: event and action artwork
    declarations, the lib/stock-display filter table (LP64 pointer slots, in name order), the
    Movie row declarations, lib/patching table and the end of read-only data."""
    # The patching start symbol is aligned without moving the location
    # counter, so builds without entries are unchanged and their empty table
    # has start >= end.
    registry = ""
    if any(lib.get("name") == "lib-features" for lib in libraries):
        registry = (" . = ALIGN(8); __fm_feature_registry_start = .;"
                    " KEEP(*(.fm.feature_registry)) __fm_feature_registry_end = .;")
    return (".rodata : { " + m.event_ranges([lib["meta"] for lib in libraries]) + registry
            + " . = ALIGN(8); __fm_action_artwork_start = .;"
            " KEEP(*(.fm.action_artwork)) __fm_action_artwork_end = .;"
            " . = ALIGN(8); __x70_stock_display_filters_start = .;"
            " KEEP(*(SORT_BY_NAME(.x70mod.stock_display_filters.*))) __x70_stock_display_filters_end = .;"
            " . = ALIGN(8); __start_fm_movie_rows = .;"
            " KEEP(*(fm_movie_rows)) __stop_fm_movie_rows = .;"
            " *(.rodata .rodata.*) __fm_late_hooks_start = ALIGN(8);"
            " KEEP(*(.x70mod.late_hooks)) __fm_late_hooks_end = .; __x70mod_rodata_end = .; }")


def init_uses_caller_stack(target, m):
    """Return whether runtime boot subscribers use the caller's stack directly."""
    value = target.get("init_uses_caller_stack", False)
    if not isinstance(value, bool):
        raise m.ModError("init_uses_caller_stack must be a boolean")
    return value


def runtime_item(nonce, m, *, caller_stack=False):
    """Select the LP64 control and cache-worker stubs with the lease's nonce."""
    if not isinstance(nonce, int) or not 0 < nonce <= 0xffffffff:
        raise m.ModError("Runtime nonce must be a nonzero u32")
    item = m.runtime_mod(nonce)
    if caller_stack:
        item['flags'] = f"{item['flags']} -DX70MOD_INIT_CALLER_STACK=1"
    item['sources'] = [m.LIBS / 'runtime_aarch64.S']
    item['flags'] += ' -DX70MOD_INIT_MASK_IRQ=1'
    item['meta'] = dict(entrypoints=['x70mod_control', 'x70mod_worker_cache'])
    return item


# Forwards api.h to the selected firmware's generated ledger declarations.
API_INCLUDE = Path(__file__).resolve().parents[1] / "mods" / "include" / "aarch64"


# lib/menu's item capacity (MAX_ITEMS). ARM32 emulator builds use 28; AArch64
# builds have no menu text plan to count declared items from yet.
MENU_DECLARED_ITEMS = 28


def compile_arguments(item, generated, build_mode, m, declarations, *, include_checked_generated=True,
                      headers=None):
    """The ordered AArch64 compiler profile used by Ninja object edges.

    declarations: the firmware ledger directory holding api.generated.h.
    include_checked_generated: include checked-in generated_source_directory
    fallbacks (-idirafter). Declaration scans pass False so checked-in
    settings headers cannot leak into action catalog extraction."""
    from decomp.tools import mod_package, mod_package_layout

    headers = mod_package.header_access(item) if headers is None else headers
    includes = [item["directory"], *mod_package_layout.private_include_dirs(item["directory"], item["meta"]),
                generated]
    if headers.stock:
        includes.extend((API_INCLUDE, declarations))
    if "architecture_include" in item and "library" not in item:
        includes.append(item["architecture_include"])
    names = mod_package.header_libraries(item, headers)
    libraries = [m.select_architecture(m.load_lib(name.removeprefix(m.LIB_PREFIX)), "aarch64")
                 for name in names]
    includes += [lib.get("architecture_include", lib["directory"] / "include")
                 if headers.legacy or lib["name"] == item["name"] else lib["directory"] / "include"
                 for lib in libraries]
    # A body's part supplies its own copy of a target header, so it precedes the library's default.
    if item.get("layout") and item["directory"] / "include" not in includes:
        includes.append(item["directory"] / "include")
    checked_generated = []
    if include_checked_generated:
        fallbacks = libraries if headers.legacy else ()
        for component in (item, *fallbacks):
            relative = component["meta"].get("generated_source_directory")
            if not relative:
                continue
            directory = (component["directory"] / relative).resolve()
            if not directory.is_relative_to(component["directory"].resolve()) or not directory.is_dir():
                raise m.ModError(f"{component['name']}: checked generated source directory is unavailable: {directory}")
            if directory not in checked_generated:
                checked_generated.append(directory)
    menu = item["name"] == m.LIB_PREFIX + "menu" or item["name"].startswith(m.LIB_PREFIX + "menu/")
    return [*COMPILE_FLAGS, *(("-I", str(m.HEADER.parent)) if headers.stock or headers.legacy or headers.hooks else ()),
            *([f"-DX70_MENU_DECLARED_ITEMS={MENU_DECLARED_ITEMS}"] if menu else []),
            *shlex.split(m.architecture_flags(item, "aarch64")),
            *shlex.split(m.compiler_mode_flags(build_mode, "aarch64")),
            *(arg for include in includes for arg in ("-I", str(include))),
            *(arg for include in checked_generated for arg in ("-idirafter", str(include)))]


def plan_link(items, libraries, owned_objects, placement, rows, stock_bytes, runtime, m, *,
              bss=(), stocks=(), caller_stack=False):
    """Prove the stock imports and plan the actual AArch64 link.

    bss: registered_bss ranges for hash-free "bss" ledger rows; stocks: the
    qualified mapped sections those rows must not overlap."""
    owners, referenced, defined, functions = [], set(), {}, {}
    strong, weak_definitions = set(), set()
    objects = []
    for owner, obj in owned_objects:
        objects.append(obj)
        elf = ELFFile(io.BytesIO(obj.read_bytes()))
        hooks = elf.get_section_by_name(".x70mod.hooks")
        owners.append((owner, hooks["sh_size"] if hooks else 0))
        for symbol in elf.get_section_by_name(".symtab").iter_symbols():
            if symbol["st_info"]["bind"] == "STB_LOCAL" or not symbol.name:
                continue
            if symbol["st_shndx"] == "SHN_UNDEF":
                referenced.add(symbol.name)
                if symbol["st_info"]["bind"] != "STB_WEAK":
                    strong.add(symbol.name)
            else:
                # The linker's rule: one strong definition replaces weak defaults,
                # and the first of several weak ones stands.
                weak = symbol["st_info"]["bind"] == "STB_WEAK"
                if symbol.name in defined:
                    if weak:
                        continue
                    if symbol.name not in weak_definitions:
                        raise m.ModError(f"duplicate definition {symbol.name}")
                    weak_definitions.discard(symbol.name)
                    functions.pop(symbol.name, None)
                elif weak:
                    weak_definitions.add(symbol.name)
                defined[symbol.name] = owner
                if symbol['st_info']['type'] == 'STT_FUNC':
                    functions[symbol.name] = owner
    base, capacity = placement["base"], placement["capacity"]
    try:
        roots = entry_roots(items, functions)
    except ValueError as error:
        raise m.ModError(str(error)) from error
    aliases = {k: v for item in items for k, v in item.get("aliases", {}).items()}
    provided, pinned, absent = [], [], []
    range_symbols = {prefix + section for section in m.event_sections([lib["meta"] for lib in libraries])
                     for prefix in ("__start_", "__stop_")}
    range_symbols.update(LINKER_SYMBOLS)
    has_startup_xp5_lib = any(item.get("library") == "startup/xp5" for item in libraries)
    if runtime or has_startup_xp5_lib:
        range_symbols.update(('x70mod_init_stack', 'x70mod_init_stack_end'))
    for name in sorted(referenced - defined.keys() - range_symbols):
        stock_name = aliases.get(name, name)
        if stock_name not in rows:
            if name in strong:
                raise m.ModError(f"unresolved ledger symbol {stock_name}")
            # Only weak references: the linker resolves the symbol to 0, as
            # in ARM32 builds, so `&name` guards see it as absent.
            absent.append(name)
            continue
        row = rows[stock_name]
        if row["kind"] == "bss":
            address, end = bss_extent(stock_name, row, bss, stocks, m)
            provided.append(f"{name} = {address:#x};")
            pinned.append(dict(name=stock_name, address=hex(address), end=hex(end), kind="bss"))
            continue
        if row["kind"] == "data" and not row["end"] and not row["sha256"]:
            address = runtime_address(stock_name, row, bss, stocks, m)
            provided.append(f"{name} = {address:#x};")
            pinned.append(dict(name=stock_name, address=hex(address), kind="data"))
            continue
        address = int(row["address"], 0)
        end = int(row["end"], 0) if row["end"] else address
        if end <= address or m.sha256(stock_bytes(address, end - address)) != row["sha256"]:
            raise m.ModError(f"unverified ledger extent {stock_name}")
        provided.append(f"{name} = {address:#x};")
        pinned.append(dict(name=stock_name, address=hex(address), end=hex(end), sha256=row["sha256"]))
    has_boot_subscribers = (runtime or has_startup_xp5_lib) and any(
        section is not None and section['sh_size']
        for path in objects
        for elf in [ELFFile(io.BytesIO(path.read_bytes()))]
        for section in (elf.get_section_by_name('fm_ev_FM_BootSettings'),
                        elf.get_section_by_name('fm_ev_FM_BootScreenOn'),
                        elf.get_section_by_name('fm_ev_FM_BootBackground')))
    init_stack = ('. = ALIGN(16); x70mod_init_stack = .; '
                  f'. += {0x4000 if has_boot_subscribers and not caller_stack else 0}; '
                  'x70mod_init_stack_end = .;') if (runtime or has_startup_xp5_lib) else ''
    # Weak undefined references are loaded through GOT slots; keep them
    # in the region image, ahead of the zero fill.
    got = ".got : { *(.got .got.*) } :region"
    shared = "__x70mod_shared_start = .; *(.x70mod.shared .x70mod.shared.* .x70mod.memory_places) __x70mod_shared_end = .;"
    region_end = ["__mod_end = .;", "__x70mod_region_end = .;",
                  f'ASSERT(__mod_end <= {base + capacity:#x}, "mod arena overflow")']
    if placement.get("card_bss") is None:
        phdrs = "PHDRS { region PT_LOAD; tables PT_LOAD; }"
        writable = [".data : { *(.data .data.*) } :region", got,
                    f".bss : {{ *(.bss .bss.* COMMON) {init_stack} }} :region",
                    f".x70mod.shared : {{ {shared} }} :region", *region_end]
    else:
        # Card mods keep code in the donor and zero-initialized state in the
        # stock BSS block only the donor addresses; stock zeroes it at boot,
        # so initialized data has nowhere to live.
        bss_base, bss_size = placement["card_bss"]
        phdrs = "PHDRS { region PT_LOAD; card_bss PT_LOAD; tables PT_LOAD; }"
        writable = [got, *region_end, f".data : {{ *(.data .data.*) {shared} }} :region",
                    'ASSERT(SIZEOF(.data) == 0, "card mods have no initialized data")',
                    f". = {bss_base:#x};", ".bss (NOLOAD) : { *(.bss .bss.* COMMON) } :card_bss",
                    "__card_bss_end = .;",
                    f'ASSERT(__card_bss_end <= {bss_base + bss_size:#x}, "card BSS overflow")']
    # The never-loaded hook tables get their own segment: merged into a
    # read-only region segment, the file would span the gap to HOOKS_BASE.
    script = "\n".join(["OUTPUT_FORMAT(elf64-littleaarch64)", *provided, phdrs, "SECTIONS {",
        f". = {base:#x};",
        ".text : { __x70mod_region_start = .; KEEP(*(.text.x70mod_runtime)) *(.text .text.*) } :region",
        event_rodata(m, libraries) + " :region", *writable,
        f".x70mod.hooks {m.HOOKS_BASE:#x} : {{ " + " ".join(f'KEEP("{o}"(.x70mod.hooks))' for o in objects) + " } :tables",
        ".x70mod.strings : { KEEP(*(.x70mod.strings)) } :tables",
        ".x70mod.hook_phases 0 (INFO) : { KEEP(*(.x70mod.hook_phases)) }",
        ".x70mod.action_layout 0 (INFO) : { KEEP(*(.x70mod.action_layout)) }",
        "/DISCARD/ : { *(.comment .note* .eh_frame*) *(.x70mod.stack_recursion) *(.x70mod.stack_task) }", "}"])
    return dict(script=script + "\n", owners=owners, roots=roots, defined=defined, pinned=pinned,
                absent=absent, objects=objects)


def link_arguments(script, output, objects, plan, placement, runtime):
    """Link the selected objects at the qualified address."""
    return ["--emit-relocs", *(["--no-relax"] if runtime else []), "-T", str(script),
            "--gc-sections", "--pic-veneer", *[f"--undefined={name}" for name in plan["roots"]],
            f"--entry={placement['base']:#x}", "-o", str(output), *map(str, objects)]


def typed_entry(record, elf, rows, stock_bytes, *, movable):
    entry = mod_entry.Entry.from_record(record, elf, reserve=32)
    row = rows.get(entry.name)
    if row is None or row["kind"] != "function" or int(row["address"], 0) != entry.site or not row["end"]:
        raise ValueError(f"{entry.name}: typed entry hook requires a checked ledger function")
    end = int(row["end"], 0)

    def read_word(address):
        if address + 4 > end:
            raise ValueError(f"{entry.name}: entry patch extends past its checked function")
        return int.from_bytes(stock_bytes(address, 4), "little")

    displaced, replacement, trampoline = mod_entry.aarch64_plan(entry, read_word, branch, movable=movable)
    kind = "insn" if len(replacement) == 1 else "entry-long"
    words = [dict(address=hex(entry.site + 4 * index), old=hex(old), new=hex(new), kind=kind,
                  mod=record["mod"], name=entry.name, symbol=hex(entry.site),
                  site_kind=record["site_kind"],
                  **({"phase": record["phase"]} if "phase" in record else {}))
             for index, (old, new) in enumerate(zip(displaced, replacement, strict=True))]
    return words, (entry.trampoline, trampoline)


def verify_elf(elf, elf_bytes, fw, libraries, plan, items, rows, stock_bytes, placement, runtime, m):
    """Verify hook ownership and stock words, and form the linked payloads.

    A card build also forms its RAM patches: the region replaces the donor's
    leading bytes, and each hook word is checked against stock."""
    owners, defined = plan["owners"], plan["defined"]
    base, capacity = placement["base"], placement["capacity"]
    card, payload = plan["mode"] == "card", plan["mode"] == "payload"
    island, island_capacity = placement["island"], placement["island_capacity"]
    objects = plan['objects']
    summaries = []
    for (owner, _), path in zip(plan['owners'], objects, strict=True):
        obj = ELFFile(io.BytesIO(path.read_bytes()))
        summaries.append((owner, path, dict(sizes={section.name: section['sh_size']
                                                   for section in obj.iter_sections()})))
    has_startup_xp5_lib = any(item.get("library") == "startup/xp5" for item in libraries)
    if runtime or has_startup_xp5_lib:
        boot_inits = m.boot_subscriptions(elf_bytes, summaries, 8)
    else:
        if any(summary['sizes'].get('fm_ev_' + event, 0) for _, _, summary in summaries
               for event in ('FM_BootSettings', 'FM_BootScreenOn', 'FM_BootBackground')):
            raise m.ModError('AArch64 boot subscribers require runtime mode')
        boot_inits = []
    if runtime and any(name.startswith('__AArch64') and 'Thunk_' in name for name in elf['symbols']):
        raise m.ModError('Runtime linker-generated veneer lacks relocation records')
    hooks = elf["sections"].get(".x70mod.hooks", {"data": b""})["data"]
    strings = elf["sections"].get(".x70mod.strings", {"address": 0, "data": b""})
    if len(hooks) % RECORD.size or len(hooks) != sum(n for _, n in owners):
        raise m.ModError("invalid AArch64 hook record sizes")
    records, offset = [], 0
    for object_index, (owner, length) in enumerate(owners):
        for start in range(offset, offset + length, RECORD.size):
            kind, reserved, address, value, expected, pointer = RECORD.unpack_from(hooks, start)
            at = pointer - strings["address"]
            if reserved or not 0 <= at < len(strings["data"]) or b"\0" not in strings["data"][at:]:
                raise m.ModError("invalid AArch64 hook metadata")
            name = strings["data"][at:].split(b"\0", 1)[0].decode()
            records.append(dict(kind=kind, address=address, value=value, expected=expected, name=name, mod=owner, object=object_index))
        offset += length
    from decomp.tools import mod_phase
    for record in records:
        if record['kind'] == 8:
            site = resolve_call(record, rows, stock_bytes, m)
            address = int(site['address'], 16)
            record.update(kind=1, address=address, semantic_site=site,
                          expected=int.from_bytes(stock_bytes(address, 4), 'little'))
        if record['kind'] == 4:
            row = rows.get(record['name'])
            if row is None or row['kind'] != 'function':
                raise m.ModError(f"override of {record['name']} needs a ledger function")
            record['stock_address'] = int(row['address'], 0)
    try:
        ranges = mod_phase.phase_ranges(fw, infer_kernel_bss=False)
        mod_phase.hook_phases(elf_bytes, records, ranges)
        event_names = [name.removeprefix('fm_ev_') for name in m.event_sections(
            [lib['meta'] for lib in libraries]) if name.startswith('fm_ev_')]
        subscribers = list(mod_phase.subscribers(elf_bytes, event_names, 8))
    except (ValueError, KeyError) as error:
        raise m.ModError(str(error)) from error
    overrides = {r["name"] for r in records if r["kind"] == 4}
    locals = m.local_definitions(items)
    for name in defined.keys() & rows.keys():
        if name in locals:
            if defined[name] != locals[name] or name in overrides:
                raise m.ModError("Local symbol ownership/override conflict: " + name)
            continue
        if name not in overrides:
            raise m.ModError(f"stock definition {name} lacks FM_OVERRIDE")
    inits = boot_inits
    island_bytes, words, plans, entry_patches = bytearray(), [], [], []
    payload_veneers = {}  # destination -> veneer: a payload's hooks into one function share its small island
    for record in records:
        veneer_info = None
        kind, site, destination, expected = (record[k] for k in ("kind", "address", "value", "expected"))
        if kind == mod_entry.ENTRY_KIND:
            try:
                entry_words, trampoline = typed_entry(record, elf, rows, stock_bytes, movable=runtime)
            except ValueError as error:
                raise m.ModError(str(error)) from error
            entry_patches.append(trampoline)
            words.extend(entry_words)
            continue
        if kind not in (1, 2, 3, 4, 5, 9):
            raise m.ModError(f"unsupported AArch64 hook kind {kind}")
        if payload and kind not in (1, 2, 4):
            raise m.ModError(f"Payload mode installs branch hooks and overrides only: {record['name']}")
        if kind == 4:
            row = rows.get(record["name"])
            if row is None or row["kind"] != "function":
                raise m.ModError(f"override of {record['name']} needs a ledger function")
            site = int(row["address"], 0)
            if m.sha256(stock_bytes(site, int(row["end"], 0) - site)) != row["sha256"]:
                raise m.ModError("override ledger hash mismatch")
            plans.append(dict(mod=record["mod"], name=record["name"], stock=hex(site),
                              address=hex(destination), placement="region",
                              **({'phase': record['phase']} if 'phase' in record else {})))
        if site % (8 if kind == 9 else 4):
            raise m.ModError("unaligned hook site")
        old = int.from_bytes(stock_bytes(site, 8 if kind == 9 else 4), "little")
        if kind in (1, 2) and old & 0xfc000000 != (0x94000000 if kind == 1 else 0x14000000):
            raise m.ModError(f"{site:#x}: expected direct {'BL' if kind == 1 else 'B'}")
        if (kind in (3, 5, 9) or (kind in (1, 2) and expected)) and old != expected:
            raise m.ModError(f"{site:#x}: expected {expected:#x}, stock {old:#x}")
        if kind in (1, 2, 4, 5):
            try:
                new = branch(site, destination, kind == 1)
            except ValueError as error:
                if runtime:
                    raise m.ModError("Runtime hook needs an out-of-image veneer: " + str(error)) from error
                if card:
                    raise m.ModError("Card hook needs a direct branch: " + str(error)) from error
                if payload and not island_capacity:
                    raise m.ModError("Payload hook needs a direct branch or the target's payload island: "
                                     + str(error)) from error
                at = payload_veneers.get(destination, island + len(island_bytes))
                try:
                    if at == island + len(island_bytes):
                        island_bytes += veneer(at, destination)
                    if payload:
                        payload_veneers[destination] = at
                    new = branch(site, at, kind == 1)
                except ValueError as error:
                    raise m.ModError(str(error)) from error
                if len(island_bytes) > island_capacity:
                    raise m.ModError("veneer island overflow")
                veneer_info = dict(address=hex(at), destination=hex(destination), clobbers=["x16"])
                if kind == 5:
                    print(f"far INSN {record['name']}: thunk must account for listed x16 clobber")
        else:
            new = destination
        if kind == 3 and new > 0xffffffff:
            raise m.ModError("WORD value exceeds u32; use FM_HOOK_PTR")
        for i in range(2 if kind == 9 else 1):
            words.append(dict(address=hex(site + i * 4), old=hex((old >> (i * 32)) & 0xffffffff),
                              new=hex((new >> (i * 32)) & 0xffffffff), kind="ptr" if kind == 9 else m.KINDS[kind],
                              mod=record["mod"], name=record["name"], symbol=hex(site),
                              site_kind=record['site_kind'],
                              **({'semantic_site': record['semantic_site']} if 'semantic_site' in record else {}),
                              **({'phase': record['phase']} if 'phase' in record else {}),
                              **({"veneer": veneer_info} if veneer_info else {})))
    if len({w["address"] for w in words}) != len(words):
        raise m.ModError("conflicting hook words")
    payload_hooks = None
    if payload and words:
        # The payload writes these at run time (FM_PayloadHooks_install): every veneer word, then the branches.
        if "fm_payload_hook_words" not in elf["symbols"]:
            raise m.ModError("Payload hooks need FM_PayloadHooks_install (library payload-hooks) called from an "
                             "entrypoint: " + ", ".join(sorted({w["name"] for w in words})))
        veneer_words = [dict(address=hex(island + offset),
                             old=hex(int.from_bytes(stock_bytes(island + offset, 4), "little")),
                             new=hex(int.from_bytes(island_bytes[offset:offset + 4], "little")), kind="veneer")
                        for offset in range(0, len(island_bytes), 4)]
        payload_hooks = dict(island=hex(island), veneer_bytes=len(island_bytes), words=veneer_words + [
            dict(address=w["address"], old=w["old"], new=w["new"], kind=w["kind"], name=w["name"]) for w in words])
        island_bytes = bytearray()  # not a region of its own: installed with the words
    if payload and not plan["roots"]:
        raise m.ModError("A payload needs at least one declared entrypoint")
    if entry_patches:
        elf = m.read_elf(m.patch_elf_many(elf_bytes, entry_patches))
    used = max([0, *[s["address"] + s["size"] - base for s in elf["sections"].values()
                     if base <= s["address"] < base + capacity]])
    data = bytearray(used)
    immutable = []
    for name, section in elf["sections"].items():
        if not base <= section["address"] < base + capacity:
            continue
        offset = section["address"] - base
        if offset + section["size"] > capacity:
            raise m.ModError("linked section exceeds arena")
        data[offset:offset + len(section["data"])] = section["data"]
        if name in (".text", ".rodata"):
            immutable.append(dict(address=hex(section["address"]), size=section["size"], sha256=m.sha256(section["data"])))
    ram_patches = None
    if card:
        # Stock code pages are not known to be writable; card mods keep no
        # writable state in the donor.
        writable = [name for name, section in elf["sections"].items()
                    if base <= section["address"] < base + capacity and section["size"]
                    and (name.startswith((".data", ".bss")) or name == ".x70mod.shared")]
        if writable:
            raise m.ModError("Card mod has writable sections in a code donor: " + ", ".join(writable))
        payloads = [dict(address=base, file="region.bin", sha256=m.sha256(bytes(data)),
                         replaces=m.sha256(stock_bytes(base, used)))] if used else []
        ram_patches = dict(words=[dict(address=int(w["address"], 16), old=int(w["old"], 16),
                                       new=int(w["new"], 16)) for w in words], payloads=payloads)
    startup_late_words = None
    opted_out = any(item["meta"].get("boot_events") is False for item in items)
    if plan["mode"] == "image" and opted_out and not has_startup_xp5_lib:
        late = sorted({word["name"] for word in words if word.get("phase") == "main"})
        if late:
            raise m.ModError("Main-phase hooks need lib/startup/xp5, which \"boot_events\": false leaves out: "
                             + ", ".join(late))
    if plan["mode"] == "image" and has_startup_xp5_lib:
        startup_late_words = []
        for word in words:
            if word.get("phase") == "main" and word["kind"] in ("bl", "b", "call", "branch", "override", "insn"):
                word["deferred"] = True
                startup_late_words.append(dict(address=word["address"], old=word["old"], new=word["new"]))
    return dict(data=data, used=used, island_bytes=island_bytes, words=words,
                inits=inits, plans=plans, immutable=immutable, subscribers=subscribers,
                ram_patches=ram_patches, payload_hooks=payload_hooks, entry_patches=entry_patches,
                startup_late_words=startup_late_words)


def write_artifacts(out, target_name, target, fw, mods, libs, sources, plan, elf, proof,
                    placement, mode, build_mode, nonce, m, availability=None):
    """Write the verified AArch64 consumer contract; prepare runtime when requested.

    Image, emulator and runtime manifests carry availability rows; without a selection
    decision every requested mod is available."""
    base, capacity, island = (placement[k] for k in ("base", "capacity", "island"))
    reservations, replacement = placement["reservations"], placement["replacement"]
    defined, roots, pinned = (plan[k] for k in ("defined", "roots", "pinned"))
    data, used, island_bytes, words, inits, plans, immutable, subscribers = (proof[k] for k in
        ("data", "used", "island_bytes", "words", "inits", "plans", "immutable", "subscribers"))
    runtime = mode == "runtime"
    regions = []
    runtime_layout = fill_runtime(elf, data, base, words, inits, nonce, out, m) if runtime else None
    payload_hooks = proof["payload_hooks"]
    if payload_hooks is not None:
        payload_hooks = dict(payload_hooks, **fill_payload_hooks(elf, data, base, payload_hooks["words"], m))
    startup_late_words = proof.get("startup_late_words")
    if startup_late_words is not None:
        fill_startup_late_hooks(elf, data, base, startup_late_words, m)
    for address, payload, filename in [(base, data, "region.bin"), (island, island_bytes, "veneers.bin")]:
        if payload:
            (out / filename).write_bytes(payload)
            regions.append(dict(address=hex(address), size=len(payload), file=filename, sha256=m.sha256(payload)))
    if island_bytes:
        immutable.append(dict(address=hex(island), size=len(island_bytes), sha256=m.sha256(island_bytes)))
    symbols = [dict(name=name, mod=defined.get(name), address=hex(s["value"]), size=s["size"],
                    section=s["section"], type=s["type"]) for name, s in elf["symbols"].items()
               if base <= s["value"] < base + used and s["size"]]
    result = dict(target=target_name, firmware_sha256=fw["source"]["sha256"], mode=mode,
                  build_mode=build_mode, arch=target["arch"], abi=target["abi"], hook_record_version=2, live_safe=runtime,
                  region=dict(address=hex(base), size=hex(capacity), used=hex(used),
                              alignment=16 if mode == "card" else 0x1000 if mode == "payload" else 0x4000),
                  reservations=[dict(address=hex(a), size=n) for a, n in reservations],
                  regions=regions, words=words, symbols=symbols, overrides=plans,
                  inits=[{**i, "address": hex(i["address"]),
                          **({"subscriber": hex(i["subscriber"])} if "subscriber" in i else {})}
                         for i in inits],
                  subscribers=[dict(event=i['event'], name=i['name'], address=hex(i['address']),
                                    subscriber=hex(i['subscriber']), phase=i['phase']) for i in subscribers],
                  immutable=immutable, stock_symbols=pinned,
                  mods=[dict(name=item["name"], flags=m.architecture_flags(item, "aarch64"), assets=item.get("assets")) for item in mods],
                  libs=[dict(name=item["library"], flags=m.architecture_flags(item, "aarch64"), assets=item.get("assets"))
                        for item in libs], sources=sources,
                  entrypoints=[dict(name=name, mod=defined[name],
                                    address=hex(elf['symbols'][name]['value'])) for name in roots],
                  load_ready=target.get("load_ready"),
                  tool_sha256={p.name: m.sha256(p.read_bytes()) for p in (Path(__file__), Path(m.__file__), m.HEADER)})
    if payload_hooks is not None:
        result["payload_hooks"] = payload_hooks
    if runtime:
        result['runtime'] = runtime_layout
        # Table contents are patched in both the image and the ELF before hashing.
        result['immutable'] = [dict(address=hex(section['address']), size=section['size'],
            sha256=m.sha256(data[section['address']-base:section['address']-base+section['size']]))
            for name, section in elf['sections'].items() if name in ('.text', '.rodata')]
        from decomp.tools import runtime_artifact
        runtime_artifact.prepare(out, result)
    if mode in ("image", "emulator", "runtime") or availability is not None:
        result["availability"] = availability if availability is not None else [
            dict(name=item["name"], available=True, status="available", reasons=[]) for item in mods]
    # Identity excludes generation time and output paths, so repeated --mod is idempotent.
    if replacement is not None:
        result['stock_region_replacement'] = replacement
    if proof["ram_patches"] is not None:
        # The startup builder's RAM patches.
        (out / "ram-patches.json").write_text(json.dumps(proof["ram_patches"], indent=2) + "\n")
        result["ram_patches"] = "ram-patches.json"
    result["build_id"] = m.sha256(json.dumps(result, sort_keys=True).encode())
    (out / "manifest.json").write_text(json.dumps(result, indent=2) + "\n")
    return result


def fill_payload_hooks(elf, data, base, words, m):
    """Write a payload's hook words into its fm_payload_hook_words table (library payload-hooks) in the image it
    loads (region.bin); mods.elf stays the linker's output, with the table empty. The table's place and use."""
    symbols = elf["symbols"]
    table, count = symbols["fm_payload_hook_words"], symbols["fm_payload_hook_words_count"]
    if table["section"].startswith(".bss") or count["section"].startswith(".bss"):
        raise m.ModError("Payload hook table must be image data, not BSS")
    capacity = table["size"] // 16
    if len(words) > capacity:
        raise m.ModError(f"Payload hook table capacity exceeded: {len(words)} words, room for {capacity}")
    patches = [(table["value"] - base, b"".join(struct.pack("<QII", *(int(w[k], 16) for k in ("address", "old", "new")))
                                                for w in words)),
               (count["value"] - base, struct.pack("<I", len(words)))]
    for offset, payload in patches:
        data[offset:offset + len(payload)] = payload
    return dict(table=hex(table["value"]), count=len(words), capacity=capacity)


def fill_startup_late_hooks(elf, data, base, words, m):
    """Write deferred main-phase hook words into FM_StartupXp5_mainWords in region.bin."""
    symbols = elf["symbols"]
    table, count = symbols["FM_StartupXp5_mainWords"], symbols["FM_StartupXp5_mainWordsCount"]
    if table["section"].startswith(".bss") or count["section"].startswith(".bss"):
        raise m.ModError("Startup late-hook table must be image data, not BSS")
    capacity = table["size"] // 16
    if len(words) > capacity:
        raise m.ModError(f"Startup late-hook table capacity exceeded: {len(words)} words, room for {capacity}")
    patches = [(table["value"] - base, b"".join(struct.pack("<QII", *(int(w[k], 16) for k in ("address", "old", "new")))
                                                for w in words)),
               (count["value"] - base, struct.pack("<I", len(words)))]
    for offset, payload in patches:
        data[offset:offset + len(payload)] = payload


def fill_runtime(elf, data, base, words, inits, nonce, out, m):
    """Populate the LP64 control tables; metadata remains independent of placement."""
    symbols = elf['symbols']
    def at(name):
        return symbols['x70mod_' + name]['value'] - base
    word_capacity = symbols['x70mod_words']['size'] // 16
    if len(words) > word_capacity:
        raise m.ModError('Runtime table capacity exceeded')
    patches = [(at('words'), b''.join(struct.pack('<QII', *[int(w[k], 16) for k in ('address', 'old', 'new')]) for w in words)),
        (at('words_count'), struct.pack('<I', len(words)))]
    raw = (out / 'mods.elf').read_bytes()
    for offset, payload in patches:
        if payload:
            data[offset:offset + len(payload)] = payload
            raw = m.patch_elf(raw, base + offset, payload)
    (out / 'mods.elf').write_bytes(raw)
    state = at('state')
    if at('control') != 0 or state % 64 or symbols['x70mod_state']['size'] != 128:
        raise m.ModError('AArch64 runtime control/state layout mismatch')
    return dict(control_offset=0, worker_offset=at('worker_cache'), state_offset=state,
        state_address=hex(base + state), magic='0x4d303758', nonce=hex(nonce),
        code_size=max(s['address'] + s['size'] for name,s in elf['sections'].items()
            if name in ('.text', '.rodata')) - base,
        words_offset=at('words'), words_count_offset=at('words_count'),
        words_count=len(words), words_capacity=word_capacity, word_address_bytes=8,
        inits_count=len(inits), core=0,
        operations=dict(install=1, rollback=2, status=3, init=4, teardown=5),
        state_layout=dict(magic=0, nonce=4, installed=8, calls=12, last_status=16,
            last_op=20, operation=20, inits_done=24, token=28, worker_mailbox=32,
            finis_done=48, live=52, control_mailbox=64, control_mailbox_size=44, size=128),
        elf_sha256=m.sha256(raw))
