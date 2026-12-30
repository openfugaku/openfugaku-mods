"""Function-button assignment on lib/menu/xpp, behind the interface the shared guides use.

The EXR II cameras implement the same methods over lib/resources' qfn bindings
(`emulator.viewer.compiled_menu_evidence`). On X-Processor Pro the engine appends each
assignable entry to the stock Fn value list (`ui_qfn_fn_assignment_node`), records the owner of
a button in `xpp_menu_fn_owned[entry]` (bit n: button n of the stock Fn button list) and opens
`xpp_menu_choosers[entry]` for the button. The stock FUNCx value is not changed. Everything
here reads guest memory; nothing executes.
"""
LABEL_BYTES = 32  # The tagged xpp_menu_labels array in lib/menu/xpp.


class FunctionButton:
    """Mixed into `ModMenuNavigation`, which provides `mod_menu` and `menu_graph`."""

    def menu_entry(self, name):
        """The engine's entry index of a linked row: an X70_MENU_ITEM or an XPP_MENU_ENTRY."""
        address = self.symbols.get(name)
        if address in self.inventory.items:
            entry = self.mod_menu.entry(address)
            if entry is None:
                raise ValueError('The engine placed no row for ' + name)
            return entry
        if address is None:
            raise ValueError('The image links no menu row ' + name)
        return self.linked_menu_entry(name)

    def menu_entry_title(self, name):
        """The row title the engine shows for a linked entry (its label slot is its index)."""
        address = self.symbols['xpp_menu_labels'] + LABEL_BYTES * self.menu_entry(name)
        raw = bytes(self.board.read_memory(address, LABEL_BYTES, 0))
        return raw.split(b'\0', 1)[0].decode('ascii')

    def menu_header(self, node):
        """The (menu code, setting) a stock menu table declares."""
        table = self.menu_graph._table(node)
        return table['menu_index'], table['setting']

    def assignment_key(self, name, *, fn=False):
        """The key of the entry's row in the open Fn or Q value list, found by its drawn title."""
        if fn and self.menu()['pointer'] != self.function_assignment_node:
            raise ValueError('The Fn value list is not open')
        title = self.menu_entry_title(name)
        found = [index for index, label in self.native_menu_labels().items() if label == title]
        if len(found) != 1:
            raise ValueError('No native assignment for ' + name)
        return next(row['value'] for row in self.menu()['raw_items'] if row['index'] == found[0])

    def function_assigned(self, name):
        """Whether the physical Fn button is assigned to the entry, and to no other."""
        owned = self.symbols['xpp_menu_fn_owned']
        bit = 1 << self.function_button_selector
        owners = [entry for entry in range(self.word(self.mod_menu.layout['entries']))
                  if self.word(owned + 4 * entry) & bit]
        return owners == [self.menu_entry(name)]

    def function_picker(self, name):
        """The table the Fn button opens for the entry."""
        return self.mod_menu.choosers + self.mod_menu.table_bytes * self.menu_entry(name)

    def function_shows(self, name):
        """The open picker is the entry's."""
        return self.menu()['pointer'] == self.function_picker(name)
