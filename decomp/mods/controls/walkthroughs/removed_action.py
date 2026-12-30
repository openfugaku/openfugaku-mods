"""Cold boot with a saved binding whose action was removed from the catalog."""
import json
import struct
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files
from .auto import _lever

CONTROLS = ('exposure_compensation_dial', 'command_control', 'control_ring',
            'auto_mode_selector_lever', 'shutter_speed_dial', 'aperture_ring',
            'focus_mode_selector', 'af_ae_lock_button', 'drive_button',
            'quick_menu_button', 'command_control_press')
FILES = {'FUJIMOD/SETTINGS.JSN': json.dumps({'controls': {
    'dial': {'version': 2, **{name: {'action': 'stills_movie'} for name in CONTROLS}},
    'function': {'selector_up': 'stills_movie'},
    'quick_menu': {'1': 'stills_movie'},
}, 'stock_choices': {'current': {'values': [
    {'setting': 'control_ring', 'value': 'stills_movie'},
]}}}).encode('ascii')}


@card_files(FILES)
@walkthrough('Boot with a removed movie-switch binding', role='test', feature='unlocked_controls')
def saved_binding(camera, guide):
    # ARM layout from lib/settings/include/x70_settings.h: eight pointer/size
    # words precede x70_settings_io. Require actual card reads and successful
    # publication, so startup defaults cannot satisfy this regression.
    def loaded(name):
        io = struct.unpack('<16i', camera.board.read_memory(camera.symbols[name] + 32, 64, 0))
        if not io[5]:
            return False
        assert io[9] == 1 and io[10] == 1 and io[7] == 0, (name, io)
        return True
    for name in ('fujimod_bindings_settings', 'function_settings', 'quick_settings'):
        camera.wait_until(lambda name=name: loaded(name), 'loaded removed-action settings: ' + name)
    # Read the executing configuration after boot, before changing a control.
    from decomp.mods.lib.bindings.gen_catalog import generate
    from tempfile import TemporaryDirectory
    from pathlib import Path
    import re
    with TemporaryDirectory() as directory:
        generate(Path(directory), camera.catalog.firmware_id)
        header = (Path(directory) / 'bindings_catalog.h').read_text()
    indices = dict((name.lower(), int(index)) for name, index in
                   re.findall(r'^#define FUJIMOD_CONTROL_(\w+) (\d+)$', header, re.M))
    with guide.step('View the shooting display after loading saved bindings'):
        assert not camera.menu_is_open()
        assert camera.word('ui_input_settings') != 0x2c
        for offset in range(0, camera.inventory.symbol_sizes['assigned'], 4):
            assert camera.word(camera.symbols['assigned'] + offset) == 0
        for control in CONTROLS:
            assert camera.word(camera.symbols['fujimod_bindings'] + 4 * indices[control]) == 0, control
    base = camera.symbols['ui_input_settings']
    with guide.step('Move the Auto lever to AUTO'):
        _lever(camera, guide, 'AUTO', lambda: camera.word(base + 8) != 0)
        assert camera.word(base) != 0x2c
    with guide.step('Move the Auto lever to MANUAL'):
        _lever(camera, guide, 'manual', lambda: camera.word(base + 8) == 0)
        assert camera.word(base) != 0x2c
    with guide.step('Press DRIVE'):
        camera.tap_control('drive_button')
        assert camera.menu_is_open()
    camera.return_to_shooting()
    with guide.step('Press Q'):
        camera.press('q')
        camera.wait_until(lambda: camera.menu()['menu_id'] == camera.catalog.grid['menu_code'], 'native stock Q menu')
        assert camera.word(camera.symbols['q_assigned']) == 0
    camera.return_to_shooting()
