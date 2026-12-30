"""Explicit firmware context while constructing fresh walkthrough factories."""
from contextlib import contextmanager
from contextvars import ContextVar
from functools import cache

_target=ContextVar('walkthrough_firmware')
_components=ContextVar('walkthrough_components')
_menu_items=ContextVar('walkthrough_menu_items',default=None)
_built_items=ContextVar('walkthrough_built_menu_items',default=None)
_symbols=ContextVar('walkthrough_symbols',default=None)
_menu_manifest=ContextVar('walkthrough_menu_manifest',default=None)


def firmware_id():
    try:return _target.get()
    except LookupError:raise ValueError('Walkthrough factory requires an explicit firmware target') from None


def build_selected():
    """Whether a build is selected; a unit test can import guides without one."""
    return _components.get(None) is not None


def built(component):
    """Whether the build under test contains a mod or library ('lib-NAME')."""
    components=_components.get(None)
    if components is None:raise ValueError('Walkthrough factory requires the selected build components')
    return component in components


@cache
def _catalog(firmware):
    from emulator.viewer.camera_catalog import CameraCatalog
    return CameraCatalog.load(firmware)


@cache
def stock_menus(firmware):
    catalog=_catalog(firmware)
    if 'stock_menus' in catalog.data['implementations']:
        return catalog.implementation('stock_menus')(catalog)
    if 'menus' not in catalog.data:
        raise ValueError(f'{firmware}: no decoded stock menus')
    image,symbols,_=catalog.implementation('stock')(catalog)
    return catalog.implementation('menus')(image,symbols,catalog)


@cache
def stock_setting_ids(firmware):
    """Stock UI_SETP_* names to the body's own setting IDs."""
    from tools import firmware_registry
    from tools.bringup.reference_inputs import firmware_document
    names=firmware_document(firmware_registry.load(firmware))['facts']['menu_setting_names']['value']
    return dict(names)


def stock_setting_row(menu, setting, *, firmware=None):
    """The stock row of `menu` whose child menu reports `setting` (a UI_SETP_* name).

    Row keys and submenu codes are per body (NOISE REDUCTION: X70 key 0x20,
    X100T 0x1f; SCREEN SET-UP code 88 vs 81), so guides name rows by the
    stock setting they open. `menu` is a stock menu, or a row whose child is
    the menu to search."""
    from fujimod.walkthroughs import MenuReference, ref
    firmware=firmware_id() if firmware is None else firmware
    menus=stock_menus(firmware)
    if isinstance(menu,MenuReference):
        pointer=menus.row(menus.pointer(menu.menu,menu.via),menu.key)['child']
        parent=dict(menu=menus.nodes[pointer]['code'],via=menu)
    else:
        pointer=menus.pointer(menu)
        parent=dict(menu=menu)
    wanted=stock_setting_ids(firmware).get(setting)
    if wanted is None:raise ValueError(f'{firmware} has no stock setting {setting}')
    keys=[row['key'] for row in menus.nodes[pointer]['rows']
          if row['child'] in menus.nodes and menus.nodes[row['child']]['setting']==wanted]
    if len(keys)!=1:raise ValueError(f'{firmware}: stock menu does not list {setting} exactly once')
    return ref(key=keys[0],**parent)


def stock_setting_opener(setting, *, firmware=None):
    """The stock row, with its path, that opens the only menu reporting `setting`.

    For menus a body keeps in different places (DISP. CUSTOM SETTING: X70
    SCREEN SET-UP, X100T SHOOTING MENU)."""
    firmware=firmware_id() if firmware is None else firmware
    menus=stock_menus(firmware)
    wanted=stock_setting_ids(firmware).get(setting)
    nodes=[pointer for pointer,node in menus.nodes.items() if wanted is not None and node['setting']==wanted]
    if reachable := getattr(menus, 'reachable_from_tabs', None):
        nodes = [pointer for pointer in nodes if reachable(pointer)]
    if len(nodes)!=1:raise ValueError(f'{firmware}: no single stock menu for {setting}')
    from fujimod.walkthroughs import ref
    node=nodes[0]
    openers=[(parent,key) for parent,key in menus.incoming[node] if parent==menus.nodes[node]['parent']]
    if len(openers)!=1:raise ValueError(f'{firmware}: {setting} has no single opening row')
    parent,key=openers[0]
    menu=menus.reference(parent)
    return ref(menu=menu.menu,key=key,via=menu.via)


def still_path_profile():
    """The board profile a guide that photographs selects before boot on this target, or None.

    An adapter that lists the still-capture inputs among its `BOARD_PROFILES` (the X-Processor 4 graph
    boards) photographs only on that board: its default board models no still path. Any other body's
    board is left as the guide declared it."""
    from tools.walkthroughs.fixtures import STILL_CAPTURE_INPUTS
    try:
        catalog = _catalog(firmware_id())
    except (KeyError, ValueError, OSError):
        return None  # a body without a walkthrough catalog runs no guide
    profiles = getattr(catalog.implementation('camera'), 'BOARD_PROFILES', ())
    return dict(STILL_CAPTURE_INPUTS) if STILL_CAPTURE_INPUTS in profiles else None


def stock_offers(reference):
    """Whether the target's stock menu tables hold a stock row (ref(menu=..., key=...)).

    A body without a stock menu decoder offers no stock menu row."""
    catalog = _catalog(firmware_id())
    if 'menus' not in catalog.data and 'stock_menus' not in catalog.data['implementations']:
        return False
    menus=stock_menus(firmware_id())
    try:pointer=menus.pointer(reference.menu,reference.via)
    except ValueError:return False
    return any(row['key']==reference.key for row in menus.nodes[pointer]['rows'])


def compiled_menu_items():
    return _menu_items.get()


def built_menu_items():
    """Menu item names selected by the image build manifest."""
    items=_built_items.get()
    if items is None:raise ValueError('Walkthrough factory requires the image build manifest')
    return items


def built_symbols():
    """Mod symbol names linked into the selected image build."""
    symbols=_symbols.get(None)
    if symbols is None:raise ValueError('Walkthrough factory requires the image build manifest')
    return symbols


def built_symbols_or_none():
    """Linked symbol names, or None when listing without an image build."""
    return _symbols.get(None)

def linked_menu_manifest():
    """The selected build's linked menu inventory, if discovery has a build."""
    return _menu_manifest.get()


def manifest_symbols(manifest):
    """Linked symbol names: arm32 manifests list {name, mod, address} rows, X-Processor Pro
    manifests map each name to its address."""
    symbols=manifest['symbols']
    return symbols.keys() if isinstance(symbols,dict) else (row['name'] for row in symbols)


@contextmanager
def selected(firmware,components=None,*,menu_items=None,manifest=None,menu_manifest=None):
    if manifest is not None and manifest['target']!=firmware:
        raise ValueError('Walkthrough build manifest is for another firmware target')
    token=_target.set(firmware)
    parts=_components.set(None if components is None else frozenset(components))
    menu_token=_menu_items.set(menu_items)
    built_items=_built_items.set(None if manifest is None else frozenset(
        row['name'] for row in manifest.get('menu_rows', {}).get('items', [])))
    symbols=_symbols.set(None if manifest is None else frozenset(manifest_symbols(manifest)))
    linked_menu=_menu_manifest.set(menu_manifest)
    try:yield
    finally:
        _menu_manifest.reset(linked_menu)
        _symbols.reset(symbols)
        _built_items.reset(built_items)
        _menu_items.reset(menu_token)
        _components.reset(parts)
        _target.reset(token)
