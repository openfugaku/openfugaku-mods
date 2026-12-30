"""Read the action and menu declarations of the selected mods and libraries.

A mod declares its actions and menus in C (DESIGN.md, "Declaring actions and
menus"):

    FM_ACTION(light_leaks_color, .label = "COLOR", ...);
    FM_MENU(light_leaks, PAGE("LIGHT LEAKS", VALUE(light_leaks_color)));
    FM_MENU_ATTACH(light_leaks, IN(screen_setup));

The compiler builds each FM_ACTION as constant data and sees nothing of the
other two. This module reads all three from the sources of the components a
build links, checks them, and numbers every action and node. The generators
beside lib/actions and lib/menu-tree write the tables from the result.

A source is read as the compiler sees it: the build hands the generator one
preprocessor command per source (its compile flags, includes and generated
headers), and the declaration headers leave FM_READ_* markers in that output
when FM_DECLARATIONS_READ is defined. The preprocessor's #line markers give
each declaration its file and line, and choose the #if branch the flags
select. There is no second, raw-text reader.
"""
from copy import deepcopy
from dataclasses import dataclass, field
import ast
import itertools
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[4]
MODS = ROOT / 'decomp/mods'
TOOLS = ROOT / 'decomp/tools'
ANCHORS = MODS / 'lib/stock-menu/include/fm_stock_menu.h'
FIRST = 0x3000  # FM_ID_MOD_FIRST
LAST = 0xefff
ANCHOR_FIRST = 0x0100  # FM_ID_ANCHOR_FIRST: the number FM_Menu_placeId names a node by
MACROS = ('FM_ACTION', 'FM_MENU', 'FM_MENU_ATTACH', 'FM_MENU_VIEW')
CONTAINERS = ('PAGE', 'GROUP')
KINDS = dict(PAGE='FM_MenuKind_PAGE', GROUP='FM_MenuKind_GROUP', VALUE='FM_MenuKind_VALUE',
             COMMAND='FM_MenuKind_COMMAND', INFO='FM_MenuKind_INFO', LINK='FM_MenuKind_LINK',
             ROWS='FM_MOD_MENU_ROWS')
PLACES = {'in': 'FM_MOD_MENU_IN', 'after': 'FM_MOD_MENU_AFTER',
          'replace': 'FM_MOD_MENU_REPLACE'}
OPTIONS = ('ITEM_VIEW', 'DETAIL_VIEW', 'STATUS', 'TEXT', 'ENTER', 'LEAVE', 'ICON', 'RECORD')
NAME = re.compile(r'[A-Za-z_][A-Za-z0-9_]*\Z')

from decomp.tools import mod as build_mod  # noqa: E402
from decomp.tools import build_toolchain  # noqa: E402
from decomp.tools import mod_stock_occurrences  # noqa: E402
from tools import stock_facts  # noqa: E402


class DeclarationError(ValueError):
    """A declaration the build refuses, with the file and line it is on."""


@dataclass
class Action:
    name: str
    command: bool
    where: str
    number: int = 0
    label: str | None = None  # the C string literal, as written
    saved_name: str = ''      # .name when given, else the declaration identifier
    owner: str = ''           # the mod or library that declares this action
    choices: int = 0          # how many choices its FM_CHOICES array lists; 0 when not read
    captions: tuple[str, ...] = ()  # its fixed choice captions; empty when not read
    names: tuple[str | None, ...] = ()  # each choice's own name; None: its caption
    preview: bool = False     # declares a preview while its picker is open (.preview)
    restore: bool = False     # keeps and puts back its exact value itself (.checkpoint/.restore)
    options: bool = False     # computes its options while the camera runs (.count/.option)
    option_limit: int | None = None  # .option_limit: the most options it ever lists
    option_names: tuple[str, ...] = ()  # a computed action's option names, one per option_limit
    assign: int = 0           # .assign: FM_ASSIGN_* destinations
    fn_after: int = 0         # Fn presentation: stock key + 1
    short_label: str | None = None  # .short_label: the C string literal, where a compact label is shown
    description: str | None = None  # .description: its value, when one string literal gives it
    choice_descriptions: tuple[str | None, ...] = ()  # each fixed choice's description; None: none


@dataclass(eq=False)
class Node:
    kind: str
    name: str = ''            # local to its parent; a tree's root has its menu's name
    label: str | None = None  # the C string literal, as written
    label_fn: str = ''        # LINK: a live label in this placement
    action: str = ''          # VALUE, COMMAND
    text: str = ''            # INFO: its text; VALUE and PAGE: their short text
    interface: bool = False   # root visible only to the interface that opens it
    optional: bool = False    # LINK: omit if the target is absent from the build
    target: str = ''          # LINK: the path of the node it refers to
    anchor: str = ''          # LINK: the stock row anchor it names instead
    anchor_id: int = 0        # LINK: that anchor's id number (FM_Menu_placeId)
    rows: tuple[str, ...] = ()  # ROWS: the count and node functions, then optional item and parent
    records: tuple[str, ...] = ()  # ROWS: the mod's record for each place, in place order
    limit: tuple[int, int, int] | None = None  # ROWS: LIMIT(rows, options, page_rows), stock's room for it
    status: str = ''          # STATUS: the function that says if it is hidden or disabled
    enter: str = ''           # PAGE: the function called when the page is entered
    leave: str = ''           # PAGE: the function called when it is left
    icon: str = ''            # the function that writes its icon
    item_view: str = ''
    detail_view: str = ''
    children: list['Node'] = field(default_factory=list)
    where: str = ''
    path: str = ''
    parent: 'Node | None' = None
    number: int = 0
    owner: str = ''           # a tree's root: the mod or library that declares it
    record: str = ''          # a tree's root: the mod's own record for it in stock's menus
    order: int | None = None   # FM_MENU_ATTACH's ORDER(n): the row's key in a declared page
    set_up_reset: bool = False  # FM_MENU_ATTACH's SET_UP_RESET, on a tree's root
    occurrence: str = ''      # component-scoped durable name, separate from the C symbol path
    aliases: tuple[str, ...] = ()


@dataclass(frozen=True)
class Placement:
    tree: str
    name: str
    owner: str
    target: str
    place: str
    where: str
    optional: bool
    order: int | None
    record: str
    aliases: tuple[str, ...]
    set_up_reset: bool = False


@dataclass
class Declarations:
    actions: list[Action]                     # in number order
    nodes: list[Node]                         # in number order
    attachments: list[tuple[Node, str, str]]  # (root, anchor, place) for stock anchors
    views: list[str]                          # declared views; view number 1 is the first
    paths: dict[str, Node]                    # every named node by its path
    legacy_enrollments: list[dict[str, str]]   # native legacy provider identities
    inputs: list[Path]                        # every file read
    feature_keys: dict[str, int]              # feature key by declaring component
    placements: list[tuple[Placement, Node | None]] = field(default_factory=list)
    # The image is for an X-Processor Pro or 4 body, whose stock menus take the
    # records a7_projection_header writes.
    a7: bool = False
    a7_linked: frozenset = frozenset()
    a7_profile: str | None = None
    a7_placements: list[tuple[Node, mod_stock_occurrences.A7Row]] = field(default_factory=list)


def component_sources(directory, target=None):
    """The C sources the build compiles for a linked component, by the manifest
    in its directory (repository-relative). A component without one has no
    sources to read. The build's own manifest loading and target selection
    decide the list. A generator is not told the build mode, so a declaration
    belongs in a source every mode compiles: one in a debug-only source is
    refused."""
    directory = (ROOT / directory).resolve()
    path = next((directory / name for name in ('mod.json', 'lib.json')
                 if (directory / name).is_file()), None)
    if path is None:
        return [], []
    target_name = target.get('name') if isinstance(target, dict) else target
    if isinstance(target, dict) and target.get('backend'):
        return [path], card_body_sources(directory, path, target_name,
                                         target.get('device_selector'))
    if path.name == 'mod.json':
        item = build_mod.load_mod(str(directory))
    else:
        item = build_mod.load_lib(directory.relative_to(build_mod.LIBS).as_posix())
    if (target.get('arch') if isinstance(target, dict) else None) == 'aarch64':
        item = build_mod.select_architecture(item, 'aarch64')
    item = build_mod._target_sources(item, target_name)

    def readable(sources):
        # A manifest may name a source outside its directory (vendored code);
        # declarations are only read from the mods' own tree.
        found = {source.resolve() for source in sources
                 if source.suffix == '.c' and source.is_file()}
        return sorted(source for source in found if source.is_relative_to(MODS))

    # A wholly debug-only component has no release source set.
    mode = 'debug' if item.get('meta', {}).get('debug_only') else 'release'
    sources = readable(build_mod.mode_sources(item, mode))
    for source in readable(item['sources']):
        if source not in sources and _mentions(source):
            raise DeclarationError(
                f'{source.name}: a debug-only source declares an action or menu; '
                'declare it in a source every build mode compiles')
    return [path], sources


def card_body_sources(directory, manifest, target_name, device_selector=None):
    """The C sources an SD card body (X-Processor Pro, X-Processor 4) compiles for a component: its
    body section's sources, as the card build reads them, not the X70's."""
    from decomp.tools import mod_package_layout, mod_sd_card_a7
    body = mod_sd_card_a7.body_for_target(target_name, device_selector=device_selector)
    raw = json.loads(manifest.read_text())
    if manifest.name == 'mod.json':
        spec = mod_sd_card_a7.mod_specification(body, raw, target_name)
        sources = mod_package_layout.selected_sources(directory, 'arm32', spec)
    else:
        section = mod_sd_card_a7.section_for_target(body, raw, target_name, owner=str(directory))
        sources = mod_package_layout.selected_sources(directory, 'arm32', raw, section)
        sources.extend(directory / name for name in section.get('target_sources', {}).get(target_name, ()))
    found = {source.resolve() for source in sources}
    return sorted(source for source in found
                  if source.suffix == '.c' and source.is_file() and source.is_relative_to(MODS))


def _matching(text, start):
    """The index after the parenthesis that closes the one at `start`."""
    depth = 0
    index = start
    while index < len(text):
        char = text[index]
        if char == '"':
            index = re.compile(r'"(?:\\.|[^"\\\n])*"').match(text, index).end()
            continue
        depth += char == '('
        depth -= char == ')'
        index += 1
        if depth == 0:
            return index
    return -1


def _arguments(text):
    """Split the text between a call's parentheses at its top-level commas."""
    parts, depth, start, index = [], 0, 0, 0
    while index < len(text):
        char = text[index]
        if char == '"':
            index = re.compile(r'"(?:\\.|[^"\\\n])*"').match(text, index).end()
            continue
        depth += char in '([{'
        depth -= char in ')]}'
        if char == ',' and depth == 0:
            parts.append(text[start:index].strip())
            start = index + 1
        index += 1
    parts.append(text[start:].strip())
    return [part for part in parts if part]


def _statements(text):
    """The statements one ROWS argument holds, split at its top-level `;`.

    A generated list macro, such as the controls catalog's
    `FUJIMOD_BINDING_MENU_ROWS(X)`, writes `X(...); X(...)`; its expansion of
    RECORDs therefore arrives as one argument, and each is a statement."""
    statements, depth, start, index = [], 0, 0, 0
    while index < len(text):
        char = text[index]
        if char == '"':
            index = re.compile(r'"(?:\\.|[^"\\\n])*"').match(text, index).end()
            continue
        depth += char in '([{'
        depth -= char in ')]}'
        if char == ';' and depth == 0:
            statements.append(text[start:index].strip())
            start = index + 1
        index += 1
    statements.append(text[start:].strip())
    return [statement for statement in statements if statement]


def _string(text):
    """`text` when it is one or more adjacent C string literals, else None."""
    if not text.startswith('"') or re.sub(r'"(?:\\.|[^"\\\n])*"|\s', '', text):
        return None
    return text


def _call(text):
    match = re.match(r'([A-Za-z_][A-Za-z0-9_]*)\s*\(', text)
    if not match or _matching(text, match.end() - 1) != len(text):
        return None
    return match.group(1), _arguments(text[match.end():-1])


CONSTANT_TOKEN = re.compile(r'0[xX][0-9A-Fa-f]+[uUlL]*|[0-9]+[uUlL]*|[()+\-*/|]')

FM_ASSIGN_Q = 1
FM_ASSIGN_FN = 2
FM_ASSIGN_CONTROL = 4


def _constant(text, where, field):
    """The value of an integer constant expression the preprocessor has
    already expanded: integers combined with + - * / | and parentheses, such
    as `7 + 1` or `FM_ASSIGN_Q | FM_ASSIGN_FN`. Anything else is refused,
    naming the field and where it is."""
    def refused():
        raise DeclarationError(
            f'{where}: {field} takes an integer the build can compute, '
            f'not {text.strip()!r}')

    tokens = CONSTANT_TOKEN.findall(text)
    if re.sub(r'\s', '', ''.join(tokens)) != re.sub(r'\s', '', text):
        refused()
    position = 0

    def expression():
        nonlocal position
        value = term()
        while position < len(tokens) and tokens[position] in ('+', '-'):
            operator = tokens[position]
            position += 1
            value = value + term() if operator == '+' else value - term()
        return value

    def bitwise():
        nonlocal position
        value = expression()
        while position < len(tokens) and tokens[position] == '|':
            position += 1
            value |= expression()
        return value

    def term():
        nonlocal position
        value = factor()
        while position < len(tokens) and tokens[position] in ('*', '/'):
            operator = tokens[position]
            position += 1
            right = factor()
            if operator == '*':
                value *= right
            elif right == 0:
                raise DeclarationError(f'{where}: {field} divides by zero')
            else:
                value = -(-value // right) if value < 0 else value // right
        return value

    def factor():
        nonlocal position
        if position >= len(tokens):
            refused()
        token = tokens[position]
        position += 1
        if token == '-':
            return -factor()
        if token == '+':
            return factor()
        if token == '(':
            value = expression()
            if position >= len(tokens) or tokens[position] != ')':
                refused()
            position += 1
            return value
        if token == ')':
            refused()
        try:
            digits = token.rstrip('uUlL')
            if digits[:2] in ('0x', '0X'):
                return int(digits, 16)
            return int(digits, 8) if len(digits) > 1 and digits[0] == '0' else int(digits)
        except ValueError:
            return refused()

    value = bitwise()
    if position != len(tokens) or value < 0:
        refused()
    return value


MARKERS = {'FM_READ_ACTION': 'FM_ACTION', 'FM_READ_MENU': 'FM_MENU',
           'FM_READ_ATTACH': 'FM_MENU_ATTACH', 'FM_READ_VIEW': 'FM_MENU_VIEW'}
LEGACY_MARKERS = {'FM_READ_LEGACY_ACTION': 'action', 'FM_READ_LEGACY_BINDING': 'binding'}
ANY = re.compile(r'^[ \t]*(%s)\s*\(' % '|'.join((*MACROS, *MARKERS.values())), re.M)
INDENTED = re.compile(r'^[ \t]+(%s)\s*\(' % '|'.join(MARKERS), re.M)
MARKER = re.compile(r'^(%s)\s*\(' % '|'.join(MARKERS), re.M)
LEGACY_MARKER = re.compile(r'\b(%s)\s*\(' % '|'.join(LEGACY_MARKERS))

# The host compile a reader without a build's compile context uses: the
# declaration headers and the includes they need. Tests and a bare generator
# run this; a build hands over the compiler's own command for each source.
# A real mod's source also includes the build's generated headers (api.h,
# x70mod_target.h), so reading it needs the build's context.
DEFAULT_INCLUDES = ('decomp/mods/lib/actions/include', 'decomp/mods/lib/menu-tree/include',
                    'decomp/mods/lib/menu/include', 'decomp/mods/lib/menu-kind/include', 'decomp/mods/lib/resources/include',
                    'decomp/mods/include')
QFN_ENROLLMENT = re.compile(r'\bX70_QFN_ACTION(?:_WITH_TILE|_METADATA)?\s*\(')


def _mentions(path):
    """Whether a source mentions a declaration macro at all. This is only the
    gate that keeps the preprocessor off the sources without one; what a
    source declares is read from the preprocessor's output."""
    text = path.read_text()
    return bool(ANY.search(text) or LEGACY_MARKER.search(text) or QFN_ENROLLMENT.search(text))


def mentions(path):
    """Whether `read` preprocesses this source. The build needs no compile
    command for any other source. An unreadable source counts."""
    try:
        return _mentions(Path(path))
    except OSError:
        return True


A7_ICON_NAMES = MODS / 'lib/xpp-icons/stock-feel/row-icons.json'
# Libraries whose presence in an X-Processor Pro or 4 image changes the native
# records written for it: two stock lists they bind, and the row artwork.
A7_LISTS = ('lib-menu-buttons', 'lib-menu-movie')
A7_ICONS = 'lib-xpp-icons/stock-feel'
A7_LINKED = (*A7_LISTS, A7_ICONS)

# Libraries the generator writes headers for whenever a component links them.
HEADER_LIBRARIES = ('lib-menu-tree', 'lib-menu-tree/exr2', 'lib-menu-tree/xpp', *A7_LINKED)


def contributes(component, target=None):
    """Whether this component can change what `read` and `generate` produce: a
    source mentions a declaration macro, its assets.json declares actions or
    icons, or it is a library whose headers the generator writes whenever it is
    linked (lib/actions' generate.py). A component that cannot be read counts,
    so the generator reports why."""
    if component_owner(component) in HEADER_LIBRARIES:
        return True
    try:
        _, sources = component_sources(component, target=target)
        if any(mentions(source) for source in sources):
            return True
        path = (ROOT / component).resolve() / 'assets.json'
        if path.is_file():
            from decomp.tools.modassets import AssetError, read_spec
            try:
                spec = read_spec(path)
            except AssetError:
                return True
            return bool(spec.get('actions') or spec.get('icons'))
    except (OSError, ValueError, KeyError, build_mod.ModError):
        return True
    return False


def _source_name(path):
    return path.relative_to(ROOT).as_posix() if path.is_relative_to(ROOT) else path.name


def default_argv(source, flags=()):
    """A host preprocessor command for a source, with the declaration headers
    forced in. A build's own command comes from its compile context instead."""
    return [os.environ.get('CC', 'cc'), '-E', '-DFM_DECLARATIONS_READ',
            *(f'-I{ROOT / include}' for include in DEFAULT_INCLUDES),
            *(f'-I{root}' for root in stock_facts.include_roots()),
            '-include', 'fm_action_declare.h', '-include', 'fm_menu_declare.h',
            '-include', 'fujimod_binding_provider.h',
            *flags, str(Path(source).resolve())]


def _locations(text):
    """(offset, file, line) for the start of every source line of -E output."""
    locations, name, line, offset = [], None, 0, 0
    for raw in text.splitlines(keepends=True):
        if raw.startswith('#'):
            marker = re.match(r'#\s+(\d+)\s+"((?:\\.|[^"\\])*)"', raw)
            if marker:
                name, line = marker.group(2), int(marker.group(1))
        elif name is not None:
            locations.append((offset, name, line))
            line += 1
        offset += len(raw)
    return locations


def _where(locations, offset, source):
    for start, name, line in reversed(locations):
        if start <= offset:
            return f'{name}:{line}'
    return _source_name(source)


def _depfile(text):
    """The prerequisite paths of a make-style depfile."""
    text = text.replace('\\\n', ' ')
    _, separator, rest = text.partition(':')
    if not separator:
        return []
    paths, current, index = [], [], 0
    while index < len(rest):
        char = rest[index]
        if char == '\\' and index + 1 < len(rest):
            current.append(rest[index + 1])
            index += 2
            continue
        if char.isspace():
            if current:
                paths.append(''.join(current))
                current = []
        else:
            current.append(char)
        index += 1
    if current:
        paths.append(''.join(current))
    return paths


MISSING_HEADER = re.compile(
    r"fatal error: (?:'([^'\n]+)'|([^:\n]+)):? (?:No such file or directory|file not found)")


def _refuses_target(stderr):
    """Whether #error lines are all that is wrong: the source does not build
    for this body. The compile that follows says so with the mod's name, and an
    image build then leaves that mod out."""
    lines = stderr.splitlines()
    # Clang quotes the directive only on the line after its message.
    errors = [' '.join(lines[at:at + 2]) for at, line in enumerate(lines) if re.search(r'\berror: ', line)]
    return bool(errors) and all('#error' in error for error in errors)


def _preprocess(source, argv):
    """Run one source's preprocessor command; return its output and every
    repository file it read, from a depfile. Errors name the source.

    A declaration generator runs before the build writes the headers it will
    write, and a source may include one (fm_menu_declarations.h) beside its
    declarations. Such a header is stood in for by an empty file, in an include
    directory after every real one: the declarations are in the source, and
    the ARM compile that follows checks the real header."""
    with tempfile.TemporaryDirectory(prefix='fm-declarations-') as temporary:
        depfile = Path(temporary) / 'deps.d'
        generated = Path(temporary) / 'generated'
        # A debug build's -g3 keeps #define bodies in -E output, where a
        # macro's own marker would read as a declaration.
        argv = [argument for argument in argv if not argument.startswith('-g')]
        command = [*argv, '-MD', '-MF', str(depfile)]
        for _ in range(64):
            completed = subprocess.run(command, capture_output=True, text=True)
            if completed.returncode == 0 or _refuses_target(completed.stderr):
                break
            missing = {name for quoted, bare in MISSING_HEADER.findall(completed.stderr)
                       for name in [quoted or bare] if not (generated / name).is_file()}
            if not missing:
                raise DeclarationError(
                    f'{_source_name(source)}: the preprocessor refused the source:\n{completed.stderr.strip()}')
            for name in missing:
                stub = generated / name
                stub.parent.mkdir(parents=True, exist_ok=True)
                stub.write_text('')
            command = [*argv[:-1], f'-I{generated}', *argv[-1:], '-MD', '-MF', str(depfile)]
        if completed.returncode and not _refuses_target(completed.stderr):
            raise DeclarationError(
                f'{_source_name(source)}: the preprocessor refused the source:\n{completed.stderr.strip()}')
        dependencies = _depfile(depfile.read_text()) if depfile.is_file() else []
    # The receipt names repository files; the compiler's own headers are not
    # the build's inputs and cannot be named relative to the repository.
    return completed.stdout, [path for name in dependencies
                              for path in [(Path(name) if Path(name).is_absolute() else ROOT / name).resolve()]
                              if path.is_relative_to(ROOT) and path.is_file()
                              and not path.is_relative_to(build_toolchain.native_root(ROOT))]


def markers(text, source):
    """Every (macro, arguments, where) the preprocessor left at the start of a
    line. The declaration headers write an FM_READ_* marker in place of each
    declaration when the source is compiled with FM_DECLARATIONS_READ; where
    comes from the compiler's #line markers."""
    locations = _locations(text)
    if indented := INDENTED.search(text):
        raise DeclarationError(
            f'{_where(locations, indented.start(), source)}: {MARKERS[indented.group(1)]} '
            'starts its line; an indented one is not read')
    for match in re.finditer(MARKER, text):
        end = _matching(text, match.end() - 1)
        where = _where(locations, match.start(), source)
        macro = MARKERS[match.group(1)]
        if end < 0:
            raise DeclarationError(f'{where}: {macro} is not closed')
        yield macro, _arguments(text[match.end():end - 1]), where
    for match in LEGACY_MARKER.finditer(text):
        line_start = text.rfind('\n', 0, match.start()) + 1
        if text[line_start:match.start()].lstrip().startswith('#'):
            continue
        end = _matching(text, match.end() - 1)
        where = _where(locations, match.start(), source)
        macro = match.group(1)
        if end < 0:
            raise DeclarationError(f'{where}: {macro} is not closed')
        yield macro, _arguments(text[match.end():end - 1]), where


def _limit(arguments, where):
    """The rows, options and page rows a ROWS' LIMIT declares: stock's room for
    the list, which its tables reserve when the camera is built. Page rows are
    zero, and may be left out, when no row of the list is a page. A list whose
    places are known then may say which open a page, as the bits of a number,
    and that a page's rows after its first offer fewer options."""
    if (len(arguments) not in (2, 3, 4, 5)
            or not all(re.fullmatch(r'[0-9]+', argument) for argument in arguments)):
        raise DeclarationError(f'{where}: LIMIT takes two to five whole numbers: rows, options, '
                               'the rows of a page in the list, which rows open it, then the options '
                               'of its rows after the first')
    rows, options, page_rows, opens, values = (*map(int, arguments), *(0, None, None)[len(arguments) - 2:])
    values = options if values is None else values
    if rows <= 0 or options <= 0 or values <= 0:
        raise DeclarationError(f'{where}: LIMIT counts are positive')
    if opens is not None and (not page_rows or opens >> rows):
        raise DeclarationError(f'{where}: LIMIT names a row that opens a page the list does not have')
    return rows, options, page_rows, opens, values


def _node(text, where, root_name=None):
    call = _call(text)
    if not call or call[0] not in KINDS or (call[0] == 'ROWS' and root_name is not None):
        raise DeclarationError(f'{where}: expected a node, got {text[:40]}')
    kind, arguments = call
    node = Node(kind=kind, where=where)
    if kind in ('VALUE', 'COMMAND'):
        if not arguments or not NAME.match(arguments[0]):
            raise DeclarationError(f'{where}: {kind} starts with one declared action')
        node.action = node.name = arguments.pop(0)
    elif kind == 'LINK':
        if not arguments or not re.match(r'[A-Za-z_][A-Za-z0-9_.]*\Z', arguments[0]):
            raise DeclarationError(f'{where}: LINK starts with the path of one node')
        node.target = arguments.pop(0)
        if 'OPTIONAL' in arguments:
            node.optional = True
            arguments.remove('OPTIONAL')
    elif kind == 'ROWS':
        arguments = [statement for argument in arguments
                     for statement in _statements(argument)]
        if any(call and call[0] == 'ICON' for call in map(_call, arguments)):
            raise DeclarationError(f'{where}: ICON is not for a ROWS')
        functions, limit, records = [], None, []
        for argument in arguments:
            call = _call(argument)
            if call and call[0] == 'LIMIT':
                if limit is not None:
                    raise DeclarationError(f'{where}: LIMIT is given more than once')
                limit = _limit(call[1], where)
            elif call and call[0] == 'RECORD':
                # The record the mod wrote for one place of the list, in the
                # order the places are listed.
                if len(call[1]) != 1 or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', call[1][0]):
                    raise DeclarationError(f'{where}: RECORD takes the name of one record')
                records.append(call[1][0])
            elif NAME.match(argument):
                functions.append(argument)
            else:
                raise DeclarationError(f'{where}: ROWS takes a count function, a node function and optional item and parent functions')
        if len(functions) not in (2, 3, 4):
            raise DeclarationError(f'{where}: ROWS takes a count function, a node function and optional item and parent functions')
        node.rows, node.limit, node.records = tuple(functions), limit, tuple(records)
        arguments = []
    else:
        if root_name is None:
            if not arguments or not NAME.match(arguments[0]):
                raise DeclarationError(f'{where}: a {kind} inside a tree starts with its name')
            node.name = arguments.pop(0)
        if arguments and _string(arguments[0]) is not None:
            node.label = _string(arguments.pop(0))
        if kind == 'INFO':
            if node.label is None or not arguments or not NAME.match(arguments[0]):
                raise DeclarationError(f'{where}: INFO takes a label and the function that writes its text')
            node.text = arguments.pop(0)
        elif kind == 'PAGE' and node.label is None:
            raise DeclarationError(f'{where}: a PAGE needs a label')
    for argument in arguments:
        call = _call(argument)
        if call and call[0] == 'LIMIT':
            raise DeclarationError(f'{where}: LIMIT is only given to a ROWS')
        if call and call[0] == 'LABEL':
            if kind != 'LINK' or len(call[1]) != 1 or node.label or node.label_fn:
                raise DeclarationError(f'{where}: LABEL is given once to a LINK')
            label = call[1][0]
            if _string(label):
                node.label = label
            elif NAME.match(label):
                node.label_fn = label
            else:
                raise DeclarationError(f'{where}: LABEL takes a string or a function name')
            continue
        if call and call[0] in OPTIONS:
            if len(call[1]) != 1 or not NAME.match(call[1][0]):
                raise DeclarationError(f'{where}: {call[0]} takes one name')
            if call[0] == 'TEXT':
                if kind not in ('VALUE', 'COMMAND', 'PAGE'):
                    raise DeclarationError(f'{where}: TEXT is only for a VALUE, COMMAND or PAGE')
                if node.text:
                    raise DeclarationError(f'{where}: TEXT is given more than once')
            if call[0] in ('ENTER', 'LEAVE'):
                if kind != 'PAGE':
                    raise DeclarationError(f'{where}: {call[0]} is only for a PAGE')
                if getattr(node, call[0].lower()):
                    raise DeclarationError(f'{where}: {call[0]} is given more than once')
            if call[0] == 'ICON':
                if kind in ('ROWS', 'LINK'):
                    raise DeclarationError(f'{where}: ICON is not for a {kind}')
                if node.icon:
                    raise DeclarationError(f'{where}: ICON is given more than once')
            if call[0] == 'RECORD':
                if kind in ('ROWS', 'LINK') or root_name is not None:
                    raise DeclarationError(
                        f'{where}: RECORD is for a node inside a tree; a root\'s is given to FM_MENU_ATTACH')
                if node.record:
                    raise DeclarationError(f'{where}: RECORD is given more than once')
            setattr(node, call[0].lower(), call[1][0])
        elif kind in CONTAINERS:
            child = _node(argument, where)
            child.parent = node
            node.children.append(child)
        else:
            raise DeclarationError(f'{where}: a {kind} has no children: {argument[:40]}')
    if root_name is not None:
        node.name = root_name
    return node


CHOICES_ARRAY = r'struct\s+FM_ActionChoiceDeclaration\s+%s\s*\[\s*\]\s*=\s*\{'
NAMES_ARRAY = r'(?:static\s+)?const\s+char\s*\*\s*const\s+%s\s*\[\s*[^\]]*\]\s*=\s*\{'


def _literal(text):
    """The value of one or more adjacent C string literals, else None."""
    if not _string(text):
        return None
    parts = re.findall(r'"((?:\\.|[^"\\\n])*)"', text)
    try:
        return ''.join(ast.literal_eval('"' + part + '"') for part in parts)
    except (SyntaxError, ValueError):
        return None


def _fields(entry):
    """The initializer fields of one braced array entry, else None."""
    text = entry.strip()
    if not (text.startswith('{') and text.endswith('}')):
        return None
    return _arguments(text[1:-1])


def _array_entries(source_text, name, declaration):
    """The entries of array `name`, defined in the source with `declaration`
    (a pattern ending at its opening brace), or None when the source does not
    define it."""
    match = re.search(declaration % re.escape(name), source_text)
    if not match:
        return None
    depth, index = 1, match.end()
    while index < len(source_text) and depth:
        if source_text[index] == '"':
            index = re.compile(r'"(?:\\.|[^"\\\n])*"').match(source_text, index).end()
            continue
        depth += (source_text[index] == '{') - (source_text[index] == '}')
        index += 1
    if depth:
        return None
    return _arguments(source_text[match.end():index - 1])


def _choice_table(source_text, arguments):
    """The entries of the array an action names with FM_CHOICES, when the array
    is defined in the same source: (count, captions, names). Captions are empty
    unless every entry starts with a string literal; a name is None for an entry
    that gives none."""
    named = re.search(r'FM_READ_CHOICES\(\s*(\w+)\s*\)', ' '.join(arguments))
    if not named:
        return 0, (), ()
    entries = _array_entries(source_text, named.group(1), CHOICES_ARRAY)
    if entries is None:
        return 0, (), ()
    captions, names = [], []
    for entry in entries:
        fields = _fields(entry)
        caption = _literal(fields[0]) if fields else None
        if not caption:
            return len(entries), (), ()
        captions.append(caption)
        name = None
        if fields is not None and len(fields) > 3:
            if _string(fields[3]):
                name = _literal(fields[3])
                if name is None:
                    return len(entries), (), ()
            elif fields[3] != '0':
                return len(entries), (), ()
        names.append(name)
    return len(entries), tuple(captions), tuple(names)


def _choice_descriptions(source_text, arguments):
    """Each choice's description in the array an action names with
    FM_CHOICES, when the array is defined in the same source: the third
    positional field or `.description =`, as a string literal. None for a
    choice without one; an empty tuple when the array cannot be read."""
    named = re.search(r'FM_READ_CHOICES\(\s*(\w+)\s*\)', ' '.join(arguments))
    if not named:
        return ()
    entries = _array_entries(source_text, named.group(1), CHOICES_ARRAY)
    if entries is None:
        return ()
    descriptions = []
    for entry in entries:
        fields = _fields(entry) or []
        description = None
        for position, value in enumerate(fields):
            if match := re.match(r'\.description\s*=', value):
                description = _literal(value[match.end():].strip())
                break
            if position == 2 and not value.startswith('.'):
                description = _literal(value)
        descriptions.append(description)
    return tuple(descriptions)


def _option_name_table(source_text, arguments):
    """The names an action gives its computed options with .option_names, when
    the array is defined in the same source: a tuple of names, else None."""
    named = next((match.group(1) for argument in arguments
                  if (match := re.match(r'\.option_names\s*=\s*(\w+)\s*\Z', argument))), None)
    if named is None:
        return None
    entries = _array_entries(source_text, named, NAMES_ARRAY)
    if entries is None:
        return None
    names = []
    for entry in entries:
        name = _literal(entry)
        if not name:
            return None
        names.append(name)
    return tuple(names)


def component_owner(directory):
    """The name the build knows a component by: a mod's own name, a library's
    with the library prefix."""
    directory = (ROOT / directory).resolve()
    if directory.is_relative_to(build_mod.LIBS):
        return build_mod.LIB_PREFIX + directory.relative_to(build_mod.LIBS).as_posix()
    manifest = directory / 'mod.json'
    if manifest.is_file():
        return json.loads(manifest.read_text()).get('name', directory.name)
    return directory.name


def _placement(tree, arguments, owner, where):
    name, order, record = tree, None, ''
    seen, aliases, destinations = set(), [], []
    for argument in arguments:
        if argument.strip() == 'SET_UP_RESET':
            if 'SET_UP_RESET' in seen:
                raise DeclarationError(f'{where}: SET_UP_RESET is given more than once')
            seen.add('SET_UP_RESET')
            continue
        call = _call(argument)
        kind, args = call if call else ('', [])
        if kind in ('NAME', 'RECORD', 'ALIAS', 'ORDER'):
            valid = r'[0-9]+' if kind == 'ORDER' else NAME
            if len(args) != 1 or not re.fullmatch(valid, args[0]):
                detail = {
                    'ORDER': 'one non-negative integer literal', 'RECORD': 'the name of one record',
                }.get(kind, 'one name')
                raise DeclarationError(f'{where}: {kind} takes {detail}')
            if kind in seen and kind != 'ALIAS':
                raise DeclarationError(f'{where}: {kind} is given more than once')
            seen.add(kind)
            if kind == 'NAME':
                name = args[0]
            elif kind == 'RECORD':
                record = args[0]
            elif kind == 'ORDER':
                order = int(args[0])
            else:
                aliases.append(args[0])
            continue

        optional = kind == 'OPTIONAL'
        if optional:
            call = _call(args[0]) if len(args) == 1 else None
            kind, args = call if call else ('', [])
        if (kind.lower() not in PLACES or len(args) != 1
                or not all(NAME.fullmatch(part) for part in args[0].split('.'))):
            raise DeclarationError(
                f'{where}: a place is IN(page), AFTER(row) or REPLACE(row), optionally wrapped in OPTIONAL')
        destinations.append((args[0], kind.lower(), optional))
    if len(destinations) != 1:
        raise DeclarationError(f'{where}: FM_MENU_ATTACH needs exactly one place')
    target, place, optional = destinations[0]
    return Placement(tree, name, owner, target, place, where, optional, order, record, tuple(aliases),
                     'SET_UP_RESET' in seen)


def read(components, target=None, sources_of=component_sources, compile_context=None):
    """Read, check and number the declarations of the linked components,
    given as their directories. compile_context maps a source's absolute path
    to the preprocessor command the build compiled it with, and a source it
    leaves out is not read; without a context, sources use default_argv."""
    inputs, actions, menus, places, views, legacy_enrollments = [ANCHORS], {}, {}, [], {}, []
    feature_keys = {}
    anchors = [name.lower() for name in
        re.findall(r'^\s*FM_STOCK_MENU_PLACE_([A-Z][A-Z0-9_]*)\s*,', ANCHORS.read_text(), re.M)
        if name.lower() not in ('none', 'count')]
    for component in sorted(components):
        owner = component_owner(component)
        manifests, sources = sources_of(component, target=target)
        inputs += manifests + sources
        for manifest in manifests:
            if manifest.name == 'mod.json':
                key = build_mod.feature_key(json.loads(manifest.read_text()), owner)
                if key is not None:
                    feature_keys[owner] = key
        for source in sources:
            if not _mentions(source):
                continue
            argv = (compile_context or {}).get(str(source.resolve()))
            if compile_context is not None and argv is None:
                # The build did not compile it (a profile-only build leaves
                # out a boot-event target's sources).
                continue
            source_text, dependencies = _preprocess(source, argv or default_argv(source))
            inputs += [Path(path) for path in dependencies]
            for macro, arguments, where in markers(source_text, source):
                name = arguments[0] if arguments else ''
                if not NAME.match(name):
                    raise DeclarationError(f'{where}: {macro} starts with a name')
                if macro in LEGACY_MARKERS:
                    if len(arguments) != 1:
                        raise DeclarationError(f'{where}: {macro} takes one identity')
                    legacy_enrollments.append(dict(
                        identifier=name,
                        kind=LEGACY_MARKERS[macro],
                        owner=owner,
                    ))
                elif macro == 'FM_ACTION':
                    if name in actions:
                        raise DeclarationError(f'{where}: action {name} is also declared at {actions[name].where}')
                    fields = {match.group(1) for argument in arguments[1:]
                              if (match := re.match(r'\.(\w+)\s*=', argument))}
                    if 'FM_READ_CHOICES' in ''.join(arguments[1:]):
                        fields.add('choices')
                    command = 'run' in fields
                    if ('count' in fields) != ('option' in fields):
                        raise DeclarationError(
                            f'{where}: action {name} gives .count and .option together or neither')
                    if command and fields & {'choices', 'count', 'value'}:
                        raise DeclarationError(
                            f'{where}: action {name} is a command (.run) and has no options or value')
                    label = next((_string(argument[match.end():].strip())
                                  for argument in arguments[1:]
                                  if (match := re.match(r'\.label\s*=', argument))), None)
                    saved_name_field = next((argument[match.end():].strip()
                                             for argument in arguments[1:]
                                             if (match := re.match(r'\.name\s*=', argument))), None)
                    saved_name = name
                    if saved_name_field is not None:
                        saved_name = _literal(saved_name_field)
                        if not saved_name:
                            raise DeclarationError(
                                f'{where}: action {name} needs a nonempty .name string literal')
                    short = next(((argument, match) for argument in arguments[1:]
                                  if (match := re.match(r'\.short_label\s*=', argument))), None)
                    short_label = None
                    if short is not None:
                        short_label = _string(short[0][short[1].end():].strip())
                        if short_label is None:
                            raise DeclarationError(
                                f'{where}: action {name} needs a .short_label that is a string literal')
                    assign = next((_constant(argument[match.end():], where, '.assign')
                                   for argument in arguments[1:]
                                   if (match := re.match(r'\.assign\s*=', argument))), 0)
                    if assign & ~(FM_ASSIGN_Q | FM_ASSIGN_FN | FM_ASSIGN_CONTROL):
                        raise DeclarationError(
                            f'{where}: action {name} assigns {assign:#x}, '
                            'not FM_ASSIGN_Q, FM_ASSIGN_FN or FM_ASSIGN_CONTROL')
                    if command and assign & FM_ASSIGN_Q:
                        raise DeclarationError(
                            f'{where}: action {name} is a command, which has no options for a Q tile')
                    count, captions, names = _choice_table(source_text, arguments[1:])
                    limit = next((match.group(1).strip() for argument in arguments[1:]
                                  if (match := re.match(r'\.option_limit\s*=\s*(.+)\Z', argument, re.S))),
                                 None)
                    if limit is not None:
                        limit = _constant(limit, where, '.option_limit')
                    option_names = ()
                    if 'option_names' in fields:
                        if 'count' not in fields:
                            raise DeclarationError(
                                f'{where}: action {name} gives .option_names without .count and .option')
                        if limit is None:
                            raise DeclarationError(
                                f'{where}: action {name} gives .option_names without .option_limit')
                        option_names = _option_name_table(source_text, arguments[1:])
                        if option_names is None:
                            raise DeclarationError(
                                f'{where}: action {name} names .option_names in an array the build cannot read')
                        if len(option_names) != limit:
                            raise DeclarationError(
                                f'{where}: action {name} gives {len(option_names)} .option_names, '
                                f'not its .option_limit {limit}')
                    if ('checkpoint' in fields) != ('restore' in fields):
                        raise DeclarationError(
                            f'{where}: action {name} gives one of .checkpoint and .restore; it needs both')
                    description = next((_literal(argument[match.end():].strip())
                                        for argument in arguments[1:]
                                        if (match := re.match(r'\.description\s*=', argument))), None)
                    actions[name] = Action(name, command, where, label=label,
                                           saved_name=saved_name, owner=owner,
                                           description=description,
                                           choice_descriptions=_choice_descriptions(
                                               source_text, arguments[1:]),
                                           choices=count, captions=captions, names=names,
                                           preview='preview' in fields,
                                           restore='restore' in fields,
                                           options='option' in fields,
                                           option_limit=limit, option_names=option_names,
                                           assign=assign, short_label=short_label,
                                           fn_after=next((_constant(argument[match.end():], where, '.fn_after')
                                               for argument in arguments[1:]
                                               if (match := re.match(r'\.fn_after\s*=', argument))), 0))
                elif macro == 'FM_MENU_VIEW':
                    if name in views:
                        raise DeclarationError(f'{where}: view {name} is also declared at {views[name]}')
                    views[name] = where
                elif macro == 'FM_MENU':
                    if name in menus:
                        raise DeclarationError(f'{where}: menu {name} is also declared at {menus[name].where}')
                    if len(arguments) != 2 and arguments[2:] != ['INTERFACE']:
                        raise DeclarationError(f'{where}: FM_MENU takes a name, one node and optional INTERFACE')
                    menus[name] = _node(arguments[1], where, root_name=name)
                    menus[name].interface = len(arguments) == 3
                    menus[name].owner = owner
                else:
                    places.append(_placement(name, arguments[1:], owner, where))

    for name, action in zip(sorted(actions), range(FIRST, LAST + 1)):
        actions[name].number = action
    if len(actions) > LAST - FIRST + 1:
        raise DeclarationError('too many declared actions')

    firmware = target.get('firmware', target.get('name')) if isinstance(target, dict) else target
    firmware_sha = target.get('firmware_sha256') if isinstance(target, dict) else None
    try:
        occurrence_facts = mod_stock_occurrences.read(firmware, firmware_sha)
        native_profile, native_rows = None, {}
        a7 = isinstance(target, dict) and target.get('backend') in ('xpp', 'xp4')
        if a7:
            native_profile, native_rows, native_inputs = mod_stock_occurrences.read_a7(
                firmware, firmware_sha, target.get('menu_profile_mods', ()), occurrence_facts.names)
            inputs.append(native_inputs)
    except mod_stock_occurrences.OccurrenceError as error:
        raise DeclarationError(str(error)) from error
    inputs.extend(occurrence_facts.inputs)
    row_anchors = occurrence_facts.legacy_names

    paths, path_roots, durable, symbols = {}, {}, {}, {}
    instances = {}
    for attachment in places:
        template = menus.get(attachment.tree)
        if template is None:
            raise DeclarationError(f'{attachment.where}: FM_MENU_ATTACH names no declared menu {attachment.tree}')
        if template.interface:
            raise DeclarationError(f'{attachment.where}: interface menu {attachment.tree} cannot be attached')
        if template.owner != attachment.owner:
            raise DeclarationError(f'{attachment.where}: attach {attachment.tree} in its declaring component')
        root = deepcopy(template)
        root.occurrence = attachment.name
        root.aliases = attachment.aliases
        root.record = attachment.record
        root.order = attachment.order
        root.set_up_reset = attachment.set_up_reset
        if attachment.name != attachment.tree:
            root.name = f'{attachment.tree}__{attachment.name}'
            prefix = attachment.tree + '.'
            for node in _all((root,)):
                if node.kind == 'LINK' and node.target.startswith(prefix):
                    node.target = root.name + node.target[len(attachment.tree):]
        instances.setdefault(attachment.tree, []).append((attachment, root))

    def index(node, path, root):
        symbol = path.replace('.', '__')
        if symbol in symbols and symbols[symbol] != path:
            raise DeclarationError(f'{node.where}: ambiguous menu symbol for {path} and {symbols[symbol]}')
        symbols[symbol] = path
        node.path = path
        if path in paths:
            raise DeclarationError(f'{node.where}: ambiguous menu node name {path}, also at {paths[path].where}')
        if path in occurrence_facts.names:
            raise DeclarationError(f'{node.where}: {path} is both a declared node and a stock occurrence')
        paths[path] = node
        path_roots[path] = root
        for local in (node.occurrence, *node.aliases):
            identity = f'{root.owner}/{local}'
            if identity in durable:
                raise DeclarationError(f'{node.where}: ambiguous menu occurrence name {identity}')
            durable[identity] = node
        seen = set()
        for child in node.children:
            if child.kind in ('VALUE', 'COMMAND'):
                action = actions.get(child.action)
                if action is None:
                    raise DeclarationError(f'{child.where}: {child.kind}({child.action}) names no declared action')
                if action.command != (child.kind == 'COMMAND'):
                    raise DeclarationError(f'{child.where}: {child.action} is {"a command; use COMMAND" if action.command else "not a command; use VALUE"}')
            for view in (child.item_view, child.detail_view):
                if view and view not in views:
                    raise DeclarationError(f'{child.where}: {view} is not a declared view')
            if root.interface and child.kind == 'LINK':
                child.name = 'link_' + child.target.replace('.', '__')
            if child.name:
                if child.name in seen:
                    raise DeclarationError(f'{child.where}: {path} has two children named {child.name}')
                seen.add(child.name)
                child.occurrence = f'{node.occurrence}.{child.name}'
                child.aliases = tuple(f'{alias}.{child.name}' for alias in node.aliases)
                index(child, f'{path}.{child.name}', root)
            else:
                child.path = f'{path}.({child.kind.lower()})'

    declared_roots = {}
    for name, template in menus.items():
        if template.interface:
            template.occurrence = name
            roots = (template,)
        elif name in instances:
            roots = tuple(root for _, root in instances[name])
        else:
            raise DeclarationError(f'{template.where}: menu {name} is never attached')
        for root in roots:
            if root.kind in ('VALUE', 'COMMAND'):
                action = actions.get(root.action)
                if action is None or action.command != (root.kind == 'COMMAND'):
                    raise DeclarationError(f'{root.where}: {root.kind}({root.action}) names no declared {"command" if root.kind == "COMMAND" else "value"} action')
            for view in (root.item_view, root.detail_view):
                if view and view not in views:
                    raise DeclarationError(f'{root.where}: {view} is not a declared view')
            index(root, root.name, root)
            declared_roots[id(root)] = root.name

    # Resolve destinations before modifying the instantiated trees. In particular,
    # omitting an optional parent also removes the places declared inside it.
    roots_for = {attachment: root for entries in instances.values() for attachment, root in entries}
    destinations, omitted, dependents = {}, set(), {}
    absent = []     # every row the camera lacks, so one build names all the mods it stops
    for attachment in places:
        where, target_name, place = attachment.where, attachment.target, attachment.place
        root = roots_for[attachment]
        if target_name in occurrence_facts.names:
            if place == 'in':
                raise DeclarationError(f'{where}: IN({target_name}) names a row, not a page')
            row = (native_rows if a7 else occurrence_facts.rows).get(target_name)
            if row is None:
                if not attachment.optional:
                    absent.append(f'{where}: {firmware or "stock menu"} is missing required stock occurrence {target_name}')
                omitted.add(root)
                continue
            if a7:
                if place != 'after':
                    raise DeclarationError(f'{where}: this body\'s stock menu keeps its own rows; use AFTER')
                if not attachment.record and row.list_name not in A7_ROW_LISTS:
                    raise DeclarationError(f'{where}: {target_name} takes a row its mod writes; name its RECORD')
                if not attachment.record and row.mode == 'layout':
                    raise DeclarationError(f'{where}: a layout places the row at {target_name}; name its RECORD')
                destinations[root] = row
                continue
            if row.anchor not in anchors:
                raise DeclarationError(f'{where}: {target_name} names unknown stock anchor {row.anchor}')
            destinations[root] = row.anchor
            continue
        node = paths.get(target_name)
        if place == 'replace':
            if node is not None:
                raise DeclarationError(
                    f'{where}: REPLACE({target_name}) names a declared node; name a stock row occurrence')
            if target_name not in anchors:
                message = 'names no stock occurrence' if '.' in target_name else 'names no anchor'
                raise DeclarationError(f'{where}: REPLACE({target_name}) {message}')
            if target_name not in row_anchors:
                raise DeclarationError(
                    f'{where}: REPLACE({target_name}) names a page or menu, not a stock row')
        if node is not None:
            dependents.setdefault(path_roots[target_name], []).append(attachment)
            destinations[root] = node
        elif target_name in anchors:
            destinations[root] = target_name
        elif attachment.optional and place == 'in':
            omitted.add(root)
        else:
            raise DeclarationError(f'{where}: {attachment.tree} is attached to nothing known: {target_name}')
    if absent:
        raise DeclarationError('\n'.join(absent))

    pending = list(omitted)
    while pending:
        parent = pending.pop()
        for attachment in dependents.get(parent, ()):
            root = roots_for[attachment]
            if root in omitted:
                continue
            if not attachment.optional:
                raise DeclarationError(f'{attachment.where}: missing required placement {attachment.target}')
            omitted.add(root)
            pending.append(root)
    paths = {path: node for path, node in paths.items() if path_roots[path] not in omitted}
    active = [root for root in (*roots_for.values(), *(n for n in menus.values() if n.interface))
              if root not in omitted]

    # Stock placements keep their first position. Attachments at one place
    # are ordered by ORDER, then by the order the source declared them.
    stock, native, placed, replacements = [], [], {}, {}
    for build, attachment in enumerate(places):
        root = roots_for[attachment]
        if root in omitted:
            continue
        target = destinations[root]
        place = attachment.place
        order = attachment.order if attachment.order is not None else 0
        where = attachment.where
        if isinstance(target, mod_stock_occurrences.A7Row):
            native.append((root, target))
            continue
        if isinstance(target, str):
            if place == 'replace':
                previous = replacements.get(target)
                if previous is not None:
                    raise DeclarationError(
                        f'{where}: stock occurrence {attachment.target} is replaced twice '
                        f'(first replacement at {previous})')
                replacements[target] = where
            stock.append((root, target, place, order, build))
            continue
        if target is root or any(ancestor is root for ancestor in _owners(target)):
            raise DeclarationError(f'{where}: {attachment.tree} cannot be attached inside itself')
        if place == 'after':
            parent = target.parent
            if parent is None:
                raise DeclarationError(f"{where}: AFTER({attachment.target}) names a tree's root; attach where that tree is attached")
            at = parent.children.index(target) + 1
        else:
            parent = target
            if parent.kind not in CONTAINERS:
                raise DeclarationError(f'{where}: IN({attachment.target}) names a {parent.kind}, not a page or group')
            at = len(parent.children)
            while at:
                meta = placed.get(parent.children[at - 1])
                if meta is None or meta[0] is not None or meta[1] <= order:
                    break
                at -= 1
            target = None
        while target is not None and at < len(parent.children):
            meta = placed.get(parent.children[at])
            if meta is None or meta[0] is not target or meta[1] > order:
                break
            at += 1
        parent.children.insert(at, root)
        root.parent = parent
        placed[root] = (target, order)

    place_rank = {}
    for root, target, place, order, number in stock:
        place_rank.setdefault((target, place), number)
    stock.sort(key=lambda item: (place_rank[(item[1], item[2])], item[3], item[4]))
    attachments = [(root, target, place) for root, target, place, _, _ in stock]
    # A row names its own record only in a tree whose mod writes them all.
    records = set()
    setup_records = {node.record for node, binding in native if binding.list_name == 'image' and node.record}
    bank_roots = {node for node, binding in native if binding.list_name == 'custom_save'}
    bank_records = set()
    for node in bank_roots:
        if node.record not in setup_records or node.record in bank_records:
            raise DeclarationError(
                f'{node.where}: bank occurrence needs its own placement of an image entry {node.record}')
        bank_records.add(node.record)
    for node in _all(active):
        if node in bank_roots:
            continue
        for record in filter(None, (node.record, *node.records)):
            if record in records:
                raise DeclarationError(f'{node.where}: record {record} belongs to more than one menu occurrence')
            records.add(record)
        if id(node) in declared_roots or not (node.record or node.records):
            continue
        tree = next(owner for owner in _owners(node) if id(owner) in declared_roots)
        if not tree.record:
            raise DeclarationError(
                f'{node.where}: {node.path} names a RECORD, but the build writes the records '
                f'of {declared_roots[id(tree)]}; give that tree its own with FM_MENU_ATTACH')
        if node.limit and len(node.records) > node.limit[0]:
            raise DeclarationError(
                f'{node.where}: {node.path} names {len(node.records)} records, more than '
                f'the {node.limit[0]} rows its LIMIT reserves')

    for node in list(_all(active)):
        if node.kind != 'LINK':
            continue
        tree = next(owner for owner in (node, *_owners(node)) if id(owner) in declared_roots)
        # A standalone interface tree may include trees attached to its
        # groups. Follow ownership to the actual root before allowing a link.
        interface = tree.interface or any(owner.interface for owner in _owners(tree))
        if node.optional and (not interface or node.parent is None):
            raise DeclarationError(f'{node.where}: OPTIONAL is for a child LINK in an interface menu')
        if node.target in paths:
            if paths[node.target].kind == 'LINK':
                raise DeclarationError(
                    f'{node.where}: LINK({node.target}) names another link; name the node it reaches')
            continue
        if node.target in anchors:
            if not interface and node.target not in row_anchors:
                raise DeclarationError(
                    f'{node.where}: LINK({node.target}) names a page or menu, not a stock row')
            # The link's target is the anchor's id. Stock's own menus cannot
            # draw a link, so only a tree whose mod writes the records itself
            # may list a stock row again.
            if not interface and not tree.record:
                raise DeclarationError(
                    f'{node.where}: LINK({node.target}) names a stock row; only a tree attached '
                    "with RECORD can list one, as stock's own menus cannot draw a link")
            node.anchor = node.target
            node.anchor_id = ANCHOR_FIRST + anchors.index(node.target)
            continue
        if node.optional:
            node.parent.children.remove(node)
            paths.pop(node.path, None)
            continue
        raise DeclarationError(f'{node.where}: LINK({node.target}) names no declared node or anchor')
    # Number the nodes so that a node's children are consecutive.
    roots = [*dict.fromkeys(root for root, _, _ in attachments), *(root for root, _ in native)]
    nodes = [*roots, *(root for root in menus.values() if root.interface)]
    for node in nodes:
        if len(node.children) > 255:
            raise DeclarationError(f'{node.where}: {node.path} has more than 255 children')
        nodes += node.children
    if len(nodes) != sum(1 for _ in _all(active)):
        raise DeclarationError('a menu is attached only inside itself')
    if len(nodes) > LAST - FIRST + 1:
        raise DeclarationError('too many declared menu nodes')
    for number, node in enumerate(nodes, FIRST):
        node.number = number
    return Declarations(actions=[actions[name] for name in sorted(actions)], nodes=nodes,
                        attachments=attachments, views=sorted(views), paths=paths,
                        legacy_enrollments=sorted(legacy_enrollments,
                                                  key=lambda item: (item['kind'], item['identifier'], item['owner'])),
                        inputs=sorted(set(inputs)), feature_keys=feature_keys,
                        placements=[(attachment, None if roots_for[attachment] in omitted else roots_for[attachment])
                                    for attachment in places],
                        a7=a7, a7_linked=frozenset(map(component_owner, components)).intersection(A7_LINKED),
                        a7_profile=native_profile, a7_placements=native)


def _owners(node):
    while node.parent is not None:
        node = node.parent
        yield node


def _feature_key(declarations, node):
    """The feature that owns `node`'s tree (its mod's mod.json "feature"), or 0."""
    owner = next((parent for parent in (node, *_owners(node)) if parent.owner), None)
    return 0 if owner is None or owner.interface else declarations.feature_keys.get(owner.owner, 0)


def _record_head(declarations, name, kind, node):
    """The start of the lib/menu record the build writes for `node`.

    The header of records is compiled once for every mod, so a record names the
    feature of the mod that declared it: lib/menu leaves the row out while that
    feature is hidden, and on EXR II puts a stock row it replaces back
    (x70_menu_features_changed)."""
    key = _feature_key(declarations, node)
    return (f'X70_MENU_ITEM_OF_FEATURE({name}_item, {kind}, {key}u) = {{' if key
            else f'X70_MENU_ITEM({name}_item, {kind}) = {{')


def _all(roots):
    pending = list(roots)
    seen = set()
    while pending:
        node = pending.pop()
        if id(node) in seen:
            continue
        seen.add(id(node))
        yield node
        pending += node.children


def component_action_assets(components, target, body, declarations):
    """The action artwork the selected components' assets.json files declare for `target`.

    Each assets.json read is added to `declarations.inputs`. On an SD card body (`body`), a component
    whose backend section replaces its sources keeps only the artwork of actions still declared."""
    from decomp.tools.modassets import for_target, read_spec
    from decomp.tools.mod_menu_artwork import action_assets
    declared = {action.name for action in declarations.actions}
    assets = []
    # XPP's native menu reads artwork from its linked xpp_menu_item records.
    # The semantic actions map supplies artwork to the menu-tree frontend.
    for component in components if target.get('backend') != 'xpp' else ():
        path = ROOT / component / 'assets.json'
        manifest = next((ROOT / component / name for name in ('mod.json', 'lib.json')
                         if (ROOT / component / name).is_file()), None)
        manifest = json.loads(manifest.read_text()) if manifest else {}
        # Firmware-selected sources (interval-timer's X-E2S EXPOSURE SMOOTHING)
        # declare only some actions: artwork of the others is not this firmware's.
        replaced = target.get('name') in manifest.get('target_sources', {})
        if body is not None:
            section = body.section(manifest)
            # A backend that replaces a component's sources has none of the
            # actions the component's X70 artwork belongs to.
            if 'sources' in section and not section.get('bitmap_assets'):
                continue
            # With its bitmaps kept, the port declares only some of them: artwork of an
            # action its sources leave out (zone-focus's SET HYPERFOCAL) is not this body's.
            replaced = replaced or 'sources' in section
        if path.is_file():
            declarations.inputs.append(path)
            spec = read_spec(path)
            if for_target(spec, target, path):
                found = action_assets(spec.get('actions', {}), spec.get('icons', {}))
                assets.extend(asset for asset in found if not replaced or asset['action'] in declared)
    return assets


def generate(render):
    """Write the selected components' declaration files and input receipt."""
    import argparse
    import hashlib
    import sys
    parser = argparse.ArgumentParser()
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    parser.add_argument('--selection', type=Path, required=True)
    parser.add_argument('--compile-context', type=Path,
                        help='the build\'s preprocessor command for each source, by absolute path')
    arguments = parser.parse_args()
    compile_context = (json.loads(arguments.compile_context.read_text())
                       if arguments.compile_context else {})
    context = compile_context.get('sources')
    target = json.loads(arguments.target.read_text())
    if 'menu_profile_mods' in compile_context:
        target['menu_profile_mods'] = compile_context['menu_profile_mods']
    try:
        components = json.loads(arguments.selection.read_text())
        declarations = read(components, target=target, compile_context=context)
    except DeclarationError as error:
        sys.exit(f'menu declarations: {error}')
    # Artwork belongs to declared actions even when no menu row projects them.
    from decomp.tools.mod_menu_artwork import validate_actions
    body = None
    if target.get('backend') in ('xpp', 'xp4'):
        from decomp.tools import mod_sd_card_a7
        body = mod_sd_card_a7.body_for_target(target['name'],
                                              device_selector=target.get('device_selector'))
    assets = component_action_assets(components, target, body, declarations)
    try:
        # Those records carry no semantic artwork on X-Processor Pro, whose Q menu shows the names.
        if target.get('backend') != 'xpp':
            validate_actions(declarations.actions, assets)
    except ValueError as error:
        sys.exit(f'action artwork: {error}')
    for name, text in render(declarations, components, target):
        (arguments.out / name).write_text(text)
    from decomp.mods.lib.actions.fm_i18n import (LANGUAGES, MESSAGES, first_start_catalog, pack_extension,
                                                 text_inputs)
    first_start = first_start_catalog(target.get('firmware', target['name']))
    owner = pack_extension()[0]
    inputs = [*declarations.inputs, Path(__file__).resolve(),
              Path(__file__).resolve().with_name('fm_i18n.py'),
              # The translated text the headers carry, and the camera's
              # languages that choose it.
              *(sorted(MESSAGES.glob('*.json')) if MESSAGES.is_dir() else ()),
              *((first_start, LANGUAGES) if first_start else ()),
              # Its "targets" decide whether this body gets the pack.
              *((owner,) if owner else ()),
              # The longer runtime text manifests name (fm_i18n.text_files).
              *text_inputs()]
    arguments.inputs.write_text(json.dumps(
        {path.relative_to(ROOT).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
         for path in inputs}, sort_keys=True, indent=2) + '\n')


def action_header(declarations, pack=()):
    """fm_action_declarations.h: the action numbers and the table of actions,
    with `pack` (C lines, fm_i18n.pack_header_lines) before the table."""
    lines = ['/* Written by the build from the mods\' FM_ACTION declarations. */',
             '#ifndef FM_ACTION_DECLARATIONS_H', '#define FM_ACTION_DECLARATIONS_H', '']
    lines += [f'#define FM_ACTION_{action.name} {action.number:#06x}u' for action in declarations.actions]
    assignable = [a for a in declarations.actions if a.assign & (FM_ASSIGN_FN | FM_ASSIGN_Q)]
    control_actions = [action for action in declarations.actions if action.assign & FM_ASSIGN_CONTROL]
    control_count = len(control_actions)
    lines += [f'#define FM_MOD_CONTROL_ACTION_COUNT {control_count}u']
    lines.append('#define FM_MOD_CONTROL_ACTIONS(X)' + (' \\' if control_actions else ''))
    lines += [f'    X({action.name}, {json.dumps(action.saved_name or action.name)})' +
              (' \\' if index + 1 < len(control_actions) else '')
              for index, action in enumerate(control_actions)]
    legacy_actions = sorted({row['identifier'].lower() for row in declarations.legacy_enrollments
                             if row['kind'] == 'action'})
    lines.append('#define FM_LEGACY_QFN_ACTIONS(X)' + (' \\' if legacy_actions else ''))
    lines += [f'    X({json.dumps(name)})' + (' \\' if index + 1 < len(legacy_actions) else '')
              for index, name in enumerate(legacy_actions)]
    lines += [f'#define FM_MOD_ASSIGNABLE_COUNT {len(assignable)}u']
    entries = []
    for action in assignable:
        if action.command:
            entries.append(f'COMMAND({action.name}, FM_ACTION_{action.name}, {action.assign}, {action.fn_after})')
        else:
            capacity = action.option_limit if action.option_limit is not None else (999 if action.options else action.choices)
            kind = ('QFN_CHOICES' if action.assign & FM_ASSIGN_Q and action.assign & FM_ASSIGN_FN else
                    'Q_CHOICES' if action.assign & FM_ASSIGN_Q else 'FN_CHOICES')
            entries.append(f'{kind}({action.name}, FM_ACTION_{action.name}, {action.assign}, {capacity}, {action.fn_after})')
    lines.append('#define FM_MOD_QFN_BINDINGS(COMMAND, FN_CHOICES, Q_CHOICES, QFN_CHOICES)' + (' \\' if entries else ''))
    lines += ['    ' + entry + (' \\' if index + 1 < len(entries) else '') for index, entry in enumerate(entries)]
    lines += [*pack, '', '#ifdef FM_ACTION_TABLE', '#include "fm_action_declare.h"']
    lines += [f'extern const struct FM_ActionDecl FM_actionDecl_{action.name};' for action in declarations.actions]
    lines.append('const struct FM_ActionDecl *const FM_modActions[] = {')
    lines += [f'    &FM_actionDecl_{action.name},' for action in declarations.actions] or ['    0,']
    lines += ['};', f'const uint16_t FM_modActionCount = {len(declarations.actions)};']
    lines.append('const char *const FM_modActionNames[] = {')
    lines += [f'    "{action.name}",' for action in declarations.actions] or ['    0,']
    lines += ['};', '#endif', '', '#endif', '']
    return '\n'.join(lines)


def assignment_catalog(declarations):
    """The saved identities for assigned actions, from these declarations."""
    actions = [
        dict(identifier=action.name, saved_name=action.saved_name or action.name,
             assign=action.assign, owner=action.owner)
        for action in declarations.actions if action.assign
    ]
    actions.sort(key=lambda action: action['identifier'])
    return {'schema': 1, 'actions': actions,
            'legacy_enrollments': declarations.legacy_enrollments}


# A detail of at least this many options is shared by every row that has one (XP5 projection).
SHARED_DETAIL_FROM = 17


def menu_header(declarations):
    """fm_menu_declarations.h: the node numbers and the mod menu tables."""
    paths = declarations.paths
    actions = {action.name: action.number for action in declarations.actions}
    views = {name: number for number, name in enumerate(declarations.views, 1)}
    nodes = declarations.nodes
    lines = ['/* Written by the build from the mods\' FM_MENU declarations. */',
             '#ifndef FM_MENU_DECLARATIONS_H', '#define FM_MENU_DECLARATIONS_H', '',
             '#include "fm_action_declarations.h"', '']
    lines += [f'#define FM_MENU_{node.path.replace(".", "__")} {node.number:#06x}u'
              for node in nodes if node.name]
    # A computed list names no node, but a homonymous record for one of its
    # rows names the list in .tree_node: give it a number to write.
    lines += [f'#define FM_MENU_{node.path.replace(".(rows)", "__rows").replace(".", "__")} {node.number:#06x}u'
              for node in nodes if not node.name and node.kind == 'ROWS']
    lines += [f'#define FM_VIEW_{name} {number}u' for name, number in views.items()]
    # How many rows the FUJIMOD page projects: its direct VALUE and COMMAND children and the
    # VALUE and COMMAND members of each PAGE or GROUP child, however deeply they nest (the lists the XP5
    # projection builds). A page inside a list is a row of its list that has no options.
    page = paths.get('fujimod_page')
    if page is not None:
        def lists_of(node):
            yield node
            for child in node.children:
                if child.kind in ('PAGE', 'GROUP'):
                    yield from lists_of(child)
        lists = [page, *(nested for child in page.children if child.kind in ('PAGE', 'GROUP')
                         for nested in lists_of(child))]
        rows = [row for group in lists for row in group.children
                if row.kind in ('VALUE', 'COMMAND') or (group is not page and row.kind in ('PAGE', 'GROUP'))]
        limits = {action.name: action.option_limit or action.choices for action in declarations.actions}
        # A command opens one RUN row. If a choice table is external, let the
        # projection budget the target's maximum detail size for just that row.
        # A row whose detail is long shares one detail with every other long row: it keeps room for its own
        # value caption, and one long row keeps the options (the projection lends it to the row that opens).
        shown = [row for row in rows if row.kind in ('VALUE', 'COMMAND')]
        counts = [1 if row.kind == 'COMMAND' else limits.get(row.action, 0) for row in shown]
        links = len(rows) - len(shown)
        direct = sum(row.kind in ('VALUE', 'COMMAND') for row in page.children)
        openers = sum(any(row.kind in ('PAGE', 'GROUP') for row in group.children) for group in lists[1:])
        shared = [count for count in counts if count >= SHARED_DETAIL_FROM]
        lines += [f'#define FM_MENU_fujimod_page_rows {len(rows)}u',
                  f'#define FM_MENU_fujimod_page_options '
                  f'{sum(count for count in counts if count < SHARED_DETAIL_FROM) + max(shared, default=0)}u',
                  f'#define FM_MENU_fujimod_page_unbounded {counts.count(0)}u',
                  f'#define FM_MENU_fujimod_page_links {links}u',
                  f'#define FM_MENU_fujimod_page_direct {direct}u',
                  f'#define FM_MENU_fujimod_page_lists {len(lists) - 1}u',
                  f'#define FM_MENU_fujimod_page_openers {openers}u',
                  f'#define FM_MENU_fujimod_page_shared_from {SHARED_DETAIL_FROM}u',
                  f'#define FM_MENU_fujimod_page_shared_room {max(shared, default=0)}']
    lines += ['', '#ifdef FM_MENU_TABLE', '#include "fm_mod_menu.h"']
    if any(node.path == 'my_menu' for node in nodes):
        # Sparse slots need no repeated numeric IDs. ROWS and links have no
        # identity of their own, and this interface cannot pin its own nodes.
        # The table makes a declared node's portable path readable
        # (FM_ModMenu_reference); a build without the interface has no paths
        # to read, and menu-tree answers none.
        lines.append('#define FM_MOD_MENU_REFERENCES 1')
        lines.append(f'const char *const FM_modMenuReferences[{len(nodes)}] = {{')
        first = nodes[0].number
        for node in nodes:
            if (node.kind in ('PAGE', 'VALUE', 'COMMAND')
                    and node.path != 'my_menu' and not node.path.startswith('my_menu.')):
                lines.append(f'    [{node.number - first}] = "mod:{node.path}",')
        lines += ['};']
    lines += [f'void {name}(struct FM_Text *out);' for name in sorted({node.text for node in nodes if node.text})]
    lines += [f'enum FM_MenuStatus {name}(void);' for name in sorted({node.status for node in nodes if node.status})]
    # Interface links have no stock records of their own. Carry the target's
    # feature visibility into those links without touching the stock projection.
    # Each hook has space for a 16-bit index. The stable key needs 31 bits.
    link_features = {}
    feature_indices = {}
    for node in nodes:
        if (node.kind != 'LINK' or node.anchor
                or not any(parent.interface for parent in (node, *_owners(node)))):
            continue
        if not (key := _feature_key(declarations, paths[node.target])):
            continue
        link_features[node.number] = feature_indices.setdefault(key, len(feature_indices) + 1)
    lines.append('const uint32_t FM_modMenuFeatureKeys[] = {')
    lines += [f'    {key}u,' for key in feature_indices] or ['    0,']
    lines.append('};')
    lines += [f'void {name}(void);' for name in sorted(
        {node.enter for node in nodes if node.enter} | {node.leave for node in nodes if node.leave})]
    lines += [f'void {name}(struct FM_Icon *out);' for name in sorted({node.icon for node in nodes if node.icon})]
    lines += [f'void {node.label_fn}(struct FM_Text *out);' for node in nodes if node.label_fn]
    for node in nodes:
        if node.rows:
            lines += [f'int {node.rows[0]}(uint32_t parent);',
                      f'void {node.rows[1]}(uint32_t item, struct FM_MenuNode *out);']
            lines += [f'uint32_t {node.rows[2]}(uint32_t parent, int index);'] if len(node.rows) > 2 else []
            lines += [f'uint32_t {node.rows[3]}(uint32_t item);'] if len(node.rows) > 3 else []
    lines += [f'extern FM_MenuViewFunction *const FM_view_{name};' for name in views]
    records = []
    for node in nodes:
        if node.action:
            reference = actions[node.action]
        elif node.kind == 'LINK':
            # A link to a declared node names its number; a link to a stock
            # row names the anchor's id, which the provider makes an id of.
            reference = node.anchor_id if node.anchor else paths[node.target].number
        else:
            reference = 0
        parent = node.parent.number if node.parent else 0
        first = node.children[0].number if node.children else 0
        records.append(f'    {{{node.label or "0"}, {parent:#06x}, {first:#06x}, {reference:#06x}, '
                       f'{len(node.children)}, {KINDS[node.kind]}}}, /* {node.number:#06x} {node.path} */')
    lines.append('const struct FM_ModMenuNode FM_modMenuNodes[] = {')
    lines += records or ['    {0, 0, 0, 0, 0, 0},']
    lines += ['};', f'const uint16_t FM_modMenuNodeCount = {len(records)};']

    def table(kind, name, count, rows):
        lines.append(f'const {kind} {name}[] = {{')
        lines.extend(rows or ['    {0},'])
        lines.extend(['};', f'const uint16_t {count} = {len(rows)};'])

    table('struct FM_ModMenuAttachment', 'FM_modMenuAttachments', 'FM_modMenuAttachmentCount',
          [f'    {{{root.number:#06x}, FM_STOCK_MENU_PLACE_{anchor.upper()}, {PLACES[place]}}}, /* {root.path} */'
           for root, anchor, place in declarations.attachments])
    table('struct FM_ModMenuText', 'FM_modMenuTexts', 'FM_modMenuTextCount',
          [f'    {{{node.number:#06x}, {node.text or 0}, {node.label_fn or 0}}},'
           for node in nodes if node.text or node.label_fn])
    table('struct FM_ModMenuRows', 'FM_modMenuRows', 'FM_modMenuRowsCount',
          [f'    {{{node.number:#06x}, ' + ', '.join((*node.rows, '0', '0')[:4]) + '},'
           for node in nodes if node.rows])
    table('struct FM_ModMenuHooks', 'FM_modMenuHooks', 'FM_modMenuHookCount',
          [f'    {{{node.number:#06x}, {link_features.get(node.number, 0)}, {node.status or 0},'
           f' {node.enter or 0}, {node.leave or 0},'
           f' {node.icon or 0}}}, /* {node.path} */'
           for node in nodes if node.status or node.enter or node.leave or node.icon or node.number in link_features])
    table('struct FM_ModMenuViews', 'FM_modMenuViews', 'FM_modMenuViewsCount',
          [f'    {{{node.number:#06x}, {views.get(node.item_view, 0)}, {views.get(node.detail_view, 0)}}},'
           for node in nodes if node.item_view or node.detail_view])
    lines.append('FM_MenuViewFunction *const *const FM_menuViews[] = {')
    lines += [f'    &FM_view_{name},' for name in views] or ['    0,']
    lines += ['};', f'const uint16_t FM_menuViewCount = {len(views)};', '#endif', '', '#endif', '']
    return '\n'.join(lines)


def menu_catalog(declarations):
    """Serializable metadata for declared menu nodes and stock attachments.

    The menu manifest consumes this record so readers can name the same nodes
    the generated provider serves, without reconstructing declaration
    ownership or placement from compiled menu records.
    """
    actions = {action.name: action for action in declarations.actions}
    attached_order = {}
    positions = {}
    for root, anchor, place in declarations.attachments:
        key = (anchor, place)
        position = positions.get(key, 0)
        positions[key] = position + 1
        attached_order[id(root)] = position

    nodes = []
    for node in declarations.nodes:
        owner = node
        while owner is not None and not owner.owner:
            owner = owner.parent
        if owner is None:
            raise DeclarationError(f'{node.where}: menu node has no declaring tree owner')
        if node.parent is not None:
            order = node.parent.children.index(node)
            parent = node.parent.path
        else:
            order = node.order if node.order is not None else attached_order.get(id(node), 0)
            parent = None
        label = _literal(node.label) if node.label else None
        if label is None and node.action:
            action = actions.get(node.action)
            label = _literal(action.label) if action and action.label else None
        nodes.append(dict(
            name=node.path,
            identity=owner.owner+'/'+node.path,
            owner=owner.owner,
            id=node.number,
            kind=node.kind,
            label_text=label or '',
            parent=parent,
            order=order,
            action=node.action,
            target=node.target,
        ))

    attachments = []
    for root, anchor, place in declarations.attachments:
        attachments.append(dict(root=root.path, anchor=anchor, place=place,
                                order=root.order if root.order is not None else attached_order[id(root)],
                                record=root.record))
    return dict(schema=1, nodes=nodes, attachments=attachments)


def occurrence_catalog(declarations):
    """Durable names and optional omissions for the linked build."""
    names = {}
    for node in declarations.nodes:
        if not node.occurrence:
            continue
        owner = node if node.owner else next(parent for parent in _owners(node) if parent.owner)
        names[f'{owner.owner}/{node.occurrence}'] = dict(
            node=node.number, aliases=[f'{owner.owner}/{alias}' for alias in node.aliases])
    attachments = [
        dict(name=f'{place.owner}/{place.name}', target=place.target, place=place.place,
             optional=place.optional, node=node.number if node else None)
        for place, node in declarations.placements
    ]
    catalog = dict(schema=1, names=names, attachments=attachments)
    if declarations.a7_profile is not None:
        catalog['native_profile'] = declarations.a7_profile
        catalog['native_records'] = [
            dict(occurrence=node.occurrence, owner=node.owner, record=node.record,
                 list=binding.list_name, anchor=binding.key, mode=binding.mode)
            for node, binding in declarations.a7_placements if node.record
        ]
    return catalog


def a7_placement_header(declarations):
    """Translate semantic placements into the native engine's record fields."""
    header = ['/* Generated from checked stock menu occurrence bindings. */',
              '#ifndef FM_MENU_A7_PLACEMENTS_GENERATED_H', '#define FM_MENU_A7_PLACEMENTS_GENERATED_H']
    for root, row in declarations.a7_placements:
        record = root.record
        if not record:
            continue
        anchor = f'XPP_MENU_SETUP_AFTER_KEY({row.key:#x})' if row.mode == 'after' else '0'
        header.append(f'#define FM_A7_RECORD_{root.path} {record}')
        if row.mode == 'layout':
            header.append(f'#define FM_A7_STOCK_CHILD_{record} {row.child}')
        elif row.list_name == 'custom_save':
            header.append(f'#define FM_A7_BANK_AFTER_{record} {anchor}')
        else:
            header += [f'#define FM_A7_LIST_{record} XPP_MENU_SETUP_{row.list_name.upper()}',
                       f'#define FM_A7_AFTER_{record} {anchor}']
            if row.list_name == 'image':
                header.append(f'#define FM_A7_PARENT_{record} (&ui_shooting_menu_node)')
    return '\n'.join([*header, '#endif', ''])


PROJECTED = ('VALUE', 'COMMAND', 'INFO')
PAGE_ROWS = (*PROJECTED, 'PAGE')
ATTACHED = (*PAGE_ROWS, 'GROUP')


# The records of a computed list. Each place LIMIT reserves has a `row`, and
# when the list may hold pages, an `opener` that shows in its place while the
# list's child there is a page. On EXR II a list whose rows are never values
# (LIMIT's one option) has the opener alone: it runs a command, and opens a
# page. Every opener opens the list's one shared
# `page`, whose `page_row` records show the children of the row that opened it.
COMPUTED_NAMES = {'row': '__row{}', 'opener': '__row{}_page', 'page': '__page', 'page_row': '__page_row{}'}


def _record_symbol(node, part=None, row=None):
    """The C name of a projected record. A row computed while the camera runs
    has one record for each place LIMIT reserves, so each gets its own name."""
    name = node.path.replace('.(rows)', '__rows').replace('.', '__')
    name = re.sub(r'[^A-Za-z0-9_]+', '_', name)
    return name if part is None else name + COMPUTED_NAMES[part].format(row)


def menu_records(declarations):
    """Legacy record symbols and the tree nodes they represent."""
    bank = {node for node, binding in declarations.a7_placements if binding.list_name == 'custom_save'}
    return ({record: node.path for node in declarations.nodes if node not in bank
             for record in (node.record, *node.records) if record}
            | {f'{entry["name"]}_item': entry['node'].path
               for entry in _projection_plan(declarations)})


def _opener_alone(node):
    """Whether one EXR II record serves both kinds of row a computed list has."""
    return bool(node.limit[2]) and node.limit[1] == 1


def _computed_parts(node, row, paired):
    """The records one place of a computed list needs: its row, the opener of
    the list's page, or both when only the camera knows which it is."""
    _, _, page_rows, opens, _ = node.limit
    if not page_rows:
        return ['row']
    if opens is not None:
        return ['opener' if opens >> row & 1 else 'row']
    return ['row', 'opener'] if paired or not _opener_alone(node) else ['opener']


def _plan_walker(plan, paired=False):
    """place(root, keys, ...), which adds the records of a tree to `plan`. A
    `paired` target always needs a record of its own for a row that opens a page."""
    def listed(node):
        """(child, part, row) in the order a page lists them: a group's children
        in place, under the group itself when it has a label (its heading row),
        and a computed row once for each place its LIMIT reserves, twice when
        the list may hold pages. A ROWS without LIMIT is not listed, as nothing
        can give it stock's room, and neither is a tree whose mod writes its
        record itself."""
        for child in node.children:
            if child.record:
                continue
            if child.kind == 'GROUP':
                if child.label is not None:
                    yield child, None, None
                yield from listed(child)
            elif child.kind == 'ROWS':
                if child.limit:
                    for row in range(child.limit[0]):
                        for part in _computed_parts(child, row, paired):
                            yield child, part, row
            elif child.kind in PAGE_ROWS:
                yield child, None, None

    def page_keys(page):
        """{(id(child), part, row): key} for the rows a page lists: a row attached
        here with ORDER(n) keeps n as its key, and every other row takes the
        next free number in declaration order."""
        rows = list(listed(page))
        keys, taken = {}, {}
        for child, part, row in rows:
            if part is not None or child.order is None:
                continue
            if child.order in taken:
                raise DeclarationError(
                    f'{child.where}: {page.path} has two rows with key {child.order}')
            taken[child.order] = child
            keys[id(child), part, row] = child.order
        free = 1
        for child, part, row in rows:
            if part is None and child.order is not None:
                continue
            while free in taken:
                free += 1
            keys[id(child), part, row] = free
            taken[free] = child
            free += 1
        return keys

    def walk(node, guard, parent, key, after, root, part=None, row=None, replace=False):
        name = _record_symbol(node, part, row)
        entry = dict(guard=guard, parent=parent, key=key, after=after, node=node, root=root, replace=replace)
        if row == 0 and node.limit[2] and part == _computed_parts(node, 0, paired)[0]:
            # The shared page is declared before the rows that open it.
            page = _record_symbol(node, 'page')
            plan.append(dict(entry, name=page, parent=None, key=None, after=None, part='page', row=None))
            for place in range(node.limit[2]):
                plan.append(dict(entry, name=_record_symbol(node, 'page_row', place), after=None,
                                 parent=f'.parent_item = &{page}_item', key=str(place + 1),
                                 part='page_row', row=place))
        plan.append(dict(entry, name=name, part=part, row=row))
        if node.kind == 'PAGE':
            keys = page_keys(node)
            for child, child_part, child_row in listed(node):
                walk(child, guard, f'.parent_item = &{name}_item',
                     str(keys[id(child), child_part, child_row]), None, root, child_part, child_row)

    def place(root, guard, parent, keys, after, index, replace=False):
        """A tree attached to one of stock's pages. A group's rows are rows of
        that page, under its heading; each takes the next of `keys`."""
        if root.kind != 'GROUP':
            walk(root, guard, parent, next(keys), after, index, replace=replace)
            return
        if root.label is not None:
            walk(root, guard, parent, next(keys), after, index)
        for child, part, row in listed(root):
            walk(child, guard, parent, next(keys), after, index, part, row)

    return place


def _projection_plan(declarations):
    """Every record projection_header writes, in order: guard, record name,
    parent initializer, key expression, after expression, node, which of a
    computed list's records it is (COMPUTED_NAMES, or None) and its place
    there, replace, and root. The shared page of a computed list has no parent
    and no key: the rows that open it place it. A record that
    replaces a stock row takes that row's page and key, as AFTER takes them
    from the same per-body row-anchor facts."""
    if declarations.a7:
        return _a7_projection_plan(declarations)
    projected = [(root, anchor, place) for root, anchor, place in declarations.attachments
                 if root.kind in ATTACHED and not root.record]
    plan = []
    attach = _plan_walker(plan)
    places = itertools.count()

    for index, (root, anchor, place) in enumerate(projected):
        if place == 'replace':
            if root.kind == 'GROUP':
                raise DeclarationError(f'{root.where}: {root.path} is a group, which cannot take one row\'s place')
            guard = f'FM_PROJECTION_REPLACE_{anchor}'
            parent = f'.parent = FM_PROJECTION_REPLACE_PARENT_{anchor}'
            next(places)
            keys = iter([f'FM_PROJECTION_REPLACE_KEY_{anchor}'])
            after = None
        elif place == 'after':
            guard = f'FM_PROJECTION_AFTER_{anchor}'
            parent = f'.parent = FM_PROJECTION_AFTER_PARENT_{anchor}'
            keys = (f'FM_PROJECTION_AFTER_KEY_{anchor}({number})' for number in places)
            after = f'FM_PROJECTION_AFTER_{anchor}'
        else:
            guard = f'FM_PROJECTION_KEY_{anchor}'
            parent = f'.parent = FM_PROJECTION_PARENT_{anchor}'
            keys = (f'FM_PROJECTION_KEY_{anchor}({number})' for number in places)
            after = None
        attach(root, guard, parent, keys, after, index, replace=place == 'replace')
    return plan


def _row_label(node, actions):
    """A row's label as the C string literal its declaration wrote."""
    action = actions.get(node.action)
    value = node.label if node.kind in ('INFO', 'PAGE', 'GROUP') else action.label if action else None
    if value is None:
        raise DeclarationError(
            f'{node.where}: {node.path} needs a '
            f'{"title" if node.kind == "PAGE" else "label"} that is a string literal '
            'to show in the camera\'s own menus')
    if node.kind == 'GROUP':
        # Stock's headings are capitals; a group's label is a section
        # title an interface may set in its own case. Escapes keep theirs.
        value = re.sub(r'\\.|[a-z]', lambda found: found.group().upper()
                       if len(found.group()) == 1 else found.group(), value)
    return value


# Stock lists an X-Processor Pro or 4 occurrence can name, by the place
# fm_projection_places.h gives each one.
A7_ROW_LISTS = {'image': 'shooting', 'raw_conversion': 'raw_conversion', 'movie': 'movie',
                'shooting_setting': 'shooting_setting', 'af_mf': 'af_mf', 'setup': 'setup',
                'screen_setup': 'screen_setup', 'save_data': 'save_data', 'button_dial': 'button_dial'}
A7_LABEL_BYTES = 31
# Rows without an order follow the rows the camera and older mods place.
A7_FIRST_KEY = 0x200


def _a7_projection_plan(declarations):
    """The records an X-Processor Pro or 4 image writes, as _projection_plan's
    entries: trees attached IN a stock page, then AFTER a stock row."""
    plan = []
    attach = _plan_walker(plan, paired=True)
    free = itertools.count(A7_FIRST_KEY)
    places = [(root, anchor, None) for root, anchor, place in declarations.attachments if place == 'in']
    places += [(root, A7_ROW_LISTS[row.list_name], row if row.mode == 'after' else None)
               for root, row in declarations.a7_placements if not root.record]
    for index, (root, place, row) in enumerate(places):
        if root.record or root.kind not in ATTACHED:
            continue
        guard = f'FM_PROJECTION_LIST_{place}'
        # The rows of a group attached with ORDER(n) are numbered from n.
        keys = map(str, itertools.count(root.order)) if root.order is not None else (f'{key:#x}' for key in free)
        written = len(plan)
        attach(root, guard, f'.parent = &(const struct xpp_menu_list){{{guard}}}', keys,
               None if row is None else f'XPP_MENU_SETUP_AFTER_KEY({row.key:#x})', index)
        for entry in plan[written:]:
            entry['menu'] = root.path
    return plan


def a7_row_icons():
    """{action or page name: the stock-feel icon of its row}."""
    return json.loads(A7_ICON_NAMES.read_text())['rows']


def a7_projection_header(declarations):
    """fm_projection_a7_records.h: a native row record for each declared node
    the X-Processor Pro and 4 stock menus can draw. The rows read their nodes
    and apply through their actions (lib/menu-tree/xpp)."""
    actions = {action.name: action for action in declarations.actions}
    icons = a7_row_icons() if A7_ICONS in declarations.a7_linked else {}
    lines = ["/* Written by the build from the mods' FM_MENU_ATTACH declarations. */",
             '#ifndef FM_PROJECTION_A7_RECORDS_H', '#define FM_PROJECTION_A7_RECORDS_H', '',
             '#ifdef FM_PROJECTION_TABLE', '#include "fm_menu_declarations.h"']
    lines += [f'#define FM_PROJECTION_HAS_{name.removeprefix("lib-").replace("-", "_")} 1'
              for name in A7_LISTS if name in declarations.a7_linked]
    lines += ['#include "target/fm_projection_a7.h"', '#include "target/fm_projection_places.h"']
    if icons:
        lines.append('#include "xpp_stock_feel_icons.h"')
    if any(action.command and action.assign & FM_ASSIGN_FN for action in declarations.actions):
        lines.append('#include "actions.generated.h"')
    lines.append('')

    def value_text(name):
        lines.extend([f'FM_PROJECTION_TEXT({name}_text);',
                      f'static unsigned int {name}_value(const struct x70_menu_item *item)',
                      '{', f'    return FM_Projection_valueText(item, &{name}_text);', '}'])
        return f'.value_resource_fn = {name}_value,'

    def capacity(node, action):
        size = action.option_limit if action.option_limit is not None else action.choices
        if not size:
            raise DeclarationError(f'{node.where}: {node.path} needs .option_limit: this body\'s menu '
                                   'reserves room for each option when the camera is built')
        return size

    def shared_row(node, part, row):
        """The place whose choice storage a computed row shows: the first with as many options. A page's first row
        may offer more than the others, and a list whose LIMIT says which places open a page has no value there."""
        if part == 'page_row':
            return min(row, 1) if node.limit[4] != node.limit[1] else 0
        opens = node.limit[3] or 0
        return next(place for place in range(row + 1) if not opens >> place & 1)

    def computed(entry):
        """(kind, fields) of a record of a computed list, which reads its row
        from the tree. A row is a value, a command or text as its node says:
        FM_Projection_choices tells the engine which."""
        name, node, part = entry['name'], entry['node'], entry['part']
        if part == 'page':
            lines.append(f'static const struct x70_menu_page {name}_page = '
                         '{.title_text = FM_Projection_pageTitle};')
            return 'PAGE', ['.label = " ",', f'.page = &{name}_page,']
        place = 'PAGE_ROW' if part == 'page_row' else 'COMPUTED'
        fields = ['.label = " ", .label_text = FM_Projection_labelText,', value_text(name),
                  f'.context = FM_PROJECTION_{place}({node.number:#06x}u, {entry["row"]}u), /* {node.path} */',
                  '.visible = FM_Projection_visible,']
        if part == 'opener':
            return 'PAGE', [*fields, f'.open_page = &{_record_symbol(node, "page")}_item,']
        fields += ['.dynamic_choices = &FM_Projection_computedChoices,',
                   f'.choice_capacity = {node.limit[4 if part == "page_row" and entry["row"] else 1]}, '
                   '.choice_resource_fn = FM_Projection_choiceResource,',
                   '.activate = FM_Projection_activate,',
                   '.assignment_exclusions = XPP_MENU_EXCLUDE_FN | XPP_MENU_EXCLUDE_Q,']
        first = shared_row(node, part, entry['row'])
        if first != entry['row']:
            # One popup is open at a time, so the rows share the slots of the first one with their options.
            fields.append(f'.choice_values = &{_record_symbol(node, part, first)}_item,')
        return 'VALUE', fields

    guard = None
    plan = _a7_projection_plan(declarations)
    for entry in plan:
        # A body whose menu app draws a page itself keeps it out of stock's tables.
        wanted = entry['guard'], entry['menu']
        if wanted != guard:
            if guard is not None:
                lines += ['#endif', '']
            guard = wanted
            lines.append(f'#if defined({entry["guard"]}) && !defined(FM_PROJECTION_OMITS_{entry["menu"]})')
        name, node = entry['name'], entry['node']
        body = [f'{entry["parent"]},', f'.key = {entry["key"]},'] if entry['parent'] else []
        if entry['after']:
            body.append(f'.setup_after_key = {entry["after"]},')
        kind = node.kind
        if entry['part'] is not None:
            kind, fields = computed(entry)
            body += fields
        else:
            action = actions.get(node.action)
            label = _row_label(node, actions)
            if len(_literal(label).encode()) > A7_LABEL_BYTES:
                raise DeclarationError(f'{node.where}: {node.path}: this body\'s menu shows {A7_LABEL_BYTES} '
                                       f'bytes of a label; {label} is longer')
            body.append(f'.label = {label},')
            icon = icons.get(node.action or node.path)
            if icon:
                body.append(f'.icon_resource = FM_STOCK_ICON({icon}),')
            elif node.icon:
                lines += [f'void {node.icon}(struct FM_Icon *out);',
                          f'static unsigned int {name}_icon(const struct x70_menu_item *item)',
                          '{', '    struct FM_Icon icon = {0};', '    (void)item;',
                          f'    {node.icon}(&icon);', '    return icon.value;', '}']
                body.append(f'.icon_resource_fn = {name}_icon,')
            if node.kind == 'PAGE':
                lines.append(f'static const struct x70_menu_page {name}_page = {{.title = {label}}};')
                body.append(f'.page = &{name}_page,')
                if node.text:
                    body.append(value_text(name))
            elif node.kind == 'GROUP':
                body.append('.heading = 1,')
            elif node.kind == 'INFO':
                body += [value_text(name), '.activate = FM_Projection_show,']
            elif node.kind == 'COMMAND':
                body.append('.activate = FM_Projection_activate,')
                if node.text:
                    body.append(value_text(name))
                if action.assign & FM_ASSIGN_FN:
                    identity = (action.saved_name or action.name).upper()
                    body.append(f'.fn_action = FM_Projection_run, .fn_action_identity = X70_ACTION_{identity},')
                    if action.fn_after:
                        body.append(f'.fn_after_key = XPP_MENU_FN_AFTER_X70({action.fn_after}),')
            else:
                if action.short_label:
                    body.append(f'.short_label = {action.short_label},')
                body += [f'.dynamic_choices = &FM_Projection_{"restoredChoices" if action.restore else "choices"},',
                         f'.choice_capacity = {capacity(node, action)},']
                if node.text:
                    body.append(value_text(name))
                excluded = [f'XPP_MENU_EXCLUDE_{list_name}' for list_name, bit in
                            (('FN', FM_ASSIGN_FN), ('Q', FM_ASSIGN_Q)) if not action.assign & bit]
                if excluded:
                    body.append(f'.assignment_exclusions = {" | ".join(excluded)},')
                title = action.short_label
                if title and action.assign & (FM_ASSIGN_FN | FM_ASSIGN_Q) and title != label and \
                        len(_literal(title)) >= len(_literal(label)):
                    # COLOR on the page HALATION is HALATION COLOR in a button's list, where no page says whose
                    # color it is. A short label that only saves room (SURROUND) is no such name.
                    lines += ['#ifdef FM_BUTTONS_TAKE_WORDED_SETTINGS', f'XPP_MENU_TEXT({name}_title, {title});', '#endif']
                    body.append('#ifdef FM_BUTTONS_TAKE_WORDED_SETTINGS\n'
                                f'    .assignment_title_resource = XPP_MENU_TEXT_WORD({name}_title),\n#endif')
            body += [f'.context = FM_PROJECTION_NODE(FM_MENU_{name}),', '.visible = FM_Projection_visible,']
        if kind != 'GROUP' and any(owner.set_up_reset for owner in (node, *_owners(node))):
            body.append('.set_up_reset = 1,')
        lines += [_record_head(declarations, name, kind, node),
                  *(field if field.startswith('#') else f'    {field}' for field in body), '};', '']
    if guard is not None:
        lines += ['#endif', '']
    placed = {entry['node'].action for entry in plan if entry['part'] is None and entry['node'].kind == 'COMMAND'}
    for action in declarations.actions:
        if action.command and action.assign & FM_ASSIGN_FN and action.name not in placed:
            lines += _a7_fn_record(declarations, action, icons, plan)
    lines += ['#endif', '', '#endif', '']
    return '\n'.join(lines)


def _a7_fn_record(declarations, action, icons, plan):
    """A command assigned to Fn that no menu shows: stock's FUNCTION (Fn) SETTING lists a record on no page, and an
    assignment sheet with tabs files it under the list its feature's own rows are in."""
    name = f'{action.name}_fn'
    icon, key = icons.get(action.name), declarations.feature_keys.get(action.owner)
    lines = []
    if key:
        lines += [f'static int {name}_visible(const struct x70_menu_item *item)',
                  '{', '    (void)item;', f'    return !fm_feature_hidden({key}u);', '}']
    identity = (action.saved_name or action.name).upper()
    body = [f'.label = {action.label},',
            *([f'.icon_resource = FM_STOCK_ICON({icon}),'] if icon else []),
            f'.fn_action = FM_Projection_fnRun, .fn_action_identity = X70_ACTION_{identity},',
            *([f'.fn_after_key = XPP_MENU_FN_AFTER_X70({action.fn_after}),'] if action.fn_after else []),
            f'.context = FM_ACTION_{action.name},',
            *([f'.visible = {name}_visible,'] if key else [])]
    lists = [entry['guard'] for entry in plan if key and _feature_key(declarations, entry['node']) == key
             and entry['guard'].startswith('FM_PROJECTION_LIST_')]
    for index, name_of_list in enumerate(dict.fromkeys(lists)):
        body.append(f'#{"elif" if index else "if"} defined({name_of_list})\n    .assignment_list = {name_of_list},')
    if lists:
        body.append('#endif')
    return [*lines, f'X70_MENU_ITEM({name}_item, COMMAND) = {{', *(field if field.startswith('#') else f'    {field}' for field in body), '};', '']


def projection_header(declarations):
    """fm_projection_records.h: a lib/menu record for each declared node that
    stock's own menus can draw (lib/menu-tree DESIGN.md, "Stock's own menus").

    A record is written for a menu attached IN a stock page, AFTER a stock
    row, or REPLACEing one, whose root is a page, a value, a command, a row
    of text or a group. A page's children become its rows: groups are
    flattened, a computed list has the records its LIMIT reserves, and links
    are left out. The body says which anchors take
    records and what keys they get (fm_projection_keys.h): an anchor it names
    no key for takes none."""
    actions = {action.name: action for action in declarations.actions}
    plan = _projection_plan(declarations)
    lines = ["/* Written by the build from the mods' FM_MENU_ATTACH declarations. */",
             '#ifndef FM_PROJECTION_RECORDS_H', '#define FM_PROJECTION_RECORDS_H', '',
             '#ifdef FM_PROJECTION_TABLE', '#include "fm_menu_declarations.h"',
             '#include "fm_projection.h"', '#include "fm_projection_keys.h"', '']

    def feature_key(node):
        """The declaring mod's feature key for this record, or 0 when it is
        always shown. A projected record must carry its mod's feature so
        lib/menu's x70_menu_item_shown_by_feature leaves it out while the
        feature is hidden, exactly as a hand-written record does."""
        for owner in (node, *_owners(node)):
            if owner.owner in declarations.feature_keys:
                return declarations.feature_keys[owner.owner]
        return 0

    def label(node):
        return _row_label(node, actions)

    def behavior(node):
        action = actions.get(node.action)
        # lib/menu sizes a record's choices when the camera is built.
        capacity = (action.option_limit if action.option_limit is not None
                    else action.choices or 999) if action else 0
        if node.kind == 'VALUE':
            fields = ['.dynamic_choices = &FM_Projection_choices, '
                      f'.choice_capacity = {capacity},',
                      # A row's option keeps the name it saves under, whether
                      # or not stock's Q can be given the row.
                      '.choice_name = FM_Projection_choiceName,']
            if action and action.short_label:
                fields.append(f'.short_label = {action.short_label},')
            # The provider supplies both fixed and computed option artwork.
            if action:
                fields.append('.choice_resource_fn = FM_Projection_choiceResource,')
            # Only an action that declares a preview is asked to show a staged
            # choice, and to take it back when stock discards it.
            if action and action.preview:
                fields.append('.staged_changed = FM_Projection_staged, '
                              '.staged_discarded = FM_Projection_discarded,')
            if node.text:
                fields.append('.value_text = FM_Projection_valueText,')
                fields.append('.value_resource_fn = FM_Projection_valueResource,')
            return fields
        if node.kind == 'COMMAND':
            fields = ['.activate = FM_Projection_activate,']
            if node.text:
                fields.append('.value_text = FM_Projection_valueText,')
            return fields
        if node.kind == 'GROUP':
            # A label-only row over the group's rows, in stock's heading style.
            return ['.heading = 1,']
        return ['.value_text = FM_Projection_valueText,']

    def capacity_of(action):
        return action.option_limit if action.option_limit is not None else action.choices

    def option_identities(node):
        """The stable name of every option of a value stock's Q can be given:
        each fixed choice's own name (or its caption), or a computed action's
        declared names. (capacity, names), or None when the action does not
        name every option this way (a computed action may name each option
        from its .option function instead)."""
        action = actions.get(node.action)
        if not action or not capacity_of(action):
            return None
        capacity = capacity_of(action)
        if action.options:
            names = action.option_names
        elif action.captions and len(action.names) == len(action.captions):
            names = tuple(name or caption for caption, name in zip(action.captions, action.names))
        else:
            return None
        return (capacity, names) if len(names) == capacity else None

    def computed(entry):
        """A record of a computed list: stock's table holds the room LIMIT
        reserves, and each record reads its row from the tree when stock asks.
        Its node is the list's child at that place, or on the shared page the
        child at that place of the row that opened it; the tree id is the
        number of the ROWS it belongs to."""
        name, node, part, row = entry['name'], entry['node'], entry['part'], entry['row']
        if node.limit[4] > node.limit[1]:
            # The page's rows show the first one's choice storage.
            raise DeclarationError(f'{node.where}: LIMIT gives a page\'s rows more options than its first')
        tree = f'    .tree_node = {node.number:#06x}u, /* {node.path} */'
        if part == 'page':
            return [f'static const struct x70_menu_page {name}_page = {{.title_text = FM_Projection_pageTitle}};',
                    _record_head(declarations, name, 'PAGE', node), '    .label = " ",',
                    f'    .page = &{name}_page,', tree, '};', '']
        # stock draws a row's label from the text resource
        # x70_menu_item_label_resource builds, and lib/menu builds one
        # only for a record with a label of its own: the resource reads
        # label_text when stock draws it, so the label holds a space.
        body = [f'    {entry["parent"]},', f'    .key = {entry["key"]},',
                '    .label = " ",',
                '    .label_text = FM_Projection_labelText,',
                '    .icon_resource_fn = FM_Projection_iconResource,',
                '    .visible = FM_Projection_visible, .disabled = FM_Projection_disabled,',
                '    .value_text = FM_Projection_valueText,']
        if entry['after']:
            body.append(f'    .after = {entry["after"]},')
        if part == 'opener':
            body += [f'    .open_page = &{_record_symbol(node, "page")}_item,', f'    .context = {row + 1},']
            if _opener_alone(node):
                body.append('    .activate = FM_Projection_activate,')
            return [_record_head(declarations, name, 'PAGE', node), *body, tree, '};', '']
        body += ['    .dynamic_choices = &FM_Projection_choices,',
                 f'    .choice_capacity = {node.limit[1]},',
                 '    .choice_name = FM_Projection_choiceName,',
                 '    .activate = FM_Projection_activate,']
        if part == 'page_row':
            body.append(f'    .context = FM_PROJECTION_PAGE_ROW({row}),')
        else:
            body.append(f'    .context = {row + 1},')
        if shared(entry) and row:
            # One popup is open at a time, so the rows share the first one's
            # choice storage: FM_Projection_choices answers for the open row.
            body.append(f'    .choice_values = &{_record_symbol(node, part, 0)}_item,')
        return [_record_head(declarations, name, 'VALUE', node), *body, tree, '};', '']

    def shared(entry):
        """Whether lib/menu draws a row's value by itself rather than from
        its choice storage: a row of a page, and of BUTTON/DIAL SETTING."""
        return entry['parent'].startswith('.parent_item') or entry['guard'].endswith('_button_dial')

    guard = None
    for entry in plan:
        if entry['guard'] != guard:
            if guard is not None:
                lines += ['#endif', '']
            guard = entry['guard']
            lines.append(f'#ifdef {guard}')
        name, node = entry['name'], entry['node']
        if entry['part'] is not None:
            lines += computed(entry)
            continue
        if node.kind == 'PAGE':
            lines.append(f'static const struct x70_menu_page {name}_page = {{ {label(node)} }};')
        body = [f'    {entry["parent"]},', f'    .key = {entry["key"]},',
                f'    .label = {label(node)},']
        if entry['replace']:
            # lib/menu replaces the stock row with this key, as a hand-written
            # record does.
            body.append('    .replace_stock = 1,')
        if node.kind == 'PAGE':
            body += [f'    .page = &{name}_page,']
            if node.text:
                body += ['    .value_text = FM_Projection_valueText,']
        else:
            action = actions.get(node.action)
            if node.kind == 'VALUE' and action and action.assign & FM_ASSIGN_Q:
                # Stock's Q lists an option by its own name. A fixed choice
                # has one the build can write; an option computed while the
                # camera runs gives its own through FM_ActionOption.name, which
                # the record's .choice_name answers, so no table is required.
                identities = option_identities(node)
                if identities is not None:
                    capacity, names = identities
                    lines += [f'static const char *const {name}_option_names[{capacity}] = {{',
                              *[f'    {json.dumps(option_name)},' for option_name in names],
                              '};', '']
                    body.append(f'    .option_names = {name}_option_names,')
                elif not action.options:
                    raise DeclarationError(
                        f'{node.where}: {node.path} is assigned to Q and needs a name for '
                        'every option: a fixed choice without one uses its caption, '
                        'and a computed action names them with .option_names')
            body += [f'    {field}' for field in behavior(node)]
        if node.icon:
            # lib/menu asks for a row's icon while it builds its tables, before
            # the menu tree can be read, so the record asks the node's own
            # function and not the tree.
            lines += [f'void {node.icon}(struct FM_Icon *out);',
                      f'static unsigned int {name}_icon(const struct x70_menu_item *item)',
                      '{', '    struct FM_Icon icon = {0};', '    (void)item;',
                      f'    {node.icon}(&icon);', '    return icon.value;', '}']
            body += [f'    .icon_resource_fn = {name}_icon,']
        elif node.kind in ('VALUE', 'COMMAND'):
            body += ['    .icon_resource_fn = FM_Projection_iconResource,']
        if entry['after']:
            body += [f'    .after = {entry["after"]},']
        body += ['    .visible = FM_Projection_visible, .disabled = FM_Projection_disabled,',
                 f'    .tree_node = FM_MENU_{name},']
        lines += [_record_head(declarations, name, node.kind, node), *body, '};', '']
    if guard is not None:
        lines += ['#endif', '']
    # Which record stands for which node, for a tool that knows rows by record.
    # A tree attached with RECORD is stood for by the record its mod wrote,
    # and so is a row of a computed list whose places name records.
    own = {}
    for node in declarations.nodes:
        for record in (node.record, *node.records):
            if record:
                own.setdefault(record, node.number)
    lines += [f'extern const struct x70_menu_item {record};' for record in own]
    # Every record in the order of the node it stands for, so
    # FM_Projection_record finds a node's by halving: a record the build
    # writes names its node in tree_node, as a mod's RECORD names the node it
    # is attached with, and a computed list's records name the list and keep
    # the order of their places. A node's own records come before its mod's.
    # A guard leaves its mod's records out and the rest stay in order.
    entries = sorted([(entry['node'].number, 0, entry['guard'], f'&{entry["name"]}_item') for entry in plan]
                     + [(number, 1, None, f'&{record}') for record, number in own.items()],
                     key=lambda entry: entry[:2])
    runs = [(guard, [entry[3] for entry in run])
            for guard, run in itertools.groupby(entries, key=lambda entry: entry[2])]

    def guarded(guard, body):
        return [f'#ifdef {guard}', *body, '#endif'] if guard else body
    lines.append('const struct x70_menu_item *const FM_projectionRecords[] = {')
    for guard, names in runs:
        lines += guarded(guard, [f'    {name},' for name in names])
    lines += ['    0,', '};', '']
    lines.append('const uint16_t FM_projectionRecordCount = 0')
    for guard, names in runs:
        lines += guarded(guard, [f'    + {len(names)}'])
    lines += [';', '']
    lines += ['#endif', '', '#endif', '']
    return '\n'.join(lines)


def projection_record_actions(declarations):
    """{record symbol: declared action name} for each projected row."""
    return {f'{entry["name"]}_item': entry['node'].action
            for entry in _projection_plan(declarations) if entry['node'].action}


def projection_record_action_ids(declarations):
    """{record symbol: stable declared action id} for each projected row."""
    action_ids = {action.name: action.number for action in declarations.actions}
    return {record: action_ids[name] for record, name in projection_record_actions(declarations).items()}


def projection_record_captions(declarations):
    """{record symbol: its options' captions and names} for the projected rows
    whose action lists fixed choice captions or names its computed options."""
    actions = {action.name: action for action in declarations.actions}
    result = {}
    for record, action_name in projection_record_actions(declarations).items():
        action = actions.get(action_name)
        if action and action.choices and len(action.captions) == action.choices:
            names = (action.names if len(action.names) == len(action.captions)
                     else (None,) * len(action.captions))
            result[record] = [dict(caption=caption, name=name or caption)
                              for caption, name in zip(action.captions, names)]
        elif action and action.option_names:
            result[record] = [dict(name=name) for name in action.option_names]
    return result


def projection_record_owners(declarations):
    """{record symbol: the mod or library whose declaration it stands for}.
    The records are compiled in one library; a row belongs to whoever
    declared its tree."""
    def owner(node):
        while node is not None and not node.owner:
            node = node.parent
        return node.owner if node is not None else ''
    return {f'{entry["name"]}_item': owner(entry['node']) for entry in _projection_plan(declarations)
            if owner(entry['node'])}


def projection_key_header(declarations):
    """fm_projection_record_keys.h: each projected record's key by name,
    under the same guard as the record."""
    lines = ["/* Written by the build from the mods' FM_MENU_ATTACH declarations. */",
             '#ifndef FM_PROJECTION_RECORD_KEYS_H', '#define FM_PROJECTION_RECORD_KEYS_H', '',
             '#include "fm_projection_keys.h"', '']
    guard = None
    for entry in _projection_plan(declarations):
        if entry['guard'] != guard:
            if guard is not None:
                lines += ['#endif', '']
            guard = entry['guard']
            lines.append(f'#ifdef {guard}')
        if entry['key'] is None:
            continue
        lines.append(f'#define FM_PROJECTION_RECORD_KEY_{entry["name"]}_item {entry["key"]}')
    if guard is not None:
        lines += ['#endif', '']
    lines += ['#endif', '']
    return '\n'.join(lines)


def projection_files(declarations):
    """The projection headers the build writes beside each other, the declared
    options it read for the projected rows, each with its caption and its
    stable name, and who declared each row. They are a generated output so the
    post-link menu manifest reads them here instead of running the
    declarations reader a second time."""
    captions = projection_record_captions(declarations)
    owners = projection_record_owners(declarations)
    actions = projection_record_action_ids(declarations)
    headers = ([('fm_projection_a7_records.h', a7_projection_header(declarations))] if declarations.a7 else
               [('fm_projection_records.h', projection_header(declarations)),
                ('fm_projection_record_keys.h', projection_key_header(declarations))])
    return [*headers,
            ('fm_projection_captions.json', json.dumps(captions, sort_keys=True, indent=2) + '\n'),
            ('fm_projection_owners.json', json.dumps(owners, sort_keys=True, indent=2) + '\n'),
            ('fm_projection_actions.json', json.dumps(actions, sort_keys=True, indent=2) + '\n')]
