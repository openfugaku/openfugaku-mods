"""Translation catalogs for declared action and menu text.

decomp/mods/locales/README.md describes the format and the workflow. In short:

- The build reads every FM_ACTION and FM_MENU declaration (fm_declarations)
  and `source_catalog` turns their English text into a source catalog, one
  entry per translatable string, keyed by where the string is declared:

      <owner>/<action>.label           an action's label
      <owner>/<action>.short_label     its compact label
      <owner>/<action>.choice.<name>   one fixed choice's caption
      <owner>/<node path>.label        a page, group, info row or link's own label

  The owner is the declaring mod or library, as fm_declarations names it,
  without a body-specific directory (`lib-quick-start/x70-110` keys as
  `lib-quick-start`), so every body shares one translation. A
  choice is keyed by its saved name (its caption when it has none), which
  saved settings already rely on, so a caption edit keeps its translations.
  Text without letters, such as "+1", is left out.
- A catalog is Weblate's WebExtension JSON: {key: {"message": text,
  "description": context}}, keys sorted, one file per locale under
  decomp/mods/locales/messages/.
- `language_locales` maps a firmware's UI language setting values to locales
  through the stock language names its first-start catalog records and
  decomp/mods/locales/languages.json.

- `language_pack` turns the catalogs into the build's language pack: per
  locale, each action's label, short label and fixed choice captions, and
  each declared node's label, and per UI language setting value the locale
  it shows. A text with no translation is left out and shows in English.
  `pack_data_header` writes it as fm_text_pack_data.h, which only the
  sd-boot-v2-runtime locales run-once extension includes, so the pack reaches the camera
  in the SD card's extension pack; the resident image holds only the reader
  (lib/actions fm_text_pack.c) and the planned memory for the pack's copy
  (sd-boot-v2-runtime locales.c), so a new locale adds no code to it. A build
  without catalogs, or whose firmware has no first-start catalog, has no
  pack.
- FM_Text_language gives the camera's UI language setting value plus one, as
  the body's action provider defines it, and `target_languages` maps each
  value to its locale.
"""
import argparse
import json
from pathlib import Path
import re
import struct
import sys

from decomp.mods.lib.actions.fm_declarations import _literal as _declared_literal

ROOT = Path(__file__).resolve().parents[4]
LOCALES = ROOT / 'decomp/mods/locales'
LANGUAGES = LOCALES / 'languages.json'
MESSAGES = LOCALES / 'messages'
SOURCE_FILE = 'fm_i18n_source.json'
# struct FM_Text holds its text in char utf8[48], terminator included.
TEXT_BYTES = 47
FIELDS = {'message', 'description'}
# The header that carries the language pack to the sd-boot-v2-runtime locales extension;
# lib/actions/include/fm_text_pack.h describes the layout.
PACK_DATA_FILE = 'fm_text_pack_data.h'
# The run-once extension that carries the pack (lib/extension/DESIGN.md
# "Run-once extensions"); only the bodies its block's "targets" name load it.
PACK_EXTENSION = 'locales'
MODS = ROOT / 'decomp/mods'

# Runtime text (README.md, "Runtime text"): an English literal a mod marks
# with FM_N or FM_T where it builds text while the camera runs.
RUNTIME_MARK = re.compile(r'\bFM_[NT]\(\s*"((?:[^"\\\n]|\\.)*)"\s*\)')
RUNTIME_ESCAPES = {'n': '\n', 't': '\t', '"': '"', '\\': '\\', "'": "'", '?': '?'}
# A manifest's "translated_text" names JSON files of longer runtime text.
TEXT_MANIFESTS = ('*/mod.json', 'lib/*/lib.json')


class CatalogError(ValueError):
    """A catalog, or the declarations it is built from, that the build refuses."""


def _component(owner):
    """The key's owner: a library's own name, without the firmware or
    processor directory (`lib-quick-start/x70-110`) a body's variant of it is
    declared in, so every body shares one translation."""
    return owner.split('/', 1)[0]


def _owner(node):
    while node is not None and not node.owner:
        node = node.parent
    if node is None:
        raise CatalogError('menu node has no declaring tree owner')
    return _component(node.owner)


def _literal(text):
    return _declared_literal(text) if text else None


def _add(entries, key, message, description, where):
    # Numbers and signs ("+1", "-0.5") read the same in every language.
    if not message or not any(character.isalpha() for character in message):
        return
    entry = dict(message=message)
    if description:
        entry['description'] = description
    if key in entries and entries[key] != entry:
        raise CatalogError(f'{where}: {key} is declared twice with different text')
    entries[key] = entry


def _action_base(action):
    return f'{_component(action.owner)}/{action.name}'


def _choice_keys(action):
    """The key of each fixed choice's caption, in choice order."""
    base = _action_base(action)
    names = action.names if len(action.names) == len(action.captions) else ()
    keys, seen = [], set()
    for index, caption in enumerate(action.captions):
        name = (names[index] if names else None) or caption
        if name in seen:
            raise CatalogError(f'{action.where}: action {action.name} has two choices named {name!r}')
        seen.add(name)
        keys.append(f'{base}.choice.{name}')
    return keys


def _node_key(node):
    return f'{_owner(node)}/{node.path}.label'


def _unescape(literal, where):
    def one(match):
        if match.group(1) not in RUNTIME_ESCAPES:
            raise CatalogError(f'{where}: runtime text uses an escape the catalogs do not read: '
                               f'\\{match.group(1)}')
        return RUNTIME_ESCAPES[match.group(1)]
    return re.sub(r'\\(.)', one, literal)


def _source_owner(path):
    """The component that owns a source under decomp/mods, as keys name it."""
    parts = path.relative_to(MODS).parts
    if parts[0] == 'lib':
        return 'lib-' + parts[1]
    manifest = MODS / parts[0] / 'mod.json'
    return json.loads(manifest.read_text()).get('name', parts[0]) if manifest.is_file() else parts[0]


def _marked_sources(declarations):
    """The C sources and headers under decomp/mods the build reads, without tests."""
    for path in sorted({Path(path).resolve() for path in declarations.inputs}):
        if (path.suffix in ('.c', '.h') and path.is_relative_to(MODS)
                and 'tests' not in path.relative_to(MODS).parts and path.is_file()):
            yield path


def text_files(mods=None):
    """[(owner, prefix, path, field)] for every manifest's "translated_text":
    {prefix: {"file": JSON file beside the manifest, "field": the object in it
    that maps names to a text or a list of lines}}."""
    mods = Path(mods) if mods is not None else MODS
    found = []
    for pattern in TEXT_MANIFESTS:
        for manifest in sorted(mods.glob(pattern)):
            meta = json.loads(manifest.read_text())
            for prefix, block in sorted(meta.get('translated_text', {}).items()):
                owner = ('lib-' + manifest.parent.name if manifest.name == 'lib.json'
                         else meta.get('name', manifest.parent.name))
                found.append((owner, prefix, manifest.parent / block['file'], block['field']))
    return found


def runtime_entries(declarations, mods=None):
    """{key: English} for runtime text: `<owner>/text.<English>` for each
    literal a source marks with FM_N or FM_T, and `<owner>/<prefix>.<name>`
    for each text a manifest's "translated_text" names, its lines joined by
    newlines."""
    entries = {}
    for path in _marked_sources(declarations):
        owner = _source_owner(path)
        text = path.read_text(encoding='utf-8', errors='replace')
        for match in RUNTIME_MARK.finditer(text):
            where = f'{path.relative_to(MODS).as_posix()}:{text.count(chr(10), 0, match.start()) + 1}'
            english = _unescape(match.group(1), where)
            if any(character.isalpha() for character in english):
                entries[f'{owner}/text.{english}'] = english
    for owner, prefix, path, field in text_files(mods):
        for name, text in json.loads(path.read_text())[field].items():
            entries[f'{owner}/{prefix}.{name}'] = '\n'.join(text) if isinstance(text, list) else text
    return entries


def text_inputs(mods=None):
    """The files text_files reads, which the generator depends on."""
    mods = Path(mods) if mods is not None else MODS
    manifests = [path for pattern in TEXT_MANIFESTS for path in mods.glob(pattern)
                 if 'translated_text' in json.loads(path.read_text())]
    return sorted({*manifests, *(path for _, _, path, _ in text_files(mods))})


def source_catalog(declarations):
    """{key: {"message", "description"}} for the declarations' English text
    and the runtime text their sources mark."""
    entries = {}
    for key, english in runtime_entries(declarations).items():
        _add(entries, key, english, 'Text a mod shows while the camera runs.', key)
    for action in declarations.actions:
        base = _action_base(action)
        _add(entries, f'{base}.label', _literal(action.label), action.description, action.where)
        _add(entries, f'{base}.short_label', _literal(action.short_label),
             f'A compact form of {_literal(action.label) or action.name}.', action.where)
        for index, (key, caption) in enumerate(zip(_choice_keys(action), action.captions)):
            description = (action.choice_descriptions[index]
                           if index < len(action.choice_descriptions) else None)
            _add(entries, key, caption, description, action.where)
    for node in declarations.nodes:
        label = _literal(node.label)
        if label:
            _add(entries, _node_key(node), label, None, node.where)
    return dict(sorted(entries.items()))


def locale_catalogs(directory=None):
    """{locale: {key: message}} from the catalogs the build compiles in, in
    locale order. Raises CatalogError for a catalog the check would refuse,
    and without the directory: a build would drop every translation unseen."""
    directory = Path(directory) if directory is not None else MESSAGES
    if not directory.is_dir():
        raise CatalogError(f'{directory} is missing, so no menu text would be translated')
    catalogs = {}
    for path in sorted(directory.glob('*.json')):
        catalog = load(path)
        found = problems(catalog, name=path.name)
        if found:
            raise CatalogError('\n'.join(found))
        # English is the declared text itself.
        if path.stem != 'en':
            catalogs[path.stem] = {key: entry['message'] for key, entry in catalog.items()}
    return catalogs


def _translated(messages, key, english):
    """The translation of `key`, or None where it would only repeat the
    English the build already holds."""
    message = messages.get(key)
    return message if message and message != english else None


def _locale_texts(declarations, messages):
    """One locale's text, by table: the labels, short labels and fixed choice
    captions of each action, and each declared node's label. None where it
    shows the declared English."""
    labels, shorts, choices, menus = [], [], [], []
    for action in declarations.actions:
        base = _action_base(action)
        labels.append(_translated(messages, f'{base}.label', _literal(action.label)))
        shorts.append(_translated(messages, f'{base}.short_label', _literal(action.short_label)))
        captions = None
        if action.captions and len(action.captions) == action.choices:
            captions = [_translated(messages, key, caption)
                        for key, caption in zip(_choice_keys(action), action.captions)]
            if not any(captions):
                captions = None
        choices.append(captions)
    for node in declarations.nodes:
        english = _literal(node.label)
        menus.append(_translated(messages, _node_key(node), english) if english else None)
    return labels, shorts, choices, menus


def _runtime_table(declarations, messages):
    """[(English, translation)] sorted by the English UTF-8 bytes: each
    translated runtime text, and each fixed choice caption whose translations
    agree, so a callback that copies a declared caption shows it translated.
    A marked text wins over captions. Raises CatalogError when two keys
    translate one English text differently."""
    marked, captions = {}, {}
    for key, english in runtime_entries(declarations).items():
        translated = _translated(messages, key, english)
        if translated is None:
            continue
        if marked.get(english, translated) != translated:
            raise CatalogError(f'{key}: runtime text {english!r} is translated as both '
                               f'{marked[english]!r} and {translated!r}')
        marked[english] = translated
    for action in declarations.actions:
        if not action.captions:
            continue
        for key, caption in zip(_choice_keys(action), action.captions):
            translated = _translated(messages, key, caption)
            if translated is not None:
                captions.setdefault(caption, set()).add(translated)
    table = {english: next(iter(found)) for english, found in captions.items() if len(found) == 1}
    table.update(marked)
    return sorted(table.items(), key=lambda pair: pair[0].encode('utf-8'))


def _locale_blob(declarations, messages):
    """One locale's text in the pack's layout (decomp/mods/locales/README.md):
    u16 offsets from the blob's start for each action's label, short label
    and choice list and each node's label, then the choice lists (a u16 count
    and one offset per choice), then NUL-terminated UTF-8. Offset 0 shows the
    declared English. None when the locale translates nothing here."""
    labels, shorts, choices, menus = _locale_texts(declarations, messages)
    runtime = _runtime_table(declarations, messages)
    if not any(labels) and not any(shorts) and not any(choices) and not any(menus) and not runtime:
        return None
    lists = [captions for captions in choices if captions]
    tables = 2 * (2 + len(labels) + len(shorts) + len(choices) + len(menus))
    runtime_at = tables + sum(2 * (1 + len(captions)) for captions in lists)
    strings_at = runtime_at + (2 * (1 + 2 * len(runtime)) if runtime else 0)
    strings, offsets = bytearray(), {}

    def string(text):
        if text is None:
            return 0
        if text not in offsets:
            offsets[text] = strings_at + len(strings)
            strings.extend(text.encode('utf-8') + b'\0')
        return offsets[text]

    entries, list_bytes, list_at = [runtime_at if runtime else 0, 0], bytearray(), tables
    for column in (labels, shorts):
        entries += [string(text) for text in column]
    for captions in choices:
        if captions:
            entries.append(list_at)
            words = [len(captions), *(string(caption) for caption in captions)]
            list_bytes += struct.pack(f'<{len(words)}H', *words)
            list_at += 2 * len(words)
        else:
            entries.append(0)
    entries += [string(text) for text in menus]
    runtime_words = [len(runtime), *(offset for english, translated in runtime
                                     for offset in (string(english), string(translated)))]
    blob = (struct.pack(f'<{len(entries)}H', *entries) + bytes(list_bytes)
            + (struct.pack(f'<{len(runtime_words)}H', *runtime_words) if runtime else b'')
            + bytes(strings))
    if len(blob) > 0xffff:
        raise CatalogError(f'one locale\'s text is {len(blob)} bytes; a pack locale holds at most 65535')
    return blob + bytes(-len(blob) % 4)


def pack_extension():
    """(the mod.json that declares the PACK_EXTENSION block, the bodies it
    is built for), or (None, empty) when no mod declares it. Only those
    bodies get a pack and compile its reader; every other body keeps the
    declared English with no reader code."""
    for path in sorted(MODS.glob('*/mod.json')):
        block = json.loads(path.read_text()).get('extension')
        if block and block.get('name') == PACK_EXTENSION:
            return path, frozenset(block.get('targets', ()))
    return None, frozenset()


def delivers_pack(target_name):
    """Whether `target_name`'s build loads the language pack."""
    return target_name in pack_extension()[1]


def language_pack(declarations, catalogs, languages):
    """The build's language pack (include/fm_text_pack.h): the count of UI
    language setting values, one u32 per value (the offset of its locale's
    text from the pack's start, 0 for the declared English), and each
    translated locale's text. None without catalogs, without the target's
    language list, or when no language of the camera has a catalog: the
    camera then shows English and the resident image carries no pack code."""
    if not catalogs or not languages:
        return None
    count = max(languages) + 1
    blobs, placed, table = bytearray(), {}, [0] * count
    start = 4 + 4 * count
    for value, locale in sorted(languages.items()):
        if locale not in catalogs:
            continue
        if locale not in placed:
            blob = _locale_blob(declarations, catalogs[locale])
            if blob is None:
                continue
            placed[locale] = start + len(blobs)
            blobs += blob
        table[value] = placed[locale]
    if not placed:
        return None
    return struct.pack(f'<I{count}I', count, *table) + bytes(blobs)


def pack_header_lines(pack):
    """fm_action_declarations.h's lines for a build with a language pack,
    which compile lib/actions' fm_text_pack.c and give the pack's size to the
    resident memory plan that holds its copy (sd-boot-v2-runtime locales.c).
    None without a pack, so every text stays English."""
    if pack is None:
        return []
    return ['/* This build has a language pack (fm_i18n.py). */', '#define FM_TEXT_PACK 1',
            f'#define FM_TEXT_PACK_BYTES {len(pack)}u']


def pack_data_header(pack):
    """PACK_DATA_FILE: the pack as 32-bit words, for the sd-boot-v2-runtime locales
    extension to copy. FM_TEXT_PACK_BYTES is 0 without a pack."""
    lines = ['/* Generated by decomp/mods/lib/actions/generate.py (fm_i18n.py). Do not edit. */',
             '#ifndef FM_TEXT_PACK_DATA_H', '#define FM_TEXT_PACK_DATA_H', '']
    if pack is None:
        lines.append('#define FM_TEXT_PACK_BYTES 0u')
    else:
        words = struct.unpack(f'<{len(pack) // 4}I', pack)
        lines += [f'#define FM_TEXT_PACK_BYTES {len(pack)}u',
                  f'static const unsigned int FM_textPackData[{len(words)}] = {{']
        lines += ['    ' + ', '.join(f'{word:#010x}' for word in words[index:index + 8]) + ','
                  for index in range(0, len(words), 8)]
        lines.append('};')
    return '\n'.join([*lines, '', '#endif', ''])


def dumps(catalog):
    """A catalog's canonical text: sorted keys, two-space indent, final newline."""
    return json.dumps(catalog, ensure_ascii=False, sort_keys=True, indent=2) + '\n'


def load(path):
    """A catalog file, checked for shape. Raises CatalogError."""
    path = Path(path)
    try:
        catalog = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as error:
        raise CatalogError(f'{path}: {error}') from error
    if not isinstance(catalog, dict):
        raise CatalogError(f'{path}: a catalog is a JSON object of entries')
    for key, entry in catalog.items():
        if not isinstance(entry, dict) or not set(entry) <= FIELDS or 'message' not in entry:
            raise CatalogError(f'{path}: {key} needs an object with "message" '
                               'and an optional "description"')
        if not all(isinstance(value, str) for value in entry.values()):
            raise CatalogError(f'{path}: {key} has a field that is not a string')
    return catalog


def problems(catalog, source=None, *, name='catalog'):
    """What keeps a translation catalog from the build: a list of messages."""
    found = []
    for key, entry in catalog.items():
        message = entry['message']
        if not message.strip():
            found.append(f'{name}: {key} has an empty message')
        # A short label, and a text of several lines (a description), is not
        # copied into a menu text.
        if (not key.endswith('.short_label') and '\n' not in message
                and len(message.encode('utf-8')) > TEXT_BYTES):
            found.append(f'{name}: {key} is {len(message.encode("utf-8"))} UTF-8 bytes; '
                         f'menu text holds at most {TEXT_BYTES}')
        if source is not None and key not in source:
            found.append(f'{name}: {key} is not in the source catalog')
    return found


def merge_sources(paths):
    """One source catalog from several builds' catalogs. Raises CatalogError
    when two builds give one key different English text."""
    merged = {}
    for path in paths:
        for key, entry in load(path).items():
            if key in merged and merged[key] != entry:
                raise CatalogError(f'{path}: {key} differs from another build\'s source')
            merged[key] = entry
    return dict(sorted(merged.items()))


def language_locales(first_start, languages=None):
    """{UI language setting value: locale} for one firmware, from its
    first-start catalog (`first-start.generated.json`). Raises CatalogError
    for a stock language the map does not name."""
    languages = languages if languages is not None else json.loads(LANGUAGES.read_text())
    rows = json.loads(Path(first_start).read_text())['languages']
    locales = {}
    for row in rows:
        if row['name'] not in languages:
            raise CatalogError(f'{first_start}: stock language {row["name"]} has no locale in '
                               f'{LANGUAGES.relative_to(ROOT).as_posix()}')
        locales[row['value']] = languages[row['name']]
    return dict(sorted(locales.items()))


def first_start_catalog(firmware_id, firmware=None):
    """The target's first-start catalog (`first-start.generated.json`), or
    None where the firmware has none."""
    firmware = firmware if firmware is not None else ROOT / 'fujimod/catalog/firmware'
    for path in sorted(firmware.glob('*/*/first-start.generated.json')):
        if json.loads(path.read_text()).get('firmware_id') == firmware_id:
            return path
    return None


def target_languages(firmware_id):
    """{UI language setting value: locale} for the target, or None where its
    firmware has no first-start catalog, and the catalog that says so."""
    path = first_start_catalog(firmware_id)
    return (language_locales(path), path) if path else (None, None)


def _check(arguments):
    source = merge_sources(arguments.source) if arguments.source else None
    found = []
    for path in sorted(MESSAGES.glob('*.json')) if MESSAGES.is_dir() else ():
        try:
            catalog = load(path)
        except CatalogError as error:
            found.append(str(error))
            continue
        name = path.relative_to(ROOT).as_posix()
        if path.read_text(encoding='utf-8') != dumps(catalog):
            found.append(f'{name}: not in canonical form; run "format"')
        found += problems(catalog, source, name=name)
    for line in found:
        print(line, file=sys.stderr)
    return 1 if found else 0


def _format(arguments):
    del arguments
    for path in sorted(MESSAGES.glob('*.json')) if MESSAGES.is_dir() else ():
        path.write_text(dumps(load(path)), encoding='utf-8')
    return 0


def _source(arguments):
    arguments.out.write_text(dumps(merge_sources(arguments.build)), encoding='utf-8')
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    check = commands.add_parser('check', help='check the locale catalogs')
    check.add_argument('--source', type=Path, action='append', default=[],
                       help=f'a build\'s {SOURCE_FILE}; repeat to merge several builds')
    check.set_defaults(run=_check)
    commands.add_parser('format', help='rewrite the locale catalogs in canonical form') \
        .set_defaults(run=_format)
    source = commands.add_parser('source', help='merge builds\' source catalogs into one file')
    source.add_argument('build', type=Path, nargs='+', help=f'a build\'s {SOURCE_FILE}')
    source.add_argument('--out', type=Path, required=True)
    source.set_defaults(run=_source)
    arguments = parser.parse_args(argv)
    try:
        return arguments.run(arguments)
    except CatalogError as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
