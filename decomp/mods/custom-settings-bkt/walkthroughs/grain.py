"""Two bracket slots differ only in grain; the developed JPEGs must differ."""
import json

import numpy as np

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files, settings_loaded, still_capture_inputs

from .capture import (SETTINGS, SETTINGS_FILE, choose_custom_bracket,
                      choose_film_bracket, choose_stock_image, document)


CARD = card_files({
    'FUJIMOD/CSETTING/CS00000.JSN': document(0, 'Current Provia', 'Provia'),
    'FUJIMOD/CSETTING/CS00001.JSN': document(
        1, 'Slot one strong grain', 'Provia', grain_roughness='strong', grain_size='large'),
    'FUJIMOD/CSETTING/CS00002.JSN': document(2, 'Slot two Provia', 'Provia'),
    SETTINGS: json.dumps({
        'custom_settings_bkt': {'slot1': 'CS00001.JSN', 'slot2': 'CS00002.JSN'},
        'recipes': {'current': 'CS00000.JSN', 'auto_update': False, 'stock_imported': True},
        'recipe_marks': {'hidden': ''}}).encode('ascii'),
})


def raster(camera, photo):
    evidence = camera.photo_store.get(photo['path'])
    pixels = np.asarray(evidence.rgb(), dtype=np.int16)
    evidence.release_pixels()
    return pixels


def texture(pixels):
    gray = pixels.mean(axis=2)
    inner = gray[16:-16, 16:-16]
    return float(np.abs(np.diff(inner, axis=0)).mean() + np.abs(np.diff(inner, axis=1)).mean())


@CARD
@still_capture_inputs
@needs_built('film-grain')
@walkthrough('Bracket a custom setting that differs only in grain')
def grain(camera, guide):
    settings_loaded(camera, SETTINGS_FILE)
    camera.prepare_still_capture()
    camera.wait_until(lambda: camera.word(camera.symbols['recipes_status'] + 4) == 1,
                      'custom setting catalog', seconds=60)
    choose_custom_bracket(camera, guide)
    choose_stock_image(camera, guide)
    choose_film_bracket(camera, guide)
    choose_custom_bracket(camera, guide)
    camera.wait_until(
        lambda: camera.word(camera.symbols['FM_customSettingsBkt_prefetched']) == 2,
        'two slot recipes resident', seconds=30)
    with guide.step('One shutter press develops the live setting and two grain slots'):
        capture = camera.take_photo(expected_count=3, hold_seconds=3)
    photos = capture['photos']
    assert len(photos) == 3, 'CURRENT plus two slots must produce three JPEGs'
    off_current = raster(camera, photos[0])
    grain_slot = raster(camera, photos[1])
    off_slot = raster(camera, photos[2])
    assert np.array_equal(off_current, off_slot), (
        'The two grain-OFF frames must match')
    assert not np.array_equal(off_current, grain_slot), (
        'The grain slot must change its JPEG')
    difference = np.abs(off_current - grain_slot)
    off_texture = (texture(off_current) + texture(off_slot)) / 2
    on_texture = texture(grain_slot)
    camera.guide.report['grain_detail'] = {
        'off': off_texture, 'on': on_texture, 'mean_difference': float(difference.mean())}
    camera.guide.report['grain_status'] = {
        'shots': camera.word('film_grain_shots'),
        'graininess': camera.word('film_grain_graininess'),
        'size': camera.word('film_grain_size'),
        'skipped': camera.word('film_grain_last_skipped')}
    camera.guide.report['development_probe'] = [
        camera.word(camera.symbols['FM_customSettingsBkt_developmentProbe'] + 4 * index)
        for index in range(8)]
    camera.guide.report['development_trace'] = [
        camera.word(camera.symbols['FM_customSettingsBkt_developmentTrace'] + 4 * index)
        for index in range(32)]
    probe = camera.guide.report['development_probe']
    assert probe[0] == 3 and probe[1] == 3 and probe[2] == 2 and probe[3] == 2, (
        'Every frame must map to its capture and each slot must scope its own development', probe)
    grain_status = camera.guide.report['grain_status']
    assert grain_status == {'shots': 1, 'graininess': 0, 'size': 0, 'skipped': 0}, (
        'Only the strong-grain slot must apply grain, and the live setting must return', grain_status)
    assert float(difference.mean()) > 0.5, (
        'The grain slot must change the picture, not only the file', float(difference.mean()))
    assert on_texture > off_texture * 1.03, (
        'The strong-grain slot must add high-frequency texture', off_texture, on_texture)
