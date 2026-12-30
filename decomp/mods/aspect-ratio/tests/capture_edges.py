#!/usr/bin/env python3
"""Capture 65:24 card JPEGs and check the default scene's top edge.

Run with --build IMAGE_BUILD --out FRESH_DIRECTORY. This is an emulator-only
investigation scenario for issue #49; it never opens a USB connection.
"""
import argparse
from hashlib import sha256
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[4]


def check_saved_edge(path):
    """Detect an isolated green strip in the saved JPEG's first eight rows.

    The declared default scene has sky at the 65:24 upper boundary. Compare
    chroma with the same columns below the edge, after full JPEG decoding.
    This scene-specific assertion is not a classifier for arbitrary photos.
    """
    with Image.open(path) as image:
        assert image.format == 'JPEG', 'Expected an encoded JPEG on disk'
        image.load()
        pixels = np.asarray(image.convert('RGB'), dtype=np.int16)
    assert pixels.shape[0] >= 32 and pixels.shape[1] >= 640
    green = np.minimum(pixels[:, :, 1] - pixels[:, :, 0],
                       pixels[:, :, 1] - pixels[:, :, 2])
    reference = np.median(green[8:32], axis=0)
    jump = green[:8] - reference
    suspect = (green[:8] > 40) & (jump > 40)
    result = dict(first_rows=8, reference_rows=[8, 32],
                  green_edge_pixels=int(suspect.sum()),
                  maximum_green_jump=float(jump.max()))
    assert result['green_edge_pixels'] == 0, ('Green strip in saved JPEG', str(path), result)
    return result


def capture(camera, guide):
    from fujimod.walkthroughs import ref
    from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus
    from tools.walkthroughs.framing.size import choose_size

    assert camera.word(camera.symbols['ui_input_settings'] + 0x6ec) == 0, 'HIGH PERFORMANCE must be off'
    assert camera.word(camera.symbols['ui_input_settings'] + 0xbc) == 0, 'Start with mechanical shutter'
    manual_focus(camera, guide)
    from decomp.mods.aspect_ratio.tests.aspect_ratios import PRESETS, ratio
    apply_menu_choice(camera, guide, 'shape_aspect_item', PRESETS.index(ratio(65, 24)), '65:24')
    assert camera.word(camera.symbols['shape_aspect_ratio']) == ratio(65, 24), 'Choose 65:24'
    camera.return_to_shooting()

    def photograph(name, dimensions):
        with guide.step(f'Take the {name} photo'):
            photo = camera.take_photo()
            assert tuple(photo['dimensions']) == dimensions, photo
            payload = camera.card_file(photo['path'])
            assert sha256(payload).hexdigest() == photo['sha256']
            path = camera.output / f'{name}.jpg'
            path.write_bytes(payload)
            result = check_saved_edge(path)
            guide.report.setdefault('jpeg_edge_checks', []).append(dict(
                file=path.name, card_path=photo['path'], sha256=photo['sha256'],
                dimensions=dimensions, performance=camera.word(
                    camera.symbols['ui_input_settings'] + 0x6ec), **result))

    for size, dimensions in enumerate(((4896, 1808), (3456, 1280), (2496, 920))):
        choose_size(camera, guide, size)
        camera.return_to_shooting()
        photograph(('L', 'M', 'S')[size], dimensions)

    shutter = ref(menu='ui_shooting_menu_node', key=0x94)
    with guide.step(t'Choose {shutter.path()}'):
        camera.select_menu_item(shutter)
    camera.open_menu_item(shutter)
    with guide.step('Choose ELECTRONIC SHUTTER'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == 1, 3)
    camera.press('menu')
    camera.return_to_shooting()
    assert camera.word(camera.symbols['ui_input_settings'] + 0xbc) == 1
    choose_size(camera, guide, 0)
    camera.return_to_shooting()
    photograph('L-electronic', (4896, 1808))


def main():
    from emulator.viewer.camera import Camera
    from fujimod.walkthroughs import Guide
    from tools.walkthroughs.execution import checked
    from tools.walkthroughs.inventory import Inventory

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    inventory = Inventory(args.build.resolve())
    assert inventory.manifest['mode'] == 'image'
    assert inventory.manifest['target'] == 'x70-110'
    guide = Guide(None, args.out.resolve(), title='65:24 saved JPEG edges',
                  identity=dict(walkthrough='aspect-ratio/capture-edges'), video=False)
    camera = Camera.open(inventory, guide.output)
    guide.camera = camera
    try:
        guide.report['execution'] = checked(camera.execution_provenance())
        guide.run(capture)
        checked(camera.execution_provenance())
    finally:
        camera.board.close()


if __name__ == '__main__':
    main()
