"""TIMING.TXT (lib/still-passes/exr2/timing): two photos give two lines on the card.

CLARITY is ON at +5 from the card's SETTINGS.JSN, so one still pass does real
work on every shot. Each line is written through lib/cardio once no still run
has started for 3 s; the guide waits for both."""
import json
import re

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import manual_focus

PATH = 'FUJIMOD/TIMING.TXT'
LINE = re.compile(r'shot=(\d+) total=(\d+) film=(\d+)((?: [a-z]+\d*=\d+)+?)'
                  r' c1color=(\d+)')
PASS = re.compile(r' ([a-z]+\d*)=(\d+)')
# Passes lib/still-passes may hold (X70_STILL_PASSES_MAX 10) and their line names.
NAMES = {'film', 'color', 'clarity', 'grain', 'halation', 'leaks', 'borders', 'stamp', 'roll'}
# Plausible emulated milliseconds: a pass or a whole run longer than a minute is not.
LIMIT_MS = 60000


def _lines(camera):
    from tools.emulator.prepare.card import CardBusy, CardUnavailable, InvalidFile
    try:
        text = camera.card_file(PATH).decode('ascii')
    except (CardBusy, CardUnavailable, InvalidFile, FileNotFoundError):
        return None
    return text.splitlines()


@still_capture_inputs
@card_files({'FUJIMOD/SETTINGS.JSN': json.dumps({'clarity': {'value': 5}}).encode('ascii')})
@walkthrough('Take two photos: TIMING.TXT gets one line per shot', role='test')
def two_shots(camera, guide):
    log = camera.symbols['x70_still_timing_log']
    if 'clarity_value' in camera.symbols:
        camera.wait_until(lambda: camera.word(camera.symbols['clarity_value']) == 5, 'CLARITY +5 from the SD card',
                          seconds=15)
    manual_focus(camera, guide)
    camera.return_to_shooting()
    for shot in (1, 2):
        with guide.step(f'Take photo {shot}'):
            photo = camera.take_photo()
            assert photo['path'] and photo['bytes'] > 0, photo
    # The file holds a line once its write is on the card; the counters follow at the timer's next tick.
    camera.wait_until(lambda: len(_lines(camera) or ()) >= 2 and camera.word(log + 4) >= 2,
                      'two lines in ' + PATH, seconds=20)
    lines = _lines(camera)
    guide.report['timing_lines'] = lines
    guide.report['timing_log'] = [camera.word(log + 4 * i) for i in range(6)]
    print('TIMING.TXT', lines, flush=True)
    with guide.step('Read ' + PATH):
        assert len(lines) == 2, lines
        for number, text in enumerate(lines, 1):
            match = LINE.fullmatch(text)
            assert match, text
            shot, total, film = (int(match.group(i)) for i in (1, 2, 3))
            passes = {name: int(ms) for name, ms in PASS.findall(match.group(4))}
            assert shot == number, text
            assert set(passes) <= NAMES, text
            assert 0 < total < LIMIT_MS and film < LIMIT_MS, text
            assert sum(passes.values()) <= total, ('passes fit in the run', text)
            if 'clarity_value' in camera.symbols:
                assert passes.get('clarity', 0) > 0, ('CLARITY +5 takes time', text)
        written, dropped, failures, _, file_bytes = (camera.word(log + 4 * i) for i in range(1, 6))
        assert (written, dropped, failures) == (2, 0, 0), guide.report['timing_log']
        assert file_bytes == sum(len(text) + 1 for text in lines), (file_bytes, lines)
