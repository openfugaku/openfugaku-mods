"""Host-buildable Focalized UI sources derived from the mod source manifest."""
import importlib
import json

host_asset_source = importlib.import_module('decomp.mods.focalized-ui.tests.asset_generation').host_asset_source
from pathlib import Path


MOD = Path(__file__).resolve().parents[1]

# These files need target-only firmware headers, ARM layout assertions, or
# linker sections, so host layout checks compile the rest of the mod sources.
TARGET_ONLY_SOURCES = frozenset({
    "alerts_x70_110.c",
    "artwork_x70_110.c",
    "confirmation_x70_110.c",
    "direct_actions_x70_110.c",
    "badge_x70_110.c",
    "editor_date_time_x70_110.c",
    "editor_interval_x70_110.c",
    "editor_instax_x70_110.c",
    "rows_x70_110.c",
    "focalized_main.c",
    "fn_setting_x70_110.c",
    "input_profile_x70_110.c",
    "live_picker_x70_110.c",
    "menu_artwork_x70_110.c",
    "menu_structure_x70_110.c",
    "menu_writes_x70_110.c",
    "menu_style.c",
    "menu_quick_edit_x70_110.c",
    "page_modal_x70_110.c",
    "perf_gpu_x70_110.c",
    "presentation_clock_x70_110.c",
    "session.c",
    "session_close.c",
    "session_handoff.c",
    "session_handover.c",
    "session_input.c",
    "session_lifecycle.c",
    "session_publication.c",
    "session_root_x70_110.c",
    "session_stock_opening.c",
    "session_teardown.c",
    "session_x70_110.c",
    "telemetry_renderer.c",
    "telemetry_x70_110.c",
    "root.c",
    "runtime_app.c",
    "q_menu_ui.c",
    "q_assignment_ui.c",
    "q_menu_x70_110.c",
    "q_value.c",
    "setting_change.c",
})

LAYOUT_SOURCE_NAMES = frozenset({
    "footer_x70_110.c",
})


def components_sources():
    """Every lib/focal/components source, from its library manifest."""
    components = MOD.parent / "lib/focal/components"
    names = json.loads((components / "lib.json").read_text(encoding="utf-8"))["sources"]
    return tuple(components / name for name in names)


def toolkit_sources():
    """Every lib/focal/ui source, from its library manifest, and its row window."""
    toolkit = MOD.parent / "lib/focal/ui"
    names = json.loads((toolkit / "lib.json").read_text(encoding="utf-8"))["sources"]
    return (*(toolkit / name for name in names), MOD.parent / "lib/focal/row-window/row_window.c")


def focalized_ui_host_sources(*, layout_only=False, with_assets=True):
    """Return host-buildable mod sources, optionally limited to page layout."""
    metadata = json.loads((MOD / "mod.json").read_text(encoding="utf-8"))
    if "sources" in metadata:
        names = metadata["sources"]
    else:
        names = sorted(path.name for path in MOD.iterdir()
                       if path.suffix in {".c", ".S"})

    sources = [host_asset_source()] if with_assets else []
    for name in names:
        path = MOD / name
        if path.suffix != ".c" or name in TARGET_ONLY_SOURCES:
            continue
        if layout_only and not (name.startswith("component_") or
                                name in LAYOUT_SOURCE_NAMES):
            continue
        if not path.is_file():
            raise FileNotFoundError(path)
        sources.append(path)
    sources.extend(components_sources())
    if layout_only:
        toolkit = MOD.parent / "lib/focal/ui"
        sources.extend((toolkit / "asset_collector.c", toolkit / "layout_text.c"))
    # Toolkit and batch sources shared by the host screen checks.
    if not layout_only:
        sources.extend(toolkit_sources())
        sources.append(MOD.parent / "lib/focal/layer/layer_tree.c")
        sources.append(MOD.parent / "lib/rect/rect.c")
        sources.append(MOD.parent / "lib/focal/gl-renderer/batch.c")
        sources.append(MOD.parent / "lib/focal/geometry/corner_raster.c")
        sources.append(MOD.parent / "lib/focal/geometry/corner_analytic.c")
        sources.append(MOD.parent / "lib/focal/geometry/rim_mask.generated.c")
        sources.append(MOD.parent / "lib/glyphs/wants.c")
        sources.append(MOD / "tests/host_log.c")
    sources.append(MOD / "tests/host_badge_stub.c")
    return tuple(sources)
