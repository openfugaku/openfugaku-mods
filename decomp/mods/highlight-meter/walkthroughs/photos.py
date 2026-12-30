"""Each native photometry choice ends at its captured photograph information."""
from io import BytesIO
from importlib import import_module

from PIL import Image
from emulator.testbed.guest_calls import guest_call
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.stock.capture import prepare as prepare_still
from tools.walkthroughs.films.catalog import selected_photo_dimensions
from .exposure_metadata import capture_exposure
from .photometry import (choose, choice_count, ready, shooting, LABELS,
                         photometry_value, _contract, _field)

EXIF = (5, 3, 1, 255, 254)


def _photo_contract(camera):
    """Checked selected native enum and playback field; never infer from a JPEG."""
    previous = getattr(camera, '_highlight_photo_contract', None)
    if previous is not None:
        assert previous['firmware'] == camera.catalog.firmware_id
        return previous
    checked = _contract(camera)
    stock = checked['stock']
    playback_target = import_module('decomp.mods.lib.exposure.exr2.added-photometry.playback_target')
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_core import enum_names
    field = playback_target.playback_field(stock)
    assert field['menu_session'] == camera.symbols['menu_session']
    view = Corpus(stock.firmware_id)
    names = enum_names(view, 'MODE_ISO_200')
    prefix = 'MODE_ISO_'
    # AUTO and NUM are not numeric ISO values. Preserve the native code, rather
    # than indexing a source-camera tuple (including its negative-index cases).
    numeric = {code: int(name[len(prefix):]) for name, code in names.items()
               if name.startswith(prefix) and name[len(prefix):].isdigit()}
    assert numeric and len(numeric) == sum(name.startswith(prefix) and name[len(prefix):].isdigit()
                                          for name in names)
    result = dict(firmware=stock.firmware_id, firmware_sha256=stock.entry['source']['sha256'],
        model=stock.entry['model'], playback=field, iso_by_code=numeric,
        iso_enum=[row for row in view.diagnostics if row.get('locator') == 'menu_layout.enum_names'])
    assert result['model'] == camera.catalog.entry['model']
    camera._highlight_photo_contract = result
    return result


def photograph(camera, guide, value):
    # Match the maintained stock/native-parser producer: declared sensor,
    # native lensless menu commit/reopen, scene input and physical MF switch.
    prepare_still(camera, guide)
    contract = _photo_contract(camera)
    dimensions = selected_photo_dimensions(camera)
    guide.report['photometry_photo_contract'] = dict(contract,
        dimensions=dimensions, dimensions_basis='Independent selected stock fixture geometry')
    shooting(camera, guide, value)
    effective_iso = _field(camera, 'iso') if value == 4 else None
    photo = camera.take_photo()
    assert tuple(photo['dimensions']) == dimensions, (photo, dimensions)
    # take_photo already accepted this complete guest-written card file.
    payload = camera.photo_store.get(photo['path']).payload
    with Image.open(BytesIO(payload)) as image:
        assert image.size == dimensions
        exif = image.getexif()
        assert exif.get(271) == 'FUJIFILM' and exif.get(272) == contract['model']
        tags=exif.get_ifd(34665)
        exposure = capture_exposure(tags)
        guide.report['photometry_capture_exposure'] = exposure
        assert tags[37383] == EXIF[value]
        if value == 4:
            assert effective_iso in contract['iso_by_code'], effective_iso
            assert tags[34855] == contract['iso_by_code'][effective_iso]
    playback = camera.enter_playback(photo)
    with guide.step(f'View the {LABELS[value]} photograph'):
        assert playback['path'] == photo['path']
        assert tuple(playback['dimensions']) == dimensions
        assert playback['decoder'] and playback['resize'] and playback['main']
    info = camera.show_photo_information()
    with guide.step(f'View {LABELS[value]} in photograph information'):
        assert info['path'] == photo['path'] and info['info_display']
        assert tuple(info['dimensions']) == dimensions
        assert info['decoder'] and info['resize'] and info['main']
        # The importer maps the saved MeteringMode to FRAME_MET; stock's own
        # reader of it is the one the playback icon asks.
        matches = camera.symbols['overlay_menu_option194_matches']
        shown = [code for code in range(7) if guest_call(camera.board, matches, code)]
        assert shown == [(3, 2, 4, 5, 6)[value]], (value, shown)
    return exposure


def verify_photo(camera, guide, value):
    if value >= choice_count(camera):
        raise AssertionError('The image does not compile this photometry choice')
    # A same-value acceptance need not invoke the stock setting callback.
    # Apply a different native value before testing MULTI from its default.
    if photometry_value(camera) == value:
        choose(camera, guide, (value+1) % choice_count(camera))
    choose(camera, guide, value)
    camera.verify_option('highlight_picker', value,
                         lambda camera, guide: photograph(camera, guide, value))


@still_capture_inputs
@walkthrough('Capture and play back MULTI', start_from=ready, feature='highlight_metering')
def multi(camera, guide):
    verify_photo(camera, guide, 0)


@still_capture_inputs
@walkthrough('Capture and play back SPOT', start_from=ready, feature='highlight_metering')
def spot(camera, guide):
    verify_photo(camera, guide, 1)


@still_capture_inputs
@walkthrough('Capture and play back AVERAGE', start_from=ready, feature='highlight_metering')
def average(camera, guide):
    verify_photo(camera, guide, 2)


@still_capture_inputs
@walkthrough('Capture and play back HIGHLIGHT', start_from=ready, feature='highlight_metering')
def highlight(camera, guide):
    verify_photo(camera, guide, 3)


@still_capture_inputs
@walkthrough('Capture and play back RAW HIGHLIGHT', start_from=ready, feature='highlight_metering')
def raw_highlight(camera, guide):
    verify_photo(camera, guide, 4)
