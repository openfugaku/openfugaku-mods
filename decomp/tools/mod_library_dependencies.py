"""Library selection shared by build backends and layer analysis."""

from dataclasses import dataclass, field
import json
from pathlib import PurePosixPath
import re

from decomp.tools import strict_json


class SelectionError(ValueError):
    """A manifest has an invalid dependency selection."""


class MissingSelection(SelectionError):
    """A manifest requires an implementation missing for the selected platform."""


SECTION_KEYS = {"xpp": ("xpp",), "xp4": ("xp4", "xpp"), "xp5": ("aarch64",)}


def section_for_target(meta, generation, target_name, *, override_keys=None):
    """Select a family block and merge its firmware override without reading files."""
    keys = SECTION_KEYS.get(generation, ())
    section = next((meta[key] for key in keys if meta.get(key) is not None), {})
    if not isinstance(section, dict):
        raise SelectionError("family section must be an object")
    if generation in ("xpp", "xp4"):
        overrides = meta.get(keys[0] + "_targets", {})
        if not isinstance(overrides, dict):
            raise SelectionError(keys[0] + "_targets must be an object")
        for name, override in overrides.items():
            if not isinstance(override, dict):
                raise SelectionError(f'{keys[0]}_targets {name} must be an object')
            if override_keys is not None:
                unknown = sorted(set(override) - set(override_keys))
                if unknown:
                    raise SelectionError(f'unknown "{keys[0]}_targets" {name} keys ' + ', '.join(unknown))
        section = {**section, **overrides.get(target_name, {})}
    return section


def selection(meta, key, selected, *, required=True, allow_empty=False):
    """Validate one selection map and return the selected dependency names."""
    mapping = meta.get(key)
    if mapping is None:
        return []
    label = "SoC" if key == "soc_libs" else "target"
    if not isinstance(mapping, dict) or (not mapping and not allow_empty):
        raise SelectionError(f"{key} must be a nonempty {label}-to-library map")
    for name, names in mapping.items():
        if not isinstance(name, str) or not name:
            raise SelectionError(f"{key} contains an invalid {label} ID")
        if (not isinstance(names, list) or any(not isinstance(n, str) or not n for n in names)
                or len(set(names)) != len(names)):
            raise SelectionError(f"{key}[{name!r}] must be a list of unique library names")
    if required and selected not in mapping:
        raise MissingSelection(f"no {label}-selected libraries for {selected}")
    return list(mapping.get(selected, ()))


def dependencies(meta, *, generation, target_name, library=True, base_libs=None, family_sections=True):
    """Selected dependencies in build order for a checked generation and firmware.

    An interface's top-level SoC map selects its implementation. Legacy A7
    family dependencies replace top-level platform selection; a section's own
    target implementations precede its ordinary dependencies.

    `family_sections` is false for a builder that does not read family
    sections (the arm32 and aarch64 builder, which is handed `base_libs`
    already chosen for its architecture). It then applies the top-level
    target and SoC maps on every generation, so a library with no entry for
    the target's processor is refused there instead of linking without one.
    """
    interface = meta.get("layer") == "interface"
    section = section_for_target(meta, generation, target_name) if family_sections and not interface else {}
    base = list(meta.get("libs", ()) if base_libs is None else base_libs)
    result = list(section.get("libs", base))
    a7 = family_sections and generation in ("xpp", "xp4")
    if a7 and not interface:
        # A7 mod entrypoints merge family/firmware libs only. Selection maps
        # participate in library resolution, never in selecting a mod's roots.
        if not library or not target_name:
            return result
        if section.get("target_libs") is not None:
            chosen = selection(section, "target_libs", target_name, allow_empty=True)
            return chosen + [name for name in result if name not in chosen]
        if "libs" not in section:
            chosen = selection(meta, "target_libs", target_name, allow_empty=True)
            return result + [name for name in chosen if name not in result]
        return result
    if target_name:
        result += selection(meta, "target_libs", target_name, required=library)
    result += selection(meta, "soc_libs", generation)
    return list(dict.fromkeys(result))



def wired_libraries(meta, wiring, name, *, generation, target_name):
    """The dependencies a body's wiring profile lists for library `name`, or None.

    A library whose "wired_socs" names the body's processor takes its
    implementations only from the profile, so a body whose profile has no
    entry for it is refused instead of linking the bare shared part.
    """
    socs = meta.get("wired_socs")
    if socs is not None and (not isinstance(socs, list) or not socs
                             or any(not isinstance(soc, str) or not soc for soc in socs)
                             or len(set(socs)) != len(socs)):
        raise SelectionError("wired_socs must be a nonempty list of unique SoC IDs")
    wired = wiring.libs.get(name)
    if wired is None and generation in (socs or ()):
        raise MissingSelection(f"no wired libraries for {target_name}")
    return wired


def check_provider(meta, providers, target_name):
    """Refuse an interface whose shared sources call its platform part ("requires_provider") on a body that selects none.

    A mod that only answers such an interface's event never calls it, so the
    diagnostic link drops the library unseen and cannot report what is missing.
    """
    if meta.get("requires_provider") and target_name and not providers:
        raise MissingSelection(f"no platform part is selected for {target_name}")


def wiring_path(mods, target):
    """The library wiring profile referenced by a checked build target, if any."""
    profile = target.get("library_wiring")
    if profile is None:
        return None
    if not isinstance(profile, str) or not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", profile):
        raise SelectionError("library_wiring must name one target wiring profile")
    return mods / "targets" / "wiring" / f"{profile}.json"


@dataclass(frozen=True)
class LibraryWiring:
    libs: dict[str, list[str]]
    sources: dict[str, list[str]]
    # Per library, the compiled sources this body links as data text (an
    # executable data region; see mod_sd_card_a7.data_text_sources).
    data_text_sources: dict[str, list[str]] = field(default_factory=dict)


LIBRARY_NAME = re.compile(r"[a-z0-9]+(?:[-/][a-z0-9]+)*")


def _source_name(name):
    path = PurePosixPath(name)
    return (not path.is_absolute() and ".." not in path.parts
            and path.as_posix() == name and path.suffix in (".c", ".S"))


def read_wiring(path, *, boot_events=True):
    """Without startup delivery a profile can narrow the regular service graph.

    Validate both branches even if this caller uses only one. Layer checks
    and asset discovery see the full dependency set by default.
    """
    data = strict_json.load(path) if path is not None else {}
    alternate = data.pop("without_boot_events", {}) if isinstance(data, dict) else {}
    full = _checked_wiring(path, data)
    reduced = _checked_wiring(path, alternate)
    for owner, deps in reduced.libs.items():
        if owner not in full.libs or not set(deps) <= set(full.libs[owner]):
            raise SelectionError(f"{path}: without_boot_events can only narrow the dependencies of {owner}")
    if boot_events:
        return full
    return LibraryWiring(full.libs | reduced.libs, full.sources | reduced.sources,
                         full.data_text_sources | reduced.data_text_sources)


def _checked_wiring(path, data):
    if not isinstance(data, dict) or set(data) - {"libs", "sources", "data_text_sources"}:
        raise SelectionError(f"{path}: library wiring supports only libs, sources and data_text_sources")
    for key, valid in (("libs", LIBRARY_NAME.fullmatch), ("sources", _source_name),
                       ("data_text_sources", _source_name)):
        entries = data.get(key, {})
        if not isinstance(entries, dict) or any(
            not LIBRARY_NAME.fullmatch(name) or not isinstance(parts, list)
            or any(not isinstance(part, str) or not valid(part) for part in parts)
            or len(parts) != len(set(parts))
            for name, parts in entries.items()
        ):
            raise SelectionError(f"{path}: library wiring {key} must map library names to ordered, unique lists")
    return LibraryWiring(data.get("libs", {}), data.get("sources", {}), data.get("data_text_sources", {}))


def wiring_for_target(mods, target_name):
    """Load a checked build target's wiring when the target has a profile."""
    if not target_name:
        return read_wiring(None)
    directory = mods / "targets"
    target_file = directory / f"{target_name}.json"
    if target_file.is_file():
        return read_wiring(wiring_path(mods, json.loads(target_file.read_text())))
    selectors = (directory / target_name).glob(f"device-*/{target_name}.json")
    profiles = {wiring_path(mods, json.loads(path.read_text())) for path in selectors}
    if len(profiles) > 1:
        raise SelectionError(f"{target_name}: device selectors must share their library wiring profile")
    return read_wiring(next(iter(profiles), None))
