"""Unsanitized host recipes for Focalized UI fixtures and previews."""

from collections.abc import Iterable, Sequence
from pathlib import Path
import sys

from tools.ctest.ninja import HostGeneratedSource, HostGenerator, HostHeader, HostLink, HostObject


COMMON_FLAGS = (
    "-std=c99", "-O1", "-Wall", "-Wextra", "-Werror",
    "-Wno-missing-braces", "-Wno-missing-field-initializers",
    "-Wno-unused-parameter", "-Wno-unused-variable", "-Wno-sign-compare",
    "-ffunction-sections", "-fdata-sections", "-fPIC",
)
PREVIEW_FLAGS = ("-std=c99", "-O2", "-w", "-ffunction-sections", "-fdata-sections", "-fPIC",
                 "-DFOCAL_LAYER_GL_IMAGES=16")
DEAD_STRIP = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"

_Source = Path | HostGeneratedSource
_Include = Path | HostHeader | HostGenerator


def clay_include_dirs(root: Path) -> tuple[Path, ...]:
    """Return the include path for clay.h, the pinned Clay fork's header."""
    return (root / "decomp/mods/lib/clay/include",)


def common_include_dirs(root: Path, *, with_settings: bool = True) -> tuple[Path, ...]:
    """Ordered paths for the Focalized UI preview and native checks."""
    from decomp.mods.lib.settings.host_inputs import request as settings_generated

    mods = root / "decomp/mods"
    mod = mods / "focalized-ui"
    libraries = mods / "lib"
    return (
        *clay_include_dirs(root),
        mod,
        mod / "tests/host-api",
        mods / "include",
        *((settings_generated(),) if with_settings else ()),
        *(libraries / name for name in (
            "bindings/include", "resources/include", "settings/include", "json/include",
            "glyphs/include", "vectors/include", "icons", "icons/include", "focal/ui/include", "focal/row-window/include",
            "focal-host/include", "focal/components/include",
            "focal/fluid-kit/include", "focal/layer-layout/include",
            "focal/banners/include", "osd-capture/include",
            "focal/layer/include", "focal/motion/include", "focal/gl-renderer/include", "focal/display-list/include",
            "focal/effects/include", "focal/geometry/include", "focal/software-renderer/include",
            "gl/include", "gpu/include", "screen/include", "rect/include", "gl-display/include", "spare-memory/include", "memory/include", "lifetime/include",
            "log/include", "critical-sections/include", "event/include", "picture-pixels/include",
            "menu-driver/include", "elapsed/include", "menu/include", "menu-kind/include", "actions/include",
        )),
        # x70_lifetime.h names the stock task and boot declarations.
        root / "decomp/app",
    )


def _check_object(source: Path, includes: tuple[_Include, ...]) -> HostObject:
    return HostObject(source, COMMON_FLAGS, includes)


def host_check(name: str, sources: Sequence[Path], *,
               includes: Sequence[_Include], link_flags: tuple[str, ...] = ()) -> HostLink:
    """Declare an unsanitized executable using the shared native check flags."""
    include_paths = tuple(includes)
    return HostLink(name, tuple(_check_object(source, include_paths) for source in sources),
                    link_flags)


def _resolve_source(source: _Source) -> _Source:
    return source.resolve() if isinstance(source, Path) else source


def preview_library(sources: Sequence[_Source], function: str, *, shim: Path,
                    clay_source: Path, layout_sources: Iterable[_Source],
                    library_sources: Iterable[_Source], includes: Sequence[_Include],
                    dynamic_root: bool = False, private_library_sources: bool = False) -> HostLink:
    """Declare the preview library without compiling or generating files."""
    requested = tuple(map(_resolve_source, sources))
    if not requested and not dynamic_root:
        raise ValueError("At least one C source is required")
    include_paths = tuple(includes)
    clay_source = clay_source.resolve()
    shared = {*map(_resolve_source, layout_sources), clay_source}
    objects = [HostObject(source, COMMON_FLAGS if source in shared else PREVIEW_FLAGS,
                          include_paths, optional_warnings=source in shared) for source in requested]
    root_flag = "-DPREVIEW_DYNAMIC_ROOT" if dynamic_root else f"-DPREVIEW_ROOT={function}"
    objects.append(HostObject(shim.resolve(), (*PREVIEW_FLAGS, root_flag),
                              include_paths, optional_warnings=False))
    selected = set(requested)
    # Compile the pinned Clay implementation cheaply unless explicitly selected.
    if clay_source not in selected:
        objects.append(HostObject(clay_source, (*COMMON_FLAGS, "-O0"), include_paths))
    library_flags = (*PREVIEW_FLAGS, "-fvisibility=hidden") if private_library_sources else PREVIEW_FLAGS
    objects.extend(HostObject(source, library_flags, include_paths, optional_warnings=False)
                   for source in map(_resolve_source, library_sources) if source not in selected)
    return HostLink("focalized-preview", tuple(objects), (DEAD_STRIP,))


def artwork_library(root: Path) -> HostLink:
    """The vector artwork library loaded by the key and picker checks."""
    source = root / "decomp/mods/lib/vectors/artwork.c"
    return HostLink("focalized-artwork", (
        _check_object(source, ()),))


def contacts_check(root: Path) -> HostLink:
    """The native check of the touch contact lifecycle."""
    input = root / "decomp/mods/lib/input"
    sources = (input / "contacts.c", input / "tests/contacts_check.c")
    return host_check("touch-contacts", sources,
                      includes=(input / "include",))
