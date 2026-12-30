"""Host-side Focalized UI menu and list-page models."""

import ctypes
from enum import IntEnum
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
LIST_ROWS = 10
POPUP_ROWS = 8
FOCAL_HINTS = 4
TEXT_BYTES = 192
ROW_KIND_STANDARD = 0
ROW_KIND_CENTERED_CAPTION = 1
ROW_KIND_CHECKBOX_OFF = 2
ROW_KIND_CHECKBOX_ON = 3
ACCENT_BLUE = 0
ACCENT_RED = 1
ACCENT_GREEN = 2
PAGE_KIND_LIST = 0
PAGE_KIND_VALUE_LIST = 1
FOCUS_SCOPE_ROWS = 0
FOCUS_SCOPE_TABS = 1
FOCUS_SCOPE_POPUP = 2
CONTROL_KIND_NONE = 0
CONTROL_KIND_TIME_DIFFERENCE = 1
CONTROL_KIND_DATE_TIME = 2


class MenuActionKind(IntEnum):
    CHOICE = 0
    SUBMENU = 1
    EDITOR = 2
    HANDOFF = 3
    HEADING = 4
    CHECKLIST = 5
    ACTIONS = 6
    BACK = 7
    SLIDER = 8
    COMMAND = 9
    VALUE = 10


class AssetRole(IntEnum):
    NONE = 0
    HOME = 1
    DESTINATION = 2
    SCROLL_UP = 3
    SCROLL_DOWN = 4
    CHEVRON = 5
    BACK = 6
    DATE_TIME = 7
    TIME_DIFFERENCE = 8
    LANGUAGE = 9
    RESET = 10
    SOUND_FLASH = 11
    SOUND_SETUP = 12
    SCREEN_SETUP = 13
    SCENE_POSITION = 14
    AUTOFOCUS_SETTING = 15
    ISO = 16
    IMAGE_SIZE = 17
    IMAGE_QUALITY = 18
    DYNAMIC_RANGE = 19
    FILM_SIMULATION = 20
    TAB_CAMERA_1 = 21
    TAB_CAMERA_2 = 22
    TAB_CAMERA_3 = 23
    TAB_CAMERA_4 = 24
    TAB_CAMERA_5 = 25
    TAB_SETUP_1 = 26
    TAB_SETUP_2 = 27
    TAB_SETUP_3 = 28
    TAB_PLAYBACK_1 = 29
    TAB_PLAYBACK_2 = 30
    TAB_PLAYBACK_3 = 31
    SELF_TIMER = 32
    INTERVAL_TIMER_SHOOTING = 33
    WHITE_BALANCE = 34
    COLOR = 35
    SHARPNESS = 36
    HIGHLIGHT_TONE = 37
    SHADOW_TONE = 38
    FILM_STANDARD = 39
    FILM_VIVID = 40
    FILM_SOFT = 41
    FILM_CLASSIC_CHROME = 42
    FILM_PRO_NEG_HIGH = 43
    FILM_PRO_NEG_STANDARD = 44
    FILM_MONOCHROME = 45
    FILM_MONOCHROME_YELLOW = 46
    FILM_MONOCHROME_RED = 47
    FILM_MONOCHROME_GREEN = 48
    FILM_SEPIA = 49
    FLASH_AUTO = 50
    FLASH_COMMANDER = 51
    FLASH_FORCED = 52
    FOCUS_STANDARD = 53
    FOCUS_SPLIT_IMAGE = 54
    FOCUS_PEAKING_STYLE_1 = 55
    FOCUS_PEAKING_STYLE_2 = 56
    FOCUS_PEAKING_STYLE_3 = 57
    FOCUS_PEAKING_STYLE_4 = 58
    FOCUS_PEAKING_STYLE_5 = 59
    FOCUS_PEAKING_STYLE_6 = 60
    IMAGE_SIZE_LARGE = 61
    IMAGE_SIZE_MEDIUM = 62
    IMAGE_SIZE_SMALL = 63
    FILTER_TOY_CAMERA = 64
    FILTER_MINIATURE = 65
    FILTER_POP_COLOR = 66
    FILTER_HIGH_KEY = 67
    FILTER_LOW_KEY = 68
    FILTER_DYNAMIC_TONE = 69
    FILTER_SOFT_FOCUS = 70
    FILTER_PARTIAL_RED = 71
    FILTER_PARTIAL_ORANGE = 72
    FILTER_PARTIAL_YELLOW = 73
    FILTER_PARTIAL_GREEN = 74
    FILTER_PARTIAL_BLUE = 75
    FILTER_PARTIAL_PURPLE = 76
    WHITE_BALANCE_CUSTOM = 77
    WHITE_BALANCE_COLOR_TEMPERATURE = 78
    WHITE_BALANCE_DAYLIGHT = 79
    WHITE_BALANCE_SHADE = 80
    WHITE_BALANCE_FLUORESCENT_1 = 81
    WHITE_BALANCE_FLUORESCENT_2 = 82
    WHITE_BALANCE_FLUORESCENT_3 = 83
    WHITE_BALANCE_INCANDESCENT = 84
    WHITE_BALANCE_UNDERWATER = 85
    VOLUME_HIGH = 86
    VOLUME_MEDIUM = 87
    VOLUME_LOW = 88
    LANGUAGE_ENGLISH = 89
    LANGUAGE_FRENCH = 90
    LANGUAGE_GERMAN = 91
    LANGUAGE_SPANISH = 92
    LANGUAGE_PORTUGUESE = 93
    LANGUAGE_ITALIAN = 94
    LANGUAGE_DUTCH = 95
    LANGUAGE_RUSSIAN = 96
    LANGUAGE_ARABIC = 97
    LANGUAGE_CHINESE_SIMPLIFIED = 98
    LANGUAGE_CHINESE_TRADITIONAL = 99
    LANGUAGE_KOREAN = 100
    LANGUAGE_JAPANESE = 101
    LANGUAGE_TURKISH = 102
    LANGUAGE_DANISH = 103
    LANGUAGE_NORWEGIAN = 104
    LANGUAGE_SWEDISH = 105
    LANGUAGE_FINNISH = 106
    LANGUAGE_POLISH = 107
    LANGUAGE_HUNGARIAN = 108
    LANGUAGE_CZECH = 109
    LANGUAGE_SLOVAK = 110
    LANGUAGE_UKRAINIAN = 111
    LANGUAGE_LITHUANIAN = 112
    LANGUAGE_GREEK = 113
    LANGUAGE_THAI = 114
    LANGUAGE_PERSIAN = 115
    LANGUAGE_INDONESIAN = 116
    LANGUAGE_ROMANIAN = 117
    LANGUAGE_VIETNAMESE = 118
    LANGUAGE_HEBREW = 119
    LANGUAGE_LATVIAN = 120
    LANGUAGE_BULGARIAN = 121
    LANGUAGE_SERBIAN = 122
    LANGUAGE_KAZAKH = 123
    SCENE_ADVANCED_AUTO = 124
    SCENE_PORTRAIT = 125
    SCENE_PORTRAIT_ENHANCER = 126
    SCENE_LANDSCAPE = 127
    SCENE_SPORT = 128
    SCENE_NIGHT = 129
    SCENE_NIGHT_TRIPOD = 130
    SCENE_FIREWORKS = 131
    SCENE_SUNSET = 132
    SCENE_SNOW = 133
    SCENE_BEACH = 134
    SCENE_UNDERWATER = 135
    SCENE_PARTY = 136
    SCENE_FLOWER = 137
    SCENE_TEXT = 138
    FACE_DETECTION = 139


class Text(ctypes.Structure):
    _fields_ = [("utf8", ctypes.c_char * TEXT_BYTES)]


class RowArtwork(ctypes.Union):
    _fields_ = [("icon_role", ctypes.c_uint32), ("label_role", ctypes.c_uint32)]


class Row(ctypes.Structure):
    _anonymous_ = ("artwork",)
    _fields_ = [("artwork", RowArtwork), ("icon_vector", ctypes.c_uint32),
                ("icon_glyph", ctypes.c_uint32),
                ("label", Text),
                ("value", Text), ("value_vector_role", ctypes.c_uint32),
                ("value_icon_role", ctypes.c_uint32),
                ("value_vector", ctypes.c_uint32),
                ("value_glyph", ctypes.c_uint32),
                ("disabled", ctypes.c_uint8), ("opens", ctypes.c_uint8),
                ("kind", ctypes.c_uint8), ("action_kind", ctypes.c_uint8),
                ("label_width", ctypes.c_uint8), ("label_secondary", ctypes.c_uint8),
                ("custom", ctypes.c_uint8), ("value_differs", ctypes.c_uint8),
                ("value_max_width", ctypes.c_uint16)]


class Hint(ctypes.Structure):
    _fields_ = [("icon_role", ctypes.c_uint32), ("text", Text)]


class ListScrollbar(ctypes.Structure):
    _fields_ = [("length", ctypes.c_uint16),
                ("width_16ths", ctypes.c_uint16),
                ("visible", ctypes.c_uint8),
                ("offset", ctypes.c_uint16)]


class Popup(ctypes.Structure):
    _fields_ = [("open", ctypes.c_uint8),
                ("row_count", ctypes.c_uint8),
                ("cursor", ctypes.c_uint8),
                ("current", ctypes.c_uint8),
                ("scrollable", ctypes.c_uint8),
                ("scrollbar", ListScrollbar),
                ("back_role", ctypes.c_uint32),
                ("rows", Row * POPUP_ROWS),
                ("accent_kind", ctypes.c_uint8)]


class Control(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_int32), ("value", ctypes.c_int32),
                ("minimum", ctypes.c_int32), ("maximum", ctypes.c_int32),
                ("step", ctypes.c_int32), ("field_cursor", ctypes.c_int32),
                ("sign", ctypes.c_int32), ("hours", ctypes.c_int32),
                ("minutes", ctypes.c_int32), ("year", ctypes.c_int32),
                ("month", ctypes.c_int32), ("day", ctypes.c_int32),
                ("hour", ctypes.c_int32), ("minute", ctypes.c_int32),
                ("am_pm", ctypes.c_int32)]


class MenuAction(ctypes.Structure):
    """32-bit fujimod_action header embedded in a native menu row."""
    _fields_ = [("ops", ctypes.c_uint), ("directional", ctypes.c_ubyte)]


class FooterHint(ctypes.Structure):
    """ARM32 mirror of Focal_FooterHint in footer.h."""
    _fields_ = [("glyph_role", ctypes.c_ubyte),
                ("text_resource", ctypes.c_uint), ("text", ctypes.c_uint)]


class MenuTab(ctypes.Structure):
    """ARM32 mirror of Focalized_MenuTab in menu_model.h: rows
    first_row..first_row + row_count - 1 of `node`, the tab's own root."""
    _fields_ = [('node', ctypes.c_uint32), ('title', ctypes.c_uint32),
                ('badge_color', ctypes.c_uint32), ('title_vector', ctypes.c_uint32),
                ('tab_vector', ctypes.c_uint32), ('first_row', ctypes.c_uint16),
                ('row_count', ctypes.c_uint16), ('footer_hints', ctypes.c_uint32),
                ('footer_hint_count', ctypes.c_uint8), ('section_page', ctypes.c_uint8),
                ('section_pages', ctypes.c_uint8), ('accent_kind', ctypes.c_uint8)]


class MenuItem(ctypes.Structure):
    """ARM32 mirror of Focalized_MenuItem in menu_model.h."""
    _fields_ = [("kind", ctypes.c_ubyte), ("disabled", ctypes.c_ubyte),
                ("custom", ctypes.c_ubyte), ("index", ctypes.c_ushort),
                ("label", ctypes.c_uint), ("icon_resource", ctypes.c_uint),
                ("label_text", ctypes.c_uint),
                ("choice", ctypes.c_uint), ("commits_choice", ctypes.c_ubyte),
                ("menu_item", ctypes.c_uint),
                ("menu_action", MenuAction), ("editor", ctypes.c_uint), ("frames", ctypes.c_uint),
                ("stock_parent", ctypes.c_uint), ("stock_node", ctypes.c_uint),
                ("key", ctypes.c_uint),
                ("label_width", ctypes.c_ubyte),
                ("footer_hints", ctypes.c_uint),
                ("footer_hint_count", ctypes.c_ubyte),
                ("value_resource", ctypes.c_uint),
                ("stock_action", MenuAction), ("stock_choice", ctypes.c_uint),
                ("popup_title_resource", ctypes.c_uint),
                ("popup_title_text", ctypes.c_uint),
                ("grid", ctypes.c_uint),
                ("native_parents", ctypes.c_uint),
                ("native_parent_count", ctypes.c_uint), ("declaration", ctypes.c_uint)]


MENU_TABS = 16


class MenuModel(ctypes.Structure):
    """ARM32 mirror of Focalized_MenuModel in menu_model.h: the open menu's tab
    rail and row source; rows are read on demand, never stored."""
    _fields_ = [('source', ctypes.c_uint32), ('root', ctypes.c_uint32),
                ('tabs', MenuTab * MENU_TABS), ('tab_count', ctypes.c_uint16),
                ('has_entry', ctypes.c_uint8), ('entry', MenuItem)]


class ValueList(ctypes.Structure):
    _fields_ = [("open", ctypes.c_uint8),
                ("reserved", ctypes.c_uint8 * 3),
                ("option_keys", ctypes.c_int32 * LIST_ROWS),
                ("current", ctypes.c_uint8), ("control", Control)]


class PageContents(ctypes.Union):
    _fields_ = [("popup", Popup), ("value_list", ValueList)]


class AppSnapshot(ctypes.Structure):
    """The focused row, the open picker and the layer geometry of the menu, as
    the walkthrough tools fill it from the menu observation."""
    _fields_ = [
        ("sequence", ctypes.c_uint32),
        ("tab", ctypes.c_uint8), ("tab_count", ctypes.c_uint8),
        ("depth", ctypes.c_uint8), ("focus", ctypes.c_uint8),
        ("focused", ctypes.c_uint16), ("item_count", ctypes.c_uint16),
        ("first_visible", ctypes.c_uint16), ("visible_count", ctypes.c_uint16),
        ("popup_open", ctypes.c_uint8), ("editor_open", ctypes.c_uint8),
        ("closed", ctypes.c_uint8), ("rail_focused", ctypes.c_uint8),
        ("popup_focused", ctypes.c_uint16), ("popup_count", ctypes.c_uint16),
        ("popup_current", ctypes.c_int16), ("focused_item", ctypes.c_uint16),
        ("popup_left", ctypes.c_float), ("popup_width", ctypes.c_float),
        ("popup_options_top", ctypes.c_float), ("popup_option_pitch", ctypes.c_float),
        ("popup_scroll_offset", ctypes.c_float),
        ("rows_left", ctypes.c_float), ("rows_top", ctypes.c_float),
        ("rows_width", ctypes.c_float), ("rows_height", ctypes.c_float),
        ("rows_scroll_offset", ctypes.c_float), ("row_height", ctypes.c_float),
        ("rows_indicator_top", ctypes.c_float), ("rows_indicator_height", ctypes.c_float),
        ("title_height", ctypes.c_float), ("tab_height", ctypes.c_float), ("guide_height", ctypes.c_float),
        ("title", Text), ("focused_label", Text), ("focused_value", Text),
        ("popup_focused_label", Text),
    ]

    def row_center(self, index=None):
        index = self.focused if index is None else index
        return (round(self.rows_left + self.rows_width / 2),
                round(self.rows_top + (index + .5) * self.row_height - self.rows_scroll_offset))

    def option_center(self, index):
        return (round(self.popup_left + self.popup_width * .75),
                round(self.popup_options_top + (index + .5) * self.popup_option_pitch -
                      self.popup_scroll_offset))

    @staticmethod
    def text(value):
        return bytes(value.utf8).split(b"\0")[0].decode("utf-8", "replace")


class MenuModal(ctypes.Structure):
    """A hosted page's dialog or keyboard as the menu observation presents
    it."""
    _fields_ = [("dialog", ctypes.c_uint8), ("focus", ctypes.c_uint8),
                ("keyboard", ctypes.c_uint8), ("key", ctypes.c_uint8),
                ("title", Text), ("text", Text)]


class PushObservation(ctypes.Structure):
    """Applied layer properties, published by the shared push component."""
    _fields_ = [("sequence", ctypes.c_uint32), ("kind", ctypes.c_uint32),
                ("moving", ctypes.c_uint32), ("progress", ctypes.c_float),
                ("front_x", ctypes.c_float), ("underneath_x", ctypes.c_float),
                ("underneath_y", ctypes.c_float), ("underneath_scale", ctypes.c_float),
                ("scrim", ctypes.c_float)]


class ListPage(ctypes.Structure):
    """ARM32 mirror of Focal_ListPage, including its row and popup padding."""
    _anonymous_ = ("contents",)
    _fields_ = [("node", ctypes.c_uint32), ("title", Text),
                ("badge_glyph", ctypes.c_uint32), ("badge_color", ctypes.c_uint32),
                ("tabs", ctypes.c_uint32 * 16),
                ("tab_count", ctypes.c_uint8),
                ("tab", ctypes.c_uint8),
                ("row_count", ctypes.c_uint8),
                ("cursor", ctypes.c_uint8),
                ("page", ctypes.c_uint8),
                ("pages", ctypes.c_uint8),
                ("rows", Row * LIST_ROWS),
                ("footer_count", ctypes.c_uint8),
                ("footer", Hint * 4),
                ("page_rows", ctypes.c_uint8),
                ("contents", PageContents),
                ("accent_kind", ctypes.c_uint8),
                ("focus_scope", ctypes.c_int32),
                ("page_kind", ctypes.c_uint8),
                ("more_above", ctypes.c_uint8),
                ("more_below", ctypes.c_uint8),
                ("rows_scrollbar", ListScrollbar),
                ("visible_scroll", ctypes.c_uint16)]


def list_page_from_snapshot(snapshot: bytes) -> ListPage:
    """A ListPage from a fixture snapshot, which ends before visible_scroll."""
    size = ListPage.visible_scroll.offset
    if len(snapshot) != size:
        raise ValueError(f"snapshot has {len(snapshot)} bytes, expected {size}")
    return ListPage.from_buffer_copy(
        snapshot + bytes(ctypes.sizeof(ListPage) - size))


def check_layout(elf_symbol_size):
    """Check the pointer-free visible page snapshot size."""
    host_size = ctypes.sizeof(ListPage)
    if host_size != int(elf_symbol_size):
        raise ValueError(
            f"Host ListPage is {host_size} bytes; ELF published_model is "
            f"{int(elf_symbol_size)} bytes")


def _page_text(value):
    return bytes(value).split(b"\0", 1)[0].decode("utf-8")


def page_as_dict(page):
    def scrollbar_data(scrollbar):
        return {"length": int(scrollbar.length),
                "width_16ths": int(scrollbar.width_16ths),
                "visible": int(scrollbar.visible),
                "offset": int(scrollbar.offset)}

    def row_data(row):
        return {"icon_role": int(row.icon_role),
                "label_role": int(row.label_role),
                "icon_glyph": int(row.icon_glyph),
                "icon_vector": int(row.icon_vector),
                "label": _page_text(row.label.utf8),
                "value": _page_text(row.value.utf8),
                "value_vector_role": int(row.value_vector_role),
                "value_icon_role": int(row.value_icon_role),
                "value_vector": int(row.value_vector),
                "disabled": int(row.disabled), "opens": int(row.opens),
                "kind": int(row.kind),
                "action_kind": int(row.action_kind)}

    result = {"node": hex(page.node), "title": _page_text(page.title.utf8),
            "badge_glyph": int(page.badge_glyph),
            "badge_color": int(page.badge_color),
            "tabs": [int(value) for value in page.tabs[:page.tab_count]],
            "tab_count": int(page.tab_count), "tab": int(page.tab),
            "row_count": int(page.row_count), "cursor": int(page.cursor),
            "page": int(page.page), "pages": int(page.pages),
            "rows": [row_data(row) for row in page.rows[:page.row_count]],
            "footer": [{"icon_role": int(hint.icon_role),
                        "text": _page_text(hint.text.utf8)}
                       for hint in page.footer[:page.footer_count]],
            "page_rows": int(page.page_rows),
            "rows_scrollbar": scrollbar_data(page.rows_scrollbar),
            "accent_kind": int(page.accent_kind),
            "focus_scope": int(page.focus_scope),
            "page_kind": int(page.page_kind)}
    if page.page_kind == PAGE_KIND_VALUE_LIST:
        result["value_list"] = {
            "option_keys": [int(value) for value in
                            page.value_list.option_keys[:page.row_count]],
            "current": int(page.value_list.current),
            "control": {name: int(getattr(page.value_list.control, name))
                        for name, _ctype in Control._fields_},
        }
        result["popup"] = {"open": 0, "row_count": 0, "cursor": 0,
                           "current": 0, "scrollable": 0,
                           "scrollbar": {"length": 0, "picked": 0,
                                         "offset": 0,
                                         "visible": 0},
                           "back_role": 0, "accent_kind": 0, "rows": []}
    else:
        result["popup"] = {"open": int(page.popup.open),
                      "row_count": int(page.popup.row_count),
                      "cursor": int(page.popup.cursor), "current": int(page.popup.current),
                      "scrollable": int(page.popup.scrollable),
                      "scrollbar": scrollbar_data(page.popup.scrollbar),
                      "back_role": int(page.popup.back_role),
                      "accent_kind": int(page.popup.accent_kind),
                      "rows": [row_data(row)
                               for row in page.popup.rows[:page.popup.row_count]]}
    return result


def _c_text(raw):
    escaped = "".join(f"\\{value:03o}" for value in bytes(raw).split(b"\0", 1)[0])
    return '{.utf8 = "' + escaped + '"}'


def _c_row(row, *, value_list=False):
    if value_list:
        artwork = f'.label_role = {int(row.label_role)}, '
    else:
        artwork = f'.icon_role = {int(row.icon_role)}, '
    return ('{' + artwork +
            f'.icon_glyph = {int(row.icon_glyph)}, '
            f'.icon_vector = {int(row.icon_vector)}, '
            f'.label = {_c_text(row.label.utf8)}, '
            f'.value = {_c_text(row.value.utf8)}, '
            f'.value_vector_role = {int(row.value_vector_role)}, '
            f'.value_icon_role = {int(row.value_icon_role)}, '
            f'.value_vector = {int(row.value_vector)}, '
            f'.disabled = {int(row.disabled)}, .opens = {int(row.opens)}, '
            f'.kind = {int(row.kind)}, '
            f'.action_kind = {int(row.action_kind)}' + '}')


def host_page_source(page):
    def scrollbar_source(scrollbar):
        return ("{" + f".length = {int(scrollbar.length)}, " +
                f".width_16ths = {int(scrollbar.width_16ths)}, " +
                f".visible = {int(scrollbar.visible)}, " +
                f".offset = {int(scrollbar.offset)}" + "}")

    tabs = ", ".join(str(int(value)) for value in page.tabs)
    value_list = page.page_kind == PAGE_KIND_VALUE_LIST
    rows = ", ".join(_c_row(row, value_list=value_list) for row in page.rows)
    footer = ", ".join("{" + f".icon_role = {int(hint.icon_role)}, "
                        f".text = {_c_text(hint.text.utf8)}" + "}"
                       for hint in page.footer)
    popup_rows = ", ".join(_c_row(row) for row in page.popup.rows)
    popup = ("{" + f".open = {int(page.popup.open)}, "
             f".row_count = {int(page.popup.row_count)}, "
             f".cursor = {int(page.popup.cursor)}, .current = {int(page.popup.current)}, "
             f".scrollable = {int(page.popup.scrollable)}, "
             f".scrollbar = {scrollbar_source(page.popup.scrollbar)}, "
             f".back_role = {int(page.popup.back_role)}, "
             f".accent_kind = {int(page.popup.accent_kind)}, "
             f".rows = {{{popup_rows}}}" + "}")
    value_data = ("{" +
                  ".open = 0, .option_keys = {" + ", ".join(
                      str(int(value)) for value in page.value_list.option_keys) + "}, " +
                  f".current = {int(page.value_list.current)}, " +
                  ".control = {" + ", ".join(
                      f".{name} = {int(getattr(page.value_list.control, name))}"
                      for name, _ctype in Control._fields_) + "}" + "}")
    header = (ROOT / "decomp/mods/lib/focal/components/include/focal_list_page.h").resolve()
    return "\n".join((
        f'#include "{header}"',
        "const struct Focal_ListPage focalized_ui_host_preview_page = {",
        f"  .node = 0x{int(page.node):08x}u, .title = {_c_text(page.title.utf8)},",
        f"  .badge_glyph = {int(page.badge_glyph)}u,",
        f"  .badge_color = 0x{int(page.badge_color):08x}u,",
        f"  .tabs = {{{tabs}}},",
        f"  .tab_count = {int(page.tab_count)}, .tab = {int(page.tab)},",
        f"  .row_count = {int(page.row_count)}, .cursor = {int(page.cursor)},",
        f"  .page = {int(page.page)}, .pages = {int(page.pages)},",
        f"  .rows = {{{rows}}},",
        f"  .footer_count = {int(page.footer_count)}, .footer = {{{footer}}},",
        f"  .page_rows = {int(page.page_rows)},",
        f"  .{'value_list' if value_list else 'popup'} = "
        f"{value_data if value_list else popup},",
        f"  .accent_kind = {int(page.accent_kind)},",
        f"  .focus_scope = {int(page.focus_scope)},",
        f"  .page_kind = {int(page.page_kind)},",
        f"  .rows_scrollbar = {scrollbar_source(page.rows_scrollbar)}",
        "};", ""))
