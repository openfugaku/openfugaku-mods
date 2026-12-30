"""Native assignment and press-again behavior beside stock DOF preview."""
from tools.walkthroughs.card_json import card_json
import importlib.util
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image
from fujimod.emulator.catalog import resolve_firmware
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.films.effects import current_recording_thumbnail, recording_thumbnail
from tools.walkthroughs.films.observe import film_words
from tools.walkthroughs.display import capture_display
from tools.walkthroughs.framing.exposure import manual_exposure
from tools.walkthroughs.navigation import select_value

DIRECTORY = Path(__file__).resolve().parents[1]
HEADROOM = DIRECTORY.parent/'lib/development/exr2/headroom-view'
spec = importlib.util.spec_from_file_location('headroom_generate', HEADROOM/'generate.py')
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)


def _registers(camera, offsets):
    bank, = card_json(camera.board.native.device_states('exr2-isp-parameters'))
    words = bank['words']
    return {offset: words[offset//4] for offset in offsets}


def _parameters_after_toggle(camera, enabled):
    # The flag is stored before native hardware acquisition and descriptor
    # copies. Require the complete upload, using the current stock shadow.
    overrides = gen.words() if enabled else {}
    stock, actual, expected = {}, {}, {}
    def ready():
        nonlocal stock, actual, expected
        stock = film_words(camera)
        expected = stock | overrides
        actual = _registers(camera, expected)
        return actual == expected
    camera.wait_until(ready, 'RAW VIEW complete live parameter upload')
    assert actual == expected
    return stock, actual


def _badge_mask(png):
    image = np.asarray(Image.open(BytesIO(png)).convert('RGB'))
    crop = image[432:468, 58:100].astype(int)
    return (crop.min(axis=2) > 180) & (crop.max(axis=2)-crop.min(axis=2) < 12)


def _badge(camera):
    return _badge_mask(camera.capture().png())


def _badge_after_toggle(camera, before, enabled):
    def ready():
        display = capture_display(camera, diagnostics=False)
        if display is None:
            return False
        changed = int(np.count_nonzero(_badge_mask(display.png()) != before))
        return changed > 40 if enabled else changed < 10
    camera.wait_until(ready, 'RAW VIEW badge after native OSD publication')
    return int(np.count_nonzero(_badge(camera) != before))


def _scene_after_toggle(camera, before, enabled):
    # Register restoration precedes the next sensor/DMA/display handoff.
    # Observe that real frame rather than the prior scanout.
    shown = None
    def ready():
        nonlocal shown
        shown = current_recording_thumbnail(camera)
        if shown is None:
            return False
        change = float(np.abs(shown-before).mean())
        return float(shown.std()) > 8 and (change > 3 if enabled else change < 10)
    camera.wait_until(ready, 'RAW VIEW scene after native image processing and scanout')
    return shown


def _action_binding(camera, name):
    layout = camera.inventory.qfn
    owner_symbol = f'action_{name}'
    target_owner = camera.inventory.symbols.get(owner_symbol)
    assert target_owner, f'No declared action owner symbol for {name}'
    used = camera.word(layout['used'])
    assert used <= layout['capacity'], 'Native Q/Fn binding count exceeds its capacity'
    for index in range(used):
        binding = camera.word(layout['bindings'] + 4 * index)
        if not binding:
            continue
        owner = camera.word(binding + layout['owner'])
        if owner == target_owner:
            return binding, owner
    raise AssertionError(f'No native Q/Fn binding is registered for {name}')


def _assignment_key(camera, name):
    _, target_owner = _action_binding(camera, name)
    layout = camera.inventory.qfn
    menu = camera.menu()
    assert menu['pointer'] == camera.symbols['x70_qfn_native_assignment_node']
    owners = []
    for index in range(camera.word(layout['used'])):
        binding = camera.word(layout['bindings'] + 4 * index)
        if camera.word(binding + layout['assignments']) & 2:
            owners.append(camera.word(binding + layout['owner']))
    assert target_owner in owners, f'{name} is not available for Fn assignment'
    keys = sorted(row['value'] for row in menu['raw_items'])
    generated = keys[-len(owners):]
    assert (len(keys) == len(set(keys)) and len(generated) == len(owners)
            and generated == list(range(generated[0], generated[0] + len(owners)))), \
        'Native Fn assignment keys do not match enrolled actions'
    return generated[owners.index(target_owner)]


def _assign(camera, guide, raw):
    camera.return_to_shooting()
    buttons, wifi = ref(menu=0x2a), ref(menu=0x2a, key=5)
    with guide.step(t'Choose {buttons.path()}'):
        camera.select_menu_item(buttons)
    camera.open_menu_item(buttons)
    with guide.step(t'Choose {wifi.path(relative_to=buttons)}'):
        camera.select_menu_item(wifi)
    camera.press('menu', navigation=True)
    key = _assignment_key(camera, 'raw_view')
    rows = camera.menu()['raw_items']
    keys = [row['value'] for row in rows]
    assert keys[keys.index(4)+1] == key, 'RAW VIEW is not beside PREVIEW DEPTH OF FIELD'
    if raw:
        with guide.step('Choose RAW VIEW'):
            select_value(camera, key)
    else:
        target = ref(menu=0x2b, key=4, via=wifi)
        with guide.step(t'Choose {target}'):
            select_value(camera, 4)
    camera.press('menu')
    binding = camera.word(camera.symbols['assigned'] + 4*5)
    if raw:
        _, owner = _action_binding(camera, 'raw_view')
        assert binding and camera.word(binding+camera.inventory.qfn['owner']) == owner
    else:
        assert binding == 0, 'Stock DOF did not clear the mod assignment'
    camera.return_to_shooting()


def _aperture_priority(camera, guide):
    mode = camera.symbols['ui_input_settings']
    # ui_operation_kind_is_eligible(4), 0x1042640, refuses DOF in P and S.
    with guide.step('Set the aperture ring to f/8'):
        with guide.action():
            camera.set_control_position('aperture_ring', '8', lambda: camera.word(mode) == 0x23)
        assert camera.word(mode) == 0x23


@walkthrough('Assign RAW VIEW and toggle it like depth-of-field preview',
             role='hero', feature='raw_view', hero=ref(menu=0x2a, key=5))
def toggle(camera, guide):
    firmware = camera.catalog.firmware_id
    # The native selector tables at 0xac6768 (X-E2) and 0xac64cc (X-E2S)
    # put DOWN in Fn6. X70's Fn6 is the Wi-Fi button (FUNCTION).
    button = 'down' if firmware in ('xe2-411', 'xe2s-111') else 'fn'
    controls = resolve_firmware(firmware)['physical_controls']['controls']
    if 'aperture_ring' in controls:
        _aperture_priority(camera, guide)
    else:
        # A lensless fixture can select manual exposure with its shutter dial.
        manual_exposure(camera, guide, iso=400 if firmware == 'xe2s-111' else 200)
    _assign(camera, guide, False)
    depth = camera.symbols['ui_input_settings'] + 0x670
    assert camera.word(depth) == 0
    for enabled in (1, 0):
        with guide.step('Press the function button to '+('preview depth of field' if enabled else 'end depth-of-field preview')):
            camera.press(button)
            camera.wait_until(lambda: camera.word(depth) == enabled, 'stock DOF toggle after the complete key pulse')
            camera.capture()
            assert camera.word(depth) == enabled, ('Stock DOF did not retain its toggle after press/release', enabled, camera.word(depth))
    guide.report['stock_dof_lifetime'] = 'press/release retains ON; second press/release turns OFF'

    _assign(camera, guide, True)
    before = recording_thumbnail(camera)
    badge_before = _badge(camera)
    for enabled in (1, 0):
        with guide.step('Press the function button for RAW VIEW '+('ON' if enabled else 'OFF')):
            camera.press(button)
            camera.wait_until(lambda: camera.word('raw_view_enabled') == enabled, 'RAW VIEW toggle after the complete key pulse')
            assert camera.word('raw_view_enabled') == enabled
            stock, actual = _parameters_after_toggle(camera, enabled)
            assert actual[0x838] == stock[0x838]
            shown = _scene_after_toggle(camera, before, enabled)
            change = float(np.abs(shown-before).mean())
            assert float(shown.std()) > 8, 'Published recording scene is blank'
            assert change > 3 if enabled else change < 10, 'Fn did not change/restore the displayed scene'
            badge_change = _badge_after_toggle(camera, badge_before, enabled)
            assert badge_change > 40 if enabled else badge_change < 10, 'Active RAW badge did not appear/disappear'
            guide.report.setdefault('raw_view_outcomes', []).append(dict(
                enabled=enabled, pixel_change=change, badge_changed_pixels=badge_change,
                indicator='owner RAW badge and eye', white_u14=gen.tables.parameters()['white_u14'],
                calibrated=False, limits='Declared preview law; physical RAW clipping remains unqualified'))
