"""Declared card input and film oracles for the owner guides.

These are actual film documents, loaded by the stock filesystem and the mod's
loader. They never populate guest settings or dynamic menu tables directly.
"""
from tools.walkthroughs.card_json import card_json
from dataclasses import dataclass
import json
from pathlib import Path
from functools import lru_cache
from hashlib import sha256


@dataclass(frozen=True)
class Film:
    slug: str
    label: str
    value: int
    key: int


KNOWN_BUILTINS = (
    Film('provia', 'PROVIA / STANDARD', 0, 0),
    Film('velvia', 'Velvia / VIVID', 3, 3),
    Film('astia', 'ASTIA / SOFT', 1, 1),
    Film('classic_chrome', 'CLASSIC CHROME', 13, 13),
    Film('pro_neg_hi', 'PRO Neg. Hi', 12, 12),
    Film('pro_neg_std', 'PRO Neg. Std', 11, 11),
    Film('monochrome', 'MONOCHROME', 7, 7),
    Film('mono_ye', 'MONOCHROME + Ye FILTER', 9, 9),
    Film('mono_r', 'MONOCHROME + R FILTER', 8, 8),
    Film('mono_g', 'MONOCHROME + G FILTER', 10, 10),
    Film('sepia', 'SEPIA', 5, 5),
    Film('eterna', 'ETERNA/CINEMA', 14, 14),
    Film('classic_neg', 'CLASSIC Neg.', 15, 15),
    Film('bleach_bypass', 'ETERNA BLEACH BYPASS', 16, 16),
    Film('nostalgic_neg', 'NOSTALGIC Neg.', 17, 17),
    Film('reala_ace', 'REALA ACE', 18, 18),
    Film('neutral', 'Neutral', 19, 19),
    Film('acros', 'ACROS', 20, 20),
    Film('acros_ye', 'ACROS+Ye FILTER', 21, 21),
    Film('acros_r', 'ACROS+R FILTER', 22, 22),
    Film('acros_g', 'ACROS+G FILTER', 23, 23),
)
_TARGET_FILMS = Path(__file__).resolve().parents[3] / 'decomp/mods/lib/films/target_films.json'


def target_builtins():
    """KNOWN_BUILTINS the walkthrough target's pickers offer (lib/films
    target_films.json), in catalog(camera).builtins order: guide factories
    make one case per offered film."""
    from tools.walkthroughs.target import firmware_id
    offered = card_json(_TARGET_FILMS.read_text())['targets'].get(firmware_id())
    if offered is None:
        return KNOWN_BUILTINS
    return tuple(film for film in KNOWN_BUILTINS if film.slug.replace('_', '-') in offered)


# Icon-only artwork after the copy sources in film_icon_names: card films and
# the editor may use it for icon=, never as a base.
ICON_ONLY = (
    Film('leica_x', 'LEICA X', -1, -1),
)
CARD_IDS = tuple(range(200, 216))
# Built-in card films (decomp/mods/card-films/builtin): compiled-in documents
# under card IDs, present with no card file. A card file with the same ID
# replaces one. key is filled in by compiled_catalog.
BUILTIN_CARDS = (
    Film('leica_x', 'LEICA X', 213, -1),
)
BUILTIN_CARD_CAPACITY = 2   # lib/film-storage FM_FILM_BUILT_INS
BUILTIN_CARD_IDS = tuple(film.value for film in BUILTIN_CARDS)
_MODS = Path(__file__).resolve().parents[3] / 'decomp/mods'
# The compiled documents by file name (card-films' assets.json).
BUILTIN_DOCUMENTS = {path.name: path.read_bytes() for path in sorted(
    [*_MODS.glob('card-films/builtin/*/FUJIMOD/FILMS/*.JSN')])}


# Unloaded copies of lib-films/picker' generated film_sources and film_icon_names
# (lib/films/generate.py): the image links them only where card films or the
# editor read them.
SOURCES_SECTION = '.x70mod.walkthrough_film_sources'
ICONS_SECTION = '.x70mod.walkthrough_film_icons'
ICON_RECORD_BYTES = 24   # char name[16]; unsigned int picker, q


@dataclass(frozen=True)
class FilmCatalog:
    builtins: tuple[Film, ...]
    films: tuple[Film, ...]      # compiled choice order (native values)
    sources: tuple[Film, ...]
    picker: tuple[Film, ...]     # picker row order: lib-films/picker film_static_order, then card films
    icons: tuple[Film, ...]      # film_icon_names order: the sources, then ICON_ONLY
    editor_sources: tuple[Film, ...] = ()   # FILM EDITOR copy sources: sources, then builtin_cards
    builtin_cards: tuple[Film, ...] = ()    # BUILTIN_CARDS
    loads_cards: bool = True                # the build links the SD card loader (CARD_LOADER)


# What only the loader of lib/films/files calls: absent where FM_FILM_FILES_SD_CARD is 0.
CARD_LOADER = 'FM_FilmRecords_begin'


def compiled_catalog(inventory):
    """Accept the exact known stock, transfer and calibrated catalog.

    Choices and capacities come from the linked UI, not current card contents.
    A changed key, value, source table, icon table or unknown new choice fails
    until its semantic oracle and complete guide are deliberately supplied.
    """
    available={row['name'] for row in inventory.manifest['availability'] if row['available']}
    rows = [row for row in inventory.native_settings.values() if row['mod'] == 'lib-films/picker']
    main, = [row for row in rows if row['name'] == 'film_picker']
    symbols = {symbol['name']:symbol for symbol in inventory.manifest['symbols'] if symbol.get('mod') == 'lib-films/picker'}
    count, remainder = divmod(len(inventory.unloaded_section(SOURCES_SECTION)), 116)
    assert not remainder and count == len(KNOWN_BUILTINS), ('Compiled source array differs: unknown film source count',count)
    # Static rows follow the linked picker-order table, which holds the
    # target's offered films (lib/films target_films.json).
    order = symbols['film_static_order']
    static = [inventory.word(int(order['address'], 0) + 4 * i) for i in range(order['size'] // 4)]
    builtins = tuple(film for film in KNOWN_BUILTINS[:count if 'film-sims' in available else 11]
                     if film.value in static)
    # film_sources and film_icon_names list ETERNA BLEACH directly after
    # ETERNA (lib/films/generate.py eterna_bleach_second); choices keep enum order.
    by_slug = {film.slug: film for film in KNOWN_BUILTINS}
    sources = [film for film in KNOWN_BUILTINS if film.slug != 'bleach_bypass']
    sources.insert(sources.index(by_slug['eterna']) + 1, by_slug['bleach_bypass'])
    sources = tuple(sources)
    first_card_key = 14 + count - 11
    cards = tuple(Film(f'card_{ident}', f'Desert {ident - 199:02}', ident, first_card_key + ident - 200)
                  for ident in CARD_IDS) if 'card-films' in available else ()
    films = builtins + cards
    keys, values = tuple(film.key for film in films), tuple(film.value for film in films)
    assert (main['dynamic_count'],main['dynamic_key_first'],main['dynamic_value_first']) == (0,0,0)
    assert main['static_count'] == 11, ('Unknown compiled stock film source count', main['static_count'])
    assert len(rows) == 7, ('Unknown compiled film UI occurrence', len(rows))
    assert all(tuple(row['keys']) == keys and tuple(row['values']) == values
               and row['capacity'] == len(films)
               for row in rows), 'Compiled film choices differ from the exact known catalog'
    icons = sources + ICON_ONLY
    # The oracle lists film_custom_icons' card-film artwork after the names.
    assert len(inventory.unloaded_section(ICONS_SECTION)) == ICON_RECORD_BYTES * (len(icons) + 1), \
        'Compiled icon array differs from UI choices'
    inline = {row['name']:row['count'] for row in inventory.inline_choices.values() if row['mod'] == 'film-editor'}
    linked = {symbol['name'] for symbol in inventory.manifest['symbols']}
    builtin_cards = tuple(Film(film.slug, film.label, film.value, first_card_key + film.value - 200)
                          for film in BUILTIN_CARDS)
    editor_sources = sources + builtin_cards
    capacity = len(sources) + BUILTIN_CARD_CAPACITY
    expected = dict(film_tone_source=capacity, film_colour_source=capacity,
                    film_chroma_source=capacity, film_luma_source=capacity,
                    film_icon_choice=len(icons)+1) if 'film-editor' in available else {}
    assert inline == expected, 'Compiled inline choices differ from the known catalog'
    loads_cards = CARD_LOADER in linked
    if not loads_cards:
        # Without the SD card loader a card ID shows the build's built-in film.
        names = {film.value: film.label for film in builtin_cards}
        cards = tuple(Film(card.slug, names.get(card.value, card.label), card.value, card.key)
                      for card in cards)
        films = builtins + cards
    # Card films follow the static rows.
    by_value = {film.value: film for film in builtins}
    picker = tuple(by_value[value] for value in static if value in by_value) + cards
    assert sorted(film.value for film in picker) == sorted(film.value for film in films), \
        'Picker order differs from the compiled choices'
    return FilmCatalog(builtins, films, sources, picker, icons, editor_sources, builtin_cards, loads_cards)


def catalog(camera):
    return compiled_catalog(camera.inventory)


def card_document(film):
    """Sixteen distinct, bounded looks using the existing PROVIA source."""
    saturation = 320 + (film.value - 200) * 48
    return dict(name=film.label, author='Film walkthrough fixture', base='provia',
                icon='custom', description=f'Desert saturation {film.value - 199:02}',
                chroma=[saturation, 0, 0, saturation])


CARD_FILES = {f'FUJIMOD/FILMS/{ident}.JSN':
              (json.dumps(card_document(Film(f'card_{ident}', f'Desert {ident - 199:02}', ident, 0)),
                          separators=(',', ':')) + '\n').encode('ascii')
              for ident in CARD_IDS}


def card_film_fixture(required=()):
    """Fill the linked loader's slots, including every film a guide will edit."""
    from tools.walkthroughs.films.observe import film_user_layout
    from tools.walkthroughs.target import linked_menu_manifest

    manifest = linked_menu_manifest()
    capacity = len(CARD_IDS)
    if manifest is not None:
        symbols = manifest['symbols']
        if CARD_LOADER not in symbols:
            capacity = 0
        elif 'film_user_slot_size' in manifest['owner_constants']:
            *_, capacity = film_user_layout(symbols['film_users']['size'], manifest['owner_constants'])
    selected = set(required)
    if not selected <= set(CARD_IDS):
        raise ValueError('Walkthrough requests a film outside the fixture catalog')
    # A smaller loader can still see high-numbered films if the SD card holds
    # fewer low-numbered files. Retain requested files in unsupported builds
    # so the guide can report their absence from the native loader.
    for ident in CARD_IDS:
        if len(selected) >= capacity:
            break
        selected.add(ident)
    ids = tuple(sorted(selected))
    return {f'FUJIMOD/FILMS/{ident}.JSN': CARD_FILES[f'FUJIMOD/FILMS/{ident}.JSN']
            for ident in ids}, ids


# Leave 215 free for the complete SAVE AS NEW and NEW FILM workflows.
EDITOR_FILES = {path: data for path, data in CARD_FILES.items()
                if path != 'FUJIMOD/FILMS/215.JSN'}

@lru_cache(maxsize=1)
def _x30_photo_sizes():
    from tools.bringup.locators.firmware_image import FirmwareImage
    view = FirmwareImage('x30-103')
    # Native eaPixel/eAspect setters store at input_settings +0x54/+0x64.
    # The 28-byte records consumed by 0x0119ca20 carry size, quality,
    # aspect and packed JPEG geometry; normal/fine must agree.
    checked = (
        (0x008ff214, 0x70, 'e25a1db561325c253923ed3d77c38dbead6b9759e1f79d13317e3ccfde80ce6b'),
        (0x008ff524, 0x70, 'e815e2bcf9021d233d8a9bb5d70eb71ae27343403b96fe8d5f56fcd4c5ab0689'),
        (0x013edb00, 24 * 28, 'a3f62ee39c7f9a4f23c7717b4850d75aab17ca37a15240d7d13a9e0652ac3ff4'),
    )
    for address, size, digest in checked:
        if sha256(view.read(address, size)).hexdigest() != digest:
            raise ValueError('X30 stock image-size evidence changed')
    sizes = {}
    for index in range(24):
        size, quality, aspect, _, packed, _, _ = view.words(0x013edb00 + index * 28, 7)
        dimensions = (packed & 0xffff, packed >> 16)
        key = (size, aspect)
        if key in sizes and sizes[key] != dimensions:
            raise ValueError('X30 JPEG qualities disagree on image dimensions')
        sizes[key] = dimensions
    return sizes


# The still each body saves with its fresh settings: L 3:2, or the X30's L 4:3.
_FRESH_PHOTO_SIZES = {
    (4000, 3000): ('x30-103',),
    (4896, 3264): ('x70-110', 'x100s-121', 'x100t-111', 'xe1-271', 'xe2-411', 'xe2s-111', 'xpro1-382',
                   'xt1-552', 'xt10-131'),
    (6000, 4000): ('x100f-212', 'xa3-222', 'xe3-132', 'xh1-215', 'xpro2-511', 'xt2-441', 'xt20-211'),
    (6240, 4160): ('x100v-301', 'xe4-201', 'xh2s-730', 'xm5-130', 'xpro3-200', 'xs10-311', 'xs20-330',
                   'xt3-511', 'xt30-201', 'xt30ii-204', 'xt30iii-110', 'xt4-212'),
    (7728, 5152): ('x100vi-131', 'xe5-112', 'xh2-530', 'xh2-533', 'xt5-431', 'xt5-432', 'xt50-132'),
}
_FRESH_PHOTO_SIZE = {firmware: size for size, bodies in _FRESH_PHOTO_SIZES.items() for firmware in bodies}


def fresh_photo_dimensions(firmware):
    """The still a body takes with its fresh settings."""
    try:
        return _FRESH_PHOTO_SIZE[firmware]
    except KeyError:
        raise ValueError(f'The fresh photo size of {firmware} is not known') from None


def selected_photo_dimensions(camera):
    """Independent stock-setting oracle, never inferred from the saved JPEG."""
    if camera.catalog.firmware_id == 'x30-103':
        settings = camera.symbols['ui_input_settings']
        size, aspect = camera.word(settings + 0x54), camera.word(settings + 0x64)
        try:
            return _x30_photo_sizes()[size, aspect]
        except KeyError:
            raise ValueError(f'Unchecked X30 image size/aspect: {size}/{aspect}') from None
    return fresh_photo_dimensions(camera.catalog.firmware_id)
