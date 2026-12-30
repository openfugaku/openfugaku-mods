"""Select private browser preparation recipes from checked firmware facts."""
from functools import lru_cache
import json

from tools import firmware_registry as registry


@lru_cache(maxsize=128)
def observation_document(firmware_id):
    """Resolve passive observations for a qualification run, without certifying them."""
    entry = registry.load(firmware_id)
    from tools.bringup.reference_inputs import firmware_document
    data = firmware_document(entry)
    if (data.get('format_version') != 2 or data.get('firmware_id') != firmware_id
            or data.get('firmware_sha256') != entry['source']['sha256']):
        raise ValueError('Browser facts differ from the registered firmware')
    for key in ('controls', 'cfgdata_location', 'remote_menu', 'ui_mode', 'menu_cursor',
                'ui_modes', 'identity_checks'):
        if data['facts'].get(key, {}).get('value') is None:
            raise ValueError('Browser facts unresolved: ' + key)
    return data


def document(firmware_id):
    data = observation_document(firmware_id)
    if not data['facts']['remote_menu']['emulator_confirmed']:
        raise ValueError('Browser menu facts have no execution confirmation')
    return data


def recipe(firmware_id):
    from tools.bringup.emulator_target import RECIPES
    selected = RECIPES[firmware_id]
    from .run_configuration import option_preset
    options = option_preset(selected.option_overlay_id, private=selected.private_options)
    from .run_configuration import resolve
    from .reference_profiles import resolve_parts
    selection = resolve(selected.configuration_id, overlays=selected.overlays + selected.browser_overlays,
                        private_overlays=selected.private_browser_overlays, firmware_id=firmware_id)
    options.update(selection.factory_options)
    # Discovery starts with erased storage. A browser opens a configured
    # camera, using the settings on its camera run even when the host graph
    # is assembled through a distinct driver run.
    if options.get('storage_profile') == 'erased':
        camera = resolve(firmware_id, firmware_id=firmware_id)
        requested = camera.preset.get('settings', {}).get('requested')
        if requested:
            options.update(storage_profile='profile', camera_settings=requested)
    body = resolve_parts(registry.load(firmware_id), power_on_inputs=selection.power_on_inputs).parts['board']
    if 'control_bus1' in body.get('service_controllers', {}):
        options.pop('secondary_bus_profile', None)
    # A shared REC overlay may request sensor frames; the browser renders them
    # only from resolved sensor geometry and radiometry, so a body without both
    # stays on its UI-only scene.
    if body.get('sensor_capture') is None or 'radiometry' not in body.get('capture_color', {}):
        options.pop('sensor_frame_clock', None)
    return dict(schema=1, firmware_id=firmware_id, execution_scope='emulator-only',
                boot_limit=selected.boot_instructions,
                factory_options=dict(options, entry='loader', quantum=10_000, video_encoder_backend='software',
                    sd_card_profile='declared-blank-sdhc-default-speed-unmeasured',
                    sd_card_present=options.get('sd_card_present', False), sd_card_sectors=16_777_216),
                initial_gpio=[], preview=None,
                virtual_card=dict(filesystem='fat32', label='CAMERA',
                                  partition_start=8192, sectors_per_cluster=64))


def profile(firmware_id):
    from tools.bringup.emulator_target import RECIPES
    from emulator.boards.boot_profile import resolve_boot
    selected = RECIPES[firmware_id]
    document(firmware_id)
    return resolve_boot(firmware_id, configuration_id=selected.configuration_id,
                        overlays=selected.overlays + selected.browser_overlays,
                        private_overlays=selected.private_browser_overlays)
