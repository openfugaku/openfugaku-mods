"""Tab-rail menu entry policy for bodies that explicitly select this adapter.

Roles, mode IDs and tab values come from the selected firmware catalog.
Other menu architectures implement their own root-entry methods on Camera.
"""
from .camera import Camera


class TabRailCamera(Camera):
    def enter_menu_list(self, route):
        # The entry method selects the root's rail group. Enter its current
        # page once; row selection then chooses the required page, if needed.
        # Returns the rail as it was when its tab was entered, or None.
        self.enter_menu_root({key: value for key, value in route.items() if key != 'tab'})
        if 'tab' in route and self.menu()['pointer'] == self.address('tabs'):
            rail = self.menu()
            self.press('right', navigation=True)
            return rail
        return None

    @staticmethod
    def _rail_tab(rail, value):
        """The visible rail tab that selects page tab `value`."""
        shown = [row['value'] for row, status in zip(rail['raw_items'], rail['item_statuses']) if status != 3]
        if value not in shown:
            # Rows past the last tab's page have no tab of their own (mods can
            # add more pages than stock's rail shows); a user scrolls down
            # into them from the last visible tab, and so does the caller.
            earlier = [tab for tab in shown if tab < value]
            if not earlier:
                raise AssertionError(f'No visible tab at or before {value}: {rail}')
            value = max(earlier)
        return value

    def shooting_menu(self):
        # A preceding S1 can replace Q's descriptor before finishing the
        # cursor teardown. Observe that operation before deciding whether
        # MENU is needed; retained descriptor fields do not prove an open UI.
        self._wait_menu(lambda state: state['navigation']['ready']
                        and not state['ui']['busy'] and not state['ui']['pending'])
        if not self.menu_is_open():
            self.press('menu', navigation=True)
            self._wait_menu(lambda state: self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
                              and state['ui']['mode'] == self.catalog.modes['record'] and not state['ui']['busy'] and not state['ui']['pending'])
            # Stock marks the menu active before constructing its cursor.
            # Settle that entry frame before exposing the retained selection.
            self._capture(allow_selection_change=True)
        for _ in range(15):
            menu = self.menu()
            active = self.word(self.symbols['menu_cursor'] + self.inventory.menu['cursor_active'])
            if self.menu_is_open() and menu['pointer'] == self.address('shooting'):
                return
            if not active:
                self.press('menu', navigation=True)
            elif menu['pointer'] == self.address('tabs'):
                self.until('up', lambda m: m['selected_item']['value'] == self.catalog.navigation['shooting_first_tab'], 12)
                self.press('right', navigation=True)
            elif menu['parent_pointer'] == self.address('tabs'):
                self.press('left', navigation=True)
            else:
                self.press('back', navigation=True)
        raise AssertionError('Could not reach shooting menu')


    def _select_tab(self, value):
        if self.menu()['pointer'] != self.address('tabs'):
            self.press('left', navigation=True)
        self._wait_menu(lambda state:
            state.get('navigation', {}).get('current_menu', {}).get('pointer') == self.address('tabs')
            and state['navigation']['current_menu'].get('selected_item') is not None)
        rail = self.menu()
        value = self._rail_tab(rail, value)
        current = rail['selected_item']['value']
        key = 'up' if value < current else 'down'
        self.until(key, lambda menu: menu['selected_item']['value'] == value, 12)
        self.press('right', navigation=True)


    def _setup_rail_ready(self, state):
        # Mode SETUP and its visible tabs can precede the cursor handoff
        # from the last shooting tab. Wait for the selected child too:
        # another DOWN during that handoff skips the first SETUP tab and
        # can wrap back to REC while the caller is still selecting SETUP.
        menu = state['navigation']['current_menu']
        first = self.catalog.navigation['setup_first_tab']
        return (menu['pointer'] == self.address('tabs') and state['ui']['mode'] == self.catalog.modes['setup']
                and not state['ui']['busy'] and not state['ui']['pending']
                and menu['selected_item'] is not None
                and menu['selected_item']['child_pointer'] == self.address('setup')
                and any(row['value'] == first and status != 3
                        for row, status in zip(menu['raw_items'], menu['item_statuses'])))

    def setup_menu(self):
        """Reach the real wrench tab rail through stock REC/SET UP input."""
        state = self.check(self.session.sample(False))
        if state['ui']['mode'] != self.catalog.modes['setup']:
            self.shooting_menu()
            self.press('left', navigation=True, capture=False)
            self._wait_menu(lambda state:
                state['navigation']['current_menu']['pointer'] == self.address('tabs')
                and state['navigation']['current_menu']['selected_item'] is not None)
            first = self.catalog.navigation['shooting_first_tab']
            last = self.catalog.navigation['shooting_last_tab']
            current = self.menu()['selected_item']['value']
            direction, edge = ('up', first) if current - first <= last - current else ('down', last)
            self.until(direction, lambda m: m['selected_item']['value'] == edge, 12)
            self.press(direction, navigation=True, capture=False)
            self._wait_menu(self._setup_rail_ready)
            return
        for _ in range(15):
            menu = self.menu()
            if menu['pointer'] == self.address('tabs'):
                self._wait_menu(self._setup_rail_ready)
                return
            self.press('left' if menu['parent_pointer'] == self.address('tabs') else 'back', navigation=True)
        raise AssertionError('Could not reach SET UP tab rail')
