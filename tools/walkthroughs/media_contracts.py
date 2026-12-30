"""Renderer contracts for website heroes.

Most heroes demonstrate features through Focalized UI. MENU STYLE and MENU
ANIMATIONS also demonstrate stock rendering itself, so their recordings need
those renderers. The ownership observer names each screen's renderer: a stock
menu is either Focalized UI's replaced page or a native screen Focalized UI
has no replacement for. Guide names only select styles, never owners.
"""
from dataclasses import dataclass


@dataclass(frozen=True)
class MenuContract:
    policy: str
    styles: tuple[int, ...]
    owners: tuple[str, ...] = ('focalized', 'native')


FOCALIZED = MenuContract('focalized-menu', (5,))
STYLE_EFFECTS = MenuContract('stock-effect-menus', (0, 1, 2, 3, 4, 5))
ANIMATION_EFFECTS = MenuContract('stock-effect-menus', (0, 5))

CONTRACTS = {
    'menu-theme/hero/menu_theme': STYLE_EFFECTS,
    'lib-menu-setup/styles/available': STYLE_EFFECTS,
    **{'lib-menu-setup/menu_style/' + style: STYLE_EFFECTS
       for style in ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01', 'fujimod')},
    'menu-animations/animations/on': ANIMATION_EFFECTS,
    'menu-animations/animations/off': ANIMATION_EFFECTS,
}


def menu_contract(walkthrough):
    return CONTRACTS.get(walkthrough, FOCALIZED)
