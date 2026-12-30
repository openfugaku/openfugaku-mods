"""The stock facts of the XP5 menu catalog, read from each selected body's stock image and symbol
table.

The catalog reads stock's menu nodes in place: the registry answers a menu's root node by number,
a node lists {key, child} rows up to the row-end key and holds one record of twelve 8-byte fields
a row. The checks here hold the target fields to that layout as the image has it: the three menus
are roots whose rows are tabs, a tab's records all carry the tab's title in the title field and a
text in the value field, a setting's node carries its choices' value pictures and labels, and
stock's own row reader calls the availability routine, and the routines that compose a row's text
are the UI library's and read the settings of the node the row opens. What the routines answer at run time is
shown by the probe's emulator run, not here. A body
that selects the part adds its row to BODIES."""

import csv
import json
import struct

import pytest

from decomp.tools import mod
from tools.bringup.locators.firmware_image import FirmwareImage
from tools import stock_facts

# Firmware: the stock symbols of the registry routine, the registry and stock's row reader.
BODIES = {
    "xe5-112": {
        "lookup": "menu_registry_lookup",
        "registry": "menu_registry",
        "row_reader": "menu_node_row_descriptor_get",
        # The unit that holds stock's UI library.
        "ui_library": "stream-01b002bc",
    },
}
ROW_END = 0x7FFFFFFE
RECORD_BYTES = 0x60
ARTWORK = 0xFF000000


class Body:
    def __init__(self, firmware):
        self.firmware = firmware
        self.names = BODIES[firmware]
        self.target = json.loads((mod.MODS / f"targets/{firmware}.json").read_text())
        self.image = FirmwareImage(firmware)

    def field(self, name):
        value = self.target[name]
        return int(value, 0) if isinstance(value, str) else value

    def symbol(self, name):
        with stock_facts.ledger_file(self.firmware, 'symbols.tsv').open(newline="") as rows:
            for row in csv.reader(rows, delimiter="\t"):
                if len(row) > 2 and row[2] == name:
                    return int(row[0], 0), int(row[1], 0)
        raise KeyError(name)

    def unpack(self, layout, address):
        return struct.unpack(layout, self.image.read(address, struct.calcsize(layout)))

    def menu(self, number):
        """The node the registry holds under `number`: {int number; node *} rows up to a null node."""
        address, end = self.symbol(self.names["registry"])
        while address < end:
            found, node = self.unpack("<i4xQ", address)
            if not node:
                break
            if found == number:
                return node
            address += 16
        raise KeyError(number)

    def node(self, address):
        index, kind, setting = self.unpack("<3i", address)
        parent, children, records = self.unpack("<3Q", address + 0x18)
        rows = []
        while children:
            key, child = self.unpack("<i4xQ", children + 16 * len(rows))
            if key == ROW_END:
                break
            rows.append((key, child))
            assert len(rows) < 256
        return {"index": index, "setting": setting, "parent": parent, "rows": rows, "records": records}

    def record(self, node, row, field):
        return self.unpack("<Q", node["records"] + RECORD_BYTES * row + 8 * self.field(field))[0]

    def is_text(self, value):
        return 0 < value <= self.field("uilib_text_last")


@pytest.fixture(scope="module", params=[pytest.param(name, marks=pytest.mark.firmware(name)) for name in BODIES])
def body(request):
    return Body(request.param)


def test_the_lookup_is_stocks_registry_routine(body):
    assert body.field("stock_menu_registry_lookup") == body.symbol(body.names["lookup"])[0]


def test_the_three_menus_are_roots_whose_rows_are_tabs(body):
    roots = [body.menu(body.field(f"stock_menu_root_{name}")) for name in ("still", "movie", "playback")]
    assert len(set(roots)) == 3
    for address in roots:
        root = body.node(address)
        assert root["parent"] == 0 and root["rows"]
        assert root["setting"] == body.field("stock_setting_menu_page_setting")
        for _, child in root["rows"]:
            assert body.node(child)["parent"] == address
        first = body.node(root["rows"][0][1])
        assert body.is_text(body.record(first, 0, "stock_menu_record_title"))
    still = body.node(roots[0])
    assert body.node(still["rows"][0][1])["index"] == body.field("stock_setting_menu_page")


def test_a_tabs_records_hold_its_title_and_each_rows_label(body):
    """Every record of a tab repeats the tab's title in the title field, which holds only if the
    records are RECORD_BYTES apart, and names its row in the value field."""
    still = body.node(body.menu(body.field("stock_menu_root_still")))
    tab = body.node(still["rows"][0][1])
    title = body.record(tab, 0, "stock_menu_record_title")
    assert len(tab["rows"]) > 8
    for row in range(len(tab["rows"])):
        assert body.record(tab, row, "stock_menu_record_title") == title
        assert body.is_text(body.record(tab, row, "stock_menu_record_value"))
    labels = {body.record(tab, row, "stock_menu_record_value") for row in range(len(tab["rows"]))}
    assert len(labels) == len(tab["rows"])


def test_a_settings_node_holds_its_choices(body):
    """FILM SIMULATION, the setting the X-E5 settings part already names: the tab's row with its
    key opens the node of that setting, whose rows carry a picture in the value field and a text
    in the label and help fields; a row without either opens a node that does."""
    still = body.node(body.menu(body.field("stock_menu_root_still")))
    tab = body.node(still["rows"][0][1])
    child = dict(tab["rows"])[body.field("setting_film_simulation_row")]
    film = body.node(child)
    assert film["setting"] == body.field("setting_film_simulation") and film["parent"] == still["rows"][0][1]
    named = groups = 0
    for row, (_, inner) in enumerate(film["rows"]):
        value = body.record(film, row, "stock_menu_record_value")
        if value:
            assert value >> 32 == 0 and value & ARTWORK == ARTWORK
            assert body.is_text(body.record(film, row, "stock_menu_record_label"))
            assert body.is_text(body.record(film, row, "stock_menu_record_help"))
            named += 1
        else:
            assert not body.record(film, row, "stock_menu_record_label")
            group = body.node(inner)
            assert group["rows"] and body.record(group, 0, "stock_menu_record_value") & ARTWORK == ARTWORK
            groups += 1
    assert named > 8 and groups


def test_stocks_row_reader_calls_the_availability_routine(body):
    start, end = body.symbol(body.names["row_reader"])
    assert body.field("stock_setting_row") == start
    target = f"#{body.field('stock_menu_availability'):#x}"
    calls = [instruction for instruction in body.image.instructions(start, end - start)
             if instruction.mnemonic == "bl" and instruction.op_str == target]
    assert len(calls) == 3


def test_the_tabs_name_every_menus_tabs_by_key(body):
    """STOCK_MENU_TABS pairs each tab row's key with what the tab is (enum FM_StockMenuTab, 1..11):
    every row of the three menus has its key in it, every key in it is a menu's row, a key names
    one tab, the movie menu's MOVIE tab has a key of its own and the same identity as the still
    menu's, and the tabs every menu shares (SET UP, NETWORK/USB) have the same key in each. A tab
    lists at most rows_per_page (+0x0c) rows a screen: 8 on each tab."""
    pairs = [int(value, 0) for value in body.field("stock_menu_tabs")]
    tabs = dict(zip(pairs[0::2], pairs[1::2]))
    assert len(tabs) * 2 == len(pairs) and set(tabs.values()) == set(range(1, 12))
    keys = {}
    for name in ("still", "movie", "playback"):
        address = body.menu(body.field(f"stock_menu_root_{name}"))
        keys[name] = [key for key, _ in body.node(address)["rows"]]
        for _, child in body.node(address)["rows"]:
            assert body.unpack("<i", child + 0x0C)[0] == 8
    assert set(tabs) == {key for row in keys.values() for key in row}
    shared = set(keys["still"]) & set(keys["movie"]) & set(keys["playback"])
    assert {tabs[key] for key in shared} == {8, 9}
    assert [tabs[key] for key in keys["still"]] == [1, 2, 3, 4, 5, 8, 9, 10]
    assert [tabs[key] for key in keys["playback"]] == [11, 8, 9]
    assert sorted(tabs[key] for key in keys["movie"]) == [1, 2, 5, 6, 7, 8, 9, 10]


class Composer:
    """A routine of the UI library that composes a row's text."""

    def __init__(self, body, field):
        self.address = body.field(field)
        image = FirmwareImage(body.firmware, unit=body.names["ui_library"])
        self.text = []
        for instruction in image.instructions(self.address, 0x100):
            self.text.append(f"{instruction.mnemonic} {instruction.op_str}")
            if instruction.mnemonic == "ret":
                break

    def numbers(self, mnemonic):
        return {int(text.rsplit("#", 1)[1], 0) for text in self.text
                if text.startswith(f"{mnemonic} w0, #")}

    def calls(self):
        return [text for text in self.text if text.startswith("bl ")]


def rows_below(body, address):
    """The child nodes of a node; a list longer than the catalog reads has none here."""
    try:
        return [child for _, child in body.node(address)["rows"] if child]
    except AssertionError:
        return []


def settings_below(body, address):
    seen, stack = set(), [address]
    while stack:
        address = stack.pop()
        seen.add(body.unpack("<3i", address)[2])
        stack.extend(rows_below(body, address))
    return seen


def node_of(body, root, setting):
    """The node of `setting` below the menu `root`."""
    stack, seen = [body.menu(body.field(root))], set()
    while stack:
        address = stack.pop()
        if address in seen:
            continue
        seen.add(address)
        if body.unpack("<3i", address)[2] == setting:
            return address
        stack.extend(rows_below(body, address))
    raise KeyError(setting)


def test_the_tone_routine_takes_the_still_or_the_movie_setting(body):
    """It opens a frame, compares its argument with the two settings and joins four texts: it
    is entered with the setting and answers for no other number."""
    routine = Composer(body, "stock_menu_text_tone_curve")
    still, movie = body.field("setting_tone_curve"), body.field("setting_tone_curve_movie")
    assert routine.text[0].startswith("stp x29, x30, [sp, #-")
    assert routine.numbers("cmp") == {still, movie}
    assert node_of(body, "stock_menu_root_still", still)
    assert node_of(body, "stock_menu_root_movie", movie)
    assert len(routine.calls()) >= 5 and len(set(routine.calls())) == 4


def test_each_monochromatic_routine_reads_the_two_settings_of_its_node(body):
    """The still and the movie routine have one shape: each asks for two settings, which are the
    settings of the two lists below the node the row opens, and ends in the same formatter."""
    shapes = []
    for field, setting, root in (
            ("stock_menu_text_monochromatic_color", "setting_monochromatic_color", "stock_menu_root_still"),
            ("stock_menu_text_monochromatic_color_movie", "setting_monochromatic_color_movie",
             "stock_menu_root_movie")):
        routine = Composer(body, field)
        assert routine.text[0].startswith("stp x29, x30, [sp, #-")
        read = routine.numbers("mov")
        below = settings_below(body, node_of(body, root, body.field(setting))) - {body.field(setting)}
        assert len(read) == 2 and read == below
        shapes.append((len(routine.text), routine.calls()))
    assert shapes[0] == shapes[1] and len(shapes[0][1]) == 5


def record_mode_choices(body):
    """Every place where stock loads its record mode word, compares it with the movie value and
    then picks one of two numbers by that compare (`mov a, #m; mov b, #s; csel a, a, b, eq`):
    {(the number for movies, the number for stills)}, and the count of all the compares."""
    word, movie = body.field("stock_record_mode"), body.field("stock_record_mode_movie")
    pairs, compares = set(), 0
    for register in range(31):
        compare = struct.pack("<I", 0x7100001F | movie << 10 | register << 5)
        for address in body.image.patterns(compare):
            text = [f"{i.mnemonic} {i.op_str}" for i in body.image.instructions(address - 8, 32)]
            if (not text[0].startswith("adrp x") or not text[0].endswith(f"#{word & ~0xFFF:#x}")
                    or not text[1].startswith("ldr w") or not text[1].endswith(f"#{word & 0xFFF:#x}]")):
                continue
            compares += 1
            moves = [line for line in text[3:5] if line.startswith("mov w")]
            if len(moves) == 2 and text[5].startswith("csel ") and text[5].endswith(", eq"):
                pairs.add(tuple(int(line.rsplit("#", 1)[1], 0) for line in moves))
    return pairs, compares


def test_the_record_mode_word_tells_movies_from_stills(body):
    """Stock compares the record mode word with the movie value in hundreds of places, and where it
    picks a setting by that compare it takes the movie menu's SELF-TIMER on equal and the still
    menu's otherwise: the value means "the camera records movies", and the movie menu belongs to
    the mode then (FM_StockMenu_modeRoot)."""
    pairs, compares = record_mode_choices(body)
    assert compares > 100
    movie_setting, still_setting = 0xAD6, 0x9AF
    assert (movie_setting, still_setting) in pairs
    assert node_of(body, "stock_menu_root_movie", movie_setting)
    assert node_of(body, "stock_menu_root_still", still_setting)
    assert movie_setting not in settings_below(body, body.menu(body.field("stock_menu_root_still")))
    assert still_setting not in settings_below(body, body.menu(body.field("stock_menu_root_movie")))


def choice_names(body):
    """{setting: {key: name}} for every page of choices below the three menus, a choice's name being
    what the catalog takes for it: the first text of the label, value and help fields, else the
    artwork of the value field."""
    found, stack, seen = {}, [body.menu(body.field(f"stock_menu_root_{name}"))
                              for name in ("still", "movie", "playback")], set()
    while stack:
        address = stack.pop()
        if address in seen:
            continue
        seen.add(address)
        try:
            node = body.node(address)
        except AssertionError:
            continue
        if node["records"]:
            for row, (key, _) in enumerate(node["rows"]):
                fields = [body.record(node, row, f"stock_menu_record_{field}") for field in ("label", "value", "help")]
                name = next((value for value in fields if body.is_text(value)), 0)
                if not name and fields[1] >> 32 == 0 and fields[1] & ARTWORK == ARTWORK:
                    name = fields[1]
                if name:
                    found.setdefault(node["setting"], {})[key] = name
        stack.extend(child for _, child in node["rows"] if child)
    return found


def row_labels(body):
    """The names of the rows of every page below the three menus: the label field, or the value field
    where the label field is empty (a tab's rows)."""
    found, stack, seen = set(), [body.menu(body.field(f"stock_menu_root_{name}"))
                                 for name in ("still", "movie", "playback")], set()
    while stack:
        address = stack.pop()
        if address in seen:
            continue
        seen.add(address)
        try:
            node = body.node(address)
        except AssertionError:
            continue
        if node["records"]:
            for row in range(len(node["rows"])):
                # A tab's rows are named by the value field, a page's by the label field.
                label = body.record(node, row, "stock_menu_record_label")
                found.add(label or body.record(node, row, "stock_menu_record_value"))
        stack.extend(child for _, child in node["rows"] if child)
    return found


# Stock's names, of choices that share a list with a name in pictures, that stock writes in words
# (CLASSIC CHROME, the volumes' "OFF" beside a speaker): the catalog's words are not needed for
# them. Read from the probe's emulator run.
NAMED_IN_WORDS = {
    0x2D9, 0x2DA, 0x2DF, 0x2E0, 0x541, 0xB52, 0xBC8, 0xCDE, 0x119B,
    # The same films in FILM SIMULATION BKT's three lists.
    0x465, 0x466, 0x467, 0x468, 0x469, 0x46A, 0x46B, 0x46C, 0xB54, 0xBCC, 0xCDF, 0x119C,
}


def test_the_words_name_choices_and_every_choice_of_their_settings(body):
    """STOCK_MENU_WORDS: pairs of a stock name (a text number or an artwork) and the number of the
    catalog's own words for it, which names a row or choice stock writes with pictures of its font
    (a film's logo, a volume level). Every name in it is a row's or a choice's name in the image, none twice,
    each with words the catalog has; and every choice of a setting that takes words for any choice
    has the catalog's words or stock's own, so no choice of such a list is left without a name."""
    pairs = body.field("stock_menu_words")
    pairs = [int(value, 0) for value in pairs]
    names, numbers = pairs[0::2], pairs[1::2]
    assert len(pairs) % 2 == 0 and len(set(names)) == len(names)
    words = (mod.MODS / "lib/stock-menu/xp5/provider.c").read_text()
    for number in numbers:
        assert f"    [{number}] = \"" in words
    found = choice_names(body)
    rows = row_labels(body)
    used = {name for keys in found.values() for name in keys.values()} | rows
    assert set(names) <= used
    pages = body.field("stock_setting_menu_page_setting")
    # A row's name stock also lists as a choice of a function button's list (PRE-SHOT) names that
    # choice the same way; the list's other choices are stock's words.
    choices_only = set(names) - rows
    for setting, keys in found.items():
        # A page's rows (setting `pages`) are names of their own, not choices of one setting.
        if setting != pages and set(keys.values()) & choices_only:
            for key, name in keys.items():
                assert name in names or name in NAMED_IN_WORDS, (hex(setting), hex(key))


def test_the_picture_words_name_pictures_stocks_texts_use(body):
    """STOCK_MENU_PICTURE_WORDS: pairs of a picture of stock's font (a code point of the private use
    area) and the number of the catalog's words for the letters it stands for, each picture once,
    each number one the catalog has."""
    pairs = [int(value, 0) for value in body.field("stock_menu_picture_words")]
    pictures, numbers = pairs[0::2], pairs[1::2]
    assert len(pairs) % 2 == 0 and len(set(pictures)) == len(pictures)
    assert all(0xE000 <= picture <= 0xF8FF for picture in pictures)
    words = (mod.MODS / "lib/stock-menu/xp5/provider.c").read_text()
    for number in numbers:
        assert f"    [{number}] = \"" in words


def test_a_sliders_choices_are_named_by_short_strings_of_stocks_own(body):
    """A choice whose label field is neither a text number nor an artwork holds the address of a
    short string of stock's own ("+5", "10"): every such field of a page of choices lies inside
    STOCK_MENU_STRINGS..._END, at a string of one to seven printable characters and its null, and
    the sliders the catalog names this way are among them (LCD BRIGHTNESS: "-5" to "+5")."""
    first, end = body.field("stock_menu_strings"), body.field("stock_menu_strings_end")
    stack, seen, strings = [body.menu(body.field(f"stock_menu_root_{name}"))
                            for name in ("still", "movie", "playback")], set(), {}
    while stack:
        address = stack.pop()
        if address in seen:
            continue
        seen.add(address)
        try:
            node = body.node(address)
        except AssertionError:
            continue
        if node["records"] and node["parent"] and body.node(node["parent"])["parent"]:
            for row, (key, _) in enumerate(node["rows"]):
                label = body.record(node, row, "stock_menu_record_label")
                if label and not body.is_text(label) and label >> 32 == 0 and label & ARTWORK != ARTWORK:
                    assert first <= label and label + 8 <= end, hex(label)
                    text = body.image.read(label, 8).split(b"\0")[0]
                    assert 0 < len(text) < 8 and all(32 <= c < 127 for c in text), (hex(label), text)
                    strings.setdefault(node["setting"], {})[key] = text.decode()
        stack.extend(child for _, child in node["rows"] if child)
    lcd_brightness = 0x148
    assert sorted(strings[lcd_brightness].values()) == sorted(f"{n:+d}" if n else "0" for n in range(-5, 6))
    assert len(strings) > 10


def test_stocks_menu_shows_isos_auto_profile_for_an_automatic_key(body):
    """Stock's routine that picks a list's selected key (`menu_rebuild_selected_key`) has a case
    for ISO: it maps the live word to a key, asks STOCK_MENU_ISO_AUTO(0, key), and if that answers
    "automatic" takes STOCK_MENU_ISO_AUTO_KEY(the record mode word) instead; otherwise it takes
    STOCK_SETTING_VALUE_GET(ISO). The catalog's rowChoice does the same. STOCK_MENU_ISO_AUTO
    answers automatic for keys 1 to 7, and the AUTO profile routine falls back to AUTO1's key."""
    start, end = body.symbol("menu_rebuild_selected_key")
    iso, auto, auto_key = body.field("setting_iso"), body.field("stock_menu_iso_auto"), body.field(
        "stock_menu_iso_auto_key")
    word = body.field("stock_record_mode")
    text = [(i.address, f"{i.mnemonic} {i.op_str}") for i in body.image.instructions(start, end - start)]
    at = next(n for n, (_, line) in enumerate(text) if line == f"bl #{auto:#x}")
    case = [line for _, line in text[at - 8:at + 6]]
    # The live word mapped by way 3, then the question, then the AUTO profile by the record mode.
    assert case[:2] == ["mov w3, #0", "mov w2, #3"] and case[4] == f"mov w0, #{iso:#x}"
    assert case[6:9] == ["mov w1, w0", "mov w0, #0", f"bl #{auto:#x}"] and case[9].startswith("cbz w0, ")
    assert case[10] == f"adrp x0, #{word & ~0xFFF:#x}" and case[11] == f"ldr w0, [x0, #{word & 0xFFF:#x}]"
    assert case[12] == f"bl #{auto_key:#x}"
    otherwise = int(case[9].split("#")[1], 0)
    tail = [f"{i.mnemonic} {i.op_str}" for i in body.image.instructions(otherwise, 8)]
    assert tail == [f"mov w0, #{iso:#x}", f"bl #{body.field('stock_setting_value_get'):#x}"]
    automatic = [f"{i.mnemonic} {i.op_str}" for i in body.image.instructions(auto, 16)]
    assert automatic[:4] == ["cbz w1, #%#x" % (auto + 0x14), "sub w1, w1, #1", "cmp w1, #6", "cset w0, ls"]
    profile = [f"{i.mnemonic} {i.op_str}" for i in body.image.instructions(auto_key, 0x48)]
    assert "mov w0, #0x25" in profile and f"mov w0, #{iso:#x}" in profile


# Stock's routines around its remembered menu position (xe5-112): the routine that stores where
# the menu is left, the one that loads the position into the cursor's per-page rows when the
# menu opens, and the open by number that calls the loader.
POSITION_ROUTINES = {"xe5-112": {"save": (0x2FF6CE0, 0x2FF6E34), "load": (0x2FF6F90, 0x2FF70B0),
                                 "open": 0x2FF70B0}}


def setting_calls(body, start, end):
    """(the constant moved into w0 within four instructions before, callee) for each bl."""
    text = [(i.mnemonic, i.op_str) for i in body.image.instructions(start, end - start)]
    calls = []
    for at, (mnemonic, operands) in enumerate(text):
        if mnemonic == "bl":
            moved = [o for m, o in reversed(text[max(0, at - 4):at]) if m == "mov" and o.startswith("w0, #")]
            calls.append((int(moved[0].split("#")[1], 0) if moved else None, int(operands[1:], 0)))
    return calls


def test_stock_remembers_its_menu_position_in_seven_settings(body):
    """STOCK_MENU_POSITION are the settings stock keeps its menu's position in: stock's save
    routine (STOCK_MENU_POSITION_SAVE) stores every one of them by STOCK_MENU_POSITION_STORE, the loader reads every one by
    STOCK_MENU_POSITION_GET, both ask STOCK_MENU_POSITION_PAGE for a key's page and the save
    routine compares its answer with STOCK_MENU_POSITION_PAGE_NONE; the open by number loads."""
    routines = POSITION_ROUTINES[body.firmware]
    assert body.field("stock_menu_position_save") == routines["save"][0]
    settings = [int(value, 0) for value in body.target["stock_menu_position"]]
    get, store = body.field("stock_menu_position_get"), body.field("stock_menu_position_store")
    page, none = body.field("stock_menu_position_page"), body.field("stock_menu_position_page_none")
    assert settings == list(range(0xCEA, 0xCF1))
    save, load = setting_calls(body, *routines["save"]), setting_calls(body, *routines["load"])
    assert {(setting, store) for setting in settings} <= set(save)
    assert {(setting, get) for setting in settings} <= set(load)
    assert any(callee == page for _, callee in save) and any(callee == page for _, callee in load)
    start, end = routines["save"]
    text = [f"{i.mnemonic} {i.op_str}" for i in body.image.instructions(start, end - start)]
    assert any(line == f"bl #{page:#x}" and text[at + 1] == f"cmp w0, #{none:#x}" for at, line in enumerate(text))
    opener = [call for span in body.image.function_ranges(routines["open"]) for call in setting_calls(body, *span)]
    assert any(callee == routines["load"][0] for _, callee in opener)


def test_grain_effects_row_shows_off_or_one_of_four_artworks(body):
    """GRAIN EFFECT's page holds the roughness and the size setting; the roughness choice of the
    off key is labeled with the off text; and stock's UI library holds the widget templates its
    IMAGE QUALITY page writes beside the row, one 0x68 bytes after another: the four artworks for
    roughness 0 and 1 with size 0 and 1, then the off text (the library holds that run more than
    once, as its other pages that show the row do)."""
    roughness, size = body.field("setting_grain_roughness"), body.field("setting_grain_size")
    off_key, off, art = (body.field(name) for name in (
        "stock_menu_grain_off_key", "stock_menu_grain_off", "stock_menu_grain_artwork"))
    nodes = [body.node(node_of(body, "stock_menu_root_still", setting)) for setting in (roughness, size)]
    assert nodes[0]["parent"] == nodes[1]["parent"]
    page = body.node(nodes[0]["parent"])
    assert {body.unpack("<3i", child)[2] for _, child in page["rows"]} == {roughness, size}
    keys = [key for key, _ in nodes[0]["rows"]]
    assert keys == [0, 1, off_key] and [key for key, _ in nodes[1]["rows"]] == [0, 1]
    assert body.record(nodes[0], keys.index(off_key), "stock_menu_record_label") == off
    image = FirmwareImage(body.firmware, unit=body.names["ui_library"])
    found = []
    for base, data in image.regions:
        at = data.find(struct.pack("<I", art))
        while at >= 0:
            if at + 4 * 0x68 + 4 <= len(data):
                words = [struct.unpack_from("<I", data, at + 0x68 * n)[0] for n in range(5)]
                if words == [art, art + 1, art + 2, art + 3, off]:
                    found.append(base + at)
            at = data.find(struct.pack("<I", art), at + 1)
    assert found
