"""Approve the phone's QR through the X70 DRIVE scanner and check SD card bytes."""

import base64
import os
from pathlib import Path

import numpy as np
import zxingcpp

from decomp.mods.recipe_qr_import.walkthroughs.read import (
    HEIGHT, WIDTH, detect_when, prepare, review_open, set_scene, wait_review,
)
from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD
from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

RECEIVER = 'FUJIMOD/RECEIVE.BIN'
NETWORKS = 'FUJIMOD/NETWORKS.JSN'
SAVED = b'{"version":1,"networks":[{"ssid":"Existing","security":"open"}]}'
PREVIOUS = b'FM1:' + base64.urlsafe_b64encode(b'\x0dOther Hotspot\x08password' + bytes(range(32))).rstrip(b'=')
# Disposable interoperability vector. The optional raster must encode
# exactly these public test bytes, never a real invitation.
TEST = b'FM1:' + base64.urlsafe_b64encode(b'\x0cTest Hotspot\x08test1234' + bytes([251]) * 32).rstrip(b'=')


def show_code(camera):
    if path := os.environ.get('FUJIMOD_TEST_QR_MODULES'):
        pixels = np.frombuffer(Path(path).read_bytes(), dtype=np.uint8).reshape(45, 45)
        qr = np.repeat(np.repeat(pixels, 7, axis=0), 7, axis=1)
        parsed = zxingcpp.read_barcode(qr)
        if not parsed or parsed.bytes != TEST:
            raise ValueError('Only the public test QR is allowed in a walkthrough')
    else:
        code = zxingcpp.create_barcode(TEST.decode('ascii'), zxingcpp.BarcodeFormat.QRCode)
        qr = np.asarray(zxingcpp.write_barcode_to_image(code, scale=7))
    # Keep a visible light gradient in the live-view margins beside the dialog.
    scene = np.empty((HEIGHT, WIDTH, 3), dtype=np.uint8)
    scene[:] = np.linspace(30, 225, WIDTH)[:, None]
    h, w = qr.shape
    y, x = (HEIGHT - h) // 2, (WIDTH - w) // 2
    scene[y:y + h, x:x + w, :] = qr[:, :, None]
    camera.board.set_scene_rgb(WIDTH, HEIGHT, scene.tobytes())


def prompt(camera):
    show_code(camera)
    wait_review(camera, screenshot=True, expected=('PAIR WITH COMPANION?', 'Test Hotspot', 'PAIR', 'CANCEL'))
    visible = ' '.join(drawn_texts(camera.board, camera.symbols))
    assert 'REPLACES ANY PAIRED PHONE' in visible
    assert 'test1234' not in visible and 'FM1:' not in visible
    assert camera.card_file(RECEIVER) == PREVIOUS
    assert camera.card_file(NETWORKS) == SAVED


@card_files({**WRITABLE_CARD, RECEIVER: PREVIOUS, NETWORKS: SAVED})
@still_capture_inputs
@walkthrough('Review and pair a Companion phone', role='test')
def pair(camera, guide):
    prepare(camera, guide, check_icon=True)
    detect_when(camera, guide, 2, 'CONTINUOUS')
    with guide.step('Review the hotspot and leave CANCEL selected'):
        prompt(camera)
    camera.press('menu', capture=False)
    camera.wait_until(lambda: not review_open(camera), 'cancel pairing')
    assert camera.card_file(RECEIVER) == PREVIOUS
    set_scene(camera)
    camera.advance(230_000_000)
    with guide.step('Scan the code again and choose PAIR'):
        prompt(camera)
        camera.press('up', capture=False)
    with guide.step('Press MENU/OK to pair the phone'):
        camera.press('menu', capture=False)
        camera.wait_until(lambda: {'COMPANION PAIRED', 'OK'} <= set(drawn_texts(camera.board, camera.symbols)),
                          'confirm only after writing and verifying the SD card profile', seconds=15)
        wait_review(camera, expected=('COMPANION PAIRED', 'OK'))
        assert camera.card_file(RECEIVER) == TEST
        assert camera.card_file(NETWORKS) == SAVED
    camera.press('menu', capture=False)
    camera.wait_until(lambda: not review_open(camera), 'dismiss pairing result')
    camera.advance(50_000_000)
    assert not review_open(camera)
