"""HDMI OUTPUT card preview: the shooting view on an HDMI monitor."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import hdmi_inputs
from .output import ITEM


@hdmi_inputs
@walkthrough('Shooting on an HDMI monitor', role='hero', feature='hdmi_output', hero=ref(menu=ITEM))
def hdmi_output(camera, guide):
    """LIVE VIEW is the default: plug in a monitor and keep shooting."""
    # ARM32 x70_settings_file: eight words precede io, whose loads/errors
    # counters are words 5/7 (x70_settings.h). Check the applied defaults.
    settings = camera.symbols['hdmi_rec_settings'] + 32
    camera.wait_until(lambda: camera.word(settings + 5*4) > 0, 'HDMI settings load')
    assert camera.word(settings + 7*4) == 0, 'HDMI settings did not decode'
    assert camera.word(camera.symbols['hdmi_rec_enabled']) == 1, 'LIVE VIEW is not the loaded default'
    camera.connect_hdmi()
    with camera.display_output('hdmi'):
        with guide.step('Shooting view on the HDMI monitor', hold=1.5, still=True):
            camera.check_hdmi(live=True)
        with guide.step('Half-press the shutter', hold=1.5):
            camera.half_press_shutter()
            camera.check_hdmi(live=True)
