"""Menu nodes named by the stock caption path that reaches them.

The EXR II bodies of the 2013 UI generation (X20, X100S, X-Q1) carry neither
menu-kind nor setting names, and their setting IDs are numbered differently
from the X70's, so a node such as RAW CONVERSION or IMAGE QUALITY has no name
of its own there. Each menu row's record starts with the caption resource
that names it on screen, and the stock language catalog holds the caption
text. A reference node is bound through those captions:

1. The language base is the static word of the located language catalog cell
   (resource_catalog); the English table pair is the one target and
   reference table whose role-root captions share the most identical texts,
   which must be unique and cover at least half of the target captions.
2. Every reference path to the node, from a checked role root (menu_tree
   roles) through rows, is followed on the target from the same role, row by
   row, through the one row whose caption text is identical. Every followed
   path must reach one target node; its address, children or records field
   is the binding, as on the reference.
3. A root reached from no role (a function-button picker) is the root whose
   children table is the one of a node bound by step 2, as on the reference.
4. A list whose every option is one pictogram and nothing else (the functions
   an Fn button can take) hangs from a different page on each generation: the
   X70 has it under BUTTON/DIAL SETTING, a page the X20 lacks. It is the one
   target root of that form, sharing most of its pictograms with the
   reference list.

Static only: no execution and no reference address is copied.
"""
from tools import firmware_registry as registry
from . import menu_data, menu_layout, resource_catalog, setting_code
from .menu_core import MENU_ROLE_KINDS

REFERENCE = 'x70-110'
TAB_ROLES = ('shooting', 'playback', 'setup')
FIELDS = ('address', 'children', 'records')
MAX_DEPTH = 6
# Anchors that select candidate language tables before every caption is compared.
TABLE_ANCHORS = 6
# Stock draws its menu pictograms as private-use code units.
PICTOGRAMS = range(0xe000, 0xf900)


def language(corpus):
    """Raw firmware bytes and the static base of the selected language catalog."""
    def build():
        from tools.firmware_bytes import read_inverted
        cell = resource_catalog.locate(corpus)
        units = {row['unit'] for row in cell['accessors']}
        if len(units) != 1:
            raise ValueError('Language catalog accessors span more than one unit')
        base = corpus.in_unit(units.pop()).words(cell['cell'], 1)[0]
        if not base:
            raise ValueError('Language catalog cell has no static table')
        entry = corpus.entry
        raw = read_inverted(registry.source_path(entry), sha256=entry['source']['sha256'],
                            size=entry['source']['size'])
        return dict(raw=raw, base=base, cell=cell['cell'])
    return corpus.cached('menu caption language', build)


def graph(corpus):
    """The checked tree, its view and every node's rows with their caption resources."""
    def build():
        tree = menu_layout.tree(corpus)
        view = corpus.in_unit(menu_layout.roots(corpus)['unit'])
        descriptor = tree['descriptor']
        nodes = {}

        def read(address):
            if address not in nodes:
                node = menu_data.read_node(view, address, descriptor)
                node['captions'] = [(view.words(row['record'], 1)[0] if row['record'] else None, row['child'], key)
                                    for key, row in node['rows'].items()]
                nodes[address] = node
            return nodes[address]
        return dict(tree=tree, view=view, read=read)
    return corpus.cached('menu caption graph', build)


def _anchors(corpus):
    found = graph(corpus)
    tree = found['tree']
    captions = []
    for role in TAB_ROLES:
        if role not in tree['roles']:
            continue
        for caption, _, _ in found['read'](tree['nodes'][str(tree['roles'][role])]['address'])['captions']:
            if caption and caption not in captions:
                captions.append(caption)
    if len(captions) < TABLE_ANCHORS:
        raise ValueError('Role roots name too few captions to select a language table')
    return captions


def _tables(corpus):
    from decomp.mods.lib.resources.stock_text import _tables, _text
    def build():
        found = language(corpus)
        anchors = _anchors(corpus)
        tables = _tables(found['raw'], found['base'], anchors[:TABLE_ANCHORS])
        return [(table, {_text(found['raw'], found['base'], table, anchor) for anchor in anchors} - {None})
                for table, _ in tables]
    return corpus.cached('menu caption tables', build)


def english(target, reference):
    """(target table, reference table): the unique pair sharing the most role-root captions."""
    def build():
        scores = sorted(((len(texts & reference_texts), table, reference_table)
                         for table, texts in _tables(target)
                         for reference_table, reference_texts in _tables(reference)), reverse=True)
        if not scores:
            raise ValueError('No language table pair')
        best = scores[0]
        if len(scores) > 1 and scores[1][0] == best[0]:
            raise ValueError('Two language table pairs share the most captions')
        if best[0] * 2 < len(_anchors(target)):
            raise ValueError(f'The best language table pair shares only {best[0]} captions')
        return dict(table=best[1], reference_table=best[2], shared=best[0])
    return target.cached('menu caption tables vs ' + reference.entry['id'], build)


def text(corpus, table, resource):
    from decomp.mods.lib.resources.stock_text import _text
    found = language(corpus)
    texts = corpus.cached('menu caption texts', dict)
    if (table, resource) not in texts:
        texts[table, resource] = _text(found['raw'], found['base'], table, resource)
    return texts[table, resource]


def walk(corpus):
    """(role, caption path, row keys, node) for every role-reachable route through the checked tree."""
    found = graph(corpus)
    tree = found['tree']
    routes = []

    def visit(role, node_address, path, keys, seen):
        node = found['read'](node_address)
        routes.append((role, tuple(path), tuple(keys), node))
        if len(path) >= MAX_DEPTH:
            return
        for caption, child, key in node['captions']:
            if child and caption and child not in seen:
                visit(role, child, path + [caption], keys + [key], seen | {child})

    for role in TAB_ROLES + ('quick_menu',):
        if role in tree['roles'] and str(tree['roles'][role]) in tree['nodes']:
            root = tree['nodes'][str(tree['roles'][role])]['address']
            visit(role, root, [], [], {root})
    return routes


def reference_paths(corpus, address):
    """(role, caption path, row keys, field, node) for every role-reachable route to a node field holding address."""
    return [(role, path, keys, field, node['address']) for role, path, keys, node in walk(corpus)
            for field in FIELDS if node[field] == address]


def follow(target, reference, role, path):
    """(node, row keys) reached on the target from role through the rows with the reference captions' text."""
    tables = english(target, reference)
    found = graph(target)
    tree = found['tree']
    if role not in tree['roles'] or str(tree['roles'][role]) not in tree['nodes']:
        raise ValueError(f'Target has no {role} role root')
    node = tree['nodes'][str(tree['roles'][role])]['address']
    keys = []
    for caption in path:
        wanted = text(reference, tables['reference_table'], caption)
        if not wanted:
            raise ValueError(f'Reference caption {caption:#x} has no text')
        rows = [(child, key) for row_caption, child, key in found['read'](node)['captions']
                if child and row_caption and text(target, tables['table'], row_caption) == wanted]
        if len(rows) != 1:
            raise ValueError(f'{len(rows)} target {role} rows read reference caption {caption:#x}')
        node, key = rows[0]
        keys.append(key)
    return found['read'](node), tuple(keys)


def _shared_children_root(target, reference, address):
    """A role-unreachable reference root bound through the node that shares its children."""
    source = graph(reference)
    roots = [n for n in source['tree']['nodes'].values() if n['address'] == address]
    if len(roots) != 1 or not roots[0]['children']:
        raise ValueError('Reference node is not one root with a children table')
    partners = [p for p in reference_paths(reference, roots[0]['children']) if p[3] == 'children']
    bound = set()
    for role, path, _, _, _ in partners:
        try:
            node, _ = follow(target, reference, role, path)
        except ValueError:
            continue
        hits = [n['address'] for n in graph(target)['tree']['nodes'].values()
                if n['children'] == node['children'] and n['address'] != node['address']]
        if len(hits) == 1:
            bound.add(hits[0])
    if len(bound) != 1:
        raise ValueError(f'{len(bound)} target roots share a bound node\'s children')
    return bound.pop()


def _pictograms(corpus, table, address):
    """The pictograms of a list whose every option is one distinct pictogram, else an empty set."""
    rows = graph(corpus)['read'](address)['captions']
    texts = [text(corpus, table, caption) if caption else None for caption, child, _ in rows if not child]
    if len(texts) < len(rows) or any(not units or len(units) != 1 or units[0] not in PICTOGRAMS for units in texts):
        return set()
    found = {units[0] for units in texts}
    return found if len(found) == len(rows) else set()


def pictogram_list(target, reference, address):
    """The target root that is the reference's pictogram-only option list at address."""
    tables = english(target, reference)
    wanted = _pictograms(reference, tables['reference_table'], address)
    if not wanted:
        raise ValueError('Reference node is not a list of single pictograms')
    found = {}
    for node in graph(target)['tree']['nodes'].values():
        try:
            icons = _pictograms(target, tables['table'], node['address'])
        except ValueError:  # Some X100S roots are not keyed row lists.
            continue
        if len(icons) > 1 and len(icons & wanted) * 2 > len(icons):
            found[node['address']] = dict(rows=len(icons), shared=len(icons & wanted))
    target.diagnostics.append(dict(locator='menu_captions.pictogram_list', reference_address=address,
                                   reference_rows=len(wanted), tables=tables,
                                   found={f'{k:#x}': v for k, v in found.items()}))
    if len(found) != 1:
        raise ValueError(f'{len(found)} target roots list the reference pictograms')
    return next(iter(found))


def _paired_rows(target, reference, target_node, reference_node):
    """[(target child, reference child)] of two bound nodes' matching rows.

    Rows match by identical caption text. Where neither node captions any row
    (DATE/TIME, TIME DIFFERENCE and WB SHIFT fields), the rows match in order
    when both nodes have the same keys and the same rows leading further.
    """
    tables = english(target, reference)

    def rows(corpus, table, node):
        return [(text(corpus, table, caption) if caption else None, child, key)
                for caption, child, key in node['captions']]
    ours = rows(target, tables['table'], target_node)
    theirs = rows(reference, tables['reference_table'], reference_node)
    if not any(caption for caption, _, _ in ours + theirs):
        if [(key, bool(child)) for _, child, key in ours] != [(key, bool(child)) for _, child, key in theirs]:
            return []
        return [(child, other) for (_, child, _), (_, other, _) in zip(ours, theirs) if child]
    paired = []
    for wanted, other, _ in theirs:
        found = [child for caption, child, _ in ours if child and wanted and caption == wanted]
        if other and len(found) == 1:
            paired.append((found[0], other))
    return paired


def bound_nodes(target, reference):
    """{(target node, reference node)} paired row by row from the shared role roots.

    A pair's settings also bind the root nodes that hold them: WHITE BALANCE's
    Q picker has no further rows, but the root nodes of that setting whose
    rows lead further open WB SHIFT. Menu pages share the setting of the role
    roots, so that setting binds no roots.
    """
    def build():
        ours, theirs = graph(target), graph(reference)
        pairs = set()

        def visit(node, other, depth):
            if (node, other) in pairs:
                return
            pairs.add((node, other))
            if depth < MAX_DEPTH:
                for child, reference_child in _paired_rows(target, reference, ours['read'](node),
                                                           theirs['read'](other)):
                    visit(child, reference_child, depth + 1)

        def leading_roots(found, setting):
            tree = found['tree']
            if setting in {tree['nodes'][str(tree['roles'][role])]['setting'] for role in TAB_ROLES
                           if str(tree['roles'].get(role)) in tree['nodes']}:
                return []
            return [node['address'] for node in tree['nodes'].values() if node['setting'] == setting
                    and any(child for _, child, _ in found['read'](node['address'])['captions'])]

        for role in TAB_ROLES + ('quick_menu',):
            nodes = [found['tree']['nodes'].get(str(found['tree']['roles'].get(role))) for found in (ours, theirs)]
            if all(nodes):
                visit(nodes[0]['address'], nodes[1]['address'], 0)
        for node, other in sorted(pairs):
            for root in leading_roots(ours, ours['read'](node)['setting']):
                for reference_root in leading_roots(theirs, theirs['read'](other)['setting']):
                    visit(root, reference_root, 0)
        # The X70 keeps several copies of one filter list under different
        # settings: a target list that more than one of them matches names none.
        lists = {}
        for other in {node['address'] for node in theirs['tree']['nodes'].values()}:
            try:
                lists.setdefault(pictogram_list(target, reference, other), set()).add(other)
            except ValueError:
                continue
        pairs.update((node, *others) for node, others in lists.items() if len(others) == 1)
        return frozenset(pairs)
    return target.cached('menu caption pairs vs ' + reference.entry['id'], build)


def setting_names(target, reference):
    """Reference setting names for the target's setting IDs, through caption-bound nodes.

    Every bound reference node with a named setting gives its name to the
    target node's setting. A name is kept when all of its nodes reach one
    target setting ID and that ID is reached from no other reference ID.
    Settings no menu row opens are then named by stock code (setting_code).
    """
    def build():
        names = menu_data.setting_names(reference)
        by_id = {}
        for name, value in names.items():
            by_id.setdefault(value, set()).add(name)
        reached = {}
        for node, other in bound_nodes(target, reference):
            setting = graph(reference)['read'](other)['setting']
            if setting in by_id:
                reached.setdefault(setting, set()).add(graph(target)['read'](node)['setting'])
        sources = {}
        for value, ids in reached.items():
            if len(ids) == 1:
                sources.setdefault(next(iter(ids)), set()).add(value)
        result = {}
        for target_id, values in sources.items():
            if len(values) == 1 and len(by_id[next(iter(values))]) == 1:
                result[next(iter(by_id[next(iter(values))]))] = target_id
        if not result:
            raise ValueError('No reference setting reaches one target setting through caption paths')
        result.update(setting_code.setting_names(target, reference, result, names))
        target.diagnostics.append(dict(locator='menu_captions.setting_names', named=len(result),
                                       reached=len(reached), tables=english(target, reference)))
        return dict(sorted(result.items()))
    return target.cached('menu caption setting names', build)


def resolve(source, target, address):
    """The target node field bound to a reference node field by its caption paths.

    The binding names the checked fact that holds both nodes: the menu_tree
    root table when both are root entries, else the menu_data_graph path from
    the role's menu kind through the followed row keys.
    """
    paths = reference_paths(source, address)
    rows, refused = {}, []
    for role, path, keys, field, reference_node in paths:
        try:
            node, target_keys = follow(target, source, role, path)
        except ValueError as error:
            refused.append(dict(role=role, path=[f'{c:#x}' for c in path], rejected=str(error)))
            continue
        if node[field]:
            rows.setdefault(node[field], []).append(dict(
                role=role, path=[f'{c:#x}' for c in path], field=field, node=node['address'],
                reference_node=reference_node, keys=target_keys, reference_keys=keys))
    if not paths:
        node = _shared_children_root(target, source, address)
        rows[node] = [dict(field='address', shared_children=True, node=node, reference_node=address)]
    elif not rows:
        try:
            node = pictogram_list(target, source, address)
        except ValueError as error:
            refused.append(dict(rejected=str(error)))
        else:
            rows[node] = [dict(field='address', pictograms=True, node=node, reference_node=address)]
    target.diagnostics.append(dict(locator='menu_captions.resolve', reference_address=address,
                                   tables=english(target, source), bound={f'{k:#x}': v for k, v in rows.items()},
                                   refused=refused))
    if len(rows) != 1:
        reasons = '; '.join(sorted({r['rejected'] for r in refused}))
        raise ValueError(f'{len(rows)} caption-path bindings from {len(paths)} reference paths'
                         + (f' ({reasons})' if reasons else ''))
    (value, proofs), = rows.items()
    row = dict(address=value, unit=menu_layout.roots(target)['unit'], reference_address=address,
               kind='data', grade='semantic-data')
    for proof in proofs:
        binding = _fact_binding(source, target, proof)
        if binding:
            return dict(row, **binding)
    raise ValueError('Caption-bound node is in neither the menu_tree roots nor the role menu graph')


def _root_key(corpus, address):
    keys = [key for key, node in graph(corpus)['tree']['nodes'].items() if node['address'] == address]
    return keys[0] if len(keys) == 1 else None


def _fact_binding(source, target, proof):
    """{fact, field, reference_field} of the checked fact that holds both nodes, or None."""
    field = proof['field']
    left, right = _root_key(source, proof['reference_node']), _root_key(target, proof['node'])
    if left is not None and right is not None:
        return dict(fact='menu_tree', field=f'nodes.{right}.{field}', reference_field=f'nodes.{left}.{field}')
    if 'role' not in proof:
        return None
    kind = MENU_ROLE_KINDS.get(proof['role'])
    left_path = '/'.join((kind, *proof['reference_keys']))
    right_path = '/'.join((kind, *proof['keys']))
    try:
        left_node = menu_data.graph(source)['nodes'].get(left_path)
        right_node = menu_data.graph(target)['nodes'].get(right_path)
    except ValueError:
        return None
    if (not left_node or not right_node or left_node['address'] != proof['reference_node']
            or right_node['address'] != proof['node']):
        return None
    return dict(fact='menu_data_graph', field=f'nodes.{right_path}.{field}',
                reference_field=f'nodes.{left_path}.{field}')
