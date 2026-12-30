"""Every IMAGE QUALITY, its saved files, and FINE versus ULTRAFINE sizes."""
from io import BytesIO
from PIL import Image
from fujimod.walkthroughs import option, ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.sd_presentation import hide_sd_card, show_sd_card
from tools.photo_files import raf_photo_metadata
from .quality import applied_quality, assert_quality_list, verify_quality, KEYS, LABELS
from .capture import jpeg_inspector
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.heroes import observe_options, setting_item
from tools.walkthroughs.target import stock_setting_row


QUALITY = stock_setting_row('ui_shooting_menu_node', 'UI_SETP_QUALITY')
ULTRA_FINE = option(QUALITY, 'ULTRAFINE')


def _choose_quality(camera, guide, index):
    with guide.step('Open IMAGE QUALITY'):
        camera.select_menu_item(QUALITY)
    camera.open_menu_item(QUALITY)
    assert_quality_list(camera)
    with guide.step(f'Choose {LABELS[index]}'):
        item = setting_item(camera.inventory, dict(menu='ui_shooting_menu_node', key=QUALITY.key))
        observe_options(camera, guide, item['identity'])
        select_choice(camera, KEYS[index])
    camera.press('menu')


def _capture_and_show(camera, guide, label, previous=None):
    camera.set_display_level('standard')
    photo = camera.take_photo()
    data = camera.photo_store.get(photo['path']).payload
    assert photo['bytes'] == len(data), (photo['bytes'], len(data))
    with guide.step(f'Show {label} on the SD card'):
        overlay = show_sd_card(camera, guide, photo=photo)
        card = guide.report['sd_card_presentations'][-1]
        rows = {row['path']: row for row in card['rows']}
        path = '/' + photo['path'].removeprefix('C:/').lstrip('/')
        assert overlay.visible and path in overlay.paths
        assert rows[path]['bytes'] == len(data), (rows[path], len(data))
        if previous is not None:
            earlier, earlier_bytes = previous
            earlier_path = '/' + earlier['path'].removeprefix('C:/').lstrip('/')
            assert earlier_path in rows, rows
            assert rows[earlier_path]['bytes'] == earlier_bytes
    return photo, len(data)


def _apply_and_capture(camera, guide, index, captures, inspector, previous=None):
    hide_sd_card(guide)
    _choose_quality(camera, guide, index)

    def verify_capture(camera, guide):
        applied_quality(camera, guide, index)
        photo, size = _capture_and_show(camera, guide, LABELS[index], previous=previous)
        captures[index] = photo, size
        data = camera.photo_store.get(photo['path']).payload
        result = dict(choice=index, label=LABELS[index], path=photo['path'], bytes=size)
        if index == 4:
            assert photo['path'].upper().endswith('.RAF'), photo
            assert data.startswith(b'FUJIFILMCCD-RAW ')
            metadata = raf_photo_metadata(data, photo['path'])
            result['raw'] = dict(path=photo['path'], bytes=len(data),
                                 dimensions=[metadata['width'], metadata['height']])
        else:
            assert photo['path'].upper().endswith('.JPG'), photo
            with Image.open(BytesIO(data)) as image:
                quality = inspector.fujifilm_quality(image)
                assert quality == ('ULTRA' if index in (5, 6) else
                                   'NORMAL' if index in (1, 3) else 'FINE'), quality
                result['jpeg_quality'] = quality
            if index in (2, 3, 6):
                path = photo['path'].rsplit('.', 1)[0] + '.RAF'
                raw = camera.card_file(path)
                assert raw.startswith(b'FUJIFILMCCD-RAW ')
                metadata = raf_photo_metadata(raw, path)
                result['raw'] = dict(path=path, bytes=len(raw),
                                     dimensions=[metadata['width'], metadata['height']])
        guide.report.setdefault('quality_outputs', []).append(result)

    verify_quality(camera, index, verify_capture)


@still_capture_inputs
@walkthrough('Compare FINE and ULTRAFINE JPEG sizes', role='hero',
             feature='jpeg_max', hero=(QUALITY, ULTRA_FINE))
def jpeg_sizes(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    captures = {}
    inspector = jpeg_inspector()
    # ULTRAFINE first: choosing the default FINE first would commit nothing.
    _apply_and_capture(camera, guide, 5, captures, inspector)
    _apply_and_capture(camera, guide, 0, captures, inspector, previous=captures[5])
    fine, fine_bytes = captures[0]
    ultra, ultra_bytes = captures[5]
    guide.report['jpeg_size_comparison'] = dict(
        fine=dict(path=fine['path'], bytes=fine_bytes),
        ultra_fine=dict(path=ultra['path'], bytes=ultra_bytes),
    )
    assert ultra_bytes > fine_bytes, (fine_bytes, ultra_bytes)


def _quality_guide(index):
    @still_capture_inputs
    @walkthrough(f'Save {LABELS[index]} files', role='test', feature='jpeg_max')
    def run(camera, guide):
        camera.set_focus_mode('mf')
        camera.prepare_still_capture()
        _apply_and_capture(camera, guide, index, {}, jpeg_inspector())
    run.__name__ = 'quality_' + LABELS[index].lower().replace('+', '_')
    return run


# One walkthrough per remaining IMAGE QUALITY keeps each within the CPU budget.
for _index in (1, 2, 3, 4, 6):
    _run = _quality_guide(_index)
    globals()[_run.__name__] = _run
del _index, _run
