"""Catalog-selected stock/mod identity, artwork and native menu traversal."""
from contextlib import contextmanager, nullcontext
from dataclasses import replace
from functools import cached_property, partial
from fujimod.walkthroughs.text import MenuEntry, MenuReference


class MenuReferences:
    def __init__(self, camera):
        self.camera, self.inventory = camera, camera.inventory
        self.catalog = camera.catalog
        self._opened_row = None
        if 'stock' not in self.catalog.data['implementations']:
            raise ValueError(
                f"The {self.catalog.firmware_id} catalog decodes no stock menus, so a guide cannot name a row "
                "by reference on it. Give the mod its own guide for this body and select it in the "
                "catalog's `guides`")
        image, symbols, digest = self.catalog.implementation('stock')(self.catalog)
        if self.inventory.manifest['firmware_sha256'] != digest:
            raise ValueError('Menu references differ from the catalog firmware')
        self.stock = self.catalog.implementation('menus')(image, symbols, self.catalog)
        self.resources = self.catalog.implementation('resources')(lambda a, n: bytes(camera.board.read_memory(a, n)), image, symbols, self.catalog)
        self.mods = {item['name']: item for item in self.inventory.items.values()}

    @cached_property
    def artwork(self):
        compiled = self.inventory.manifest.get('menu_artwork', {'items': [], 'assets': []})
        icons = {item['name']: item['icon_resource'] for item in compiled['items']}
        icons.update({art['item']: art['resource'] for art in compiled['assets']
                      if art['option'] is None and art['role'] == 'menu'})
        return icons

    def mod_icon(self, item):
        return self.resources.mod_icon(item, self.inventory, self.artwork)

    @property
    def tree_nodes(self):
        return getattr(self.inventory, 'tree_nodes_by_name', {})

    def _tree_entry(self, reference, tree=None):
        from tools.walkthroughs.menu_labels import _Tree

        if reference.key is not None or reference.via is not None:
            raise ValueError('Declared menu-tree nodes already identify their row')
        node = self.tree_nodes[reference.menu]
        with (nullcontext(tree) if tree is not None else _Tree(self.camera)) as observation:
            return observation.menu_entry(node, getattr(self.inventory, 'tree_nodes_by_id', {}))

    @contextmanager
    def observe_catalog(self):
        """Share native label and parent reads for a catalog with no intervening input."""
        if not self.tree_nodes:
            yield self.resolve
            return
        from tools.walkthroughs.menu_labels import _Tree
        with _Tree(self.camera) as tree:
            yield partial(self.resolve, tree=tree)

    @staticmethod
    def _tree_route(entry):
        labels = [ancestor.name for ancestor in entry.ancestors]
        labels.append(entry.name)
        if not all(labels):
            raise ValueError('The declared menu-tree route has an empty live label')
        return labels

    def _page_opener(self, item):
        openers = [row for row in self.inventory.items.values()
                   if row['name'] != item['name'] and row['open_page'] == item['address']]
        if not openers:
            return None
        # The caller uses the opener's ancestors. When every opener sits on
        # the same page, visibility cannot change the resulting path.
        if len({(row['parent_item'], row['parent']) for row in openers}) == 1:
            return openers[0]

        visible = self.camera._shown_menu_rows(openers)
        # Rows on one page give the page one place. Rows on several pages (a
        # recipe from CURRENT, C1-C7 or the library list) give it none.
        candidates = visible or openers
        if len({(row['parent_item'], row['parent']) for row in candidates}) != 1:
            return None
        return candidates[0]

    def describe(self, reference, *, tree=None):
        """Use the same placed route for captions as for physical navigation."""
        return self.describe_placement(reference, tree=tree) or self.resolve(reference)

    def describe_placement(self, reference, *, tree=None, _seen=()):
        """Describe a reference moved by the active menu arrangement."""
        from tools.focalized_ui.observation import Resolver, UncoveredScreen
        from tools.walkthroughs.menu_labels import KIND_LINK, RowLabelError, _Tree, _new_style

        item = self.mods.get(reference.menu)
        node = self.tree_nodes.get(reference.menu)
        if ('Focalized_placeShootingLink' not in self.camera.symbols or not _new_style(self.camera)):
            return None
        if reference.menu in _seen:
            raise ValueError('Menu placement parent cycle')
        try:
            with (nullcontext(tree) if tree is not None else _Tree(self.camera)) as reader:
                if node is not None:
                    route = reader.placed_node(node['id'], require_focus=False)
                elif item is not None and 'stock_node' not in item:
                    route = reader.placed_record(item['address'], require_focus=False)
                else:
                    stock_row = self._placement_stock_row(reference, item)
                    if stock_row is None:
                        return None
                    route = reader.placed_node(reader.stock_row_id(*stock_row), require_focus=False)
                if route is None and item is not None and node is None and 'stock_node' not in item:
                    return self._placed_legacy_parent(reference, item, reader, (*_seen, reference.menu))
        except RowLabelError:
            return None
        if route is None:
            return None

        entry = self.resolve(reference)
        resolver = Resolver(self.camera.board, self.camera.symbols)
        ancestors = []
        for row in route[:-1]:
            target = row['target'] if row['kind'] == KIND_LINK else row['id']
            pointer = resolver.page_node(target)
            if pointer in self.stock.nodes:
                ancestor = self._node(pointer, ())
            else:
                try:
                    record = resolver.row_identity(target).menu_item
                except UncoveredScreen:
                    record = None
                parent = self.inventory.items.get(record)
                ancestor = (self.resolve(MenuReference(parent['name'])) if parent else
                            MenuEntry(f'{self.catalog.firmware_id}/tree/{target:08x}', row['label']))
            ancestors.append(replace(ancestor, name=row['label']))
        return replace(entry, name=route[-1]['label'] or entry.name, ancestors=tuple(ancestors))

    def _placed_legacy_parent(self, reference, item, tree, seen):
        """A generated page's child can lack a provider route to its opener."""
        if item['parent_item']:
            parent = self.inventory.items[item['parent_item']]
        elif item['page'] and not item['parent']:
            parent = self._page_opener(item)
        else:
            return None
        if parent is None:
            return None
        placed = self.describe_placement(MenuReference(parent['name']), tree=tree, _seen=seen)
        if placed is None:
            return None
        entry = self.resolve(reference)
        if item['parent_item']:
            return replace(entry, ancestors=(*placed.ancestors, placed))
        # A parentless page sits where its opener is and keeps its own label:
        # several rows can open it (RECIPES' library lists), so the opener's
        # label names only one way in.
        return replace(entry, ancestors=placed.ancestors)

    def _placement_stock_row(self, reference, item):
        if item is not None:
            return self.stock.opener(self._stock_override(item))
        pointer = self.stock.pointer(reference.menu, reference.via)
        if reference.key is not None:
            return pointer, reference.key
        if reference.via is not None:
            return self.stock.pointer(reference.via.menu, reference.via.via), reference.via.key
        return self.stock.opener(pointer)

    def resolve(self, reference, _seen=(), *, tree=None):
        marker = (reference.menu, reference.key, reference.via)
        if marker in _seen:
            raise ValueError('Menu reference parent cycle')
        seen = (*_seen, marker)
        if reference.menu in self.tree_nodes:
            return self._tree_entry(reference, tree)
        if reference.menu in self.mods:
            if reference.key is not None:
                raise ValueError('Mod menu declarations already identify their row')
            item = self.mods[reference.menu]
            if 'stock_node' in item:
                return self._node(self._stock_override(item), seen)
            if item['parent_item']:
                parent = self.inventory.items[item['parent_item']]
                ancestor = self.resolve(MenuReference(parent['name']), seen, tree=tree)
            elif item['parent']:
                ancestor = self._node(item['parent'], seen)
            else:
                # A parentless page is reached by the row that opens it: that
                # row names the page's place in its top-level menu, and its
                # label is the page's own label.
                opener = self._page_opener(item)
                lineage = opener and self.resolve(MenuReference(opener['name']), seen)
                # An opener on a page that has no place of its own gives none.
                if lineage and lineage.ancestors and '/stock/' in lineage.ancestors[0].identity:
                    return MenuEntry(item['identity'], self.camera._mod_menu_label(item), self.mod_icon(item),
                                     lineage.ancestors)
                ancestor = None
            return MenuEntry(item['identity'], self.camera._mod_menu_label(item), self.mod_icon(item),
                             (*ancestor.ancestors, ancestor) if ancestor else ())
        pointer = self.stock.pointer(reference.menu, reference.via)
        if reference.key is None:
            if reference.via is not None:
                return self._via(pointer, reference.via, seen)
            return self._node(pointer, seen)
        return self._row(pointer, reference.key, seen, reference.via)

    def _node(self, pointer, seen):
        marker = ('stock', pointer)
        if marker in seen:
            raise ValueError('Stock menu parent cycle')
        seen = (*seen, marker)
        opener = self.stock.opener(pointer)
        if opener:
            return self._row(*opener, seen)
        resource = self.catalog.root_titles.get(self.stock.nodes[pointer]['code'])
        if resource is None:
            return MenuEntry(f'{self.catalog.firmware_id}/stock/{pointer:08x}', '')
        name, glyphs = self.resources.text(resource)
        icon = self.resources.png([self.resources.glyph(code) for code in glyphs])
        return MenuEntry(f'{self.catalog.firmware_id}/stock/{pointer:08x}', name, icon)

    def _row(self, pointer, key, seen, via=None):
        row = self.stock.row(pointer, key)
        name, icon = self.resources.caption(row['record'])
        if not name and row['child'] in self.stock.nodes:
            title = self.catalog.root_titles.get(self.stock.nodes[row['child']]['code'])
            if title is not None:
                name, _ = self.resources.text(title)
        ancestor = self._via(pointer, via, seen) if via else self._node(pointer, seen)
        return MenuEntry(f'{self.catalog.firmware_id}/stock/{pointer:08x}/{key:x}', name, icon,
                         (*ancestor.ancestors, ancestor))

    def _via(self, pointer, via, seen):
        if via.menu in self.mods or via.key is None:
            raise ValueError('Stock via must identify a parent menu row with key=')
        parent = self.stock.pointer(via.menu, via.via)
        if self.stock.row(parent, via.key)['child'] != pointer:
            raise ValueError('via does not open the referenced menu')
        return self.resolve(via, seen)

    def _stock_override(self, item):
        node = item['stock_node']
        replaced = {int(word['old'], 0) for word in self.inventory.manifest['words']
                    if int(word['new'], 0) == node}
        if not replaced:
            if node not in self.stock.nodes:
                raise ValueError('Stock menu node lacks a verified stock entry')
            return node
        originals = {old for old in replaced if old in self.stock.nodes}
        if len(originals) != 1:
            raise ValueError('Stock menu replacement lacks a unique verified original node')
        return originals.pop()

    def select(self, reference):
        """Use physical UI input; constructing/resolving a ref earns no coverage."""
        if reference.menu in self.tree_nodes:
            from tools.walkthroughs.menu_labels import select_row
            entry = self._tree_entry(reference)
            return select_row(self.camera, *self._tree_route(entry))
        if reference.menu in self.mods:
            if 'stock_node' in self.mods[reference.menu]:
                return self._select_node(self._stock_override(self.mods[reference.menu]))
            return self.camera.select_menu_item(reference.menu)
        pointer = self.stock.pointer(reference.menu, reference.via)
        if reference.key is None:
            return self._select_node(pointer, reference.via)
        return self._select_row(pointer, reference.key, reference.via)

    def _select_node(self, pointer, via=None):
        if via is not None:
            return self.select(via)
        opener = self.stock.opener(pointer)
        if opener is None:
            return self._enter_node(pointer)
        return self._select_row(*opener)

    def _enter_node(self, pointer, via=None, seen=()):
        if pointer in seen:
            raise ValueError('Stock navigation parent cycle')
        code = self.stock.nodes[pointer]['code']
        canonical = 0 <= code < len(self.stock.roots) and self.stock.roots[code] == pointer
        root = self.catalog.root_routes.get(code) if canonical else None
        if root is not None:
            self.camera.enter_menu_list(root)
            return
        if via is not None:
            self.select(via)
        else:
            opener = self.stock.opener(pointer)
            if opener is None:
                raise ValueError('This stock menu has no navigable opening row')
            self._select_row(*opener, seen=(*seen, pointer))
        self._activate()

    def _select_row(self, pointer, key, via=None, seen=()):
        node = self.stock.nodes[pointer]
        active = self.camera.menu_active()
        menu = self.camera.menu() if active else None
        via_pointer = self.stock.pointer(via.menu, via.via) if via is not None else None
        if (via is not None and menu is not None and self._opened_row == (via_pointer, via.key)):
            eligible = [item['value'] for item, status in zip(menu['raw_items'], menu['item_statuses']) if status < 2]
            if key in eligible:
                # Fn assignment and similar native pickers publish a composed
                # menu after opening the referenced parent row. Its pointer
                # and menu code need not match the stock inventory descriptor.
                from tools.walkthroughs.navigation import select_value
                select_value(self.camera, key)
                self._opened_row = None
                return
        self._opened_row = None
        if menu is not None and menu['pointer'] != pointer:
            eligible = [item['value'] for item, status in zip(menu['raw_items'], menu['item_statuses']) if status < 2]
            # Native assignment code can compose a replacement descriptor at
            # the same stock parent. Select its visible row instead of reopening
            # the stock root pointer that the composition replaced.
            canonical = (0 <= node['code'] < len(self.stock.roots)
                         and self.stock.roots[node['code']] == pointer
                         and node['code'] not in self.catalog.root_routes)
            same_setting = menu['setting_id'] == node['setting']
            # Enrolled native assignment nodes retain their menu occurrence
            # while using a registered setting ID. The canonical menu code
            # and parent still identify the slot being edited.
            if (menu['menu_id'] == node['code'] and menu['parent_pointer'] == node['parent']
                    and (same_setting or canonical and menu.get('owner') == 'focalized-ui') and key in eligible):
                from tools.walkthroughs.navigation import select_value
                select_value(self.camera, key)
                return
        if not active or menu is None or menu['pointer'] != pointer:
            self._enter_node(pointer, via, seen)
        menu = self.camera.menu()
        eligible = [item['value'] for item, status in zip(menu['raw_items'], menu['item_statuses']) if status < 2]
        current = menu['selected_item']['value']
        if key not in eligible:
            raise ValueError(f'Stock menu entry is unavailable: key {key:#x} in {pointer:#x}; '
                             f'the open list {menu["pointer"]:#x} offers {[hex(value) for value in eligible]}')
        # The cursor may rest on a row that became disabled (e.g. after a
        # focus-mode change); stock still moves from it, so order by visible rows.
        code = node['code']
        if (code in self.catalog.page_tabs and 0 <= code < len(self.stock.roots)
                and self.stock.roots[code] == pointer):
            visible = [item['value'] for item, status in zip(menu['raw_items'], menu['item_statuses']) if status != 3]
            page = visible.index(key)//menu['rows_per_page']
            if visible.index(current)//menu['rows_per_page'] != page:
                self.camera._select_tab(self.catalog.page_tabs[node['code']]+page)
                menu = self.camera.menu(); current = menu['selected_item']['value']
        if menu.get('owner') == 'focalized-ui' and sum(
                item['value'] == key for item, status in zip(menu['raw_items'], menu['item_statuses'])
                if status < 2) > 1:
            # Focalized UI's page can list one key from several stock tables
            # (X-E2S SET UP lists key 10 twice). Its placement of this stock
            # row names the one it shows for this table.
            return self._select_placed_row(pointer, key)
        from tools.walkthroughs.navigation import select_value
        # Runtime enrollment can add keys absent from the immutable stock
        # table. The destination's published, selectable rows own selection.
        select_value(self.camera, key)

    def _select_placed_row(self, pointer, key):
        from tools.walkthroughs.menu_labels import NONE, _focus_new, _navigate_new, _Tree
        with _Tree(self.camera) as tree:
            row = tree.stock_row_id(pointer, key)
            route = tree.placed_node(row)
        if row == NONE:
            raise ValueError(f'Focalized UI places no row for stock key {key:#x} in {pointer:#x}')
        if route is None:
            # Focalized shows the row where stock does: on this open page
            # (X70 SCREEN SET-UP lists LCD COLOR and a mod row with key 8).
            return _focus_new(self.camera, row)
        return _navigate_new(self.camera, route, open_it=False)

    def _activate(self):
        menu = self.camera.menu()
        row = menu['selected_item']
        destination = (row['child_pointer'] if row is not None and (menu.get('owner') == 'focalized-ui'
                       or row['child_pointer'] in self.stock.nodes) else None)
        self.camera._activate_menu_row(destination)
        if row is not None:
            self._opened_row = (menu['pointer'], row['value'])

    def open(self, reference, *, activate=None):
        """Reach a semantic entry, optionally using an opaque-screen activator.

        Editors and composed pickers can retain the parent descriptor. Their
        driver supplies a native activation with its own completion predicate.
        Keep the semantic opener so subsequent references retain their context.
        """
        if reference.menu in self.tree_nodes:
            if activate is not None:
                raise ValueError('A declared menu-tree node does not take an activation callback')
            from tools.walkthroughs.menu_labels import open_row
            entry = self._tree_entry(reference)
            return open_row(self.camera, *self._tree_route(entry))
        if activate is not None and (reference.menu in self.mods or reference.key is None):
            raise ValueError('An activation callback requires a stock row reference')
        if reference.menu in self.mods:
            if 'stock_node' in self.mods[reference.menu]:
                return self._enter_node(self._stock_override(self.mods[reference.menu]))
            return self.camera.open_menu_item(reference.menu)
        if reference.key is None:
            return self._enter_node(self.stock.pointer(reference.menu, reference.via), reference.via)
        self.select(reference)
        if activate is None:
            self._activate()
        else:
            pointer = self.stock.pointer(reference.menu, reference.via)
            activate()
            self._opened_row = (pointer, reference.key)
