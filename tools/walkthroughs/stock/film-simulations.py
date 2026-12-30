"""Compare stock RAW color-path output with that body's camera captures.

This grades the image processor's packed YCbCr output, never an encoded JPEG
or a standalone mathematical color model.
"""
from pathlib import Path

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.stock.checks import check, plan
from tools.walkthroughs.stock.native import require_method


def reference_bytes(camera, reference):
    root = Path(camera.catalog.root).resolve()
    path = (root / reference['path']).resolve()
    if not path.is_relative_to(root):
        raise ValueError('Film reference escapes the catalog root')
    data = path.read_bytes()
    return data


@walkthrough('Reproduce stock film simulations')
def film_simulations(camera, guide):
    body = camera.catalog.data['body_id']
    references = camera_references(camera.catalog)
    simulations = require_method(camera, 'stock_film_simulations')()
    assert len(simulations) == len(film_parts(camera.catalog)), 'Native film inventory lost stock choices'
    plan(guide, [film['id'] for film in simulations])
    for film in simulations:
        identity = film['id']
        with check(guide, identity), guide.step(film['label']):
            captures = references['simulations'].get(identity)
            if not captures:
                raise ValueError(f'{body}: no camera reference captures for {identity}')
            for capture in captures:
                raf = reference_bytes(camera, capture['raf'])
                expected_input = reference_bytes(camera, capture['raw_input'])
                expected_output = reference_bytes(camera, capture['ycbcr_output'])
                observed = require_method(camera, 'develop_raw_color_path')(raf, film)
                assert observed['native_commit'] and observed['film_id'] == identity
                assert observed['raw_input'] == expected_input, 'Image-processor RAW input differs from camera'
                assert observed['ycbcr_output'] == expected_output, 'Pre-JPEG YCbCr differs from camera'
                assert observed['patches'] == capture['patches'] > 0


def camera_references(catalog):
    body = catalog.data['body_id']
    references = catalog.data['observation'].get('film_simulation_references')
    if not references:
        raise ValueError(f'{body}: no per-body camera reference captures registered for stock RAW color-path replay')
    if references['body_id'] != body:
        raise ValueError('Film camera references belong to a different body')
    return references


def film_parts(catalog):
    from tools.bringup.reference_inputs import firmware_document
    facts = firmware_document(catalog.entry)['facts']
    setting_names = facts.get('menu_setting_names')
    menu_tree = facts.get('menu_tree')
    if setting_names and setting_names.get('value') and menu_tree and menu_tree.get('value') and 'UI_SETP_FILM_SIM' in setting_names['value']:
        setting = setting_names['value']['UI_SETP_FILM_SIM']
        nodes = [node for node in menu_tree['value']['nodes'].values()
                 if node['setting'] == setting]
        counts = {node['row_count'] for node in nodes}
        if len(counts) != 1 or not (count := counts.pop()):
            raise ValueError('No unambiguous located stock film-simulation inventory')
        return [f'film-{index}' for index in range(count)]
    references = catalog.data.get('observation', {}).get('film_simulation_references')
    if references and 'simulations' in references:
        return list(references['simulations'].keys())
    return [f'film-{index}' for index in range(11)]


film_simulations.stock_preflight = camera_references
film_simulations.stock_parts = film_parts
