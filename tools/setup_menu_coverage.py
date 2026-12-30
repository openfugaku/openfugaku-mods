"""Small host-side coverage ledger for actual sampled firmware menu screens.

The menu pointer and fields come from read-only stock RAM observations. A
render observation is required: a pointer and current PNG alone prove no menu.
An optional verified SETUP descriptor inventory restricts the counted screens.
This tracks screens and selections, not successful setting changes or dialogs.
"""
from __future__ import annotations

import re


def _word(value, name):
    if type(value) is not int or not 0 <= value <= 0xffffffff:
        raise ValueError(f"Menu {name} must be a plain unsigned word")
    return value


def _rendered(observation, pointer, frame_sha256):
    if observation is None:
        return False
    if type(observation) is not dict:
        raise ValueError("Menu render observation must have explicit plain fields")
    kind = observation.get('kind')
    fields = {'kind', 'pointer', 'frame_sha256'}
    changed = True
    if kind == 'stock-menu-page':
        fields |= {'consumer', 'page_generation', 'buffer', 'previous_frame_sha256'}
        if any(not _word(observation.get(name), name)
               for name in ('consumer', 'page_generation', 'buffer')):
            raise ValueError("Stock menu render observation needs its consumer, generation and buffer")
        previous = observation.get('previous_frame_sha256')
        if type(previous) is not str or not re.fullmatch('[0-9a-f]{64}', previous):
            raise ValueError("Stock menu render observation needs its preceding frame SHA-256")
        changed = previous != frame_sha256
    elif kind != 'reviewed-menu-pixels':
        raise ValueError("Unknown menu render observation kind")
    if set(observation) != fields or _word(observation.get('pointer'), 'render pointer') != pointer or observation.get('frame_sha256') != frame_sha256:
        raise ValueError("Menu render observation does not identify this descriptor and frame")
    return changed


class MenuCoverage:
    def __init__(self, setup_pointers=(), *, max_screens=256, max_items=2048):
        if any(type(value) is not int or value < 1 for value in (max_screens, max_items)):
            raise ValueError("Menu coverage bounds must be positive integers")
        self.inventory = frozenset(_word(value, 'inventory pointer') for value in setup_pointers)
        if 0 in self.inventory or len(self.inventory) > max_screens:
            raise ValueError("Menu inventory has a null pointer or exceeds its bound")
        self.max_screens, self.max_items = max_screens, max_items
        self.descriptors, self.screens, self.items = {}, {}, {}
        self.unavailable_selections = {}

    def observe_state(self, state, *, render_observation=None):
        """Consume a MenuSession sample; metadata alone never counts pixels."""
        if type(state) is not dict:
            raise ValueError("Menu coverage needs a sampled session state")
        menu = (state.get('navigation') or {}).get('current_menu')
        frame = (state.get('display') or {}).get('last_frame')
        if not menu or not menu.get('pointer') or not frame:
            return self.snapshot()
        # Editors/keyboards can keep live row counts without a static array in
        # descriptor+18. Missing selection metadata must not break sampling or
        # turn retained counts into invented rows.
        items = menu.get('raw_items')
        count = menu.get('raw_count', len(items) if type(items) is list else None)
        visible = menu.get('visible_count')
        if (type(items) is not list or type(count) is not int or count != len(items) or
                type(visible) is not int or not 0 <= visible <= count):
            identity = tuple(_word(menu.get(name), name) for name in
                             ('pointer', 'menu_id', 'type_code', 'setting_id'))
            pointer, frame_hash = identity[0], frame.get('frame_sha256')
            if self.inventory and pointer not in self.inventory:
                return self.snapshot()
            if type(frame_hash) is not str or not re.fullmatch('[0-9a-f]{64}', frame_hash):
                return self.snapshot()
            rendered = _rendered(render_observation, pointer, frame_hash)
            if pointer not in self.descriptors and len(self.descriptors) >= self.max_screens:
                raise ValueError("Observed menu screen bound reached")
            screen = dict(zip(('pointer', 'menu_id', 'type_code', 'setting_id'), identity))
            self.descriptors[pointer] = dict(screen)
            if rendered:
                self.screens[pointer] = dict(screen, frame_sha256=frame_hash)
            self.unavailable_selections[pointer] = 'Live counts do not identify a captured static row array'
            return self.snapshot()
        return self.observe(menu, frame_sha256=frame.get('frame_sha256'),
                            menu_visible=True, render_observation=render_observation)

    def review_current(self, state, *, expected_frame_sha256, expected_pointer,
                       expected_cursor):
        """Record the exact sampled selection whose saved pixels were reviewed.

        The caller must actually inspect the current PNG as a menu. These
        expected values prevent a delayed review from endorsing a newer cursor
        or frame. This is a host assertion, never a pixel classifier.
        """
        _word(expected_pointer, 'reviewed pointer')
        _word(expected_cursor, 'reviewed cursor')
        if (type(expected_frame_sha256) is not str or
                not re.fullmatch('[0-9a-f]{64}', expected_frame_sha256)):
            raise ValueError("Menu review needs the inspected frame SHA-256")
        menu = (state.get('navigation') or {}).get('current_menu') if type(state) is dict else None
        frame = (state.get('display') or {}).get('last_frame') if type(state) is dict else None
        if (not menu or not frame or menu.get('pointer') != expected_pointer or
                menu.get('cursor') != expected_cursor or
                frame.get('frame_sha256') != expected_frame_sha256):
            raise ValueError("Menu review is stale or has no delivered frame")
        return self.observe_state(state, render_observation=dict(
            kind='reviewed-menu-pixels', pointer=expected_pointer,
            frame_sha256=expected_frame_sha256))

    def observe(self, menu, *, frame_sha256, menu_visible=False, render_observation=None):
        """Record one current frame/selection, preflighting all bounds first."""
        if type(menu_visible) is not bool:
            raise ValueError("Coverage needs an explicit observed menu visibility")
        if not menu_visible or frame_sha256 is None or menu is None:
            return self.snapshot()
        if type(frame_sha256) is not str or not re.fullmatch('[0-9a-f]{64}', frame_sha256):
            raise ValueError("Coverage needs the current rendered frame SHA-256")
        if type(menu) is not dict:
            raise ValueError("Coverage needs the observed stock menu fields")
        fields = ('pointer', 'menu_id', 'type_code', 'setting_id')
        identity = tuple(_word(menu.get(name), name) for name in fields)
        pointer = identity[0]
        if not pointer or self.inventory and pointer not in self.inventory:
            return self.snapshot()
        rendered = _rendered(render_observation, pointer, frame_sha256)
        cursor = _word(menu.get('cursor'), 'cursor')
        subcursor = _word(menu.get('subcursor'), 'subcursor')
        visible = _word(menu.get('visible_count'), 'visible count')
        raw_items = menu.get('raw_items')
        if type(raw_items) is not list:
            raise ValueError("Observed menu items must be a captured array")
        count = _word(menu.get('raw_count', len(raw_items)), 'raw count')
        if count != len(raw_items) or visible > count:
            raise ValueError("Observed menu counts differ from its captured raw array")
        selection = None
        if rendered and cursor < count:
            item = raw_items[cursor]
            if type(item) is not dict:
                raise ValueError("Selected menu item must have observed stock fields")
            value = _word(item.get('value'), 'selected value')
            child = _word(item.get('child_pointer'), 'selected child pointer')
            # F5B35C can change the filtered subcursor without changing the
            # selected raw row. Count that row once, retaining its latest view.
            selection = (pointer, cursor, value, child)
        if pointer not in self.descriptors and len(self.descriptors) >= self.max_screens:
            raise ValueError("Observed menu screen bound reached")
        if selection is not None and selection not in self.items and len(self.items) >= self.max_items:
            raise ValueError("Observed menu selection bound reached")
        screen = dict(zip(fields, identity))
        self.descriptors[pointer] = dict(screen)
        self.unavailable_selections.pop(pointer, None)
        if rendered:
            screen['frame_sha256'] = frame_sha256
            self.screens[pointer] = screen
        if selection is not None:
            self.items[selection] = dict(pointer=pointer, cursor=cursor, subcursor=subcursor,
                                         value=value, child_pointer=child)
        return self.snapshot()

    def snapshot(self):
        return dict(observed_descriptors=len(self.descriptors),
                    observed_screens=len(self.screens), observed_items=len(self.items),
                    inventory_screens=len(self.inventory) if self.inventory else None,
                    scope='SETUP descriptor inventory' if self.inventory else 'observed descriptors',
                    descriptors=[dict(self.descriptors[key]) for key in sorted(self.descriptors)],
                    screens=[dict(self.screens[key]) for key in sorted(self.screens)],
                    selected_items=[dict(self.items[key]) for key in sorted(self.items)],
                    unavailable_selections=[dict(pointer=key, reason=self.unavailable_selections[key])
                                            for key in sorted(self.unavailable_selections)],
                    limits=['Rendered coverage requires reviewed menu pixels or a changed frame with an explicit stock menu page observation.',
                            'Selection coverage does not prove entry, confirmation or action completion.',
                            'Coverage is host history and remains available after guest checkpoint restore.'])


class MenuNavigator:
    """Yield bounded stock key/run steps from a saved SETUP starting point.

    A path is a sequence of raw row indices in the captured descriptor graph.
    Each intermediate row is entered with OK; the final row is only selected
    unless enter_last=True. Yielding lets the owner inspect/review each actual
    latest PNG before the next step. render=True waits after every key;
    terminal_render=True waits only after a screen's final selection or entry,
    using raw intermediate direction keys. Neither option promotes coverage.
    No setting values or confirmations are synthesized, and a later walk
    restores the original guest checkpoint.
    """
    def __init__(self, session, inventory, *, root_pointer=0xa93fe0,
                 max_keys=64, max_settle_runs=4, settle_instructions=1_000_000,
                 render=False, terminal_render=False):
        if type(render) is not bool or type(terminal_render) is not bool:
            raise ValueError("Menu navigator render must be a boolean")
        if render and terminal_render:
            raise ValueError("Choose every-key or terminal rendering")
        if any(type(value) is not int or not 1 <= value <= bound
               for value, bound in ((max_keys, 256), (max_settle_runs, 16),
                                    (settle_instructions, 3_000_000))):
            raise ValueError("Menu navigator budgets must be positive and bounded")
        if session.checkpoint is None:
            raise ValueError("Menu navigator requires a saved starting checkpoint")
        self.session, self.checkpoint = session, session.checkpoint
        self.root_pointer = _word(root_pointer, 'navigation root')
        nodes = inventory.get('nodes') if type(inventory) is dict else None
        if type(nodes) is not list or not 1 <= len(nodes) <= 512:
            raise ValueError("Menu navigator requires a bounded descriptor inventory")
        self.nodes = {}
        for node in nodes:
            pointer = _word(node.get('pointer'), 'navigation pointer')
            if pointer in self.nodes or type(node.get('raw_items')) is not list:
                raise ValueError("Menu navigator inventory has duplicate or incomplete descriptors")
            if 'wraps_navigation' in node and type(node['wraps_navigation']) is not bool:
                raise ValueError("Menu navigator wrap metadata must be a boolean")
            self.nodes[pointer] = node
        if self.root_pointer not in self.nodes:
            raise ValueError("Menu navigator root is absent from the inventory")
        self.max_keys, self.max_settle_runs = max_keys, max_settle_runs
        self.settle_instructions = settle_instructions
        self.render, self.terminal_render = render, terminal_render

    def _key(self, name, *, terminal=False):
        return self.session.press(name, render=bool(self.render or self.terminal_render and terminal))

    @staticmethod
    def _next_row(statuses, cursor, name, wraps):
        """F5B434's bounded status<2 search; no guest function is invoked."""
        step = 1 if name == 'down' else -1
        for _ in statuses:
            cursor += step
            if not 0 <= cursor < len(statuses):
                if not wraps:
                    return None
                cursor %= len(statuses)
            if statuses[cursor] < 2:
                return cursor
        return None

    @classmethod
    def _direction(cls, statuses, cursor, target, wraps):
        monotonic = 'down' if cursor < target else 'up'
        if not wraps:
            return monotonic
        distances = {}
        for name in ('up', 'down'):
            row = cursor
            for distance in range(1, len(statuses) + 1):
                row = cls._next_row(statuses, row, name, True)
                if row == target:
                    distances[name] = distance
                    break
                if row is None or row == cursor:
                    break
        if set(distances) != {'up', 'down'}:
            raise ValueError("Menu navigation target is not reachable in its enabled rows")
        other = 'up' if monotonic == 'down' else 'down'
        return other if distances[other] < distances[monotonic] else monotonic

    @staticmethod
    def _menu(state):
        if state.get('failure') is not None or state.get('execution_error') is not None:
            raise ValueError("Menu navigation stopped at a strict execution failure")
        menu = (state.get('navigation') or {}).get('current_menu')
        if type(menu) is not dict or not menu.get('pointer'):
            raise ValueError("Menu navigation has no current stock descriptor")
        return menu

    def walk(self, path, *, enter_last=False):
        """Restore once, then yield every key/settle state; never blind retry."""
        if type(path) not in (list, tuple) or not path or type(enter_last) is not bool:
            raise ValueError("Menu navigation requires a nonempty raw-row path")
        plan, pointer = [], self.root_pointer
        for position, index in enumerate(path):
            items = self.nodes[pointer]['raw_items']
            if type(index) is not int or not 0 <= index < len(items):
                raise ValueError("Menu navigation row is outside the captured descriptor")
            child = _word(items[index].get('child_pointer'), 'navigation child')
            enter = position < len(path)-1 or enter_last
            if enter and (not child or child not in self.nodes):
                raise ValueError("Menu navigation cannot enter an unresolved action/child")
            plan.append((pointer, index, child, enter))
            if enter:
                pointer = child
        if self.session.checkpoint is not self.checkpoint:
            raise ValueError("Menu starting checkpoint was replaced")
        state = self.session.run({'limit': 0, 'restore': True})
        yield dict(action='restore', state=state)
        keys = 0
        for pointer, target, child, enter in plan:
            visited = set()
            while True:
                menu = self._menu(state)
                if menu['pointer'] != pointer:
                    raise ValueError("Menu navigation reached an unexpected descriptor")
                statuses = menu.get('item_statuses')
                items = menu.get('raw_items')
                if (type(items) is not list or items != self.nodes[pointer]['raw_items'] or
                        type(statuses) is not list or len(statuses) != len(items) or
                        any(type(value) is not int or not 0 <= value <= 3 for value in statuses)):
                    raise ValueError("Menu navigation requires current captured rows/statuses")
                if statuses[target] >= 2:
                    raise ValueError("Menu navigation target is disabled or hidden")
                node = self.nodes[pointer]
                wraps = menu.get('wraps_navigation', node.get('wraps_navigation', False))
                if type(wraps) is not bool:
                    raise ValueError("Menu navigation wrap metadata must be a boolean")
                if 'wraps_navigation' in node and wraps != node['wraps_navigation']:
                    raise ValueError("Menu navigation wrap metadata differs from its captured descriptor")
                cursor = _word(menu.get('cursor'), 'navigation cursor')
                if cursor == target:
                    break
                if cursor >= len(items) or cursor in visited:
                    raise ValueError("Menu navigation made no progress or cycled")
                visited.add(cursor)
                if keys == self.max_keys:
                    raise ValueError("Menu navigation key bound reached")
                name = self._direction(statuses, cursor, target, wraps)
                terminal = not enter and self._next_row(statuses, cursor, name, wraps) == target
                state = self._key(name, terminal=terminal)
                keys += 1
                yield dict(action=name, state=state)
            if not enter:
                continue
            if keys == self.max_keys:
                raise ValueError("Menu navigation key bound reached")
            state = self._key('ok', terminal=True)
            keys += 1
            yield dict(action='ok', state=state)
            for attempt in range(self.max_settle_runs + 1):
                actual = self._menu(state)['pointer']
                if actual == child:
                    break
                if actual != pointer or attempt == self.max_settle_runs:
                    raise ValueError("Menu navigation entry did not reach its captured child")
                state = self.session.run({'limit': self.settle_instructions})
                yield dict(action='settle', state=state)
