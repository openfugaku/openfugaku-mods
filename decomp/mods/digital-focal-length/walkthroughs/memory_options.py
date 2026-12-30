"""Native restart behavior for the teleconverter remember preference."""
import json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from ._focal import (FOCAL_LENGTH, FOCAL_LENGTHS, SETTINGS, applied, card_choice,
                     choose, wait_saved)
from .shooting_menu import read_menu


def _wait_loaded(camera, remember):
    camera.wait_until(
        lambda: camera.word('focal_length_loaded') == 1
        and camera.word('FM_teleconverter_remember') == int(remember),
        'load teleconverter remember preference', seconds=10)


@card_files({SETTINGS: json.dumps(dict(teleconverter=dict(
    remember_zoom=True, upscale_jpeg=False))).encode()})
@walkthrough('Restore DIGITAL FOCAL LENGTH after restart when remember zoom is on',
             role='test', feature='digital_focal_length')
def remember_zoom_on(camera, guide):
    _wait_loaded(camera, True)
    choose(camera, guide, FOCAL_LENGTH, 1, FOCAL_LENGTHS[1])
    wait_saved(camera, 1)
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: camera.word('focal_length_loaded') == 1
                      and camera.word('FM_teleconverter_remember') == 1
                      and applied(camera, 1) and card_choice(camera) == '35mm',
                      'restore 35mm with remember zoom on', seconds=20)
    read_menu(camera, guide, 1, 'View 35mm after restarting with remember zoom on')


@card_files({SETTINGS: json.dumps(dict(teleconverter=dict(
    remember_zoom=False, upscale_jpeg=False, focal_length='50mm'))).encode()})
@walkthrough('Ignore saved DIGITAL FOCAL LENGTH after restart when remember zoom is off',
             role='test', feature='digital_focal_length')
def remember_zoom_off(camera, guide):
    _wait_loaded(camera, False)
    assert card_choice(camera) == '50mm'
    assert applied(camera, 0)
    choose(camera, guide, FOCAL_LENGTH, 1, FOCAL_LENGTHS[1])
    assert applied(camera, 1)
    assert card_choice(camera) == '50mm'
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: camera.word('focal_length_loaded') == 1
                      and camera.word('FM_teleconverter_remember') == 0
                      and applied(camera, 0) and card_choice(camera) == '50mm',
                      'restart at 28mm with remember zoom off', seconds=20)
    read_menu(camera, guide, 0, 'View 28mm after restarting with remember zoom off')


@card_files({SETTINGS: json.dumps(dict(teleconverter=dict(
    remember_zoom=True, upscale_jpeg=True))).encode()})
@walkthrough('Restore focal length with JPEG upscaling enabled',
             role='test', feature='digital_focal_length')
def remember_zoom_on_upscaled(camera, guide):
    remember_zoom_on(camera, guide)
    assert camera.word('FM_teleconverter_upscale') == 1


@card_files({SETTINGS: json.dumps(dict(teleconverter=dict(
    remember_zoom=False, upscale_jpeg=True, focal_length='50mm'))).encode()})
@walkthrough('Retain stock focal length startup with JPEG upscaling enabled',
             role='test', feature='digital_focal_length')
def remember_zoom_off_upscaled(camera, guide):
    remember_zoom_off(camera, guide)
    assert camera.word('FM_teleconverter_upscale') == 1
