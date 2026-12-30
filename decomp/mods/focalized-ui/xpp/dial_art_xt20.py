#!/usr/bin/env python3
"""The X-T20's top view and levers for DIAL SETTING.

    python3 -m decomp.mods.focalized_ui.xpp.dial_art_xt20 --write | --check
"""
import math

from decomp.mods.focalized_ui.xpp.dial_art import CAP, FACE, LINE, Drawing, edge_dial, main, polar, rounded


def body():
    d = Drawing('body', 416, 300, scale=0.69, origin=(1, 72))
    drive, speed, exposure = (100, 102), (407, 102), (534, 119)
    for centre, r in ((drive, 45.5), (speed, 42.5), (exposure, 40.5)):
        d.disc(*centre, r, FACE)
    # Shoulders, the viewfinder hump standing forward, the grip's bulge.
    d.stroke(rounded([(22, 30), (162, 30), (170, 14), (352, 14), (360, 30), (486, 30), (499, 12), (556, 10),
                      (584, 30), (592, 62), (592, 166), (580, 182), (22, 182), (14, 170), (14, 42)], 9))
    d.stroke(rounded([(26, 38), (160, 38), (160, 174), (26, 174)], 10))
    d.stroke(rounded([(176, 22), (346, 22), (346, 176), (176, 176)], 12))
    d.stroke(rounded([(362, 38), (488, 38), (502, 22), (552, 20), (576, 36), (582, 64), (582, 172), (362, 172)], 10))
    # Strap lugs, flash release, hot shoe, eyecup.
    d.box(3, 64, 14, 86, 3)
    d.box(592, 64, 600, 86, 3)
    d.stroke([(57, 121), (42, 129), (40, 132), (42, 136), (46, 137), (65, 134)], closed=False)
    d.box(214, 84, 306, 168, 3)
    d.stroke([(220, 92), (300, 92)], closed=False)
    d.stroke([(220, 160), (300, 160)], closed=False)
    d.ring(260, 126, 7)
    d.box(204, 182, 316, 214, 9)
    d.box(214, 186, 306, 208, 7)
    # A pancake lens.
    lens = 119
    d.stroke(rounded([(260 - lens + 13, -84), (260 + lens - 13, -84), (260 + lens, -70), (260 + lens, 0),
                      (260 - lens, 0), (260 - lens, -70)], 7))
    d.stroke([(262 - lens, -66), (258 + lens, -66)], closed=False)
    d.stroke([(262 - lens, -18), (258 + lens, -18)], closed=False)
    for i in range(25):
        x = 260 + (i - 12) * 9.2
        d.stroke([(x, -60), (x, -24)], closed=False, width=0.8)
    d.stroke([(270 - lens, 2), (270 - lens, 12), (250 + lens, 12), (250 + lens, 2)], closed=False)
    for centre, outer, inner, count in ((drive, 46, 40, 32), (speed, 43, 37, 32), (exposure, 41, 35, 32)):
        d.ring(*centre, outer)
        d.ring(*centre, inner)
        d.notches(*centre, inner + 0.5, outer - 1, count)
    # The AUTO lever: a tab from under the shutter dial's rim, its two dots.
    tab = rounded([polar(speed, 43, 10), polar(speed, 66, 17), polar(speed, 66, 33), polar(speed, 43, 40)], 5)
    d.stroke(tab[2:-2], closed=False)
    d.stroke([polar(speed, 46, 21), polar(speed, 61, 22.5)], closed=False, width=0.8)
    d.stroke([polar(speed, 46, 29), polar(speed, 61, 27.5)], closed=False, width=0.8)
    d.ring(477, 134, 2.2, width=1.5)
    d.ring(463, 150, 2.2, width=1.5)
    # Shutter button in its collar; Fn button.
    for centre, r in (((476, 70), 20), ((476, 70), 13), ((530, 59), 13), ((530, 59), 9)):
        d.ring(*centre, r)
    edge_dial(d, 438, 20, 484, 30)
    edge_dial(d, 438, 182, 488, 192)
    # The focus mode selector on the front, seen edge-on.
    d.stroke(rounded([(88, 27.5), (93, 22.5), (102, 22.5), (103.5, 19), (111.5, 19), (113, 22.5), (122, 22.5),
                      (127, 27.5), (125, 30), (90, 30)], 1.5))
    d.box(141, 16, 162, 30, 2)
    return d


def focus():
    """The focus mode selector from the front, pointing straight up."""
    d = Drawing('focus', 268, 268, pivot=(134, 134), scale=0.6, origin=(134, 134))

    def arc(r, a0, a1, steps):  # degrees clockwise from straight down
        return [(-r * math.sin(math.radians(a0 + (a1 - a0) * i / steps)),
                 r * math.cos(math.radians(a0 + (a1 - a0) * i / steps))) for i in range(steps + 1)]

    foot = rounded([(-81, 112), (-66, 184), (0, 194), (66, 184), (81, 112)], 26)
    each = len(foot) // 5
    foot = foot[each:-each]
    d.disc(0, 0, 131.5 / 0.6, CAP)
    d.ring(0, 0, 220)
    d.turning = True
    knob = arc(141, 36, 324, 48) + foot[::-1]
    d.shape([(0, 0)] + knob + knob[:1], FACE)
    d.stroke(knob, width=2.2)
    # The cap, open where the grip rises over it, the grip's shoulders.
    d.stroke(arc(97, 27, 333, 40), closed=False)
    d.stroke([(-72, 112), (-57, 102), (-48, 88), (-44, 72), (41, 72), (46, 88), (56, 102), (72, 112)], closed=False)
    for x in (-17, 15):         # its two ridges
        d.stroke([(x - 6, 182), (x - 6, 102), (x - 3, 97), (x + 3, 97), (x + 6, 102), (x + 6, 182)], closed=False)
    d.stroke([(0, -139), (0, -76)], closed=False, width=7)
    return d


def lever():
    """The auto mode selector under the shutter dial's rim, at OFF."""
    c, k = 192, 190 / 480
    d = Drawing('lever', 488, 480, pivot=(c, c), scale=k, origin=(c, c))
    outline = rounded([(485, 90), (660, 212), (690, 262), (640, 362), (560, 362), (375, 305)], 55)
    each = len(outline) // 6
    outline = [(485, 90)] + outline[each:-each] + [(375, 305)]
    d.turning = True
    # The rim's face, drawn next, covers the lever's root.
    d.shape([(400, 180)] + outline, CAP)
    d.turning = False
    d.disc(0, 0, 189 / k, FACE)
    d.ring(0, 0, 191.1 / k, width=2.2)
    d.ring(0, 0, 178.5 / k)
    d.notches(0, 0, 179 / k, 188 / k, 120)
    for degrees in (24.8, 39.4):
        d.disc(*(v / k for v in polar((0, 0), 310, degrees)), 5 / k, LINE)
    d.turning = True
    d.stroke(outline, closed=False, width=2.2)
    d.stroke([(470, 158), (640, 262), (652, 262)], closed=False)
    d.stroke([(425, 258), (612, 316), (620, 326)], closed=False)
    return d


if __name__ == '__main__':
    main(__file__, body(), (focus(), lever()))
