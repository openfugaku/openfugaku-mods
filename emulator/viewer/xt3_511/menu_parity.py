"""X-T3 5.11 driver for stock-derived menu intents (tools/walkthroughs/parity.py).

The stock descriptors come from the generated stock menu tree (tools/xp4_menu_tree), never from a
typed list: roots are the tree's tabs plus the Q menu; screens are its pages, pickers, toggles and
field groups. Rows that open an opaque stock flow (actions, editors, text entry) are rows without
a child screen. `menu-parity.json` names what this driver observes.
"""
from contextlib import contextmanager
import json
from types import SimpleNamespace

from tools import firmware_registry as registry

Q_ROOT = 'Q'
PLAYBACK_ROOT = 'PLAYBACK'


def load_tree(facts):
    """The generated stock tree the map pins by SHA-256."""
    import hashlib
    entry = registry.load(facts['firmware_id'])
    data = registry.path(entry, facts['tree']['registry_key']).read_bytes()
    if hashlib.sha256(data).hexdigest() != facts['tree']['sha256']:
        raise ValueError('Menu parity map pins a different stock menu tree')
    return json.loads(data)


def root_ids(tree):
    """Root ids in tree order: each tab that has rows, then the Q menu."""
    tabs = []
    for node in tree['nodes']:
        if node['tab'] not in tabs:
            tabs.append(node['tab'])
    return [*tabs, Q_ROOT]


def hidden_over_rec(tree, root):
    """A tab the stock menu does not show over REC and playback does not own (MY MENU)."""
    flags = [t for t in tree['tabs'] if t['tab'] == root and t.get('index') is not None]
    return bool(flags) and not flags[0]['shown_over_rec_by_default'] and root != PLAYBACK_ROOT


def stock_menus(tree):
    """Stock descriptors in the shape tools.walkthroughs.menu_tree.stock_screens reads.

    Node numbers count screens in tree order; each node's `code` is its number."""
    nodes, roots, by_id = {}, {}, {}

    def new(setting, kind, rows, dimmed=()):
        number = len(nodes) + 1
        nodes[number] = dict(code=number, setting=setting, kind=kind, rows=rows, dimmed_default=set(dimmed))
        return number

    children = {}
    for node in tree['nodes']:
        children.setdefault((node['tab'], tuple(node['path'][:-1])), []).append(node)

    def choice_screen(node, choices):
        return new(node['property'] or 0, node['ok_action'],
                   [dict(key=c['key'], child=0) for c in choices])

    def screen_of(node):
        action = node['ok_action']
        if action == 'page':
            rows, kids = [], children.get((node['tab'], tuple(node['path'])), [])
            number = new(node['property'] or 0, 'page', rows, dimmed_keys(kids))
            rows.extend(row_of(child) for child in kids)
            return number
        if action in ('picker', 'toggle', 'page-picker'):
            return choice_screen(node, node.get('choices', []))
        if action == 'field-group':
            rows = []
            number = new(node['property'] or 0, 'field-group', rows)
            rows.extend(dict(key=f['index'], child=new(f['property'], 'field', [
                dict(key=c['key'], child=0) for c in f['choices']])) for f in node['fields'])
            return number
        return 0

    def dimmed_keys(nodes_):
        return [n['row_key'] for n in nodes_ if n['dimmed_by_default']]

    def row_of(node):
        number = screen_of(node)
        by_id[node['id']] = number
        return dict(key=node['row_key'], child=number)

    for root in root_ids(tree):
        if root == Q_ROOT:
            tiles = tree['q_menu']['tiles']
            rows = [dict(key=t['slot'], child=new(t['property'] or 0, 'q-popup',
                    [dict(key=r['key'], child=0) for r in t['popup_rows']]) if t['popup_rows'] else 0)
                    for t in tiles]
            roots[root] = new(0, 'q', rows)
        else:
            top = [n for n in children.get((root, ()), [])]
            rows = []
            roots[root] = new(0, 'tab', rows, dimmed_keys(top))
            rows.extend(row_of(n) for n in top)
    return SimpleNamespace(nodes=nodes, roots=roots)


class XT3MenuParity:
    def __init__(self, camera, facts):
        self.camera, self.facts = camera, facts
        self.panel_context = None
        self.tree = load_tree(facts)
        self.menus = stock_menus(self.tree)
        self.style = None

    # Stock descriptors

    def stock_menus(self):
        return self.menus

    def roots(self):
        """Roots reachable from REC or playback; hidden tabs are reported by `unreachable_roots`."""
        hidden = set(self.unreachable_roots())
        return [dict(id=r, stock_menu=r, entry='playback' if r == PLAYBACK_ROOT else
                     'q' if r == Q_ROOT else 'menu') for r in root_ids(self.tree) if r not in hidden]

    def unreachable_roots(self):
        return [r for r in root_ids(self.tree) if r != Q_ROOT and hidden_over_rec(self.tree, r)]

    def prepare_media(self):
        pass

    # MENU STYLE: the "menu" section of FUJIMOD/SETTINGS.JSN, read when the card comes up

    @staticmethod
    def settings_files(facts, style):
        """The preboot SD card files that select a MENU STYLE for one boot."""
        document = json.loads(json.dumps(facts['style']['initial_settings']))
        document['menu']['style'] = style
        return {facts['style']['settings_file']: json.dumps(document).encode()}

    def select_style(self, style):
        """A booted X-T3 has no board keyframe, so each style is its own boot from
        `settings_files`. This confirms the booted card selects `style`."""
        stored = json.loads(self.camera.card_file(self.facts['style']['settings_file']))
        if stored.get('menu', {}).get('style') != style:
            raise ValueError(f'Booted card selects {stored.get("menu")}, not MENU STYLE {style}')
        self.style = style

    @contextmanager
    def checkpoint(self):
        raise NotImplementedError(
            'The X-T3 board has no keyframe (Board.checkpoint refuses it); sibling intents run in '
            'forked processes of one boot (tools/walkthroughs/parallel.py), not under a checkpoint')
        yield

    # Observation

    def snapshot(self):
        return self.camera.published_snapshot()

    def menu_open(self):
        return self.snapshot() is not None or bool(self.camera.menu_open())

    def logical_state(self):
        c = self.camera
        if not self.menu_open():
            return dict(selection=dict(active=False), availability=[])
        snapshot = self.snapshot()
        if snapshot is not None:
            state = c.focalized_ui_menu.state(c.board)
            selection = dict(active=True, focus='tabs' if state.rail else 'rows', node=(state.tab, state.depth),
                             key=state.choice_key if state.picker else state.row, setting=state.property)
        else:
            selection = dict(active=True, focus='rows', node=(c.ui_word(), 0), key=c.cursor_row())
        return dict(selection=selection, availability=[])

    def availability(self, screen):
        """Rows' status: the tree's default dimming (2) or enabled (0).

        The live status is `menucom_request`, which the emulator cannot call passively, so
        both styles report the same table and `diagnostic()` names the source."""
        dimmed = self.menus.nodes[screen['node']]['dimmed_default']
        return {str(row['key']): 2 if row['key'] in dimmed else 0 for row in screen['rows']}

    def diagnostic(self):
        return dict(availability_source='tree-default', state=self.camera.state())

    # Input

    def perform(self, action):
        c = self.camera
        if action['kind'] == 'key':
            c.press(action['name'], until=False)
        elif action['kind'] == 'turn':
            c.turn_dial(action['control'], action['steps'])
        else:
            raise NotImplementedError('Unmapped X-T3 input kind: ' + action['kind'])
        c.settle(c.catalog.data['execution']['quiet_instructions'])

    def input_outcome(self, action, screen):
        before = self.logical_state()['selection']
        self.perform(action)
        after = self.logical_state()['selection']
        if before['active'] and not after['active']:
            effect = 'menu-closed'
        elif before['active'] != after['active']:
            effect = 'menu-opened'
        elif before.get('node') != after.get('node'):
            effect = 'screen-changed'
        elif before.get('key') != after.get('key') or before.get('focus') != after.get('focus'):
            effect = 'selection-changed'
        else:
            effect = 'unchanged'
        return dict(active=after['active'], effect=effect)

    def exit_menu(self, method):
        for _ in range(32):
            if not self.menu_open():
                return dict(active=False)
            self.perform(method)
        raise AssertionError('BACK did not close the X-T3 menu')

    def reopen(self, screen, key):
        self.select_choice(screen, key)
        self.exit_menu(self.facts['exit_methods'][0])
        self.perform(dict(kind='key', name='menu_ok'))
        self.camera.wait_until(self.menu_open, 'the reopened X-T3 menu')
        return self.logical_state()['selection']

    # Navigation by stock row order: both styles list the stock rows in table order.

    def open_root(self, root):
        raise NotImplementedError('X-T3 tab navigation is not mapped yet: ' + root['id'])

    def reach(self, root, screen):
        raise NotImplementedError('X-T3 screen navigation is not mapped yet: ' + root['id'])

    def select_choice(self, screen, value):
        raise NotImplementedError('X-T3 row selection is not mapped yet')

    def accept_choice(self, screen, value):
        self.perform(dict(kind='key', name='menu_ok'))
        return dict(setting=screen['setting'], value=value)

    def current_key(self):
        return self.logical_state()['selection'].get('key')

    def screen_marker(self):
        return self.logical_state()['selection']

    def new_panel(self, before, screen):
        return False
