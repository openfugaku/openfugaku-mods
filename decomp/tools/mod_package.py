"""Header visibility and relocatable object checks for layered mod packages."""

from collections import defaultdict
from dataclasses import dataclass
import json
from pathlib import Path
import re

from decomp.tools import mod_hook_policy, mod_stock_package
RATCHETS = "ratchets"
HEADERS = "package-headers"
CARD_HEADERS = "package-card-headers"
IMPORTS = "package-imports"
STORAGE = "package-storage"
DECLARATION_TABLES = "declaration_tables"
RULE_ONE = (HEADERS, CARD_HEADERS, IMPORTS, STORAGE)

# The image link script bounds the work item range, the memory plan's places,
# the regions the image links into (lib/memory/xp4 keeps its leases off them)
# and, on Thumb cards, the ARM entry table XPP_STOCK_ENTRY searches
# (include/xpp_stock_entry.h). The records modicons.py writes for a component's
# row icons take their caption from lib/menu. They are where the build places
# records, not another component's code, so reading a bound is not an import a
# manifest has to declare.
LINK_SCRIPT = re.compile(
    r"^__(?:(?:start|stop)_fm_(?:work|still_pass)|x70mod_(?:text_|bulk_)?region_(?:start|end)"
    r"|(?:x70mod_memory_places|xpp_stock_veneers)_(?:start|end))$"
    r"|^x70_menu_artwork_caption_text$"
)
# NAME__xpp_icon_id: the ID the SD card link gives the icon record NAME.
ICON_ID = "__xpp_icon_id"


def read_ratchet(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    if lines != sorted(set(lines)) or any(not name or name != name.strip() for name in lines):
        raise ValueError("expected unique names in sorted order, one per line")
    return frozenset(lines)


def read_exceptions(mods, check):
    return read_ratchet(ratchet_file(mods, check))


def ratchet_file(mods, check):
    return mods / RATCHETS / f"{check}.txt"


def object_check_inputs(mods):
    return (Path(__file__), Path(mod_stock_package.__file__), Path(mod_hook_policy.__file__),
            *(ratchet_file(mods, check) for check in (IMPORTS, STORAGE)))


def component_name(owner):
    return "lib/" + owner[4:] if owner.startswith("lib-") else owner


@dataclass(frozen=True)
class HeaderAccess:
    legacy: bool
    stock: bool
    hooks: bool = False
    tables: bool = False

    @property
    def generated(self):
        """Whether the package includes headers generated for its libraries:
        its own declaration tables are written by lib/actions."""
        return self.legacy or self.tables


def header_access(item, exceptions=(), *, stock_exceptions=()):
    """The general header exception still excludes stock declarations."""
    layer = item["meta"].get("layer")
    name = component_name(item["name"])
    stock_exception = name in stock_exceptions
    return HeaderAccess(layer is None or name in exceptions or stock_exception,
                        layer in (None, "implementation") or stock_exception,
                        layer == "feature",
                        bool(item["meta"].get(DECLARATION_TABLES)))


def header_libraries(item, access):
    closure = item["lib_includes"]
    if access.legacy or item.get("layout"):
        # Public headers can include other public headers. The object check
        # still admits direct imports only from the package's direct dependencies.
        return closure
    direct = {*item.get("direct_libs", ()), item["name"]}
    providers = tuple(name + "/" for name in direct)
    return [name for name in closure if name in direct or name.startswith(providers)]


def object_facts(path, *, feature=False):
    """Collect definitions, undefined references, and storage before linker GC."""
    from elftools.elf.constants import SH_FLAGS
    from elftools.elf.elffile import ELFFile

    with Path(path).open("rb") as stream:
        elf = ELFFile(stream)
        symbols = elf.get_section_by_name(".symtab")
        if symbols is None:
            raise ValueError(f"{path}: package check requires an ELF symbol table")
        defines, uses, writable = set(), set(), set()
        for symbol in symbols.iter_symbols():
            name, index = symbol.name, symbol["st_shndx"]
            if not name:
                continue
            if index == "SHN_UNDEF":
                uses.add(name)
            elif index == "SHN_COMMON":
                writable.add(f"common symbol {name}")
                defines.add(name)
            elif symbol["st_info"]["bind"] != "STB_LOCAL":
                defines.add(name)
        mask = SH_FLAGS.SHF_ALLOC | SH_FLAGS.SHF_WRITE
        writable.update(section.name for section in elf.iter_sections()
                        if section["sh_flags"] & mask == mask and section["sh_size"])
        hook_imports = mod_hook_policy.feature_stock_imports(elf) if feature else set()
    return defines, uses, writable, hook_imports


def stock_package_names(mods, target_file, firmware, *, resolved=None):
    """Read checked absolute symbol declarations for the selected target."""
    target = json.loads(target_file.read_text())
    if firmware == mod_stock_package.SELECTED:
        firmware = target["firmware"]
    if firmware != target["firmware"]:
        raise ValueError(f"stock package {firmware} belongs to another firmware than {target_file.stem}")
    path = mod_stock_package.package_path(mods, firmware)
    package = json.loads(path.read_text())
    if package["firmware"] != firmware or package["firmware_sha256"] != target["firmware_sha256"]:
        raise ValueError(f"{firmware}: stock package identity differs from {target_file.stem}")
    key = mod_stock_package.target_key(target_file, target)
    symbols = package["targets"][key]["symbols"]
    if "addresses" in symbols:
        addresses = symbols["addresses"]
        if (symbols.get("address_map") != mod_stock_package.address_member(mods.parents[1], target)
                or addresses != mod_stock_package.address_declarations(mods.parents[1], target)):
            raise ValueError(f"{firmware}: stock package symbol addresses are stale")
        # A body can declare a few addresses beside its located map; the link resolves names from both.
        located = resolved or () if "located_map" in symbols else ()
        return frozenset((*addresses, *located))
    expected = json.loads(mod_stock_package.generated_packages(mods, {target_file: target})[path])
    if symbols != expected["targets"][key]["symbols"]:
        raise ValueError(f"{firmware}: stock package symbol declarations are stale")
    if resolved is None:
        raise ValueError(f"{firmware}: stock package needs its checked symbol resolution")
    return frozenset(resolved)


def object_findings(items, objects, *, abi_symbols=(), stock_symbols=None):
    """Yield (check, component, message) for the input objects of one link."""
    layered = {item["name"]: item for item in items if item["meta"].get("layer")}
    if not layered:
        return
    by_owner = {item["name"]: item for item in items}
    def provider_closure(name):
        for provider in by_owner.get(name, {}).get("providers", ()):
            if provider in by_owner and provider not in seen:
                seen.add(provider)
                yield provider
                yield from provider_closure(provider)

    visible = {}
    for owner, item in layered.items():
        direct = item.get("direct_libs", ())
        # A selected provider implements the declared library's contract.
        # Its ordinary dependencies do not become visible to the caller.
        seen = set()
        visible[owner] = {owner, *direct, *(provider for name in direct
                                             for provider in provider_closure(name))}
    # A platform part publishes through the shared code of the interface it implements.
    for owner, item in layered.items():
        if item["meta"]["layer"] == "interface":
            seen = set()
            for provider in provider_closure(owner):
                if provider in visible:
                    visible[provider].add(owner)
    # A package that compiles the tables the build writes from the components'
    # declarations names what those declarations name, in whichever component.
    for owner, item in layered.items():
        if item["meta"].get(DECLARATION_TABLES):
            visible[owner].update(by_owner)
    # A variant inside a generation's folder and the provider that encloses it
    # are two parts of one implementation; the variant cannot name the provider
    # in "libs" (mod_layers: "encloses this implementation").
    parts = [owner for owner, item in layered.items() if item["meta"]["layer"] == "implementation"]
    for variant in parts:
        for enclosing in parts:
            if variant.startswith(enclosing + "/"):
                visible[variant].add(enclosing)
                visible[enclosing].add(variant)
    needed = set().union(*visible.values())
    # The linker bounds each declared event's section for the library that declares it.
    definitions = {name: {*by_owner[name].get("aliases", ()),
                          *(f"__{side}_fm_ev_{event}" for event in by_owner[name]["meta"].get("events", ())
                            for side in ("start", "stop"))}
                   for name in needed & by_owner.keys()}
    imports = defaultdict(set)
    storage = defaultdict(set)
    hook_imports = defaultdict(set)
    for owner, path in objects:
        if owner not in definitions:
            continue
        feature = owner in layered and layered[owner]["meta"]["layer"] == "feature"
        defines, uses, writable, hooks = object_facts(path, feature=feature)
        definitions[owner].update(defines)
        if owner in layered:
            imports[owner].update(uses)
            storage[owner].update(writable)
            hook_imports[owner].update(hooks)

    for owner, item in layered.items():
        name = component_name(owner)
        layer = item["meta"]["layer"]
        allowed = set(abi_symbols)
        allowed.update(hook_imports[owner])
        # A name the manifest records as optional ("weak_calls", checked to be a weak
        # declaration with a reason) is a declared import, defined by whoever has it.
        allowed.update(item["meta"].get("weak_calls", ()))
        # The linker bounds the sections of the events the package declares.
        allowed.update(f"__{side}_fm_ev_{event}" for event in item["meta"].get("events", ()) for side in ("start", "stop"))
        if layer == "implementation":
            allowed.update(item["meta"].get("symbols", ()))
            if stock_symbols and (firmware := item["meta"].get(mod_stock_package.REFERENCE)):
                allowed.update(stock_symbols.get(firmware, ()))
        for dependency in visible[owner]:
            allowed.update(definitions.get(dependency, ()))
        # The link gives each icon record its ID; the ID belongs to the record's library.
        allowed.update(f"{icon}{ICON_ID}" for icon in tuple(allowed))
        if missing := {name for name in imports[owner] - allowed
                       if not LINK_SCRIPT.match(name)}:
            yield IMPORTS, name, "imports names outside its declared libraries: " + ", ".join(sorted(missing))
        if layer == "pure" and storage[owner]:
            yield STORAGE, name, "owns writable data: " + ", ".join(sorted(storage[owner]))


def verify_objects(mods, items, objects, *, abi_symbols=(), stock_symbols=None):
    if not any(item["meta"].get("layer") for item in items):
        return
    exceptions = {check: read_exceptions(mods, check) for check in (IMPORTS, STORAGE)}
    objects = tuple(objects)
    findings = list(object_findings(items, objects, abi_symbols=abi_symbols, stock_symbols=stock_symbols))
    failures = {(check, name) for check, name, _ in findings}
    problems = [f"{name}: package rule 1: {message}"
                for check, name, message in findings if name not in exceptions[check]]
    built = {component_name(owner) for owner, _ in objects}
    problems.extend(f"{name}: package rule 1: now passes; remove the name from {check}.txt"
                    for check, listed in exceptions.items() for name in sorted(built & listed)
                    if (check, name) not in failures)
    if problems:
        raise ValueError("\n".join(problems))
