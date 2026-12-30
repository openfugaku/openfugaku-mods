"""A still effect checked in the photograph it makes.

A guide for a still effect (lib/still-passes) takes one photograph with the effect ON and one with it OFF, and
compares the decoded JPEGs. What the ON photograph should hold is the effect's own drawing code, built for the host,
run on the OFF photograph. A menu row, a saved setting and the mod's state do not show that a photograph changed. A guide starts the camera with the effect in the card's
SETTINGS.JSN (`saved`), so the first photographs show that a saved effect works after a start, and turns it OFF on
the Focal page.

`Photographs` drives one session: it chooses the rows on the Focal page, takes each photograph under the still
chain's reader (`tools.walkthroughs.still_chain`) and checks which passes ran and how long they took.
"""
from io import BytesIO
import json

import numpy as np
from PIL import Image

from fujimod._native.emulator import NativeError
from tools.emulator.prepare.card import InvalidFile
from tools.photo_files import photo_metadata
from tools.walkthroughs.still_chain import still_chain

IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
# xpp_still_ran's bits on the chain the X-Processor 4 bodies share with the X100F (lib/still-passes chain.c, published()).
PASS_BITS = dict(color=0, clarity=1, grain=2, halation=3, leaks=4, borders=5, stamp=6, mist=7, tone=8, smooth=9, matte=11)
# The passes hold the still in the JPEG begin handler. On the X-S10 board's clock the longest look of one mod
# (three leaks on an expired film) takes about half of this.
LONGEST_CHAIN_MS = 4000
SAVE_LIMIT = 12_000_000_000         # instructions until a RAW+JPEG photograph's second file is complete


def saved(sections):
    """The card file with these SETTINGS.JSN sections."""
    return {'FUJIMOD/SETTINGS.JSN': json.dumps(sections).encode()}


def planes(jpeg):
    """A JPEG's stored Y, Cb and Cr at full resolution, without the RGB round trip."""
    with Image.open(BytesIO(jpeg)) as image:
        image.draft('YCbCr', image.size)
        assert image.mode == 'YCbCr', image.mode
        return np.asarray(image, dtype=np.uint8).copy()


def packed(ycc):
    """The plane the passes work on: (height, width / 2, 4) of Y0 Y1 Cb Cr."""
    out = np.empty((ycc.shape[0], ycc.shape[1] // 2, 4), np.uint8)
    out[..., 0], out[..., 1] = ycc[:, 0::2, 0], ycc[:, 1::2, 0]
    out[..., 2], out[..., 3] = ycc[:, 0::2, 1], ycc[:, 0::2, 2]
    return out


def unpacked(plane):
    out = np.empty((plane.shape[0], plane.shape[1] * 2, 3), np.uint8)
    out[:, 0::2, 0], out[:, 1::2, 0] = plane[..., 0], plane[..., 1]
    out[..., 1], out[..., 2] = np.repeat(plane[..., 2], 2, axis=1), np.repeat(plane[..., 3], 2, axis=1)
    return out


def distance(one, other):
    """The mean difference of two pictures in levels, over the three planes."""
    assert one.shape == other.shape, (one.shape, other.shape)
    return float(np.mean([np.abs(one[..., i].astype(np.int16) - other[..., i]).mean() for i in range(3)]))


class Photographs:
    def __init__(self, camera, guide, nav):
        self.camera, self.guide, self.nav = camera, guide, nav

    def start(self, *passes):
        """The still path with manual focus, and one photograph for the exposure to settle: the first one of a session
        differs from the next ones by a few levels everywhere."""
        self.camera.prepare_still_capture()
        self.camera.start_scene()
        self.camera.set_focus_mode('mf')
        self.take('the exposure settles', *passes)

    def choose(self, *rows):
        """Rows of the I.Q. tab, each (group captions, row caption, choice caption), in the page's order."""
        nav, camera = self.nav, self.camera
        nav.open_page(camera)
        tab = nav.tab_index(camera, IMAGE_QUALITY)
        if nav.state(camera).tab != tab:
            nav.rail_to(camera, tab)
        at = ()
        for path, row, choice in rows:
            while at != path[:len(at)]:
                nav.leave_group(camera)
                at = at[:-1]
            for group in path[len(at):]:
                nav.enter_group(camera, group)
            at = path
            with self.guide.step(f'Choose {row} > {choice}'):
                nav.choose_label(camera, row, choice)
                nav.wait_row_shows(camera, row, choice)
        nav.close_page(camera)
        assert camera.focal_health().error == 0

    def take(self, what, *passes, mains=1):
        """One photograph, taken by exactly the named passes; its JPEG bytes. `mains` is how many pictures of a main
        still's width it encodes: two for RAW+JPEG on a body whose RAF holds a preview that wide (X-S10)."""
        camera = self.camera
        chain = still_chain(camera)
        with self.guide.step(f'Take a photograph: {what}'), chain.watching():
            photo = camera.take_photo()
        shot = chain.shot()
        self.guide.report.setdefault('still_chain', []).append(dict(photograph=what, **shot))
        print('STILL CHAIN', what, shot, flush=True)
        assert (shot['mains'], shot['refused'], shot['arena_failed'], shot['aborted']) == (mains, 0, 0, 0), shot
        assert shot['passes'] == sum(1 << PASS_BITS[name] for name in passes), (passes, shot)
        assert shot['chain_ms'] < LONGEST_CHAIN_MS, shot
        return self.file(photo['path'], '.JPG') if mains > 1 else bytes(camera.card_file(photo['path']))

    def file(self, path, suffix):
        """The photograph's file with this suffix, once stock has finished it: the camera writes a RAW+JPEG
        photograph's RAF first, and `take_photo` answers with it while the JPEG is still being written."""
        path = path[:-4] + suffix

        def complete():
            try:
                data = bytes(self.camera.card_file(path))
                photo_metadata(data, path)
            except (InvalidFile, NativeError, ValueError):
                return None                                     # not there yet, or the card is mid-transfer
            return data
        return self.camera.wait_until(complete, f'{path} complete', instruction_limit=SAVE_LIMIT)

    def matches(self, what, on, off, expected, *, shown):
        """The ON photograph is the effect's own drawing over the OFF photograph: far nearer to it than to the OFF
        photograph, which it differs from by at least `shown` levels."""
        report = dict(photograph=what, over_off=round(distance(on, off), 3), over_expected=round(distance(on, expected), 3))
        self.guide.report.setdefault('still_photographs', []).append(report)
        print('STILL PHOTOGRAPH', report, flush=True)
        assert report['over_off'] >= shown, ('the effect does not reach the photograph', report)
        assert report['over_expected'] < 0.25 * report['over_off'], ('the photograph is not what the effect draws', report)
