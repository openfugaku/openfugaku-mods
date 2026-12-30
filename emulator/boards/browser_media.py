"""Requested camera settings for browser USB sessions, as a settings-bank NAND input.

The emulator builds the bank at run time from the installed flash image and the
firmware's catalog settings layout. Stock firmware loads it through its NAND
controller and produces every USB packet. No RAM write, callee replacement, or
execution observer is used.
"""
import json

from .profile import ProfileError


def _layout(firmware_id):
    """The firmware's generated catalog settings layout."""
    from tools import catalog_records
    records = catalog_records.firmware_records()
    path = records[firmware_id][0] / 'settings.generated.json' if firmware_id in records else None
    if path is None or not path.is_file():
        raise ProfileError(f'{firmware_id} has no located settings layout')
    return json.loads(path.read_text())


def settings_input(firmware_id, recipe, graph):
    """The settings-bank NAND input that replaces the run's selected medium."""
    spec = recipe['settings']
    source = graph['scene']['nands'][spec['nand']]
    layout = _layout(firmware_id)
    unknown = sorted(set(spec['requested']) - set(layout['settings']))
    if unknown:
        raise ProfileError(f'{firmware_id} has no located setting {", ".join(unknown)}')
    if graph['assets'][source['base']]['kind'] != 'dat':
        raise ProfileError('Settings banks require the verified update as the flash image')
    return dict(kind='settings', options=source['options'], base=source['base'],
                layout=layout, requested=spec['requested'])


def install_settings(firmware_id, recipe, graph):
    if recipe.get('settings') is None:
        return
    name = recipe['settings']['nand']
    replaced = graph['scene']['nands'][name]
    graph['scene']['nands'][name] = settings_input(firmware_id, recipe, graph)
    # The replaced medium's own windows (a catalog set) or camera sections are no
    # longer inputs; a session graph carries no camera's compressed sections.
    for asset in [*(replaced.get('assets') or {}).values(), *(replaced.get('camera') or {}).values()]:
        del graph['assets'][asset]


def verify_settings(firmware_id, recipe, graph):
    """The graph's medium must be exactly the requested settings input."""
    if recipe.get('settings') is None:
        raise ProfileError('No requested browser USB settings')
    nand = graph['scene']['nands'][recipe['settings']['nand']]
    if nand.get('kind') != 'settings':
        raise ProfileError('Browser USB medium is not a settings-bank input')
    expected = settings_input(firmware_id, recipe, dict(graph, scene=dict(
        graph['scene'], nands=dict(graph['scene']['nands'], **{recipe['settings']['nand']: dict(
            kind='raw', options=nand['options'], base=nand['base'])}))))
    if nand != expected:
        raise ProfileError('Browser USB settings differ from the catalog layout')
