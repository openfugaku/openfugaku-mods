"""Both X-Processor 5 bodies with a completed-frame False Color, the X-E5 1.12 and the GFX100RF 1.14,
link the one preview in lib/completed-frame-preview/xp5, and each gives it its own values as target
fields. No body keeps a preview of its own (false-color-gfx is gone, false-color/xe5-112 too)."""

from __future__ import annotations

import re

from decomp.tools import mod, strict_json

SHARED = "lib-completed-frame-preview/xp5"

# The GFX100RF's values are those of main's false-color-gfx before the move (preview.c, hooks.S):
# four 1600 x 900 live buffers at pitch 3200, pool lock 0x77, the picture load at
# display_frame_commit+0x2d2c, shooting UI mode 3, the UI task entry at TCB+0x178, and
# entry 8 of the level 1 table as the cacheable alias of the source.
GFX100RF = {
    "movie_preview_lcd_selector": 0x2D2C,
    "movie_preview_translation_root_cell": 0xEEE98,
    "movie_preview_source_base": 0x18599000,
    "movie_preview_source_stride": 0x3A9800,
    "movie_preview_source_count": 4,
    "movie_preview_pool_lock": 0x77,
    "movie_preview_frame_bytes": 1600 * 900 * 2,
    "movie_preview_width": 1600,
    "movie_preview_height": 900,
    "movie_preview_pitch": 3200,
    "movie_preview_shooting_ui_mode": 3,
    "movie_preview_ui_task_entry_offset": 0x178,
    "movie_preview_cacheable_alias": 8,
}

# The X-E5's are those of its port before the move (false-color/xe5-112/preview.c): three live
# buffers, pool lock 0x7b, 480 rows of 2048 bytes, and its menu and record-state words.
XE5 = {
    "movie_preview_lcd_selector": 0x2E08,
    "movie_preview_translation_root_cell": 0xEEE98,
    "movie_preview_source_base": 0x16708000,
    "movie_preview_source_stride": 0x180000,
    "movie_preview_source_count": 3,
    "movie_preview_pool_lock": 0x7B,
    "movie_preview_frame_bytes": 480 * 2048,
    "movie_preview_menu_active": 0x029E5D98,
    "movie_preview_record_state": 0x02A829BC,
}


def libraries(target_name: str) -> tuple[dict[str, dict], dict]:
    target = strict_json.load(mod.MODS / "targets" / f"{target_name}.json")
    target.setdefault("name", target_name)
    order = mod.resolve_libs(
        [mod.load_mod("false-color")], target=target, compiler_runtime=None, architecture="aarch64")
    return {lib["name"]: lib for lib in order}, target


def preview_fields(target_name: str) -> dict[str, int]:
    libs, target = libraries(target_name)
    assert SHARED in libs, f"{target_name}: false-color does not link {SHARED}"
    return {name: int(value) for name, value in mod._target_field_values(libs[SHARED], target).items()}


def test_the_gfx100rf_selects_the_shared_preview_with_its_own_values() -> None:
    assert preview_fields("gfx100rf-114") == GFX100RF


def test_the_xe5_selects_the_shared_preview_with_its_own_values() -> None:
    assert preview_fields("xe5-112") == XE5


def test_only_a_body_that_names_an_alias_gets_the_cacheable_alias() -> None:
    assert "movie_preview_cacheable_alias" in preview_fields("gfx100rf-114")
    assert "movie_preview_cacheable_alias" not in preview_fields("xe5-112")


def test_no_body_keeps_a_preview_of_its_own() -> None:
    assert not (mod.MODS / "false-color-gfx").exists()
    assert not (mod.MODS / "false-color" / "xe5-112").exists()
    for target_name in ("xe5-112", "gfx100rf-114"):
        libs, _ = libraries(target_name)
        own = [source for lib in libs.values() for source in lib["sources"]
               if str(source).endswith("preview.c")]
        assert not own, f"{target_name} links a preview of its own: {own}"


def test_the_preview_changes_the_loaders_stop_word_only_by_atomic_read_modify_write() -> None:
    """The loader stores 1 into FM_FramePreview_stop_requested from outside. A separate load and
    store of the same word in the drain or the retreat would lose a store landing between them
    (tests/stop_word_check.c shows it), so frames.c reads the word only to test it and changes it
    only through stop_word.h."""
    source = (mod.MODS / "lib" / "completed-frame-preview" / "xp5" / "frames.c").read_text()
    stores = re.findall(r"RELEASE\(\s*FM_FramePreview_stop_requested\b|FM_FramePreview_stop_requested\s*[|&^+-]?=(?!=)",
                        source)
    assert not stores, f"frames.c stores the stop word directly: {stores}"
    changes = re.findall(r"FM_FramePreviewXp5_stop(?:Raise|Lower)\(&FM_FramePreview_stop_requested", source)
    assert len(changes) == 3, "the drain's raise and lower and the retreat's raise"
