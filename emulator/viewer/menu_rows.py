"""Read the rows of a menu a camera reports."""

HIDDEN = 3


def row_statuses(menu):
    """Each row value's native status: 0 available, 2 shown disabled, 3 hidden.

    A mod's row can stand in for a stock row on the same key. The menu then
    reports both, the stock one hidden: the row on screen answers for the key."""
    statuses = {}
    for row, status in zip(menu['raw_items'], menu['item_statuses'], strict=True):
        if statuses.get(row['value'], HIDDEN) == HIDDEN:
            statuses[row['value']] = status
    return statuses
