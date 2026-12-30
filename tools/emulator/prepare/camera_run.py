"""Checked camera runs selected by the firmware and configuration graph."""
from dataclasses import dataclass

from emulator.boards.profile import ProfileError, number
from tools import firmware_registry


@dataclass(frozen=True)
class CameraProfile:
    firmware: object
    recipe: dict

    @property
    def factory_options(self):
        return dict(self.recipe['factory_options'], firmware_profile=self.firmware,
                    initial_gpio=self.recipe['initial_gpio'])


def _recipe(selection):
    preset = selection.preset
    camera = preset.get('browser_camera') or {}
    recipe = dict(schema=1, firmware_id=selection.firmware_id,
                  execution_scope=preset.get('execution_scope'),
                  factory_options=selection.factory_options,
                  initial_gpio=[dict(row, level=int(row['level'])) for row in preset.get('initial_gpio', [])],
                  limits=preset.get('limits', []), preview=camera.get('preview'),
                  virtual_card=camera.get('virtual_card', preset.get('virtual_card')))
    for key in ('still_capture', 'sensor'):
        if key in camera:
            recipe[key] = camera[key]
    card = recipe.get('virtual_card')
    if (not isinstance(card, dict) or set(card) - {'filesystem', 'label', 'partition_start', 'sectors_per_cluster', 'sectors'}
            or card['filesystem'] != 'fat32' or not isinstance(card['label'], str)
            or not 1 <= len(card['label']) <= 11 or not card['label'].isascii()
            or type(recipe['factory_options'].get('sd_card_present')) is not bool
            or not recipe['factory_options'].get('sd_card_profile')):
        raise ProfileError('Browser camera requires explicit virtual FAT32 media')
    number(card['partition_start'], positive=True)
    number(card['sectors_per_cluster'], positive=True)
    levels = recipe.get('initial_gpio')
    if not isinstance(levels, list):
        raise ProfileError('Browser camera requires explicit initial external GPIO levels')
    for row in levels:
        if (set(row) != {'port', 'pin', 'level', 'basis'}
                or any(type(row[k]) is not int or not 0 <= row[k] < 16 for k in ('port', 'pin'))
                or type(row['level']) is not int or row['level'] not in (0, 1)
                or not isinstance(row['basis'], str) or not row['basis']):
            raise ProfileError('Browser camera external GPIO level differs')
    if 'preview' not in recipe:
        raise ProfileError('Browser camera requires an explicit preview policy')
    preview = recipe['preview']
    if preview is not None and (not isinstance(preview, dict)
            or set(preview) != {'frames_per_second', 'statistics_every_frames', 'active_statistics_every_frames', 'statistics_profile', 'basis'}
            or type(preview['frames_per_second']) is not int or not 1 <= preview['frames_per_second'] <= 60
            or type(preview['statistics_every_frames']) is not int or not 1 <= preview['statistics_every_frames'] <= 60
            or type(preview['active_statistics_every_frames']) is not int or not 1 <= preview['active_statistics_every_frames'] <= 60
            or not isinstance(preview['statistics_profile'], str) or not preview['statistics_profile']
            or not isinstance(preview['basis'], str) or not preview['basis']):
        raise ProfileError('Browser camera requires explicit preview/statistics cadence')
    hdmi_sink = recipe['factory_options'].get('hdmi_sink')
    if hdmi_sink is not None:
        if (not isinstance(hdmi_sink, dict)
                or set(hdmi_sink) != {'connected', 'edid_hex', 'basis'}
                or type(hdmi_sink['connected']) is not bool
                or not isinstance(hdmi_sink['edid_hex'], str)
                or len(hdmi_sink['edid_hex']) not in (256, 512, 768, 1024)
                or any(char not in '0123456789abcdefABCDEF' for char in hdmi_sink['edid_hex'])
                or not isinstance(hdmi_sink['basis'], str) or not hdmi_sink['basis']):
            raise ProfileError('HDMI scenario requires explicit cable state, EDID bytes and a basis')
    return recipe


def _selection(firmware_id, scenario='browser-camera'):
    from tools.emulator.prepare.run_configuration import resolve
    key = {'browser-camera': 'browser_run', 'connected-hdmi': 'browser_hdmi'}[scenario]
    selection = firmware_registry.load(firmware_id).get(key)
    if selection is None:
        raise ProfileError('No ' + scenario + ' run registered for ' + firmware_id)
    return resolve(firmware_id=firmware_id, **selection)


def _has_browser_recipe(firmware_id):
    return firmware_registry.load(firmware_id).get('browser_run') is not None


def recipe_for(firmware_id, scenario="browser-camera"):
    """Read checked run policy without loading a second firmware image."""
    if scenario not in ("browser-camera", "connected-hdmi"):
        raise ProfileError("Unknown browser camera scenario: " + str(scenario))
    if scenario == "browser-camera" and not _has_browser_recipe(firmware_id):
        from tools.emulator.prepare.browser_facts import recipe
        return recipe(firmware_id)
    return _recipe(_selection(firmware_id, scenario))


def from_selection(selection):
    """Build a camera recipe from a checked run selection, including its inputs."""
    from tools.emulator.prepare.firmware_profile import resolve as resolve_profile
    firmware = resolve_profile(selection.firmware_id, **selection.parameters)
    return CameraProfile(firmware, _recipe(selection))


def resolve(firmware_id, scenario='browser-camera'):
    if scenario == 'connected-usb':
        from emulator.boards.browser_usb import resolve as connected
        return connected(resolve(firmware_id))
    if scenario == 'browser-camera' and not _has_browser_recipe(firmware_id):
        from tools.bringup.emulator_target import RECIPES
        if firmware_id not in RECIPES:
            raise ProfileError('No browser camera run registered for ' + firmware_id)
        from tools.emulator.prepare.browser_facts import profile, recipe
        return CameraProfile(profile(firmware_id), recipe(firmware_id))
    if scenario not in ('browser-camera', 'connected-hdmi'):
        raise ProfileError('Unknown browser camera scenario: ' + str(scenario))
    selection = _selection(firmware_id, scenario)
    return from_selection(selection)


def make_board(profile, *, clock_seconds_2000=None, card_files=(), card_revision=None, card_media=None,
               execution_policy='interactive', video_encoder_backend=None, camera_settings=None):
    from emulator.browser_factory import make_board as construct
    from tools.emulator.prepare.board_inputs import BootInputs
    if card_revision is not None and (type(card_revision) is not int or not 0 <= card_revision < 1 << 64):
        raise ValueError('Initial card revision must be an unsigned 64-bit integer')
    if card_media is not None and card_revision is not None:
        raise ValueError('Retained media already has its revision')
    if card_media is not None and card_files:
        raise ValueError('Retained media cannot also preload files')
    selected_options = dict(profile.factory_options)
    if video_encoder_backend is not None:
        selected_options['video_encoder_backend'] = video_encoder_backend
    if camera_settings is not None:
        selected_options['camera_settings'] = camera_settings
        # Erased storage has no settings bank, so requested settings need one.
        if selected_options.get('storage_profile') == 'erased':
            selected_options['storage_profile'] = 'settings'
    if card_files:
        selected_options['sd_card_present'] = True
    board = construct(**dict(selected_options, clock_seconds_2000=clock_seconds_2000,
                             sd_card_format=profile.recipe['virtual_card'], sd_card_files=tuple(card_files)))
    board.set_execution_policy(execution_policy)
    controls = [d for d in board.devices if type(d) is BootInputs]
    if len(controls) != 1 or 'sd-host' not in board.native_storage_nodes:
        raise ProfileError('Browser camera graph requires one native SD host and GPIO owner')
    if card_media is not None:
        from tools.emulator.prepare.card import CardFiles
        CardFiles.for_board(board).retain(*card_media)
    elif card_revision is not None:
        board._native.card_initialize_revision(board.native_storage_nodes['sd-host'], card_revision)
    return board
