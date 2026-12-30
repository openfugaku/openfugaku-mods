"""Menu coverage of the X-S10 3.11 stock menu: which declared lib/menu rows a native press opened or committed.

The X-S10 runs no Focal page: lib/menu/xpp places its pages and value popups in the stock menu
(`emulator.viewer.xt4_212.stock_menu`). The stock menu keeps the table header it shows in its node word
(catalog `observation.menu_node`) and the highlighted row in its cursor word; lib/menu/xpp gives each
declared page its own table and each value entry a popup table whose rows are keyed by choice index
(`emulator.viewer.xpp.mod_menu.ModMenu`).

The adapter calls `observe()` before a recorded press and `record(before, index)` after its effect
settled (the X-E4 press path, `XE4Camera._press`):

- a press that shows a declared page's table, or a declared entry's popup, covers that item's menu
  surface;
- a press that leaves an entry's popup while the engine made exactly one `commit_value` call, for that
  entry, and counted it (`xpp_menu_commits` moved by one) commits the choice the popup highlighted: its
  row key, which is the choice index;
- a flat page (`ModMenu.flat_rows`: no table of its own, its rows are its parent list's) is shown when a
  press highlights one of its rows, and so are the flat pages it sits on (`XPP_MENU_NESTED_FLAT`);
- a command row (an `activate` and no choices) runs in place: a press on it that lib/menu counts as an
  activate call (`xpp_menu_activate_counts[1]`, as the X-Processor Pro model reads it) covers it.

`verify_option` runs a guide's illustrated postconditions for the latest commit of an item, with the
record and checks the X-T3 Focal page uses (`focal_coverage.verify_option`). Observation only: nothing
here writes memory or calls guest code.
"""
import json

from emulator.viewer.xpp.mod_menu import ModMenu
from emulator.viewer.xt3_511.focal_coverage import verify_option


class StockMenuCoverage:
    @classmethod
    def for_camera(cls, camera):
        """The observer for a card build with a catalog menu manifest and the engine's commit hook, else None."""
        card = getattr(camera, 'card', None)
        if card is None or getattr(camera, 'mod_commits', None) is None or camera.target is None:
            return None
        if 'menu_manifest' not in json.loads((card.build / 'manifest.json').read_bytes()):
            return None
        from tools.walkthroughs.inventory import Inventory
        return cls(camera, Inventory(card.build))

    def __init__(self, camera, inventory):
        self.camera, self.inventory = camera, inventory
        self.node_address = camera.catalog.data['observation']['menu_node']
        self.mod_menu = ModMenu(inventory, lambda address, size, _uncached=0: camera.read(address, size),
                                table_bytes=int(camera.target['menu_layout']['table_header']['size'], 16))
        counts = inventory.symbols.get('xpp_menu_activate_counts')
        self.activations = None if counts is None else counts + 4

    def _owner(self, node):
        """The declared page or entry whose table `node` is, or None (a stock table, or the menu closed)."""
        address = self.mod_menu.owner(node) if node else None
        return address if address in self.inventory.items else None

    def observe(self):
        camera = self.camera
        node = camera.u32(self.node_address)
        key = None
        if node and camera.menu_open():
            try:
                rows = camera.menu_table(node)
                cursor = camera.cursor_row()
                key = rows[cursor]['key'] if 0 <= cursor < len(rows) else None
            except ValueError:
                key = None
        return dict(node=node, key=key, calls=len(camera._commit_calls),
                    commits=camera.u32(camera.mod_commits.commits),
                    activations=None if self.activations is None else camera.u32(self.activations))

    def _flat_pages(self, key):
        """The flat pages a row key is a row of, with the flat pages they sit on."""
        items, mod_menu = self.inventory.items, self.mod_menu
        pages = [address for address in items if key in (mod_menu.flat_rows(address) or ())]
        for address in pages:
            parent = items[address].get('parent_item')
            if parent in items and parent not in pages and mod_menu.flat_rows(parent) is not None:
                pages.append(parent)
        return pages

    def _command(self, key):
        """The command item (an activate, no page, no choices) whose row has `key`, or None."""
        for address, item in self.inventory.items.items():
            if (item.get('activate') and not item['page'] and not item['choice_capacity']
                    and self.mod_menu.row_key(address) == key):
                return address
        return None

    def _cover(self, address, index, **evidence):
        item = self.inventory.items[address]
        if 'menu' in item['surfaces']:
            self.camera.guide.interaction('menu', item['identity'], input_index=index, **evidence)

    def record(self, before, index):
        camera, guide = self.camera, self.camera.guide
        if index is None or before is None or guide is None or not guide._recording:
            return
        after = self.observe()
        opened = self._owner(after['node']) if after['node'] != before['node'] else None
        if opened is not None:
            self._cover(opened, index, observation='xs10-stock-table', table=hex(after['node']))
        if after['node'] and after['key'] is not None:
            for page in self._flat_pages(after['key']):
                self._cover(page, index, observation='xs10-flat-page', table=hex(after['node']))
        if (before['key'] is not None and after['activations'] is not None
                and after['activations'] != before['activations']):
            command = self._command(before['key'])
            if command is not None:
                self._cover(command, index, observation='xs10-command', table=hex(before['node']))
        address = self._owner(before['node'])
        if address is None or after['node'] == before['node']:
            return
        item = self.inventory.items[address]
        calls = camera._commit_calls[before['calls']:]
        if (item['page'] or not item['choice_capacity'] or len(calls) != 1 or calls[0]['item'] is None
                or calls[0]['item']['identity'] != item['identity']
                or after['commits'] != before['commits'] + 1):
            return
        option = before['key']
        if type(option) is not int or not 0 <= option < item['choice_count']:
            raise RuntimeError(f'{item["identity"]} committed popup row {option!r}, outside its '
                               f'{item["choice_count"]} choices')
        guide.report.setdefault('option_commits', []).append(dict(
            item=item['identity'], option=option, input_index=index, instructions=calls[0]['instructions'],
            fixture_count=len(guide.report['fixtures']), observation='xs10-stock-popup',
            popup=hex(before['node']), entry=calls[0]['entry']))

    def verify_option(self, item, option, verify):
        verify_option(self.camera, self.inventory, item, option, verify)
