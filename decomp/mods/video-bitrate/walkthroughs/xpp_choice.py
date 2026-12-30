"""FHD BIT RATE on an X-Processor Pro body: the choice, and its save to the SD card.

The emulated body does not record, so nothing here shows the rate of a movie; that takes a
camera clip (README.md)."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.navigation import select_value

SETTING = ref(menu='video_bitrate_fhd_item')
CHOICES = ((2, '16Mbps', '16mbps'), (6, '100Mbps', '100mbps'), (0, 'STANDARD', 'stock'))
WALKTHROUGH_NEEDS_LINKED = ('video_bitrate_fhd_item', 'xpp_focal_open')


@walkthrough('Choose and save FHD BIT RATE', role='test', feature='video_bitrate')
def fhd(camera, guide):
    assert camera.word('FM_VideoBitrate_choice') == 0
    for value, label, name in CHOICES:
        camera.return_to_shooting()
        with guide.step(t'Choose {SETTING.path()}'):
            camera.select_menu_item(SETTING)
        camera.open_menu_item(SETTING)
        with guide.step(f'Choose {label}'):
            select_value(camera, value)
        camera.press('menu')
        camera.return_to_shooting()

        def verify(camera, guide, value=value, name=name, label=label):
            with guide.step(f'{label} is saved to the SD card'):
                assert camera.word('FM_VideoBitrate_choice') == value
                # The document leaves out a setting at its default, STANDARD.
                camera.wait_until(lambda: (section := saved_settings.section(camera, 'video_bitrate', {})) is not None
                                  and section.get('bitrate', 'stock') == name, f'FHD BIT RATE {label} saved', seconds=10)
        camera.verify_option('video_bitrate_fhd_item', value, verify)
