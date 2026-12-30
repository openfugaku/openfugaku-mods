"""RAW HIGHLIGHT stays chosen after stock re-reads the saved photometry."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.menu_labels import open_value

photometry = import_module('decomp.mods.highlight-meter.walkthroughs.photometry')


def _raw_saved(camera):
    raw = photometry._contract(camera).get('raw')
    if raw and not raw['native_photometry']['extra_choice_required']:
        # X70 saves key 4 directly in stock's full-byte photometry field.
        return photometry._underlay(camera) == 4
    # The two-bit X-E2 and X-E2S fields keep a stock mode. The extra choice
    # is persisted separately on the card.
    document = saved_settings.saved(camera)
    if not isinstance(document, dict):
        return False
    values = document.get('stock_choices', {}).get('current', {}).get('values', [])
    return [item.get('value') for item in values if item.get('setting') == 'photometry'] == ['raw_highlight']


@walkthrough('Keep RAW HIGHLIGHT through an IMAGE QUALITY change', feature='highlight_metering')
def saved_choice(camera, guide):
    photometry.ready(camera, guide)
    if photometry.choice_count(camera) != 5:
        raise AssertionError('This guide requires RAW HIGHLIGHT')

    def verify(camera, guide):
        camera.wait_until(lambda: _raw_saved(camera),
                          'RAW HIGHLIGHT saved', seconds=10)
        # NORMAL+RAW makes stock re-read the saved photometry.
        photometry.select_quality(camera, guide, 3)
        open_value(camera, photometry._contract(camera)['primary'])
        with guide.step('PHOTOMETRY still shows RAW HIGHLIGHT'):
            assert camera.menu()['selected_item']['value'] == 4
        camera.press('back', navigation=True)
        camera.return_to_shooting()
        assert photometry.selected_photometry(camera) == 4
        assert _raw_saved(camera)
        if 'raw' in photometry._contract(camera):
            photometry._saved(camera, guide, 4, underlay)

    photometry.choose(camera, guide, 3)
    underlay = photometry.choose(camera, guide, 4)
    camera.verify_option('highlight_picker', 4, verify)
