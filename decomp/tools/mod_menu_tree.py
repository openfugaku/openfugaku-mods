"""Validate declared mod menu item parent and page relationships."""

from collections.abc import Mapping
from typing import Any


def validate(items: Mapping[int, Mapping[str, Any]], max_depth: int = 4) -> None:
    """Validate menu links and limit nested page depth.

    ``items`` maps item addresses to their declarations. ``parent`` may refer
    to a stock menu node outside this mapping; ``parent_item`` must refer to a
    declared page item. An item without either parent is allowed, including a
    standalone page opened through ``open_page``.
    """
    if max_depth < 1:
        raise ValueError("max_depth must be positive")

    def has_parent(item: Mapping[str, Any]) -> bool:
        return bool(item.get("parent") or item.get("parent_item"))

    for address, item in items.items():
        parent = item.get("parent")
        parent_item = item.get("parent_item")
        if parent and parent_item:
            raise ValueError(f"item {address:#x} declares both parent and parent_item")
        if parent_item:
            if parent_item not in items:
                raise ValueError(f"item {address:#x} has missing parent_item {parent_item:#x}")
            if not items[parent_item].get("page"):
                raise ValueError(f"item {address:#x} parent_item {parent_item:#x} is not a page")

        open_page = item.get("open_page")
        if open_page:
            target = items.get(open_page)
            if target is None or not target.get("page") or has_parent(target):
                raise ValueError(
                    f"item {address:#x} open_page {open_page:#x} must target a standalone page"
                )

    # A page row and an alias row both push page tables. Follow navigation
    # edges, including aliases, so reuse cannot bypass the depth/cycle bound.
    children = {address: set() for address, item in items.items() if item.get("page")}
    for address, item in items.items():
        parent = item.get("parent_item")
        target = item.get("open_page") or (address if item.get("page") else 0)
        if parent and target:
            children[parent].add(target)

    heights: dict[int, int] = {}
    visiting: set[int] = set()

    def height(address: int) -> int:
        if address in heights:
            return heights[address]
        if address in visiting:
            raise ValueError(f"page cycle includes item {address:#x}")
        visiting.add(address)
        depth = 1 + max((height(child) for child in children[address]), default=0)
        visiting.remove(address)
        heights[address] = depth
        if depth > max_depth:
            raise ValueError(
                f"page chain at item {address:#x} has depth {depth}, maximum is {max_depth}"
            )
        return depth

    for address in children:
        height(address)
