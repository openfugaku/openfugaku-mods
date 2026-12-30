"""Run an existing walkthrough once under each menu theme.

    from tools.walkthroughs.per_theme import for_each_theme

    @walkthrough('Choose the grain size')
    def grain_size(camera, guide): ...
    for_each_theme(grain_size)

registers grain_size_x100vi, grain_size_cupertino, grain_size_teenage and
grain_size_eva01 in the calling module. Each boots with its theme saved in
FUJIMOD/SETTINGS.JSN (merged into the original's own card fixtures), so the
original steps run unchanged under that theme, with no menu trip before them;
the variant waits (3 s at most) for the boot load to apply the theme. The theme selector itself is
exercised natively by the menu-theme walkthroughs. The original runs with the
default menu style: FUJIMOD where Focalized UI is built, otherwise STOCK.

for_stock_style(grain_size) registers grain_size_stock the same way, so one
source runs in the FUJIMOD and STOCK styles. @in_stock_style boots a guide
that checks stock's own menu in the STOCK style. Such a walkthrough names menus
and choices (ref, select_menu_item, open_menu_item, select_value) and reads
results through the native menu, never through one style's drawing.
"""
from __future__ import annotations
from tools.walkthroughs.card_json import card_json

import functools
import json
import sys

from fujimod.walkthroughs import Scenario, walkthrough
from tools.walkthroughs.fixtures import SETTINGS, card_files
from tools.walkthroughs.menu_style import STYLES, offered, stock_offered
from tools.walkthroughs.target import build_selected, built

THEMES = ('stock', 'x100vi', 'cupertino', 'teenage', 'eva01')
LABELS = ('STOCK', 'X100VI', 'CUPERTINO', 'TEENAGE', 'EVA-01')


def _register(scenario: Scenario, option: int, caller: dict) -> Scenario:
    name = f'{scenario.__name__}_{THEMES[option]}'
    if name in caller:
        return caller[name]
    # The theme is read at boot, so a walkthrough that starts from another
    # starts from that one's variant under the same theme.
    start = scenario.walkthrough_start_from
    if start is not None:
        start = _register(start, option, sys.modules[start.__module__].__dict__)

    def variant(camera, guide):
        # SETTINGS.JSN is read by lib/cardio's boot pump after REC, which
        # can finish just after the guide's first instruction: wait for it.
        camera.wait_until(lambda: camera.word('x70_menu_style_selected') == option,
                          f'{THEMES[option]} loaded from SETTINGS.JSN', seconds=3)
        scenario(camera, guide)
    variant = walkthrough(f'{scenario.walkthrough_title} with {LABELS[option]}',
                          start_from=start,
                          role='test' if scenario.walkthrough_role != 'hero' else None,
                          feature=scenario.walkthrough_feature)(variant)
    files = dict(getattr(scenario, 'walkthrough_card_files', {}))
    settings = card_json(files.get(SETTINGS, b'{}'))
    settings.setdefault('menu', {})['style'] = THEMES[option]
    files[SETTINGS] = json.dumps(settings).encode()
    card_files(files)(variant)
    for attribute, value in vars(scenario).items():
        if attribute.startswith('walkthrough_') and not hasattr(variant, attribute):
            setattr(variant, attribute, value)
    variant.walkthrough_factory = True
    variant.walkthrough_module = caller['__name__']
    caller[name] = stock_offered(variant) if option == 0 else offered(option, variant)
    return caller[name]


def for_each_theme(scenario: Scenario) -> None:
    # The themes exist only where menu-theme is built (lib/menu-setup).
    if not built('menu-theme'):
        return
    caller = sys._getframe(1).f_globals
    for option in range(1, len(THEMES)):
        _register(scenario, option, caller)


def for_stock_style(scenario: Scenario) -> None:
    # Without Focalized UI the original already runs in the STOCK style.
    if not built('focalized-ui'):
        return
    _register(scenario, 0, sys._getframe(1).f_globals)


def in_stock_style(scenario: Scenario) -> Scenario:
    """Boot `scenario` in the STOCK menu style where Focalized UI is built:
    it checks stock's own menu, so it runs only where MENU STYLE offers STOCK
    (not on a Focalized-only build). Theme variants registered from it still
    boot in their theme."""
    if not build_selected() or not built('focalized-ui'):
        return scenario
    files = dict(getattr(scenario, 'walkthrough_card_files', {}))
    settings = card_json(files.get(SETTINGS, b'{}'))
    settings.setdefault('menu', {})['style'] = THEMES[0]
    files[SETTINGS] = json.dumps(settings).encode()

    @functools.wraps(scenario)
    def run(camera, guide):
        wait_style_loaded(camera)
        scenario(camera, guide)
    return stock_offered(card_files(files)(run))


def wait_style_loaded(camera) -> None:
    """Wait for an @in_stock_style guide's style after a boot: SETTINGS.JSN
    applies after REC (see _register), and FUJIMOD shows until it does."""
    if 'x70_menu_style_selected' in camera.symbols:
        camera.wait_until(lambda: camera.word('x70_menu_style_selected') != STYLES.index('fujimod'),
                          'menu style loaded from SETTINGS.JSN', seconds=3)
