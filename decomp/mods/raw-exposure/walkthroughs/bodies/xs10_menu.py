"""X-S10 3.11: RAW HIGHLIGHT on the Focal page's SHOOTING SETTING > PHOTOMETRY. RAW HIGHLIGHT (key 6) is the second
choice highlight-meter's photometry binding adds to the stock row; it is offered only while IMAGE QUALITY records RAW
(INPUT eCcdRaw 1 or 2). The dial is turned to M first: the X-S10 boots at AUTO, where PHOTOMETRY is greyed.

The guide sets I.Q. > IMAGE QUALITY to RAW, chooses RAW HIGHLIGHT, reads it back in the photometry binding's
file-local latch (`highlight_enabled` 2, lib/exposure/xpp/added-photometry/selection.c; the stock photometry is MULTI under it), in
the picker reopening on it, and through the INPUT bytes the adapter drives: dynamic range MODE_DRANGE_100, and an Auto ISO resolved to
the saved Auto profile's base ISO. It then restores the photometry and IMAGE QUALITY it started on, and RAW HIGHLIGHT
leaves PHOTOMETRY again. Addresses are the build's link-map names."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

PHOTOMETRY = 'PHOTOMETRY'
QUALITY = 'IMAGE QUALITY'
STOCK = ['MULTI', 'CENTER WEIGHTED', 'SPOT', 'AVERAGE', 'HIGHLIGHT']
RAW_HIGHLIGHT = 'RAW HIGHLIGHT'
RAW_HIGHLIGHT_KEY = 6
MULTI, RAW_LATCH = 0, 2    # the stock photometry and highlight_enabled under RAW HIGHLIGHT
MODE_DRANGE_100 = 1
ISO_AUTO_LAST = 7          # MODE_ISO_AUTO .. MODE_ISO_AUTO_12800
ISO_BASE = range(13, 33)   # MODE_ISO_160 .. MODE_ISO_12800, the values of stock's DEFAULT SENSITIVITY list


def _byte(camera, name):
    return camera.read(camera.symbols[name], 1)[0]


def _manual(camera):
    if camera.control_position('mode_dial') != 'M':
        camera.set_mode_dial('M')


def _tab(camera, title):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, title))


def _quality_now(camera):
    _tab(camera, 'IMAGE QUALITY SETTING')
    value = nav.row_values(camera, [QUALITY])[QUALITY]
    nav.close_page(camera)
    return value


def _quality(camera, guide, caption):
    _tab(camera, 'IMAGE QUALITY SETTING')
    with guide.step(f'Choose I.Q. > {QUALITY} > {caption}'):
        nav.set_row(camera, QUALITY, caption)
    nav.close_page(camera)


def _photometry(camera):
    """The PHOTOMETRY choices and the current one: (captions, keys, current caption)."""
    _tab(camera, 'SHOOTING SETTING')
    opened = nav.open_picker(camera, PHOTOMETRY)
    captions, keys = [], []
    for index in range(opened.choices):
        nav.move_choice(camera, index)
        captions.append(nav.choice_label(camera))
        keys.append(nav.state(camera).choice_key)
    current = captions[opened.picker_current]
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    nav.close_page(camera)
    return captions, keys, current


def _choose(camera, guide, caption):
    _tab(camera, 'SHOOTING SETTING')
    with guide.step(f'Choose SHOOTING SETTING > {PHOTOMETRY} > {caption}'):
        nav.set_row(camera, PHOTOMETRY, caption)
    applied = (nav.state(camera).value, nav.local_int(camera, 'highlight_enabled'))
    nav.close_page(camera)
    return applied


@walkthrough('Choose RAW HIGHLIGHT metering on the X-S10', role='test')
def raw_highlight_row(camera, guide):
    _manual(camera)
    quality = _quality_now(camera)
    captions, keys, original = _photometry(camera)
    assert captions == STOCK and original in STOCK[:4], (quality, captions, original)
    iso, drange = _byte(camera, 'input_iso'), _byte(camera, 'input_drange')

    _quality(camera, guide, 'RAW')
    assert _byte(camera, 'input_ccd_raw') == 1, _byte(camera, 'input_ccd_raw')  # MODE_CCDRAW_ON
    captions, keys, _ = _photometry(camera)
    assert captions == STOCK + [RAW_HIGHLIGHT] and keys[-1] == RAW_HIGHLIGHT_KEY, (captions, keys)
    assert _choose(camera, guide, RAW_HIGHLIGHT) == (MULTI, RAW_LATCH)
    with guide.step('PHOTOMETRY reopens on RAW HIGHLIGHT'):
        assert _photometry(camera)[2] == RAW_HIGHLIGHT
    raw = dict(iso=_byte(camera, 'input_iso'), drange=_byte(camera, 'input_drange'))
    guide.report['raw_highlight_input'] = dict(before=dict(iso=iso, drange=drange), raw_highlight=raw)
    assert raw['drange'] == MODE_DRANGE_100, raw
    if iso <= ISO_AUTO_LAST:
        assert raw['iso'] in ISO_BASE, raw
    else:
        assert raw['iso'] == iso, raw

    assert _choose(camera, guide, original)[1] == 0
    _quality(camera, guide, quality)
    with guide.step('RAW HIGHLIGHT leaves PHOTOMETRY without RAW'):
        captions, _, current = _photometry(camera)
        assert (captions, current) == (STOCK, original), (captions, current)
    assert (_byte(camera, 'input_iso'), _byte(camera, 'input_drange')) == (iso, drange)
    assert camera.focal_health().error == 0
