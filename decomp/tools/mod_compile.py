"""Plan ARM32 mod compilation without building or discovering generated inputs."""
from __future__ import annotations

from dataclasses import dataclass, replace
import os
from pathlib import Path
from typing import Mapping, Sequence

from decomp.tools import mod_thumb
from decomp.tools.mod_package import HeaderAccess


@dataclass(frozen=True)
class HeaderInputs:
    """A generated include root and the members Ninja must build first."""

    directory: Path
    headers: tuple[Path, ...] = ()

    def __post_init__(self):
        for header in self.headers:
            _relative_to(header, self.directory)


@dataclass(frozen=True)
class GeneratedInputs:
    """One asset output directory, with sources in the order they link."""

    directory: Path
    sources: tuple[Path, ...] = ()
    headers: tuple[Path, ...] = ()

    def __post_init__(self):
        for source in self.sources:
            _relative_to(source, self.directory)
            if source.suffix not in (".c", ".S"):
                raise ValueError(f"not an ARM32 source: {source}")
        for header in self.headers:
            _relative_to(header, self.directory)


@dataclass(frozen=True)
class Arm32Profile:
    compiler: str
    flags: tuple[str, ...]
    mode_flags: tuple[str, ...]
    mode: str | None
    menu_item_count: int


@dataclass(frozen=True)
class CompileItem:
    name: str
    directory: Path
    sources: tuple[Path, ...]
    flags: tuple[str, ...] = ()
    libraries: tuple[str, ...] = ()
    generated_source_directory: Path | None = None
    headers: HeaderAccess = HeaderAccess(legacy=True, stock=True)
    public_headers: bool = False
    private_includes: tuple[Path, ...] = ()
    # The owner's C compiles as Thumb-2, except sources mod_thumb keeps ARM.
    thumb: bool = False


@dataclass(frozen=True)
class CompileRoots:
    include: Path
    app: Path
    mod_include: Path
    target_header: Path


@dataclass(frozen=True)
class CompileJob:
    item: CompileItem
    source: Path
    canonical: Path
    aliases: tuple[tuple[str, Path], ...]
    argv: tuple[str, ...]
    input_directories: tuple[Path, ...]
    generated_headers: tuple[Path, ...]

    @property
    def object_path(self):
        return Path("obj") / (str(self.canonical.relative_to("src")) + ".o")


def _relative_to(path: Path, directory: Path) -> Path:
    relative = path.relative_to(directory)
    if not directory.is_absolute() or relative == Path() or ".." in relative.parts:
        raise ValueError(f"generated input must be inside its output directory: {path}")
    return relative


def _canonical_source(owner: str, relative: Path) -> Path:
    alias = Path(os.path.normpath(Path("src") / owner / relative))
    if alias == Path("src") or not alias.is_relative_to("src"):
        raise ValueError(f"{owner}: source escapes the staged source root: {relative}")
    return alias


def arm32_jobs(
    items: Sequence[CompileItem],
    profile: Arm32Profile,
    roots: CompileRoots,
    library_includes: Mapping[str, Path],
    *,
    generated: Mapping[str, GeneratedInputs] | None = None,
    library_generated_source_dirs: Mapping[str, Path] | None = None,
    public_generated: frozenset[str] = frozenset(),
    api: HeaderInputs | None = None,
) -> list[CompileJob]:
    """Return one job per staged source, retaining link and include order.

    Each caller supplies effective mode sources and flags. A source shared
    by nested libraries is compiled once under its first owner, with all
    logical source aliases retained for availability attribution.
    A library's generated headers are private to it unless it is named in
    public_generated; legacy components see every listed library's.
    """
    generated = generated or {}
    library_generated_source_dirs = library_generated_source_dirs or {}
    jobs = {}
    for item in items:
        own = generated.get(item.name)
        item_root = _canonical_source(item.name, Path())
        includes = [item_root, *item.private_includes]
        physical_includes = [item.directory, *item.private_includes]
        if item.public_headers:
            includes.append(item_root / "include")
            physical_includes.append(item.directory / "include")
        prerequisites = []
        fallback_includes = []
        if item.generated_source_directory is not None:
            fallback_includes.append(item.generated_source_directory)
        if item.headers.legacy:
            fallback_includes.extend(library_generated_source_dirs[name]
                                     for name in item.libraries if name in library_generated_source_dirs)
        fallback_includes = list(dict.fromkeys(fallback_includes))
        for directory in fallback_includes:
            if not directory.is_absolute() or not directory.is_dir():
                raise ValueError(f"checked generated source directory is unavailable: {directory}")
        physical_includes.extend(fallback_includes)
        for name in item.libraries:
            include = library_includes[name]
            includes.append(include)
            physical_includes.append(include)
            if ((item.headers.generated or name == item.name or name in public_generated)
                    and (bundle := generated.get(name))):
                includes.append(bundle.directory)
                prerequisites.extend(bundle.headers)
        if own is not None:
            includes.append(item_root / "gen")
            prerequisites.extend(own.headers)
        if item.headers.stock:
            includes.extend((roots.include, roots.app, roots.mod_include))
            if api is not None:
                includes.append(api.directory)
                prerequisites.extend(api.headers)
            includes.append(roots.target_header.parent)
        elif item.headers.legacy or item.headers.hooks:
            includes.append(roots.mod_include)
        checked_generated = item.generated_source_directory
        checked_sources = list(item.sources)
        if own is not None and checked_generated is not None:
            checked_generated = checked_generated.resolve()
            expected = {source.name for source in checked_sources
                        if source.parent.resolve() == checked_generated}
            available = {}
            for source in own.sources:
                if source.name in available:
                    raise ValueError(f"generated source basename is ambiguous: {source.name}")
                available[source.name] = source
            missing = expected - set(available)
            if missing:
                raise ValueError("generated bundle omits checked source(s): " + ", ".join(sorted(missing)))
            checked_sources = [source for source in checked_sources
                               if source.parent.resolve() != checked_generated]
        sources = [(source, source.relative_to(item.directory), False) for source in checked_sources]
        if own is not None:
            sources.extend((source, Path("gen") / _relative_to(source, own.directory), True)
                           for source in own.sources)
        for source, relative, is_generated in sources:
            canonical = _canonical_source(item.name, relative)
            if previous := jobs.get(canonical):
                if source.resolve() != previous.source.resolve():
                    raise ValueError(f"staged source path aliases different files: {canonical}")
                if (item.name, relative) not in previous.aliases:
                    jobs[canonical] = replace(previous, aliases=(*previous.aliases, (item.name, relative)))
                continue
            argv = [
                profile.compiler, *profile.flags, *item.flags,
                *("-I" + str(include) for include in includes),
                *(arg for directory in fallback_includes for arg in ("-idirafter", str(directory))),
            ]
            if item.headers.stock:
                argv.extend(("-include", str(roots.target_header)))
            if item.name == "lib-menu" or item.name.startswith("lib-menu/"):
                argv.append(f"-DX70_MENU_DECLARED_ITEMS={profile.menu_item_count}")
            argv.extend(profile.mode_flags)
            if item.thumb and mod_thumb.thumb_source(
                    source, generated=is_generated, branches=mod_thumb.assembly_branches(item.sources)):
                argv.extend(mod_thumb.THUMB_FLAGS)
            if profile.mode:
                argv.append(f"-DX70MOD_MODE_{profile.mode.upper()}")
            argv.extend(("-iquote", str(source.resolve().parent)))
            if is_generated:
                # A generated source finds the owner's own headers, and
                # their relative includes, where they are checked in.
                argv.extend(("-iquote", str(item.directory.resolve())))
            argv.extend(("-c", str(canonical)))
            directories = physical_includes if is_generated else [*physical_includes, source.parent]
            jobs[canonical] = CompileJob(item, source, canonical, ((item.name, relative),), tuple(argv),
                                         tuple(dict.fromkeys(directories)),
                                         tuple(dict.fromkeys(prerequisites)))
    return list(jobs.values())
