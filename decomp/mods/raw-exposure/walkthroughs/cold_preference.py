"""X-E2 global named RAW preference through native OFF and a fresh boot.

Use the release boot inputs and keep the original SD and NAND media
through native power off and a fresh boot.
"""
from importlib import import_module
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.target import firmware_id
from tools.emulator.prepare.card import CardBusy, InvalidFile

photometry = import_module('decomp.mods.highlight-meter.walkthroughs.photometry')
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
PREPARED = 'raw-exposure/cold_preference/prepared_global_raw'
EXPECTED = [dict(setting='photometry', value='raw_highlight')]


def _storage(camera):
    document = json.loads(camera.card_file(SETTINGS))
    section = document.get('stock_choices', {})
    def entries(snapshot):
        return [item for item in snapshot.get('values', [])
                if item.get('setting') == 'photometry']
    return dict(current=entries(section.get('current', {})),
                custom={f'c{i}': entries(section.get(f'c{i}', {})) for i in range(1, 8)})


def _saved_storage(camera):
    def saved():
        try:
            return _storage(camera)['current'] == EXPECTED
        except CardBusy:
            return False
        except InvalidFile as error:
            if str(error) != 'Card path not found':
                raise
            return False
    camera.wait_until(saved, 'native SD global RAW preference', seconds=10)
    result = _storage(camera)
    assert result['current'] == EXPECTED
    # These scenarios have made no CUSTOM SET SAVE operations. Do not invent
    # RAW entries in C1..C7 or describe this as custom-slot switching coverage.
    assert all(not values for values in result['custom'].values()), result
    return result


def _prepare(camera, guide):
    assert camera.catalog.firmware_id == 'xe2-411'
    assert {'highlight-meter', 'raw-exposure'} <= {
        row['name'] for row in camera.inventory.manifest['mods']}
    assert photometry.choice_count(camera) == 5
    photometry.ready(camera, guide)
    photometry.choose(camera, guide, 3)
    photometry._saved(camera, guide, 3)
    underlay = photometry.choose(camera, guide, 4)
    assert underlay == 3
    photometry._saved(camera, guide, 4, 3)
    assert photometry.photometry_value(camera) == 4
    guide.report['raw_cold_prepared'] = dict(native_underlay=underlay,
        storage=_saved_storage(camera), scope='Global current named preference; no custom-slot operation')


def _cold(camera, guide):
    parents = [row for row in guide.report['prerequisites']
               if row['walkthrough'] == PREPARED]
    assert len(parents) == 1 and parents[0]['passed'], parents
    assert photometry.photometry_value(camera) == 4
    photometry._saved(camera, guide, 4, 3)
    before = _saved_storage(camera)
    old_board = camera.board
    cycle_count = len(guide.report.get('power_cycles', []))
    with guide.fixture('Native POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    assert camera.board is not old_board
    cycles = guide.report['power_cycles']
    assert len(cycles) == cycle_count + 1
    cycle = cycles[-1]
    assert cycle['card_replaced'] is False
    assert cycle['cold_media']['instructions'] == 0
    assert cycle['cold_media']['virtual_ticks'] == 0
    camera.wait_until(lambda: camera.word('FM_RawPhotometry_selected') == 1
        and photometry.photometry_value(camera) == 4,
        'restore global named RAW preference after cold boot', seconds=15)
    # No menu choice or setter may run before checking the restored state.
    assert photometry._field(camera, 'ccd_raw') == 2
    photometry._saved(camera, guide, 4, 3)
    after = _saved_storage(camera)
    assert after == before
    with guide.step('RAW HIGHLIGHT restored after cold boot'):
        assert photometry.selected_photometry(camera) == 4
        assert camera.word('FM_RawPhotometry_selected') == 1
    photometry._saved(camera, guide, 4, 3)
    assert _saved_storage(camera) == before
    guide.report['raw_cold_retention'] = dict(prerequisite=parents[0],
        before=before, after=after, native_underlay=3, logical=4,
        new_board=True, power_cycle=cycle,
        limits='Strict native emulator cold retention; no physical camera, custom-slot switching/copy, removal/unload, or malformed-storage claim')


if firmware_id() == 'xe2-411':
    @walkthrough('Save global RAW HIGHLIGHT for cold boot',
                 role='test', feature='highlight_metering')
    def prepared_global_raw(camera, guide):
        _prepare(camera, guide)

    @walkthrough('Retain global RAW HIGHLIGHT through a cold boot',
                 start_from=prepared_global_raw, role='test', feature='highlight_metering')
    def global_raw_after_cold_boot(camera, guide):
        _cold(camera, guide)
