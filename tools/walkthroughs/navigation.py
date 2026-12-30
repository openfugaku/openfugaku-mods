"""Native navigation by observed row order and screen geometry."""
from collections import deque


def _grid_route(menu, target, eligible):
    columns, count = menu['columns'], len(menu['raw_items'])
    start = menu['cursor']
    pending = deque([(start, [])])
    seen = {start}
    for_current = (('down', columns), ('up', -columns), ('right', 1), ('left', -1))
    while pending:
        current, route = pending.popleft()
        if current == target:
            return route
        for key, delta in for_current:
            next_index = current
            for _ in range(count):
                candidate = next_index + delta
                if menu.get('wraps_navigation'):
                    candidate %= count
                elif (not 0 <= candidate < count or abs(delta) == 1
                      and candidate // columns != next_index // columns):
                    break
                next_index = candidate
                if next_index in eligible:
                    if next_index not in seen:
                        seen.add(next_index)
                        pending.append((next_index, [*route, (key, next_index)]))
                    break
    raise ValueError('Requested grid row cannot be reached by native input')



def select_value(camera, value, *, cursor_wait=False):
    menu = camera.menu()
    if menu.get('focus') == 'tabs':
        camera.press('right', navigation=True)
        menu = camera.menu()
    rows = menu['raw_items']
    statuses = menu['item_statuses']
    if len(rows) != len(statuses):
        raise ValueError('Menu status count differs from its rows')
    eligible = [row for row, status in zip(rows, statuses) if status < 2]
    targets = [row for row in eligible if row['value'] == value]
    if len(targets) != 1:
        raise ValueError('Requested native value is absent, disabled or ambiguous: '+str(value))
    visible = [row['index'] for row, status in zip(rows, statuses) if status != 3]
    here, there = visible.index(menu['cursor']), visible.index(targets[0]['index'])
    direction = 'up' if there < here else 'down'
    # The checked descriptor explicitly identifies wrapping lists. Choose
    # the short route through selectable rows without assuming IDs are sorted.
    indices = [row['index'] for row in eligible]
    if menu.get('wraps_navigation') and menu['cursor'] in indices:
        here, there = indices.index(menu['cursor']), indices.index(targets[0]['index'])
        direction = 'up' if (here-there) % len(indices) <= (there-here) % len(indices) else 'down'
    identity = menu.get('identity', menu['pointer'])
    def selected(current):
        if current.get('identity', current['pointer']) != identity:
            raise AssertionError('Native list changed during navigation')
        return current['selected_item']['value'] == value
    if menu.get('columns', 1) > 1:
        for key, index in _grid_route(menu, targets[0]['index'], set(indices)):
            def reached(current):
                selected(current)  # Enforce screen identity at every native move.
                return current['cursor'] == index
            camera.until(key, reached, 2)
        assert selected(camera.menu())
        return
    if menu.get('screen_kind') == 'editor':
        direction = 'left' if there < here else 'right'
    if cursor_wait:
        camera.until(direction, selected, len(visible), cursor_wait=True)
    else:
        camera.until(direction, selected, len(visible))


def menu_key(camera, item):
    """The row value of a mod menu item in this build.

    A build assigns each mod item its key, and the same item's key differs
    between bodies and builds (MOVIE FILM is 0x1011 on the X70 1.10 and 0x1010
    on the X-E2S 1.11), so a guide finds a row by this key, never by a number
    written into the guide. `item` is the item's symbol name or its ref()."""
    name = getattr(item, 'menu', item)
    if not isinstance(name, str):
        raise TypeError(f'menu_key needs a mod item symbol name, not {name!r}')
    return camera.inventory.items[camera.symbols[name]]['key']
