"""Resolve checked connected USB run inputs without inspecting execution."""
from dataclasses import replace

from tools import firmware_registry
from tools.emulator.prepare.run_configuration import resolve as resolve_run
from .profile import ProfileError, freeze, thaw


def _selection(firmware_id):
    selection = firmware_registry.load(firmware_id).get('browser_usb')
    if selection is None:
        raise ProfileError('No browser USB run registered for ' + firmware_id)
    return resolve_run(firmware_id=firmware_id, **selection)


def recipe_for(firmware_id):
    selection = _selection(firmware_id)
    inputs = selection.firmware_inputs
    entry = firmware_registry.load(firmware_id)
    if inputs is None or inputs['source_sha256'] != entry['source']['sha256']:
        raise ProfileError('Browser USB inputs differ from the registered firmware')
    return dict(inputs, factory_options=selection.factory_options)


def resolve(profile):
    """Select declared hardware wiring and external cold inputs on this body."""
    selection = _selection(profile.firmware.firmware_id)
    recipe = recipe_for(selection.firmware_id)
    from tools.emulator.prepare.reference_profiles import resolve_parts
    references = resolve_parts(firmware_registry.load(selection.firmware_id),
        firmware_profile_id=selection.preset.get('firmware_profile_id'),
        power_on_inputs=selection.power_on_inputs)
    base = profile.firmware
    soc, body = thaw(base.soc), thaw(base.board)
    reference = {block['id']: block for block in references.parts['soc']['blocks']
                 if (block.get('device') or {}).get('model') in ('usb', 'usb_phy')}
    soc['blocks'] = [reference.get(block['id'], block) for block in soc['blocks']]
    body.setdefault('service_controllers', {}).update(references.parts['board']['service_controllers'])
    body.setdefault('inputs', {})['usb_connected'] = selection.preset['usb_connected']
    firmware = dict(thaw(base.firmware), **recipe['firmware'])
    connected = replace(base, soc=freeze(soc), board=freeze(body), firmware=freeze(firmware),
                        run_selection=selection)
    from .firmware_contracts import validate
    validate(connected)
    return replace(profile, firmware=connected,
                   recipe=dict(profile.recipe, factory_options=dict(profile.recipe['factory_options'],
                               **recipe['factory_options']), usb=recipe))
