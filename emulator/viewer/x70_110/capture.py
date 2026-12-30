"""X70 card-media budget shared by native walkthroughs and rehearsals."""
import json


def _browser_card_budget():
    from fujimod._native.emulator import prepare_configuration
    prepared = json.loads(prepare_configuration('x70-110-rec', ['x70-110-browser-camera']))
    card = next(node['model']['card'] for node in prepared['devices']['nodes'] if node['name'] == 'sd')
    budget = card['options']['max_dirty_sectors']
    if type(budget) is not int or not 1 <= budget <= 1 << 21:
        raise ValueError('Browser SD allocation budget is outside the native medium limit')
    return budget


# Preloaded files and subsequent writes share the browser medium's allocation.
SD_MAX_DIRTY_SECTORS = _browser_card_budget()
