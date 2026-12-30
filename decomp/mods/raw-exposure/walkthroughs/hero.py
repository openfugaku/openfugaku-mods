"""Show RAW HIGHLIGHT changing the live exposure preview."""
import struct

from fujimod.walkthroughs import option, ref, walkthrough
from tools.walkthroughs.framing.memory import main_image
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs.input_settings import input_setting


FACE_DETECTION = ref(menu=0x31, key=6)
QUALITY = ref(menu='ui_shooting_menu_node', key=0x3d)
PHOTOMETRY = ref(menu='ui_shooting_menu_node', key=0x14)
RAW_HIGHLIGHT = option(PHOTOMETRY, 'RAW HIGHLIGHT')


def _choose(camera, guide, item, index, label):
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step('Choose ' + label):
        select_value(camera, index)
    camera.press('menu')
    camera.return_to_shooting()


def _preview_light(camera):
    frame = camera.board.live_preview_state()
    physical, readouts = frame['physical_exposure'], frame['readouts']
    assert physical is not None and readouts is not None, 'No live sensor exposure is available'
    digital_gain = readouts['digital_gain_q10']
    sensor = physical['exposure']
    light = sensor['seconds'] * sensor['analog_gain'] / physical['aperture_squared']
    return light * digital_gain / 1024


def _visible_live_view(camera):
    state = camera.session.sample(False)
    assert state['ui']['mode'] == 3
    main = main_image(camera, pixels=True)
    assert main is not None and main.rgb is not None
    assert float(main.rgb.std()) > 5, 'The live view is blank'
    return _preview_light(camera)


@walkthrough('RAW HIGHLIGHT live exposure preview', role='hero',
             feature='highlight_metering', hero=RAW_HIGHLIGHT)
def raw_highlight(camera, guide):
    _choose(camera, guide, FACE_DETECTION, 1, 'OFF')
    camera.set_focus_mode('mf')
    _choose(camera, guide, QUALITY, 2, 'FINE+RAW')
    assert input_setting(camera, 'ccd_raw') == 2
    camera.set_display_level('standard')

    camera.return_to_shooting()
    value_address = camera.inventory.native_settings[camera.symbols['highlight_picker']]['value_address']
    with guide.step('MULTI live view'):
        assert camera.word(value_address) == 0
        multi_light = _visible_live_view(camera)

    _choose(camera, guide, PHOTOMETRY, 4, 'RAW HIGHLIGHT')

    def report():
        return struct.unpack('<3I3i8f', camera.board.read_memory(
            camera.symbols['highlight_meter_observation'], 56, 0))

    def result_ready():
        observed = report()
        return (observed[:3] == (1, 1, 1) and observed[7:9] == (360.0, 33.0)
                and camera.word(camera.symbols['highlight_primary_trace'] + 20) == 0x200)

    with guide.step('RAW HIGHLIGHT live view'):
        camera.wait_until(result_ready, 'RAW HIGHLIGHT exposure result')
        observed = report()
        assert camera.word(value_address) == 4
        assert observed[3] == max(-32768, min(32767, int(observed[6]) - 360 + 33)), observed
        camera.wait_until(lambda: _preview_light(camera) > multi_light,
                          'live exposure raised by RAW HIGHLIGHT', seconds=5)
        raw_light = _visible_live_view(camera)
    guide.report['live_exposure_change'] = dict(
        multi=multi_light, raw_highlight=raw_light, ratio=raw_light / multi_light)
    assert raw_light > multi_light, (multi_light, raw_light)
