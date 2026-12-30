"""X-T3 5.11: photos with LIGHT LEAKS, FILM BORDERS, NEGATIVE and DATE STAMP, checked in camera memory.

One guide for the three still-effect mods (it needs light-leaks, film-borders and date-stamp in the image;
the X-T3 release set builds neither light-leaks nor date-stamp, so its catalog does not offer the guide):
they share lib/still-passes/xpp's pass chain, so one shot checks all of them. A baseline shot with every effect OFF is
followed by five shots where shot i sets choice i of every row at once (wrapping), so the five shots cover every
BORDERS STYLE, every DATE STAMP STYLE, FORMAT and CORNER, every LIGHT LEAKS level, COLOR and EXPIRED,
and NEGATIVE ON (with the 35MM NEGATIVE strip, which NEGATIVE draws as film base: NEGATIVE
and the borders are one pass). Every row is set through Focal with the keypad, and only rows whose value changes are
opened. After each shot the guide waits for the chain to finish (xpp_still_walks, written at its end) and checks
xpp_still_ran's bits and each pass's own counters and status; no JPEG is read. The rows end at their starting values.

Drive must be single frame (lib/still-passes/xpp runs only DATE STAMP in continuous drive) and the camera clock set (DATE
STAMP refuses an invalid clock, status 2)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.applicability import needs_built

LEAKS = ('FILM EFFECTS', 'LIGHT LEAKS')
EFFECTS = ('FILM EFFECTS',)
BORDERS = ('FILM EFFECTS', 'FILM BORDERS')
STAMP = ('FILM EFFECTS', 'DATE STAMP')

# Every row, in the order the pages are visited: name -> (page path, row, mod variable holding the menu index, choices).
ROWS = {
    'leaks': (LEAKS, 'LEAKS', 'light_leaks_level', ('OFF', 'SUBTLE', 'STRONG')),
    'color': (LEAKS, 'COLOR', 'light_leaks_color', ('WARM', 'RED', 'RAINBOW')),
    'expired': (LEAKS, 'EXPIRED', 'light_leaks_expired', ('OFF', 'ON')),
    'borders': (BORDERS, 'BORDERS', 'borders_enabled', ('OFF', 'ON')),
    'style': (BORDERS, 'STYLE', 'borders_style', ('35MM NEGATIVE', '35MM SLIDE', 'INSTANT', 'THIN BLACK', '35-TO-120')),
    'negative': (EFFECTS, 'NEGATIVE', 'negative_enabled', ('OFF', 'ON')),
    'stamp': (STAMP, 'STAMP', 'date_stamp_on', ('OFF', 'ON')),
    'stamp_style': (STAMP, 'STYLE', 'date_stamp_style', ('ORANGE LED', 'WHITE', 'YELLOW')),
    'format': (STAMP, 'FORMAT', 'date_stamp_format', ("'YY MM DD", "DD MM 'YY", "MM DD 'YY", 'TIME')),
    'corner': (STAMP, 'CORNER', 'date_stamp_corner', ('BOTTOM RIGHT', 'BOTTOM LEFT')),
}

BASELINE = dict(leaks=0, expired=0, borders=0, negative=0, stamp=0)
# Shot i (1..5): the choices of each row. LEAKS and EXPIRED skip OFF where the baseline covers it; shot 4 is
# EXPIRED alone (no leak level); NEGATIVE is ON once, over the 35MM NEGATIVE strip.
SHOTS = [
    dict(leaks=1, color=0, expired=0, borders=1, style=0, negative=1,
         stamp=1, stamp_style=0, format=0, corner=0),
    dict(leaks=2, color=1, expired=0, borders=1, style=1, negative=0,
         stamp=1, stamp_style=1, format=1, corner=1),
    dict(leaks=1, color=2, expired=1, borders=1, style=2, negative=0,
         stamp=1, stamp_style=2, format=2, corner=0),
    dict(leaks=0, color=0, expired=1, borders=1, style=3, negative=0,
         stamp=1, stamp_style=0, format=3, corner=1),
    dict(leaks=2, color=2, expired=0, borders=1, style=4, negative=0,
         stamp=1, stamp_style=0, format=3, corner=1),
]

# lib/still-passes/xpp's published xpp_still_ran bits for the X100F chain the X-T3 builds (x100f-212/include/xpp_still.h:
# 0 COLOR CHROME, 1 CLARITY, 2 unused, 3 HALATION, 4 LIGHT LEAKS, 5 FILM BORDERS, 6 DATE STAMP).
RAN_LEAKS, RAN_BORDERS, RAN_STAMP = 1 << 4, 1 << 5, 1 << 6
RAN_MASK = RAN_LEAKS | RAN_BORDERS | RAN_STAMP
FRAMES = 36                         # borders.c: frame numbers 1..36 on the roll
COUNTERS = ('xpp_still_mains', 'xpp_still_refused', 'light_leaks_shots', 'borders_shots',
            'negative_shots', 'date_stamp_shots', 'borders_frame')
SHOT_SECONDS = 30


def _int(camera, name):
    return nav.mod_int(camera, name)


def _values(camera):
    return {name: _int(camera, row[2]) for name, row in ROWS.items()}


def _goto(camera, path, at):
    """Move from the page path `at` (a list, updated) to `path`, leaving and entering only what differs."""
    while at and tuple(at) != path[:len(at)]:
        nav.leave_group(camera)
        at.pop()
    for label in path[len(at):]:
        nav.enter_group(camera, label)
        at.append(label)


def _set(camera, wanted):
    """Apply `wanted` (row name -> choice index) through Focal, opening only the rows whose value differs."""
    changes = [name for name in ROWS if name in wanted and _int(camera, ROWS[name][2]) != wanted[name]]
    if not changes:
        return
    nav.open_page(camera)
    if nav.state(camera).tab:
        nav.rail_to(camera, 0)              # I.Q. is the first tab
    at = []
    for name in changes:
        path, label, symbol, choices = ROWS[name]
        index = wanted[name]
        _goto(camera, path, at)
        nav.open_picker(camera, label)
        nav.move_choice(camera, index)
        assert nav.choice_label(camera) == choices[index], (label, nav.choice_label(camera), choices[index])
        nav.apply_choice(camera, index)
        nav.wait_row_shows(camera, label, choices[index])
        assert _int(camera, symbol) == index, (label, _int(camera, symbol), index)
    nav.close_page(camera)


def _describe(values):
    on = []
    if values['leaks'] or values['expired']:
        leak = ROWS['leaks'][3][values['leaks']] if values['leaks'] else 'EXPIRED'
        on.append(f"LIGHT LEAKS {leak} {ROWS['color'][3][values['color']]}" +
                  (' EXPIRED' if values['leaks'] and values['expired'] else ''))
    if values['borders']:
        on.append(f"BORDERS {ROWS['style'][3][values['style']]}")
    if values['negative']:
        on.append('NEGATIVE')
    if values['stamp']:
        on.append(f"DATE STAMP {ROWS['stamp_style'][3][values['stamp_style']]} "
                  f"{ROWS['format'][3][values['format']]} {ROWS['corner'][3][values['corner']]}")
    return ', '.join(on) or 'every effect OFF'


def _shoot(camera, guide, values):
    """Take one photo with the current rows and check every pass's state against `values` (all ten rows)."""
    leaks = values['leaks'] != 0 or values['expired'] != 0
    framed, negative, stamp = values['borders'] == 1, values['negative'] == 1, values['stamp'] == 1
    advancing = dict(light_leaks_shots=leaks, borders_shots=framed, negative_shots=negative,
                     date_stamp_shots=stamp)
    before = {name: _int(camera, name) for name in COUNTERS}
    with guide.step(f'Press the shutter release: {_describe(values)}'):
        camera.shoot()

        def finished():
            now = {name: _int(camera, name) for name in ('xpp_still_mains', *advancing)}
            if now['xpp_still_mains'] <= before['xpp_still_mains']:
                return False
            if not all(now[name] > before[name] for name, on in advancing.items() if on):
                return False
            # the chain writes xpp_still_walks last; it is 0 from the run's start, after every pass's begin counted
            return not any(advancing.values()) or _int(camera, 'xpp_still_walks') != 0
        camera.wait_until(finished, 'the still chain to finish the photo', seconds=SHOT_SECONDS)
    after = {name: _int(camera, name) for name in COUNTERS}
    assert after['xpp_still_mains'] == before['xpp_still_mains'] + 1, (before, after)
    assert after['xpp_still_refused'] == before['xpp_still_refused'], (before, after)
    assert _int(camera, 'xpp_still_burst') == 0, 'set DRIVE to single frame (S)'
    for name, on in advancing.items():
        assert after[name] == before[name] + (1 if on else 0), (name, before[name], after[name])
    ran = _int(camera, 'xpp_still_ran') & RAN_MASK
    want = ((RAN_LEAKS if leaks else 0) | (RAN_BORDERS if framed or negative else 0) |
            (RAN_STAMP if stamp else 0))
    assert ran == want, (hex(ran), hex(want))

    if leaks:
        status = _int(camera, 'light_leaks_last_status')
        # a frame without a leak (status 2) is part of the look; EXPIRED always marks the frame
        assert (status == 0) if values['expired'] else (status in (0, 2)), (values, status)
    if negative:
        assert _int(camera, 'negative_last_status') == 0, _int(camera, 'negative_last_status')
    if framed:
        frame = before['borders_frame'] if 1 <= before['borders_frame'] <= FRAMES else 1
        assert _int(camera, 'borders_last_status') == 0, _int(camera, 'borders_last_status')
        assert _int(camera, 'borders_last_style') == values['style'], (_int(camera, 'borders_last_style'), values)
        assert _int(camera, 'borders_last_frame') == frame, (_int(camera, 'borders_last_frame'), frame)
        assert after['borders_frame'] == frame % FRAMES + 1, (after['borders_frame'], frame)
    if stamp:
        assert _int(camera, 'date_stamp_last_status') == 0, _int(camera, 'date_stamp_last_status')


@walkthrough('Take photos with LIGHT LEAKS, FILM BORDERS, NEGATIVE and DATE STAMP on the X-T3',
             role='test')
@needs_built('light-leaks', 'date-stamp')
def still_effects(camera, guide):
    start = _values(camera)
    covered = {name: set() for name in ROWS}
    for wanted in [BASELINE, *SHOTS]:
        _set(camera, wanted)
        values = _values(camera)
        assert all(values[name] == index for name, index in wanted.items()), (wanted, values)
        _shoot(camera, guide, values)
        for name, index in wanted.items():
            covered[name].add(index)
    for name, (_, label, _, choices) in ROWS.items():
        assert covered[name] == set(range(len(choices))), (label, sorted(covered[name]))
    _set(camera, start)
    assert _values(camera) == start, (_values(camera), start)
    assert camera.focal_health().error == 0
