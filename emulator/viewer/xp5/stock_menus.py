"""An X-Processor 5 body's stock menu graph, from the located menu tree.

The `stock_menus` implementation of a walkthrough catalog
(tools.walkthroughs.target.stock_menus). It reads the firmware's corpus, as the
mod build does; labels and artwork are not decoded here.
"""
from types import SimpleNamespace


def stock_menus(catalog):
    from emulator.viewer.stock_menu import LocatedMenus
    from tools.bringup.locators import menu_tree64
    from tools.bringup.locators.corpus import Corpus
    corpus = Corpus(catalog.firmware_id)
    contract = menu_tree64.tree(corpus)
    # No route opens a root by name yet, so every menu is named through its opener.
    return LocatedMenus(SimpleNamespace(read=corpus.read), contract, SimpleNamespace(root_routes={}))
