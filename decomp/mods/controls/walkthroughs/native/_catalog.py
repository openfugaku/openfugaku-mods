"""Body identities and enrolled controls from the selected target's own catalogs."""
import json

from tools.walkthroughs.target import firmware_id
from tools.bringup.control_mod import documents
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from decomp.mods.controls.walkthroughs.picker import action_candidates

FIRMWARE=firmware_id()
PROFILE=StockInputs(FIRMWARE)
BODY,_=documents(FIRMWARE)
TABLE={row['id']:row for row in PROFILE.controls()['controls']}
ENROLLED=tuple(PROFILE.profile['binding_controls'])
assert set(ENROLLED)<=TABLE.keys(),'Binding profile names a control absent from its own firmware table'
CONTROLS=tuple(TABLE[identifier] for identifier in ENROLLED)
RINGS=frozenset(identifier for identifier in ENROLLED
    if (BODY['controls'].get(identifier,{}).get('behavior') or {}).get('kind')=='ring')


def fixture(action):
    document={'controls':{'dial':{'version':3,**{
        identifier:{'action':action} for identifier in ENROLLED if identifier not in RINGS}}}}
    if RINGS and action in ('exposure_compensation',*action_candidates()):
        document['stock_choices']={'current':{'values':[
            {'setting':identifier,'value':action} for identifier in sorted(RINGS)]}}
    return {'FUJIMOD/SETTINGS.JSN':json.dumps(document).encode('ascii')}


def excluded_controls():
    """Explain absent reference controls without substituting aliases on this body."""
    reference=StockInputs('x70-110')
    reference_body,_=documents('x70-110')
    excluded=[]
    for identifier in reference.profile['binding_controls']:
        if identifier in ENROLLED:continue
        control=next(row for row in reference.controls()['controls'] if row['id']==identifier)
        physical=control.get('control_id',identifier)
        if physical not in BODY['controls']:
            excluded.append(dict(control=identifier,physical_control=physical,
                reason='Canonical physical control is absent from this body inventory',
                source_body=BODY['body_id'],reference_body=reference_body['body_id']))
        elif identifier not in TABLE:
            excluded.append(dict(control=identifier,physical_control=physical,
                reason='Physical control has no enrolled firmware binding in this target catalog',
                source_body=BODY['body_id'],reference_body=reference_body['body_id']))
    return excluded
