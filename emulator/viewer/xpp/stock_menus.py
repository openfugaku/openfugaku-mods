"""Expose the checked XPP menu graph to stock walkthrough references."""
from collections import defaultdict, deque
import struct
from types import SimpleNamespace

from tools.bringup.locators.firmware_image import FirmwareImage
from tools.bringup.reference_inputs import firmware_document

from ..stock_menu import StockMenus
from .menus import XPPMenuGraph


class UnroutedStockMenu(ValueError):
    """The stock table has no route from its tab column."""


def stock_menus(catalog):
    """Read only mapped update bytes using the same table decoder as the live camera."""
    image = FirmwareImage(catalog.firmware_id)
    facts = firmware_document(catalog.entry, root=catalog.root)['facts']
    reader = SimpleNamespace(read_memory=lambda address, size, cpu: image.read(address, size))
    return XppStockMenus(catalog, image, XPPMenuGraph(reader, facts))


class XppStockMenus(StockMenus):
    """The common reference index projected from XPP's keyed root table."""

    def __init__(self, catalog, image, graph):
        self.catalog, self.image = catalog, image
        self.symbols = catalog.stock_symbols()
        roots = {node['node_index']: node['address'] for node in graph.nodes.values()}
        self.roots = [0] * (max(roots) + 1)
        for code, address in roots.items():
            self.roots[code] = address
        self.tab_pointer = graph.nodes[0]['address']
        self.tabs = {row['child']: (graph.root_by_address[row['child']][0], row['value'])
                     for row in graph._table(self.tab_pointer)['rows']
                     if row['child'] in graph.root_by_address}
        self._root_routes = {
            graph.nodes[int(kind)]['node_index']: route
            for kind, route in graph.routes['root_routes'].items()
        }

        self.nodes, self.incoming = {}, defaultdict(list)
        pending = deque(roots.values())
        seen = set()
        record_format = '<' + 'I' * (graph.layout['record_bytes'] // 4)
        while pending:
            address = pending.popleft()
            if address in seen:
                continue
            seen.add(address)
            if len(seen) > 8192:
                raise ValueError('XPP menu graph exceeds its descriptor bound')
            try:
                node = graph._table(address)
            except ValueError:
                if address in graph.root_by_address:
                    raise
                continue  # Some stock rows use scalar values in the child word.
            rows = []
            for row in node['rows']:
                key, child, record = row['value'], row['child'], row['record']
                words = (struct.unpack(record_format, image.read(record, graph.layout['record_bytes']))
                         if record else (0,) * (graph.layout['record_bytes'] // 4))
                rows.append(dict(key=key, child=child, record=words))
                if child:
                    self.incoming[child].append((address, key))
                    pending.append(child)
            self.nodes[address] = dict(pointer=address, code=node['menu_index'],
                                       kind=node['menu_index'] & 0xff, setting=node['setting'],
                                       page_size=node['rows_per_page'], parent=node['parent'], rows=rows)

    def route(self, pointer, via=None):
        """Find a tab and the ordered opening rows for one stock occurrence."""
        opening_rows = []
        seen = set()
        while pointer not in self.tabs:
            if pointer in seen:
                raise ValueError('Stock menu opening-row cycle')
            seen.add(pointer)
            if via is None:
                opener = self.opener(pointer)
                if opener is None:
                    raise UnroutedStockMenu('Stock menu has no opening row from the tab column')
                parent, key = opener
            else:
                parent, key = self.pointer(via.menu, via.via), via.key
                via = via.via
            if self.row(parent, key)['child'] != pointer:
                raise ValueError('Stock opening row does not lead to its declared child')
            opening_rows.append((parent, key))
            pointer = parent
        kind, tab_key = self.tabs[pointer]
        return kind, tab_key, tuple(reversed(opening_rows))

    def reachable_from_tabs(self, pointer):
        try:
            self.route(pointer)
        except UnroutedStockMenu:
            return False
        return True

    @property
    def root_routes(self):
        return self._root_routes
