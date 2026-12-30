"""Owner documentation from each selected mod's docs.toml (decomp/mods/DOCS.md).

Checks every docs.toml against the schema and the compiled menu inventory,
then resolves each menu reference to the label and path the camera shows.
Stock English captions are loaded at boot, so resolution uses a booted camera,
exactly as walkthrough text does. A build writes the menu inventory and the
resolved labels to a labels file; release validation keeps one per body in
the release tree (`validation/menu-labels-<firmware>.json`), so a docs-only
change regenerates from a release's labels without building or booting.
Output is docs.json for the website (DOCS-OUTLINE.md, "Website").
"""
from tools.walkthroughs.card_json import card_json
from contextlib import contextmanager
import json
import re
import tomllib
from contextlib import contextmanager, nullcontext
from dataclasses import dataclass
from functools import cache
from pathlib import Path

SCHEMA = 1
ROOT = Path(__file__).resolve().parents[2]
MODS = ROOT/'decomp/mods'
MANUAL = MODS/'manual'
MANUAL_DATA = ROOT/'fujimod/apps/web/src/docs/manual.generated.json'
SD_BOOT_BUTTONS = '{{sd_boot_buttons}}'
PAGE_ID = re.compile(r'[a-z][a-z0-9]*(?:-[a-z0-9]+)*')
MENU_TEMPLATE = re.compile(r'\{[a-z][a-z0-9_-]*\}', re.IGNORECASE)
TREE_KINDS = dict(PAGE='page', VALUE='value', COMMAND='command',
                  GROUP='group', INFO='info', LINK='link')
MENU_KINDS = frozenset(TREE_KINDS.values())
GROUPS = ('photography', 'videography', 'recipes', 'system')
IDENT = re.compile(r'[a-z][a-z0-9_]*')
MENU_NAME = re.compile(r'[a-z][a-z0-9_]*(?:\.[a-z][a-z0-9_]*)*')      # a row, or a row of a page such as fujimod_setup.backup
RATIO = re.compile(r'[1-9][0-9]*(?:\.[0-9]+)?:[1-9][0-9]*(?:\.[0-9]+)?')
FEATURE_KEYS = {'id', 'menu', 'stock_menu', 'stock_key', 'title', 'name', 'group', 'order',
                'icon', 'summary', 'where', 'path', 'hidden', 'controls', 'targets'}
CONTROL_KEYS = {'menu', 'stock_menu', 'stock_key', 'primary', 'choices', 'stock', 'icons', 'actions', 'targets'}
CREDIT_KEYS = {'world_premiere', 'inspired_by', 'thanks'}
FEATURE_KEYS |= CREDIT_KEYS
CHOICE_KEYS = {'menu', 'stock_menu', 'stock_key', 'label', 'summary', 'targets'} | CREDIT_KEYS
CARD_KEYS = ({'id', 'menu', 'stock_menu', 'stock_key', 'summary', 'related', 'manual', 'changes', 'choices',
              'drive_mode', 'outline', 'photo_frame',
              'choice_credits', 'targets'} | CREDIT_KEYS)
INLINE = re.compile(r'\\(.)|\*\*(.+?)\*\*|\*(.+?)\*|\[(.+?)\]\((\S+?)\)')


def photo_frame(table, where):
    """A card's photo frame: a fraction of the screen's height, at least
    min_height CSS pixels, filled by the photo around the focus point
    (fractions of the photo's width and height)."""
    frame = table.get('photo_frame')
    if frame is None:
        return None
    number = (int, float)
    if (not isinstance(frame, dict) or set(frame) != {'screen_height', 'min_height', 'focus'}
            or not isinstance(frame['screen_height'], number) or not 0 < frame['screen_height'] <= 1
            or not isinstance(frame['min_height'], number) or frame['min_height'] < 0
            or not isinstance(frame['focus'], list) or len(frame['focus']) != 2
            or not all(isinstance(x, number) and 0 <= x <= 1 for x in frame['focus'])):
        raise DocsError(f'{where}: photo_frame is {{ screen_height = F, min_height = PX, focus = [x, y] }}'
                        ' with F, x and y from 0 to 1')
    return dict(screen_height=frame['screen_height'], min_height=frame['min_height'],
                focus=list(frame['focus']))


# Drive modes a card's row works in, shown as the drive mode's icon.
DRIVE_MODES = ('single',)


class DocsError(ValueError):
    pass


def read(mods, root=MODS):
    """(mod, document) for every selected mod with a docs.toml, in selection order."""
    out = []
    for mod in mods:
        path = root/mod/'docs.toml'
        if path.is_file():
            try:
                out.append((mod, tomllib.loads(path.read_text())))
            except (UnicodeError, tomllib.TOMLDecodeError) as error:
                raise DocsError(f'{path}: {error}') from None
    return out


MENU_ALIASES = 'docs-menu-aliases.json'
ALIAS_DOCUMENT_TABLES = ('feature', 'card', 'choice', 'row', 'hide', 'page')


def menu_aliases_path(target):
    """A body's hand-authored menu alias table, firmware/<model>/<version>/docs-menu-aliases.json,
    or None for a target that is no registered firmware or has no table."""
    from tools import firmware_registry
    if target is None:
        return None
    try:
        directory = Path(firmware_registry.load(target)['_dir'])
    except firmware_registry.RegistryError:
        return None
    path = directory/MENU_ALIASES
    return path if path.is_file() else None


def _alias_entry(value, where):
    if not isinstance(value, dict):
        raise DocsError(f'{where}: an alias is a table')
    _keys(value, {'menu', 'absent', 'reason'}, where)
    reason = value.get('reason')
    if not isinstance(reason, str) or not reason.strip():
        raise DocsError(f'{where}: every alias gives its reason')
    if ('menu' in value) == ('absent' in value):
        raise DocsError(f'{where}: an alias names a menu row or is absent: true, not both')
    if 'absent' in value:
        if value['absent'] is not True:
            raise DocsError(f'{where}: absent must be true')
        return None
    if not isinstance(value['menu'], str) or not value['menu']:
        raise DocsError(f'{where}: menu must name a row of the build')
    return value['menu']


def read_menu_aliases(path, target):
    """{(old name, mod or None): new name or None (absent)} from a body's alias table.

    The table maps a menu name the mod documents use (written for another body)
    to the row of this body's built menu tree that plays its role, or declares it
    absent: the documents' entries naming it are left out for this body. A
    `by_mod` table overrides the entry for one mod's documents."""
    try:
        data = json.loads(Path(path).read_text())
    except (OSError, ValueError) as error:
        raise DocsError(f'{path}: {error}') from None
    if not isinstance(data, dict):
        raise DocsError(f'{path}: not a table')
    _keys(data, {'schema', 'firmware_id', 'note', 'aliases'}, str(path))
    if data.get('schema') != 1:
        raise DocsError(f'{path}: schema must be 1')
    if data.get('firmware_id') != target:
        raise DocsError(f'{path}: firmware_id {data.get("firmware_id")!r} is not {target!r}')
    aliases = data.get('aliases')
    if not isinstance(aliases, dict) or not aliases:
        raise DocsError(f'{path}: aliases maps old menu names to their entries')
    out = {}
    for name, value in aliases.items():
        where = f'{path.name} {name}'
        if not MENU_NAME.fullmatch(name):
            raise DocsError(f'{where}: an old menu name is a snake_case name')
        by_mod = value.pop('by_mod', None) if isinstance(value, dict) else None
        out[(name, None)] = _alias_entry(value, where)
        if by_mod is not None:
            if not isinstance(by_mod, dict) or not by_mod:
                raise DocsError(f'{where}: by_mod maps a mod to its entry')
            for mod, entry in by_mod.items():
                out[(name, mod)] = _alias_entry(entry, f'{where} by_mod {mod}')
    return out


def apply_menu_aliases(documents, menus, aliases, *, target=None, path='menu aliases'):
    """Documents with each old menu name replaced as the body's alias table says.

    Only names the build lacks are looked up, and only in entries that apply to
    target. An absent name leaves out the entry naming it: the feature, card,
    choice, row, hide or page; the control; or the feature's `where`. Strict: an
    alias must point at a row of the build, must not alias a name the build has,
    and must be used by some document."""
    if not aliases:
        return documents
    for (name, mod), new in aliases.items():
        label = f'{path}: {name}' + (f' (by_mod {mod})' if mod else '')
        if name in menus:
            raise DocsError(f'{label}: the build has this row; remove the alias')
        if new is not None and new not in menus:
            raise DocsError(f'{label}: {new} is not a row of the build')
    used = set()

    def look_up(name, mod):
        if name in menus:
            return False, name
        for key in ((name, mod), (name, None)):
            if key in aliases:
                used.add(key)
                return True, aliases[key]
        return False, name

    out = []
    for mod, document in documents:
        document = dict(document)
        for kind in ALIAS_DOCUMENT_TABLES:
            if kind not in document:
                continue
            tables = []
            for index, table in enumerate(document[kind]):
                if not isinstance(table, dict) or not _applies(table, target, f'{mod} {kind} {index}'):
                    tables.append(table)
                    continue
                table = dict(table)
                if isinstance(table.get('menu'), str):
                    found, new = look_up(table['menu'], mod)
                    if found and new is None:
                        continue
                    table['menu'] = new
                if kind == 'feature' and isinstance(table.get('where'), str):
                    found, new = look_up(table['where'], mod)
                    if found and new is None:
                        del table['where']
                    else:
                        table['where'] = new
                elif kind == 'feature' and isinstance(table.get('where'), list):
                    # One place per menu layout: each is renamed, an absent one is left out.
                    places = [new for found, new in (look_up(name, mod) if isinstance(name, str) else (False, name)
                                                     for name in table['where']) if not (found and new is None)]
                    if places:
                        table['where'] = places
                    else:
                        del table['where']
                if kind == 'feature' and isinstance(table.get('controls'), list):
                    controls = []
                    for cindex, control in enumerate(table['controls']):
                        if (isinstance(control, dict) and isinstance(control.get('menu'), str)
                                and _applies(control, target, f'{mod} feature {index} control {cindex}')):
                            found, new = look_up(control['menu'], mod)
                            if found and new is None:
                                continue
                            control = dict(control, menu=new)
                        controls.append(control)
                    table['controls'] = controls
                tables.append(table)
            document[kind] = tables
        out.append((mod, document))
    if unused := sorted(set(aliases) - used, key=lambda key: (key[0], key[1] or '')):
        raise DocsError(f'{path}: unused aliases ' + ', '.join(
            name + (f' (by_mod {mod})' if mod else '') for name, mod in unused))
    return out


def body_documents(documents, menus, target):
    """documents after the selected body's menu alias table, if it has one."""
    path = menu_aliases_path(target)
    if path is None:
        return documents
    return apply_menu_aliases(documents, menus, read_menu_aliases(path, target), target=target,
                              path=path.name)


def _keys(table, allowed, where):
    unknown = set(table) - allowed
    if unknown:
        raise DocsError(f'{where}: unknown keys {sorted(unknown)}')


def _text(table, key, where, required=True):
    value = table.get(key)
    if value is None and not required:
        return None
    if not isinstance(value, str) or not value.strip():
        raise DocsError(f'{where}: {key} must be nonempty text')
    return value


def _labels(table, key, where):
    value = table.get(key, [])
    if not isinstance(value, list) or not all(isinstance(v, str) and v for v in value):
        raise DocsError(f'{where}: {key} must be a list of labels')
    if len(set(value)) != len(value):
        raise DocsError(f'{where}: duplicate {key}')
    return value


def _applies(table, target, where):
    if 'targets' not in table:
        return True
    targets = _labels(table, 'targets', where)
    if not targets or any(not value.strip() or value != value.strip() for value in targets):
        raise DocsError(f'{where}: targets must be a nonempty list of firmware ids')
    if target is None:
        raise DocsError(f'{where}: targets requires the selected firmware target')
    return target in targets


def _where(table, where, menus):
    """The place a feature is found in: a card id or menu item. A list names one per menu layout; the first item the
    build links is its place."""
    if not isinstance(table.get('where'), list):
        return _text(table, 'where', where, required=False)
    names = _labels(table, 'where', where)
    return next((name for name in names if name in menus), names[0])


def reference(table, where, menus):
    """('mod', name) or ('stock', node, key); exactly one form per table."""
    has_mod, has_stock = 'menu' in table, 'stock_menu' in table or 'stock_key' in table
    if has_mod and has_stock:
        raise DocsError(f'{where}: use menu or stock_menu/stock_key, not both')
    if has_mod:
        name = _text(table, 'menu', where)
        if name not in menus:
            raise DocsError(f'{where}: no linked menu item {name}')
        return ('mod', name)
    if has_stock:
        node, key = table.get('stock_menu'), table.get('stock_key')
        if type(node) is int and node >= 0 and key is None:
            return ('stock', node, None)  # a stock menu by its code, e.g. 0xac
        if not (isinstance(node, str) or type(node) is int and node >= 0) or type(key) is not int or key < 0:
            raise DocsError(f'{where}: stock_menu needs a node symbol and stock_key, or a menu code')
        return ('stock', node, key)
    return None


def _check_actions(ref, actions, menus, where):
    """Action chips are rows of the control's page. Rows with static text
    must match exactly; a row captioned by a camera resource (empty label)
    cannot be read before boot and accepts the one remaining chip."""
    if ref[0] != 'mod':
        raise DocsError(f'{where}: actions need a mod page as their menu')
    name = ref[1]
    parent = menus[name].get('canonical', name)
    def page_rows(owner):
        for name, item in menus.items():
            if item['parent'] == owner and 'canonical' not in item:
                yield item['label_text']
                if item.get('kind') == 'group':
                    yield from page_rows(name)

    rows = list(page_rows(parent))
    unread = rows.count('')
    unknown = [action for action in actions if action not in rows]
    if len(unknown) > unread:
        raise DocsError(f'{where}: actions {unknown} are not rows of {ref[1]}')


def inline(text, where):
    """Inline Markdown: **bold**, *italic*, [text](https://...) and \\ escapes (underscores stay literal,
    as in Reddit usernames).

    Returns a list of strings and {'b': [...]}, {'i': [...]}, {'href': url, 'text': [...]}."""
    out, at = [], 0

    def push(text):
        if text:
            if out and isinstance(out[-1], str):
                out[-1] += text
            else:
                out.append(text)
    for match in INLINE.finditer(text):
        push(text[at:match.start()])
        escaped, bold, italic, label, url = match.groups()
        if escaped is not None:
            push(escaped)
        elif bold is not None:
            out.append({'b': inline(bold, where)})
        elif italic is not None:
            out.append({'i': inline(italic, where)})
        else:
            if not url.startswith('https://'):
                raise DocsError(f'{where}: links must be https ({url})')
            out.append({'href': url, 'text': inline(label, where)})
        at = match.end()
    push(text[at:])
    if any(isinstance(part, str) and ('[' in part or '](' in part) for part in out):
        raise DocsError(f'{where}: malformed Markdown link in {text!r}')
    return out


def credits(table, where):
    """WORLD PREMIERE, INSPIRED BY and THANKS for a feature, card or added choice."""
    premiere = table.get('world_premiere', False)
    if type(premiere) is not bool:
        raise DocsError(f'{where}: world_premiere must be true or false')
    lists = {}
    for key in ('inspired_by', 'thanks'):
        value = table.get(key, [])
        if not isinstance(value, list) or not all(isinstance(v, str) and v.strip() for v in value):
            raise DocsError(f'{where}: {key} is a list of Markdown lines')
        lists[key] = [inline(v.strip(), f'{where} {key}') for v in value]
    return dict(premiere=premiere, inspired=lists['inspired_by'], thanks=lists['thanks'])


def option_credits(table, choices, where):
    """[card.choice_credits."LABEL"]: credits for one of the card's own options."""
    out = {}
    value = table.get('choice_credits', {})
    if not isinstance(value, dict):
        raise DocsError(f'{where}: choice_credits maps an option label to its credits')
    for label, entry in value.items():
        if label not in choices:
            raise DocsError(f'{where}: choice_credits for undescribed option {label!r}')
        if not isinstance(entry, dict):
            raise DocsError(f'{where}: choice_credits.{label} is a table')
        _keys(entry, CREDIT_KEYS, f'{where} choice_credits {label!r}')
        out[label] = credits(entry, f'{where} choice_credits {label!r}')
    return out


ROW_KEYS = {'menu', 'path', 'title', 'kind', 'summary', 'choices', 'feature', 'order', 'targets'}
HIDE_KEYS = {'menu', 'children', 'targets'}
PAGE_KEYS = {'menu', 'under', 'entry', 'targets'}


def outline_entries(documents, menus, *, target=None):
    """Read outline annotations, additional rows, and explicit exclusions."""
    rows, hidden, pages = [], {}, {}
    for mod, document in documents:
        for index, table in enumerate(document.get('page', [])):
            where = f'{mod} page {index}'
            _keys(table, PAGE_KEYS, where)
            if not _applies(table, target, where):
                continue
            name = _text(table, 'menu', where)
            if name not in menus:
                raise DocsError(f'{where}: no linked menu item {name}')
            under = _labels(table, 'under', where)
            if not under:
                raise DocsError(f'{where}: under is the path of the row whose entries open the page')
            # The chosen entry stands in the path as '{entry}', in place of the page's title.
            entry = _text(table, 'entry', where, required=False)
            if entry is not None and not re.fullmatch(r'[a-z][a-z ]*', entry):
                raise DocsError(f'{where}: entry is a lowercase noun such as recipe')
            pages[menus[name].get('label_text') or name] = [*under, '{' + entry + '}' if entry else None]
        for index, table in enumerate(document.get('row', [])):
            where = f'{mod} row {index}'
            _keys(table, ROW_KEYS, where)
            if not _applies(table, target, where):
                continue
            menu = _text(table, 'menu', where, required=False)
            choices = table.get('choices', {})
            if not isinstance(choices, dict) or not all(isinstance(v, str) and v for v in choices.values()):
                raise DocsError(f'{where}: choices maps a label to one line')
            row = dict(summary=_text(table, 'summary', where), choices=choices, mod=mod,
                       targets=table.get('targets'),
                       feature=_text(table, 'feature', where, required=False))
            if menu:
                if menu not in menus or {'path', 'title', 'kind', 'order'} & table.keys():
                    raise DocsError(f'{where}: name a linked menu item and use its placement')
                row['menu'] = menu
            else:
                path = _labels(table, 'path', where)
                if not path:
                    raise DocsError(f'{where}: path names the menu or button the row is in')
                order = table.get('order', 1000)
                if type(order) is not int:
                    raise DocsError(f'{where}: order must be an integer')
                row.update(path=path, title=_text(table, 'title', where), order=order,
                           kind=declared_kind(where, table.get('kind')))
            rows.append(row)
        for index, table in enumerate(document.get('hide', [])):
            where = f'{mod} hide {index}'
            _keys(table, HIDE_KEYS, where)
            if not _applies(table, target, where):
                continue
            name = _text(table, 'menu', where)
            if name not in menus:
                raise DocsError(f'{where}: no linked menu item {name}')
            children = table.get('children', False)
            if type(children) is not bool:
                raise DocsError(f'{where}: children must be true or false')
            hidden[name] = 'children' if children else 'row'
    return dict(rows=rows, hidden=hidden, pages=pages)


def merge_credits(*parts):
    parts = [p for p in parts if p]
    return dict(premiere=any(p['premiere'] for p in parts), inspired=[x for p in parts for x in p['inspired']],
                thanks=[x for p in parts for x in p['thanks']])


def check(documents, menus, *, target=None):
    """Schema and cross-reference checks that need no camera.

    documents are (mod, table) pairs from read(); menus maps linked mod
    menu item names to menu_facts() entries; target is the selected firmware id.
    Scoped entries are included only on their declared targets. Returns (features, cards) with
    each reference normalized by reference()."""
    features, cards, ids, added = [], [], set(), []
    for mod, document in documents:
        _keys(document, {'feature', 'card', 'choice', 'row', 'hide', 'page',
                         'manual_page', 'manual_row'}, f'{mod}/docs.toml')
        for table in document.get('choice', []):
            where = f'{mod} choice {table.get("label")!r}'
            _keys(table, CHOICE_KEYS, where)
            if not _applies(table, target, where):
                continue
            ref = reference(table, where, menus)
            if ref is None:
                raise DocsError(f'{where}: a choice names the menu item it is added to')
            added.append(dict(ref=ref, label=_text(table, 'label', where), summary=_text(table, 'summary', where),
                              where=where, credits=credits(table, where)))
        for table in document.get('feature', []):
            where = f'feature {table.get("id")!r}'
            _keys(table, FEATURE_KEYS, where)
            if not _applies(table, target, where):
                continue
            ident = _text(table, 'id', where)
            if not IDENT.fullmatch(ident) or ident in {f['id'] for f in features}:
                raise DocsError(f'{where}: id must be a unique snake_case name')
            ref = reference(table, where, menus)
            name = _text(table, 'name', where, required=False)
            if (ref is None) == (name is None):
                raise DocsError(f'{where}: a tile is a menu item or has a name, not both')
            if 'title' in table and (ref is None or ref[0] != 'stock'):
                raise DocsError(f'{where}: title only checks a stock row label')
            if table.get('group') not in GROUPS:
                raise DocsError(f'{where}: group must be one of {GROUPS}')
            if type(table.get('order')) is not int:
                raise DocsError(f'{where}: order must be an integer')
            _text(table, 'icon', where, required=False)
            _text(table, 'summary', where)
            where_ref = _where(table, where, menus)
            hidden = table.get('hidden', False)
            if type(hidden) is not bool:
                raise DocsError(f'{where}: hidden must be true or false')
            # A feature reached outside the menus (the DRIVE button) names where it is found.
            path = _labels(table, 'path', where)
            controls = []
            for index, control in enumerate(table.get('controls', [])):
                cwhere = f'{where} control {index}'
                _keys(control, CONTROL_KEYS, cwhere)
                if not _applies(control, target, cwhere):
                    continue
                cref = reference(control, cwhere, menus)
                if cref is None:
                    raise DocsError(f'{cwhere}: a control names its menu item')
                choices = _labels(control, 'choices', cwhere)
                stock = _labels(control, 'stock', cwhere)
                if not set(stock) <= set(choices):
                    raise DocsError(f'{cwhere}: stock lists a choice not in choices')
                icons = control.get('icons')
                if icons == 'ratio':
                    if not all(RATIO.fullmatch(c) for c in choices):
                        raise DocsError(f'{cwhere}: icons = "ratio" needs W:H choices')
                    icons = ['ratio:'+c for c in choices]
                elif icons is not None and (not isinstance(icons, list) or len(icons) != len(choices)
                                            or not all(isinstance(i, str) for i in icons)):
                    raise DocsError(f'{cwhere}: icons needs one symbol ("" for none) per choice')
                actions = _labels(control, 'actions', cwhere)
                if choices and actions:
                    raise DocsError(f'{cwhere}: a control shows choices or actions, not both')
                if actions:
                    _check_actions(cref, actions, menus, cwhere)
                primary = control.get('primary', False)
                if type(primary) is not bool:
                    raise DocsError(f'{cwhere}: primary must be true or false')
                controls.append(dict(ref=cref, primary=primary, choices=choices, stock=stock,
                                     icons=icons, actions=actions, targets=control.get('targets')))
            if sum(c['primary'] for c in controls) > 1:
                raise DocsError(f'{where}: at most one primary control')
            primary = next((c for c in controls if c['primary']), None)
            if primary is not None and ref is not None and primary['ref'] != ref:
                raise DocsError(f'{where}: the primary control is the tile\'s own menu item')
            features.append(dict(id=ident, ref=ref, name=name, title=table.get('title'),
                                 group=table['group'], order=table['order'], icon=table.get('icon'),
                                 summary=table['summary'], where=where_ref, path=path, controls=controls, mod=mod, hidden=hidden,
                                 credits=credits(table, where), targets=table.get('targets')))
        for table in document.get('card', []):
            where = f'card {table.get("id") or table.get("menu") or table.get("stock_key")!r}'
            _keys(table, CARD_KEYS, where)
            if not _applies(table, target, where):
                continue
            ref = reference(table, where, menus)
            if ref is None:
                raise DocsError(f'{where}: a card describes one menu item')
            ident = _text(table, 'id', where, required=False)
            if ident is not None:
                if not IDENT.fullmatch(ident) or ident in ids or ident in menus:
                    raise DocsError(f'{where}: id must be a unique snake_case name')
                ids.add(ident)
            # Stock rows, including stock rows a mod replaces, link the X70
            # manual and say what changed.
            stock = ref[0] == 'stock' or menus[ref[1]]['stock']
            if stock != ('manual' in table) or stock != ('changes' in table):
                raise DocsError(f'{where}: stock rows (only) need manual and changes')
            if stock:
                if not re.fullmatch(r'[a-z_]+/[a-z0-9_-]+(#[a-z0-9_-]+)?', _text(table, 'manual', where)):
                    raise DocsError(f'{where}: manual is an X70 manual page such as menu_shooting/image_size'
                                    ' or menu_setup/screen_set-up#framing_guidline')
                _text(table, 'changes', where)
            else:
                _text(table, 'summary', where)
            drive_mode = table.get('drive_mode')
            if drive_mode not in (None, *DRIVE_MODES):
                raise DocsError(f'{where}: drive_mode is one of {DRIVE_MODES}')
            show_in_outline = table.get('outline', True)
            if type(show_in_outline) is not bool:
                raise DocsError(f'{where}: outline must be true or false')
            choices = table.get('choices', {})
            if not isinstance(choices, dict) or not all(isinstance(v, str) and v for v in choices.values()):
                raise DocsError(f'{where}: choices maps a label to one line')
            related = table.get('related', [])
            if not isinstance(related, list) or not all(
                    isinstance(r, list) and len(r) == 2 and all(isinstance(x, str) and x for x in r)
                    for r in related):
                raise DocsError(f'{where}: related is a list of [target, reason]')
            cards.append(dict(id=ident, ref=ref, stock=stock, summary=table.get('summary'), manual=table.get('manual'),
                              changes=table.get('changes'), drive_mode=drive_mode, choices=choices, related=related,
                              outline=show_in_outline, mod=mod, targets=table.get('targets'),
                              credits=credits(table, where), choice_credits=option_credits(table, choices, where),
                              photo_frame=photo_frame(table, where)))
    refs = [c['ref'] for c in cards]
    if len(set(refs)) != len(refs):
        raise DocsError('two cards describe the same menu item')
    # Options one mod adds to another mod's control, after its own choices.
    for choice in added:
        controls = [c for f in features for c in f['controls'] if c['ref'] == choice['ref']]
        card = next((c for c in cards if c['ref'] == choice['ref']), None)
        if not controls and card is None:
            raise DocsError(f'{choice["where"]}: no selected feature or card shows this menu item')
        for control in controls:
            if choice['label'] in control['choices']:
                raise DocsError(f'{choice["where"]}: the control already lists it')
            control['choices'].append(choice['label'])
            if control['icons'] is not None:
                control['icons'].append('')
        if card is not None:
            if choice['label'] in card['choices']:
                raise DocsError(f'{choice["where"]}: the card already describes it')
            card['choices'][choice['label']] = choice['summary']
            card['choice_credits'][choice['label']] = choice['credits']
    card_ids = {c['id']: c['ref'] for c in cards if c['id']}
    for feature in features:
        name = feature['where']
        if name is not None:
            if name not in card_ids and name not in menus:
                raise DocsError(f'feature {feature["id"]}: where names no card id or menu item {name!r}')
            feature['where'] = card_ids.get(name) or ('mod', name)
    targets = ids | set(menus)
    for card in cards:
        kept = []
        for related in card['related']:
            target = related[0]
            if target in targets:
                kept.append(related)
            elif target not in declared_ids():
                raise DocsError(f'card {card["ref"]}: related names unknown {target!r}')
        # A related feature that this build lacks is left out of its manual.
        card['related'] = kept
    return features, cards


@cache
def declared_ids(root=MODS):
    """Every feature and card id any mod's docs.toml declares, for any body."""
    found = set()
    for path in sorted(root.glob('*/docs.toml')):
        document = tomllib.loads(path.read_text())
        for kind in ('feature', 'card'):
            found.update(table['id'] for table in document.get(kind, ()) if 'id' in table)
    return frozenset(found)


def hero_target(target):
    """A walkthrough hero= target as (card reference, option label or None)."""
    from fujimod.walkthroughs.text import MenuReference
    item, label = (target, None) if isinstance(target, MenuReference) else (target.item, target.label)
    if type(item.menu) is int:
        ref = ('stock', item.menu, item.key)
    elif item.key is None:
        ref = ('mod', item.menu)
    else:
        ref = ('stock', item.menu, item.key)
    return ref, label


def check_heroes(cards, heroes, *, complete=True):
    """Every card needs exactly one hero walkthrough; options may have one.

    heroes maps walkthrough names to their hero= targets. Sets each card's
    'hero' (and 'option_heroes') to walkthrough names. Incremental ingestion
    uses complete=False to retain unassigned cards as missing media and
    guides for rows without website cards as recording-only evidence. The
    incremental caller validates the current guide's option assignments."""
    owners = {}
    for name, targets in heroes.items():
        for target in targets:
            owners.setdefault(hero_target(target), []).append(name)
    duplicate = {key: names for key, names in owners.items() if len(names) > 1}
    if duplicate:
        raise DocsError(f'more than one hero walkthrough for {duplicate}')
    refs = {card['ref'] for card in cards}
    stray = sorted(str(key) for key in owners if key[0] not in refs)
    if stray and complete:
        raise DocsError(f'hero walkthroughs for menu rows without a card: {stray}')
    missing = [card['ref'] for card in cards if (card['ref'], None) not in owners]
    if missing and complete:
        raise DocsError('cards without a hero walkthrough: ' + ', '.join(
            ref[1] if ref[0] == 'mod' else f'menu 0x{ref[1]:x}' if ref[2] is None
            else f'{ref[1]} key=0x{ref[2]:x}' for ref in missing))
    for card in cards:
        card['hero'] = owners.get((card['ref'], None), [None])[0]
        card['option_heroes'] = {label: names[0] for (ref, label), names in owners.items()
                                 if ref == card['ref'] and label is not None}
        unknown = set(card['option_heroes']) - set(card['choices'])
        if unknown and complete:
            raise DocsError(f'{card["ref"]}: option heroes for undescribed options {sorted(unknown)}')


def check_icons(features, symbols):
    """Every icon is a website SVG symbol we drew; never a camera bitmap."""
    for feature in features:
        names = [feature['icon']] * bool(feature['icon']) + [i for c in feature['controls'] for i in c['icons'] or ()
                                     if i and not i.startswith('ratio:')]
        missing = sorted(set(names) - set(symbols))
        if missing:
            raise DocsError(f'feature {feature["id"]}: no website icon {missing}')


def render(features, cards, resolve, menus, outline=None):
    """docs.json from checked tables. resolve(ref) -> (identity, title, path); outline is
    outline_entries()."""
    outline = outline or dict(rows=[], hidden={}, pages={})
    cache = {}

    def entry(ref):
        if ref not in cache:
            identity, title, path = resolve(ref)
            if not title:
                raise DocsError(f'{ref}: the camera shows no label for this menu item')
            cache[ref] = dict(identity=identity, title=title, path=path)
        return cache[ref]

    card_ids = {c['id']: c['ref'] for c in cards if c['id']}
    out_cards = {}
    for card in cards:
        target = entry(card['ref'])
        related = []
        for name, reason in card['related']:
            ref = card_ids.get(name) or ('mod', name)
            related.append(dict(identity=entry(ref)['identity'], reason=reason))
        out_cards[target['identity']] = dict(
            target, id=card['id'], stock=card['stock'], summary=card['summary'],
            mod=card['mod'], targets=card['targets'],
            outline=card['outline'], photo_frame=card['photo_frame'],
            choices=card['choices'], related=related, manual=card['manual'], changes=card['changes'],
            drive_mode=card['drive_mode'], order=card['ref'][2] if card['ref'][0] == 'stock' else None,
            hero=card.get('hero'), option_heroes=card.get('option_heroes', {}),
            credits=card['credits'], choice_credits=card['choice_credits'])
    out_features = []
    for feature in sorted(features, key=lambda f: (GROUPS.index(f['group']), f['order'], f['id'])):
        tile = entry(feature['ref']) if feature['ref'] else None
        if feature['title'] is not None and tile['title'] != feature['title']:
            raise DocsError(f'feature {feature["id"]}: title {feature["title"]!r} differs from the '
                            f'camera label {tile["title"]!r}')
        controls = []
        for control in feature['controls']:
            target = entry(control['ref'])
            icons = control['icons'] or [''] * len(control['choices'])
            controls.append(dict(
                identity=target['identity'], title=target['title'], primary=control['primary'],
                choices=[dict(label=label, stock=label in control['stock'], icon=icon or None)
                         for label, icon in zip(control['choices'], icons)],
                actions=control['actions'], card=target['identity'] in out_cards,
                targets=control['targets']))
        where = entry(feature['where']) if feature['where'] else tile
        out_features.append(dict(
            id=feature['id'], group=feature['group'], icon=feature['icon'],
            title=tile['title'] if tile else feature['name'], menu=tile is not None, order=feature['order'],
            identity=tile['identity'] if tile else None,
            path=_path(feature, tile, where, controls, cache), placed=bool(feature['path']),
            # A named feature that changes another mod's (or a stock) row is listed on that row.
            hidden=feature['hidden'],
            attached=bool(feature['where']) and tile is None
            and where['identity'].split('/')[0] != feature.get('mod'),
            summary=feature['summary'], controls=controls, credits=feature['credits'],
            mod=feature['mod'], targets=feature['targets'],
            # Cards whose preview can head the tile, in order of preference.
            media_cards=[ref['identity'] for ref in
                         ([tile] if tile else []) + ([where] if feature['where'] else []) + controls]))
    # A linked feature may document its row at a second native surface, such
    # as a button's popup. Use that route for both the row and its card.
    placements = {f['identity']: f['path'] for f in out_features if f['identity'] and f['placed']}
    for identity, path in placements.items():
        if identity in out_cards:
            out_cards[identity]['path'] = path
    menu_rows = _menu_rows(menus, resolve, outline['hidden'])
    for row in menu_rows:
        for identity in (row['identity'], *row.get('aliases', ())):
            if identity in placements:
                row['path'] = placements[identity]
                break
    check_outline_rows(menu_rows, check_order=False)
    rows_by_identity = {row['identity']: row for row in menu_rows}
    annotated = []
    for row in outline['rows']:
        if name := row.get('menu'):
            target = entry(('mod', name))
            if target['identity'] not in rows_by_identity:
                raise DocsError(f'{name}: no menu row to annotate')
            row = dict(row, **{key: target[key] for key in ('identity', 'path', 'title')})
        annotated.append(row)
    return dict(schema=SCHEMA, groups=list(GROUPS), features=out_features, cards=out_cards,
                menus=menu_rows, rows=annotated,
                pages=outline['pages'])


def _menu_rows(menus, resolve, hidden=None):
    """Every mod menu row the camera names in a menu, in menu order of path then title.

    Rows without an on-screen label or menu path (picker entries, internal sources)
    are not places a reader can visit."""
    rows = []
    aliases = {}
    for name, item in menus.items():
        if target := item.get('canonical'):
            try:
                identity, _, _ = resolve(('mod', name))
            except (ValueError, DocsError):
                continue
            aliases.setdefault(target, []).append(identity)
    for name, item in menus.items():
        kind = declared_kind(name, item.get('kind'))
        # Slots that only hold a stock row's place are drawn by nothing.
        if not item.get('shown', True) or _hidden(name, menus, hidden or {}):
            continue
        try:
            identity, title, path = resolve(('mod', name))
        except (ValueError, DocsError):
            continue
        if not path and item.get('tree') and title:
            raise DocsError(f'outline row has no top menu: {title}')
        if not path or not title or title == name:
            continue
        row = dict(identity=identity, title=title,
                   path=path, order=item.get('order', 0), kind=kind, stock=item.get('stock', False))
        if name in aliases:
            row['aliases'] = aliases[name]
        rows.append(row)
    return sorted(rows, key=lambda row: (row['path'], row['title']))


def _hidden(name, menus, hidden):
    """A row `[[hide]]` removes, or one on a page under a hidden row."""
    if hidden.get(name) == 'row':
        return True
    def parents(item):
        return {item.get('parent'), item.get('legacy_parent')} - {None}

    seen, pending = {name}, list(parents(menus[name]))
    while pending:
        parent = pending.pop()
        if parent in seen:
            continue
        if parent in hidden:
            return True
        seen.add(parent)
        pending.extend(parents(menus.get(parent, {})))
    return False


def _path(feature, tile, where, controls, cache):
    """Where to find the tile: its own path, the named menu, or (for a named
    feature) the menu all its controls share."""
    if feature['path']:
        return feature['path']
    if feature['where']:
        return [*where['path'], where['title']]
    if tile:
        return tile['path']
    paths = [cache[control['ref']]['path'] for control in feature['controls']]
    common = []
    for parts in zip(*paths) if paths else ():
        if len(set(parts)) != 1:
            break
        common.append(parts[0])
    return common


def website(docs, elf=None):
    """The public site's copy of docs.json: names only, no firmware identities.

    Cards are keyed by their id, or else by the menu item's declared name."""
    key = {identity: card['id'] or identity.rsplit('/', 1)[1] for identity, card in docs['cards'].items()}
    if len(set(key.values())) != len(key):
        raise DocsError('two cards share a website key')
    cards = {key[identity]: dict(
        title=card['title'], path=card['path'], summary=card['summary'], choices=card['choices'],
        related=[dict(card=key[r['identity']], reason=r['reason']) for r in card['related']],
        changes=card['changes'], drive_mode=card['drive_mode'],
        # A tile's credits also close the hover card of its own menu item.
        credits=merge_credits(card['credits'], *(f['credits'] for f in docs['features'] if f['identity'] == identity)),
        choice_credits=card['choice_credits'])
        for identity, card in docs['cards'].items()}
    own = mod_icons(docs, elf=elf)
    drawn = lambda identity: identity and '/stock/' not in identity and icon_id(identity) in own
    claims = {}
    for f in docs['features']:
        for identity in {f['identity'], *f['media_cards']}:
            if drawn(identity):
                claims[icon_id(identity)] = claims.get(icon_id(identity), 0) + 1
    def icon(feature):
        """The menu icon a mod draws for the feature's own row, else for a where or control
        row no other feature shows, else the docs' own website mark."""
        if drawn(feature['identity']):
            return icon_id(feature['identity'])
        for identity in feature['media_cards']:
            if drawn(identity) and claims[icon_id(identity)] == 1:
                return icon_id(identity)
        if not feature['icon']:
            raise DocsError(f'feature {feature["id"]}: no mod draws its icon; give it an icon')
        return feature['icon']
    features = [dict(
        id=f['id'], group=f['group'], icon=icon(f), title=f['title'], path=f['path'],
        summary=f['summary'], card=key.get(f['identity']), attached=f.get('attached', False),
        media_cards=list(dict.fromkeys(key[i] for i in f['media_cards'] if i in key)),
        controls=[dict(title=c['title'], primary=c['primary'], card=key.get(c['identity']),
                       choices=c['choices'], actions=c['actions'])
                  for c in f['controls'] if c['choices'] or c['actions']],
        credits=f['credits'])
        # Internal mechanisms (hidden = true) are not features a reader visits.
        for f in docs['features'] if not f.get('hidden')]
    empty = dict(premiere=False, inspired=[], thanks=[])
    for row in docs.get('rows', []):
        cards[row_key(row)] = dict(title=row['title'], path=row['path'], summary=row['summary'],
                                   choices=row['choices'], related=[], changes=None, drive_mode=None,
                                   credits=empty, choice_credits={})
    return dict(schema=SCHEMA, groups=docs['groups'], features=features, cards=cards,
                menus=_outline(docs, key, own))


TOP_MENUS = ('DRIVE', 'SHOOTING MENU', 'SET-UP', 'PLAYBACK MENU', 'SYSTEM CHANGES')


def mod_directory(name, root=MODS):
    """A mod's directory from its build name, which joins the path below decomp/mods with '-'."""
    parts = name.split('-')
    for cuts in range(1 << (len(parts) - 1)):
        path, piece = root, parts[0]
        for i, part in enumerate(parts[1:]):
            if cuts >> i & 1:
                path, piece = path/piece, part
            else:
                piece += '-' + part
        if (path/piece/'assets.json').is_file():
            return path/piece
    return None


def built_resource(image, name):
    """Read the GVFF bytes of a linked x70_bitmap_resource."""
    import struct

    def read(address, size):
        data = image.read(address, size)
        if data is None:
            raise DocsError(f'{name}: {address:#x} is outside the linked sections')
        return data

    symbols = image.get_symbol_by_name(name)
    if not symbols:
        raise DocsError(f'The linked image has no icon resource {name}')
    magic, _, _, data, size = struct.unpack('<IHHII', read(symbols[-1]['st_value'], 16))
    if magic != 0x58424d52:
        raise DocsError(f'{name} is not an x70_bitmap_resource')
    return read(data, size)


def menu_icon(identity, root=MODS, image=None):
    """SVG text for the icon a mod draws for its menu row (assets.json `<item>.menu.icon`), or None.

    Drawn SVGs, the mod's own or the camera icon library's, are read as they are, from the
    path the build packages; generated resources come from the build's mods.elf when one is
    given. Stock and missing artwork return None: the site draws its own mark."""
    from decomp.tools.modicons import source_path

    if not identity or identity.count('/') != 1:
        return None
    mod, item = identity.split('/')
    directory = mod_directory(mod, root)
    if directory is None:
        return None
    spec = card_json((directory/'assets.json').read_text())
    icons = (spec.get('icons') or {}) | (spec.get('actions') or {})
    entry = icons.get(f'{item}.menu.icon')
    while entry and 'reuse' in entry:
        entry = icons.get(entry['reuse'])
    for kind in ('svg', 'library'):
        if entry and kind in entry:
            return source_path(directory, kind, entry[kind]).read_text()
    if entry and 'resource' in entry and image is not None:
        from tools.gvff import GVFF
        from tools.gvff_from_svg import svg_from_gvff
        return svg_from_gvff(GVFF.parse(built_resource(image, entry['resource'])))
    return None


def icon_id(identity):
    """The site's symbol id for a mod's own menu icon."""
    return 'mod-' + identity.split('/')[1].replace('_', '-')


def mod_icons(docs, root=MODS, elf=None):
    """Symbol id -> SVG text for every documented row whose mod draws its icon."""
    from decomp.tools.mod_elf import load_elf

    rows = [*docs['menus'], *({'identity': i} for f in docs['features'] for i in [f['identity'], *f['media_cards']])]
    image = load_elf(Path(elf).read_bytes()) if elf is not None else None

    @cache
    def artwork(identity):
        return menu_icon(identity, root, image)

    icons = {}
    for row in rows:
        canonical = artwork(row['identity'])
        for identity in (row['identity'], *row.get('aliases', ())):
            if svg := artwork(identity) or canonical:
                icons[icon_id(identity)] = svg
    return icons


def _complete_paths(rows):
    """A page opened from another menu lists only the titles inside it; prefix the full
    path of the one row with the page's title, until each path starts at a top menu."""
    rows = [dict(row) for row in rows]
    for _ in range(8):
        titles = {}
        for row in rows:
            if row['path'][:1] and row['path'][0] in TOP_MENUS:
                titles.setdefault(row['title'], []).append(row)
        changed = False
        for row in rows:
            head = row['path'][0] if row['path'] else None
            if head in TOP_MENUS or len(titles.get(head, ())) != 1:
                continue
            opener = titles[head][0]
            row['path'] = [*opener['path'], *row['path']]
            changed = True
        if not changed:
            break
    return sorted(rows, key=lambda row: (row['path'], row['title']))


def _outline(docs, key, own, *, check_order=True, include_sources=False):
    """Each mod menu row with its card, if documented, and the feature it belongs to:
    the feature naming the row or its nearest ancestor row."""
    owner = {}
    for feature in docs['features']:
        for identity in [feature['identity'], *(c['identity'] for c in feature['controls'])]:
            if identity:
                owner.setdefault(identity, feature['id'])
    # A page opened from a list's entries (LIBRARY's recipes) hangs under that list.
    pages = docs.get('pages', {})
    def placed(path):
        *under, entry = pages[path[0]]
        return [*under, entry or path[0], *path[1:]]
    menus = _complete_paths([dict(row, path=placed(row['path'])) if row['path'] and row['path'][0] in pages
                             else row for row in docs['menus']])
    def identities(row):
        return (row['identity'], *row.get('aliases', ()))

    by_place = {(*row['path'], row['title']): identities(row) for row in menus}
    annotations = {}
    for row in docs.get('rows', []):
        if identity := row.get('identity'):
            if identity in annotations:
                raise DocsError(f'duplicate menu annotation: {identity}')
            annotations[identity] = row

    check_outline_rows(menus, check_order=False)
    rows, seen = [], set()
    for row in menus:
        place = (*row['path'], row['title'])
        seen.add(place)
        annotation = annotations.get(row['identity'], {})
        feature = annotation.get('feature')
        card = row_key(annotation) if annotation else next((key[i] for i in identities(row) if i in key), None)
        icon = next((icon_id(i) for i in identities(row) if icon_id(i) in own), None)
        while feature is None and len(place) > 1:
            feature = next((owner[i] for i in by_place.get(place, ()) if i in owner), None)
            place = place[:-1]
        rows.append(dict(title=row['title'], path=row['path'], order=row['order'], kind=row['kind'],
                         stock=row['stock'], card=card, feature=feature, icon=icon))
        if include_sources:
            rows[-1]['identities'] = identities(row)
    # Documented rows no mod item draws: stock rows FujiMod changes in place, features found
    # through a camera button (path), and the docs' own [[row]] entries.
    extra = [dict(title=card['title'], path=card['path'], stock=card['stock'], card=key[identity],
                  feature=owner.get(identity), kind='value', order=card.get('order') or 0,
                  **({'identities': (identity,)} if include_sources else {}))
             for identity, card in docs.get('cards', {}).items()
             if '/stock/' in identity and card.get('outline', True)]
    extra += [dict(title=f['title'], path=f['path'], stock=False, card=key.get(f['identity']),
                   feature=f['id'], kind='info', order=10000 + f['order'])
              for f in docs['features'] if f.get('placed') and not f.get('hidden') and f['id'] not in {r['feature'] for r in rows}]
    own = [dict(title=row['title'], path=row['path'], stock=False, card=row_key(row),
                feature=row['feature'], order=row['order'], kind=row['kind'])
           for row in docs.get('rows', []) if 'identity' not in row]
    # A [[row]] that stands for a feature supplies its placement.
    placed_features = {r['feature'] for r in own if r['feature']}
    for row in own:
        rows.append(dict(row, icon=None))
    for row in extra:
        place = (*row['path'], row['title'])
        if row['path'] and place not in seen and row['feature'] not in placed_features:
            rows.append(dict(row, icon=None))
    positions = {(*row['path'], row['title']): row['order']
                 for row in docs.get('menu_order', ())}
    places = {(*row['path'], row['title']) for row in rows}
    ancestors = {place[:depth] for place in places for depth in range(2, len(place))}
    for place in sorted((ancestors - places) & positions.keys()):
        rows.append(dict(path=list(place[:-1]), title=place[-1], kind='page',
                         stock=True, card=None, feature=None, icon=None, order=positions[place]))
    for row in rows:
        place = (*row['path'], row['title'])
        if place in positions:
            row['order'] = positions[place]
    check_outline_rows(rows, require_top_menu=True, check_order=check_order)
    return sorted(rows, key=lambda row: (row['path'], row['title']))


def read_manual(root, camera_models):
    """Load the authored outline and Markdown page text."""
    source = root/'chapters.toml'
    outline = tomllib.loads(source.read_text())
    _keys(outline, {'chapter'}, source)
    chapters, pages = [], {}
    for chapter in outline.get('chapter', []):
        _keys(chapter, {'title', 'pages'}, source)
        title = _text(chapter, 'title', source)
        ids = _labels(chapter, 'pages', title)
        if not ids:
            raise DocsError(f'{title}: chapter has no pages')
        chapters.append(dict(title=title, pages=ids))
        for page in ids:
            if not PAGE_ID.fullmatch(page) or not (path := root/'pages'/f'{page}.md').is_file():
                raise DocsError(f'{title}: unknown manual page {page!r}')
            if page in pages:
                raise DocsError(f'{page}: page is in more than one chapter')
            markdown = (path.read_text()).strip()
            reject_camera_names(markdown, camera_models, path)
            heading, _, body = markdown.partition('\n')
            if not heading.startswith('# ') or not heading[2:].strip():
                raise DocsError(f'{page}: page must start with a title')
            prose, *sections = re.split(r'^## +', body.strip(), flags=re.MULTILINE)
            summary, _, introduction = prose.strip().partition('\n\n')
            if not summary:
                raise DocsError(f'{page}: page needs an outline summary')
            headings = []
            for section in sections:
                name, _, content = section.partition('\n')
                if not name.strip() or not content.strip():
                    raise DocsError(f'{page}: empty prose section')
                headings.append(dict(title=name.strip(), markdown=content.strip()))
            pages[page] = dict(title=heading[2:].strip(), summary=summary,
                               introduction=introduction.strip(), sections=headings)
    if unlisted := sorted(path.stem for path in (root/'pages').glob('*.md') if path.stem not in pages):
        raise DocsError(f'manual pages in no chapter: {", ".join(unlisted)}')
    if not chapters:
        raise DocsError('manual has no chapters')
    return chapters, pages


def reject_camera_names(text, camera_models, where):
    for model in camera_models:
        if re.search(rf'(?<![\w-]){re.escape(model)}(?![\w-])', text, re.IGNORECASE):
            raise DocsError(f'{where}: camera name {model!r} must come from the build lists')


def manual_assignments(documents, pages):
    """A mod's default page and explicit assignments for shared or relocated rows."""
    defaults, assignments, aliases = {}, {}, {}

    def menu_path(table, key, where):
        path = table.get(key)
        if not isinstance(path, list) or len(path) < 2 or not all(isinstance(s, str) and s for s in path):
            raise DocsError(f'{where}: {key} must be a full menu path')
        return tuple(path)

    for mod, document in documents:
        where = f'{mod}/docs.toml'
        defaults[mod] = _text(document, 'manual_page', where)
        if defaults[mod] not in pages:
            raise DocsError(f'{where}: unknown manual page {defaults[mod]!r}')
        for table in document.get('manual_row', []):
            place = menu_path(table, 'path', where)
            if place in assignments or place in aliases:
                raise DocsError(f'{" › ".join(place)}: menu row assigned more than once')
            if 'alias_for' in table:
                _keys(table, {'path', 'alias_for'}, where)
                aliases[place] = menu_path(table, 'alias_for', where)
                continue
            _keys(table, {'path', 'page', 'summary', 'targets'}, where)
            page = _text(table, 'page', where)
            if page not in pages:
                raise DocsError(f'{where}: unknown manual page {page!r}')
            assignments[place] = dict(mod=mod, page=page, summary=_text(table, 'summary', where, required=False),
                                      targets=_labels(table, 'targets', where) if 'targets' in table else None)
    return defaults, assignments, aliases


def _anchor(title):
    return re.sub(r'[^a-z0-9]+', '-', title.lower()).strip('-')


def _visible_menu_path(place):
    return [part for part in place if not MENU_TEMPLATE.fullmatch(part)]


def manual_data(catalog, documents, required, models, *, root=MANUAL, sd_boot_buttons=None, left_out=(),
                target=None):
    """Compile the manual from the same rows and camera order as the catalog.

    left_out holds the documents of the mods this build does not have. A shared page
    (FUJIMOD SET-UP) declares their rows too and hides them on the camera, so a row
    only they document needs no page. An assignment scoped to other targets needs no
    row in target's build."""
    documents = list(documents)
    chapters, pages = read_manual(root, sorted(set(models.values())))
    defaults, assignments, aliases = manual_assignments(documents, pages)
    if unknown := required.keys() - models.keys():
        raise DocsError(f'manual camera labels need registered targets: {sorted(unknown)}')

    def cameras(mod=None, *scopes):
        targets = [target for target, mods in required.items()
                   if (mod is None or mod in mods) and all(scope is None or target in scope for scope in scopes)]
        return sorted({models[target] for target in targets})

    cards = catalog['cards']
    features = {feature['id']: feature for feature in catalog['features']}
    annotations = {row_key(row): row for row in catalog['rows']}
    rows = _outline(catalog, dict.fromkeys(cards), {}, include_sources=True)
    orders = {(*row['path'], row['title']): row['order'] for row in rows}

    def camera_order(row):
        place = (*row['path'], row['title'])
        return (TOP_MENUS.index(place[0]), *(
            (orders.get(place[:depth], 0), place[depth - 1]) for depth in range(2, len(place) + 1)))

    # Use the declared tree for assignments and order. Dynamic list entries
    # have no fixed label, but their named descendants still belong in the manual.
    by_place = {(*row['path'], row['title']): row for row in sorted(rows, key=camera_order)
                if not MENU_TEMPLATE.fullmatch(row['title'])}
    alternate_paths = {}
    for place, canonical in aliases.items():
        if place not in by_place or canonical not in by_place:
            raise DocsError(f'unknown manual alias or destination: {place} → {canonical}')
        if canonical in aliases or by_place[canonical]['kind'] == 'link':
            raise DocsError(f'manual alias must point to a section: {place} → {canonical}')
        alternate_paths.setdefault(canonical, []).append(place)

    absent_places = {tuple(table['path']) for _, document in left_out for table in document.get('manual_row', ())}
    absent_menus = {table['menu'] for _, document in left_out for table in document.get('row', ()) if 'menu' in table}
    destinations, missing, absent = {}, [], set()
    for place, row in by_place.items():
        if place in aliases:
            continue
        if row['kind'] == 'link':
            raise DocsError(f'{" › ".join(place)}: LINK needs a manual alias destination')
        identities = row.get('identities', ())
        annotation = annotations.get(row['card'], {})
        card = next((cards[identity] for identity in identities if identity in cards), {})
        feature = features.get(row['feature'], {})
        direct_feature = feature if not identities or feature.get('identity') in identities else {}
        if not card and not identities:
            card = next((cards[identity] for identity in direct_feature.get('media_cards', ())
                         if identity in cards), {})
        control = next((control for control in feature.get('controls', [])
                        if control['identity'] in identities), {})
        assignment = assignments.pop(place, {})
        declared_mod = next((identity.split('/')[0] for identity in identities
                             if identity.split('/')[0] in defaults), None)
        mod = (assignment.get('mod') or annotation.get('mod') or card.get('mod')
               or declared_mod or feature.get('mod'))
        page = assignment.get('page') or defaults.get(mod)
        if page is None:
            if place in absent_places or any(identity.rsplit('/', 1)[-1] in absent_menus for identity in identities):
                absent.add(place)
            else:
                missing.append(' › '.join(place))
            continue
        shown_path = _visible_menu_path(place)
        anchor = '--'.join(_anchor(part) or 'row' for part in shown_path)
        labels = dict.fromkeys([*(option['label'] for option in control.get('choices', [])),
                                *card.get('choices', {}), *annotation.get('choices', {})])
        descriptions = card.get('choices', {}) | annotation.get('choices', {})
        stock = {option['label'] for option in control.get('choices', []) if option.get('stock')}
        options = [dict(label=label, summary=descriptions.get(label), stock=label in stock,
                        credits=card.get('choice_credits', {}).get(label))
                   for label in labels]
        media = None
        if card and (card.get('hero') or card.get('option_heroes')):
            media = dict(card=card['id'] or card['identity'].rsplit('/', 1)[1],
                         options=list(card.get('option_heroes', {})))
            if card.get('photo_frame'):
                media['frame'] = card['photo_frame']
        location = dict(path=shown_path[:-1],
                        **{key: row[key] for key in ('title', 'kind', 'order', 'stock')})
        if row.get('anonymous'):
            location['anonymous'] = True
        location.update(anchor=anchor, cameras=cameras(mod, annotation.get('targets'), card.get('targets'),
                                                       direct_feature.get('targets'), control.get('targets'),
                                                       assignment.get('targets')))
        pages[page]['sections'].append(dict(
            location, paths=[shown_path, *(_visible_menu_path(path)
                                          for path in alternate_paths.get(place, ()))],
            summary=(assignment.get('summary') or annotation.get('summary') or card.get('summary')
                               or card.get('changes') or direct_feature.get('summary')),
            options=options, credits=merge_credits(card.get('credits'), direct_feature.get('credits')),
            media=media))
        destinations[place] = dict(location, page=page)
    if missing:
        raise DocsError('menu rows on no manual page:\n' + '\n'.join(missing))
    assignments = {place: assignment for place, assignment in assignments.items()
                   if target is None or assignment['targets'] is None or target in assignment['targets']}
    if assignments:
        raise DocsError('manual assignments for unknown rows:\n' + '\n'.join(' › '.join(p) for p in assignments))
    menus = []
    for place, row in by_place.items():
        if place in absent:
            continue
        destination = destinations[aliases.get(place, place)]
        menus.append(dict(destination, path=_visible_menu_path(row['path']),
                          **{key: row[key] for key in ('title', 'kind', 'order', 'stock')}))
    check_outline_rows(menus, require_top_menu=True, check_order=False)
    for page, entry in pages.items():
        if SD_BOOT_BUTTONS in entry['introduction']:
            if not sd_boot_buttons:
                raise DocsError(f'{page}: missing SD boot buttons for the release cameras')
            buttons = '\n'.join(f'- **{model}** — ' + ' + '.join(chord) for model, chord in sd_boot_buttons.items())
            entry['introduction'] = entry['introduction'].replace(SD_BOOT_BUTTONS, buttons)
        if not (entry['introduction'] or entry['sections']):
            raise DocsError(f'{page}: manual page is empty')
        for section in entry['sections']:
            if 'markdown' in section:
                section.update(anchor=_anchor(section['title']), cameras=cameras())
        anchors = [section['anchor'] for section in entry['sections']]
        if len(set(anchors)) != len(anchors) or '' in anchors:
            raise DocsError(f'{page}: invalid or duplicate section anchor')
    release_features, feature_links = {}, {}
    for mod, document in documents:
        for feature in document.get('feature', []):
            if feature.get('hidden'):
                continue
            ident = feature['id']
            if ident not in feature_links:
                # A feature may describe a menu row, another feature's row, or a whole page.
                rendered = features.get(ident)
                location = None
                if rendered:
                    path = tuple(rendered['path'])
                    for place in ((*path, rendered['title']), path):
                        location = destinations.get(aliases.get(place, place))
                        if location:
                            break
                feature_links[ident] = (
                    dict(page=location['page'], anchor=location['anchor'])
                    if location else dict(page=defaults[mod])
                )
            available = cameras(mod, feature.get('targets'))
            if not available:
                continue
            entry = release_features.setdefault(ident, dict(cameras=[], credits=None))
            entry['cameras'] = sorted(set(entry['cameras']) | set(available))
            entry['credits'] = merge_credits(entry['credits'], credits(feature, ident))
            for key in ('inspired', 'thanks'):
                lines = entry['credits'][key]
                entry['credits'][key] = [line for index, line in enumerate(lines) if line not in lines[:index]]
    return dict(schema=SCHEMA, chapters=chapters, pages=pages, menus=menus,
                features=release_features, feature_links=feature_links)



def manual_release_notes(markdown, current, previous, camera_models):
    """Resolve authored feature links using the current and previous release manuals."""
    reject_camera_names(markdown, camera_models, 'release notes')
    identifiers = dict.fromkeys(re.findall(r'\]\(feature:([^\s)]*)\)', markdown))
    features = current['features']
    if unknown := identifiers.keys() - features.keys():
        raise DocsError(f'release notes name unknown features: {sorted(unknown)}')
    if missing := features.keys() - previous['features'].keys() - identifiers.keys():
        raise DocsError(f'new features missing from release notes: {sorted(missing)}')
    links = current['feature_links']
    return dict(markdown=markdown, features={
        ident: dict(features[ident], **links[ident]) for ident in identifiers})


def generate_manual(stored, required, walkthroughs):
    """Generate from stored camera facts without building or booting firmware."""
    from tools.firmware_registry import entries
    from tools.bringup.reference_inputs import _physical_controls
    from tools.release.build import load_bodies

    firmware = entries()
    models = {target: entry['model'] for target, entry in firmware.items()}
    bodies = load_bodies()
    targets = [body['firmware'] for body in bodies]
    if stored['target'] not in targets:
        raise DocsError(f'{stored["target"]}: the manual labels must come from a release body')
    if missing := set(targets) - required.keys():
        raise DocsError(f'release bodies without required mod lists: {sorted(missing)}')
    required = {target: required[target] for target in targets}
    buttons = {}
    for target in targets:
        physical = _physical_controls(firmware[target], root=ROOT)
        chord = physical.get('boot', {}).get('sd', {})
        if not chord.get('hold') or chord.get('usb') or any(set(hold) != {'id'} for hold in chord['hold']):
            raise DocsError(f'{target}: expected a power-on chord in the SD boot data')
        names = []
        for hold in chord['hold']:
            control, _, part = hold['id'].partition('.')
            if part not in ('', 'press'):
                raise DocsError(f'{target}: cannot describe SD boot input {hold["id"]}')
            name = physical['controls'][control]['name']
            names.append(f'center of the {name.lower()}' if part == 'press' else name)
        buttons[models[target]] = names

    documents = dict(read(sorted(path.parent.name for path in MODS.glob('*/docs.toml'))))
    selected = [(mod, documents[mod]) for mod in stored['mods'] if mod in documents]
    left_out = [(mod, document) for mod, document in documents.items() if mod not in stored['mods']]
    target, menus = stored['target'], stored['menus']
    features, cards = check(selected, menus, target=target)
    check_heroes(cards, {name: guide.hero for name, guide in walkthroughs if guide.hero}, complete=False)
    result = render(features, cards, stored_resolver(stored), menus,
                    outline_entries(selected, menus, target=target))
    result['menu_order'] = stored.get('menu_order', [])
    return labels_text(manual_data(result, selected, required, models, sd_boot_buttons=buttons,
                                   left_out=left_out, target=target))


def observe_outline_order(camera, result):
    from .menu_order import read

    outline = _outline(result, dict.fromkeys(result['cards']), {}, check_order=False)
    cards = [dict(row, identity=identity) for identity, row in result['cards'].items()]
    stock_keys = {(*row['path'], row['title']): int(row['identity'].rsplit('/', 1)[1], 16)
                  for row in [*cards, *result['menus']] if '/stock/' in row['identity']
                  and len(row['identity'].split('/')) == 4}
    places = {(*row['path'], row['title']) for row in outline}
    orders = read(camera, places, stock_keys)
    if camera.catalog.firmware_id == 'x70-110':
        # This page mixes stock records, legacy mod rows, tree attachments,
        # and stock pages we only list because a descendant is documented.
        shooting = {place[:2] for place in places if place[0] == 'SHOOTING MENU'}
        observed = {(*row['path'], row['title']) for row in orders}
        if missing := sorted(shooting - observed):
            raise DocsError('built X70 shooting menu has no position for: '
                            + ', '.join(place[-1] for place in missing))
    return orders


def row_key(row):
    """The site's card key for a [[row]] entry."""
    return 'row:' + '/'.join([*row['path'], row['title']])


def _plain(title):
    return ''.join(token.get('text', '') if token['type'] == 'text' else token.get('name', '')
                   for token in title) if isinstance(title, list) else str(title)



def declared_kind(name, kind):
    if not isinstance(kind, str) or kind not in MENU_KINDS:
        raise DocsError(f'{name}: undeclared or unknown menu kind {kind!r}')
    return kind


def check_outline_rows(rows, *, require_top_menu=False, check_order=True):
    places, identities, positions = set(), set(), {}
    for row in rows:
        parent, title = tuple(row['path']), row['title']
        place, position = (*parent, title), (parent, row['order'])
        if require_top_menu and (not parent or parent[0] not in TOP_MENUS):
            raise DocsError(f'outline row has no top menu: {" › ".join(place)}')
        declared_kind(' › '.join(place), row.get('kind'))
        identity = row.get('identity')
        if place in places or identity is not None and identity in identities:
            raise DocsError(f'duplicate menu row: {" › ".join(place)}')
        if check_order and position in positions:
            raise DocsError(f'{" › ".join(parent)}: sibling order {row["order"]} is shared by '
                            f'{positions[position]!r} and {title!r}')
        places.add(place)
        identities.add(identity)
        positions[position] = title


def menu_facts(inventory):
    """What check() and the outline need from a build: each mod menu item's parent, static
    label, stock row, position among its siblings, kind and whether any surface draws it."""
    items = inventory.items
    tree = getattr(inventory, 'tree_nodes_by_name', {})
    mirrors = dict(getattr(inventory, 'tree_records', {}))
    # The controls' rows have their control's name; the build's name for the
    # record still says which list wrote it. A row on a page keeps that page.
    symbols = getattr(inventory, 'symbols', {})
    writers = {symbols[record]: target for record, target in mirrors.items() if record in symbols}
    for item in items.values():
        if item['name'] not in mirrors and not item.get('parent_item') and item.get('address') in writers:
            mirrors[item['name']] = writers[item['address']]
    destinations = {}
    for item in items.values():
        target = mirrors.get(item['name'])
        if target is not None and tree[target]['kind'] == 'PAGE' and item.get('open_page'):
            destinations.setdefault(items[item['open_page']]['name'], set()).add(target)
    for name, targets in destinations.items():
        if len(targets) == 1:
            mirrors.setdefault(name, next(iter(targets)))
    # A page without a parent is the destination of the rows that open it,
    # not a row of its own.
    opened = {page['name'] for page in (items.get(item.get('open_page')) for item in items.values())
              if page and not page.get('parent_item') and not page.get('parent')}
    attachments = getattr(inventory, 'tree_attachments', ())
    replaced = {row['root'] for row in attachments if row['place'] == 'replace'}
    attached = {row['root'] for row in attachments} | set(mirrors.values())

    def in_outline(name):
        root = name
        while tree[root]['parent'] is not None:
            root = tree[root]['parent']
        # INTERFACE trees supply layout and links for an existing screen.
        # The destinations still have their own documented identities.
        return root in attached
    replaced_slots = {(item['parent'], item['key']) for item in items.values()
                      if item.get('parent') and mirrors.get(item['name']) in replaced}
    menus = {}
    for item in items.values():
        name = item['name']
        kind = declared_kind(name, item.get('kind'))
        if name in menus:
            raise DocsError(f'duplicate menu declaration: {name}')
        parent = items[item['parent_item']]['name'] if item.get('parent_item') else None
        legacy_parent = parent
        target = mirrors.get(name)
        unused = False
        if target is not None and tree[target]['kind'] == 'ROWS':
            # Computed lists have no static node for any individual row. The
            # build writes two records for a place that may open a page or
            # hold a value; the camera shows one of them.
            parent, target = tree[target]['parent'], None
            unused = item.get('surfaces') == []
        if target is not None:
            # Retain record references for cards and walkthroughs.
            kind = TREE_KINDS.get(tree[target]['kind'])
        stock = 'stock_node' in item
        order = item.get('key', 0)
        shown = (target is None and not unused and name not in destinations and name not in opened
                 and bool(item.get('surfaces') or parent)
                 and not (stock and (item.get('parent'), order) in replaced_slots))
        menus[name] = dict(parent=mirrors.get(parent, parent), label_text=item.get('label_text', ''),
                           stock=stock, order=order, kind=declared_kind(name, kind), shown=shown)
        if item.get('computed_rows'):
            menus[name]['computed_rows'] = True
        if legacy_parent and menus[name]['parent'] != legacy_parent:
            menus[name]['legacy_parent'] = legacy_parent
        if target is not None:
            menus[name]['canonical'] = target
            if item.get('parent') and tree[target]['parent'] is None:
                menus[name]['stock_opener'] = True
    mirror_orders = {mirrors[item['name']]: item['key'] for item in items.values()
                     if item['name'] in mirrors and item.get('parent')}
    for name, node in tree.items():
        if node['kind'] == 'ROWS':
            # A computed-list declaration provides rows; its bare ID is not
            # a menu node that can be opened or named by the camera.
            continue
        order = node['order'] if node['parent'] else mirror_orders.get(name, node['order'])
        menus[name] = dict(parent=node['parent'], label_text=node['label_text'], stock=False,
                           order=order, kind=declared_kind(name, TREE_KINDS.get(node['kind'])),
                           shown=in_outline(name), tree=True)
    computed = {name: 'children' for name, item in menus.items() if item.get('computed_rows')}
    for name, item in menus.items():
        if _hidden(name, menus, computed):
            item['shown'] = False
    return menus


def label_key(ref):
    if ref[0] == 'mod':
        return f'mod:{ref[1]}'
    node = f'0x{ref[1]:x}' if type(ref[1]) is int else ref[1]
    return f'stock:{node}' if ref[2] is None else f'stock:{node}:0x{ref[2]:x}'


def stock_references(features, cards):
    """The stock menu rows the checked docs name."""
    refs = {f['ref'] for f in features if f['ref']} | {f['where'] for f in features if f['where']}
    refs |= {c['ref'] for f in features for c in f['controls']} | {c['ref'] for c in cards}
    return {ref for ref in refs if ref[0] == 'stock'}


@dataclass(frozen=True)
class CatalogLabel:
    identity: str
    title: str
    path: list[str]
    arranged: bool = False
    omitted_by_arrangement: bool = False


def labels_from_build(target, mods, menus, stock_refs, resolve):
    """Labels file content: every mod menu item the camera can name, and the
    stock rows the docs name. Stock popup replacements are named by their stock row instead."""
    labels = {}
    arranged = set()
    for name in sorted(menus):
        try:
            label = resolve(('mod', name))
        except UnicodeError:
            raise
        except ValueError:
            continue
        labels[label_key(('mod', name))] = dict(identity=label.identity, title=label.title, path=label.path)
        if label.arranged:
            arranged.add(name)
        if label.omitted_by_arrangement:
            menus[name]['shown'] = False
    for ref in sorted(stock_refs, key=label_key):
        label = resolve(ref)
        labels[label_key(ref)] = dict(identity=label.identity, title=label.title, path=label.path)

    # Some attached pages report the mod tree itself as their live root.
    # A linked stock opener carries their placement in the camera's menu.
    openers = {}
    for name, item in menus.items():
        if item.get('stock_opener') and (opener := labels.get(label_key(('mod', name)))):
            if opener['path'] and opener['path'][0] in TOP_MENUS:
                openers.setdefault(item['canonical'], set()).add(tuple(opener['path']))
    for name, paths in openers.items():
        row = labels.get(label_key(('mod', name)))
        if row and not (row['path'] and row['path'][0] in TOP_MENUS) and len(paths) == 1:
            row['path'] = list(next(iter(paths)))

    @cache
    def child_paths(name):
        """Return the navigation and outline paths for children of this row."""
        row = labels.get(label_key(('mod', name)))
        if row is None:
            return None
        parent = menus[name]['parent']
        route = row['path']
        if (parent in menus and (name in tree_rows or parent in tree_rows)
                and (above := child_paths(parent)) is not None):
            # Focal routes skip section headings. Inherit them only when
            # the arrangement still lists this row on its parent's page.
            page, outline = above
            if name not in arranged or route == page:
                route = page
                row['path'] = outline
        title = row['title']
        group = menus[name].get('kind') == 'group'
        if not title and not group:
            return None
        return (route if group else [*route, title],
                [*row['path'], title] if title else row['path'])

    tree_rows = {name for name, item in menus.items() if item.get('tree')}
    for name in menus:
        child_paths(name)
    for name, item in menus.items():
        if 'canonical' in item:
            alias = labels.get(label_key(('mod', name)))
            row = labels.get(label_key(('mod', item['canonical'])))
            if alias and row and row['title']:
                alias.update(title=row['title'], path=row['path'])
    return dict(schema=SCHEMA, target=target, mods=list(mods), menus=menus, labels=labels)


def stored_resolver(stored):
    def resolve(ref):
        found = stored['labels'].get(label_key(ref))
        if found is None:
            raise DocsError(f'{label_key(ref)} has no stored label; resolve labels with docs --build')
        return found['identity'], found['title'], found['path']
    return resolve


def labels_text(stored):
    return json.dumps(stored, indent=2, ensure_ascii=False) + '\n'


def prepare_catalog_camera(camera, output):
    """Present the menu tree once, and keep the scan past the stock idle timeout."""
    from .menu_labels import _new_style, open_row, select_row
    from .waits import wait_focalized_ui_started

    tree_nodes = getattr(getattr(camera, 'inventory', None), 'tree_nodes', None)
    if not isinstance(tree_nodes, list) or not tree_nodes:
        return

    from fujimod.walkthroughs import Guide

    focalized_timeout = 'Focalized_placeShootingLink' in camera.symbols and _new_style(camera)
    if not focalized_timeout:
        # Opening the menu places the tree's attached rows; reading them
        # before its first presentation can leave their parents unresolved.
        def refresh(camera, guide):
            if camera.menu_active():
                camera.return_to_shooting()
            with guide.step('Open the menu'):
                wait_focalized_ui_started(camera)
                camera.press('menu', capture=False)
                camera.wait_until(camera.menu_active, 'the menu opens', seconds=20,
                                  track_frames=False)
            camera.return_to_shooting()

        Guide(camera, output, identity={}, title='Documentation camera setup').run(refresh)
        return

    from .navigation import select_value

    path = ('SET-UP', 'POWER MANAGEMENT', 'AUTO POWER OFF')

    def disable_timeout(camera, guide):
        open_row(camera, *path)
        select_value(camera, 2)  # Stock EXR II AUTO POWER OFF choice code for OFF.
        with guide.step('Set AUTO POWER OFF to OFF'):
            camera.press('menu', capture=False)
            assert select_row(camera, *path)['value'] == 'OFF'
        camera.return_to_shooting()

    Guide(camera, output, identity={}, title='Documentation camera setup').run(disable_timeout)


@contextmanager
def camera_resolver(camera):
    from fujimod.walkthroughs.text import MenuReference
    from .menu_labels import KIND_GROUP, KIND_LINK, _Tree, _new_style

    references = camera._menu_references()
    arranged = _new_style(camera) and 'Focalized_placeShootingLink' in camera.symbols
    with (_Tree(camera, snapshot=True) if arranged or references.tree_nodes else nullcontext()) as tree:
        @cache
        def arranged_rows(parent):
            page, _ = tree._page_roots(parent)
            if page == parent:
                return None
            return {row['target'] if row['kind'] == KIND_LINK else row['id']
                    for row in tree._page_rows(parent, include_hidden_groups=True)
                    if row['kind'] != KIND_GROUP}

        def resolve(ref):
            reference = MenuReference(ref[1]) if ref[0] == 'mod' else MenuReference(ref[1], key=ref[2])
            placement = references.describe_placement(reference, tree=tree) if arranged else None
            found = placement or references.resolve(reference, tree=tree)
            path = [a.name for a in found.ancestors if a.name]
            omitted = False
            if arranged and placement is None and ref[0] == 'mod' and path == ['SHOOTING MENU']:
                node = references.tree_nodes.get(ref[1])
                if node is not None:
                    rows = arranged_rows(tree.parent(node['id']))
                    # An arrangement replaces the native list. The native page
                    # wrappers and placeholder rows can still have a stock path.
                    omitted = rows is not None and node['id'] not in rows
            return CatalogLabel(found.identity, found.name, path, arranged=placement is not None,
                                omitted_by_arrangement=omitted)
        yield resolve
