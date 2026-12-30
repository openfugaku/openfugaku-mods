"""Native menu-tree traversal shared by inventory and behavioral qualification.

The visitor owns execution, observations and whole-machine checkpoints. This
module has no firmware addresses, menu numbers or body-specific input policy.
"""


def stock_screens(menus, root):
    """Plan semantic screen/choice intents from stock descriptors, not pixels.

    Chains identify menu occurrences (including shared child descriptors).
    Native and replacement drivers are free to use different input routes.
    """
    result = []

    def visit(node, chain, ancestors):
        if node in ancestors:
            return
        page = menus.nodes[node]
        rows = [dict(key=row['key'], child=row['child']) for row in page['rows']]
        result.append(dict(node=node, setting=page['setting'], kind=page['kind'],
                           chain=list(chain), rows=rows))
        for row in rows:
            if row['child'] in menus.nodes:
                visit(row['child'], [*chain, dict(menu=node, key=row['key'])], (*ancestors, node))

    visit(root, [], ())
    return result


class MenuTreeWalker:
    max_depth = 32

    def page_identity(self, menu):
        return (menu.get('owner'), menu['pointer'], menu.get('screen_kind'))

    def rows(self, menu):
        rows = []
        for index, status in enumerate(menu['item_statuses']):
            if status == 3:
                continue
            row = self.camera.menu_row(index)
            rows.append((index, status, row, row.get('label') or f"key {row['value']:#x}"))
        return rows

    def includes(self, path, menu, row):
        return True

    def page_opened(self, path, menu):
        pass

    def disabled(self, path, source):
        pass

    def after_open(self, path, record, source):
        pass

    def descend(self, before, after, row):
        return (bool(after['raw_items']) and after.get('focus') != 'fields'
                and self.page_identity(before) != self.page_identity(after)
                and (after.get('owner') == 'focalized-ui'
                     or after['pointer'] == row['child_pointer']))

    def finish_entry(self, before, record, restore):
        pass

    def entry_failed(self, path, source, error):
        self.observe(path, source=source, error=error)

    def select(self, index):
        for _ in range(512):
            menu = self.camera.menu()
            if menu['cursor'] == index:
                return
            if menu['cursor'] is None:
                raise AssertionError('No row cursor')
            columns = max(1, menu.get('columns', 1))
            row, column = divmod(menu['cursor'], columns)
            target_row, target_column = divmod(index, columns)
            key = ('down' if row < target_row else 'up') if row != target_row else (
                'right' if column < target_column else 'left')
            self.press(key)
        raise AssertionError(f'Cannot select row {index}')

    def walk(self, path, *, depth=0):
        if depth >= self.max_depth:
            raise AssertionError(f'Menu recursion exceeded {self.max_depth} pages')
        menu = self.camera.menu()
        if not menu['raw_items']:
            raise AssertionError(f'No rows at {path}: {menu}')
        identity = self.page_identity(menu)
        if identity in self.stack:
            return
        self.stack.append(identity)
        try:
            self.page_opened(path, menu)
            for index, status, row, label in self.rows(menu):
                target = [*path, label]
                if not self.includes(target, menu, row):
                    continue
                source = dict(node=hex(menu['pointer']), key=row['value'],
                              child=hex(row['child_pointer']), status=status,
                              action_kind=row.get('action_kind'))
                if status >= 2:
                    self.disabled(target, source)
                    continue
                self.select(index)
                with self.checkpoint() as restore:
                    record = None
                    try:
                        self.press('ok')
                        record = self.observe(target, source=source)
                        self.after_open(target, record, source)
                        after = self.camera.menu()
                        if (self.descend(menu, after, row)
                                and self.page_identity(after) not in self.stack):
                            self.walk(target, depth=depth + 1)
                    except Exception as error:
                        self.entry_failed(target, source, error)
                        record = None
                    finally:
                        self.finish_entry(menu, record, restore)
        finally:
            self.stack.pop()
