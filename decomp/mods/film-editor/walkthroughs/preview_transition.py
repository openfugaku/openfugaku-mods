"""Every sensor preview through native edits must retain an endpoint look."""
from tools.walkthroughs.card_json import card_json
from tools.walkthroughs.fixtures import card_files as _film_visibility_fixture
from contextlib import contextmanager
from hashlib import sha256
import struct

from emulator import film_stage
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.films.observe import (
    assert_recipe_applied, choose_editor_row, editor, recipe_words,
    recording_coefficients, wait_editor, wait_loaded,
)


def word_offsets(sample):
    return film_stage.FRAME_WORDS if len(sample['words']) == len(film_stage.FRAME_WORDS) else film_stage.MODEL_WORDS


@contextmanager
def preview_frames(camera, guide):
    samples = []
    original_run = camera.board.run

    def observe():
        number = camera.board.live_preview_state()['frames']
        if samples and samples[-1]['frame'] == number:
            return
        states = card_json(camera.board.native.device_state_values('external-image-frames'))
        if any(state['renderer'] is not None for state in states):
            state, = [state for state in states if state['images']['edge'] is not None
                      and state['images']['pixels'].get('sensor')]
            words = state['images']['pixels']['sensor']['film']
        else:
            # X30 publishes external RGB without sensor radiometry. Read the
            # committed ISP bank at each live-frame publication instead.
            bank = committed_film_words(camera)
            words = [bank[offset] for offset in film_stage.MODEL_WORDS]
        samples.append(dict(frame=number, tick=camera.board.virtual_ticks, words=words))

    def run(limit=100_000, **options):
        # Observe every physical frame publication even when the surrounding
        # wait only watches UI RAM. These passive stops do not change clocks.
        options['device_watches'] = list(dict.fromkeys(
            [*(options.get('device_watches') or ()), 'live_frames']))
        # Bound observation time too: a device without a diagnostic
        # publication can otherwise advance several frames in one wait.
        boundary = camera.board.virtual_ticks + 12_000  # 1 ms at 12 MHz
        if options.get('pause_at_tick') is not None:
            boundary = min(boundary, options['pause_at_tick'])
        options['pause_at_tick'] = boundary
        return original_run(limit, **options)

    camera.board.run = run
    camera.board._run_observers.append(observe)
    try:
        with camera.observe_input(observe):
            observe()
            yield samples
    finally:
        camera.board.run = original_run
        camera.board._run_observers.remove(observe)
        reports = guide.report.setdefault('film_preview_transitions', [])
        directory = camera.output / f'preview-transition-{len(reports)}'
        directory.mkdir(parents=True, exist_ok=True)
        report = []
        for sample in samples:
            raw = struct.pack(f'<{len(sample["words"])}I', *sample['words'])
            path = directory / f'{sample["frame"]}.bin'
            path.write_bytes(raw)
            report.append(dict(frame=sample['frame'], tick=sample['tick'],
                               words_file=str(path.relative_to(camera.output)),
                               words_sha256=sha256(raw).hexdigest()))
        reports.append(report)


def assert_transition(samples, old, new):
    assert len(samples) > 2, 'No intervening preview frames observed'
    numbers = [sample['frame'] for sample in samples]
    assert numbers == list(range(numbers[0], numbers[-1] + 1)), ('Missed preview frames', numbers)
    # Frozen frame words follow the native Film GROUPS order (MODEL_WORDS).
    # Compare recipe-owned fields, including stock live-view chroma gains.
    looks = [dict(zip(word_offsets(sample), sample['words'], strict=True)) for sample in samples]
    # Saturation and hue edits leave the brightness gain table unchanged.
    # Include those remaining native words so a gain-only flash also fails.
    old = {**looks[0], **old}
    new = {**looks[0], **new}
    unexpected = [sample['frame'] for sample, look in zip(samples, looks, strict=True)
                  if not (old.items() <= look.items() or new.items() <= look.items())]
    assert not unexpected, ('Preview showed a third look between the old and edited film', unexpected)
    assert new.items() <= looks[-1].items(), 'Edited look never reached the preview'


@card_files({**{'FUJIMOD/FILMS/200.JSN': b'{"name":"Chrome","base":"classic-chrome"}\n'}, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Open a CLASSIC CHROME recipe')
def classic_chrome(camera, guide):
    wait_loaded(camera, (200,))
    camera.set_focus_mode('mf')
    camera.select_menu_item(ref(menu='film_editor_item'))
    camera.press('right', navigation=True)
    wait_editor(camera, 1, 0)
    camera.press('menu')
    wait_editor(camera, 2, 0)
    with guide.step('CLASSIC CHROME'):
        assert_recipe_applied(camera, editor(camera)['recipe'])
    choose_editor_row(camera, 2, 2)
    camera.press('menu')
    wait_editor(camera, 5, 0)


def _change(camera, guide, screen, row, key, title):
    choose_editor_row(camera, screen, row)
    before = editor(camera)['recipe']
    old = recipe_words(before, chroma=recording_coefficients(camera, before)[1])
    with preview_frames(camera, guide) as frames:
        camera.press(key)
        wait_editor(camera, screen, row)
        after = editor(camera)['recipe']
        assert before != after
        with guide.step(title):
            assert_recipe_applied(camera, after)
    new = recipe_words(after, chroma=recording_coefficients(camera, after)[1])
    assert_transition(frames, old, new)


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Adjust CLASSIC CHROME saturation without a preview flash', start_from=classic_chrome)
def saturation(camera, guide):
    _change(camera, guide, 5, 0, 'right', 'Increase saturation')
    _change(camera, guide, 5, 0, 'left', 'Decrease saturation')


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Adjust CLASSIC CHROME hue without a preview flash', start_from=classic_chrome)
def hue(camera, guide):
    _change(camera, guide, 5, 1, 'right', 'Increase hue')
    _change(camera, guide, 5, 1, 'left', 'Decrease hue')


@_film_visibility_fixture({"FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
@walkthrough('Change the saturation source without a preview flash', start_from=classic_chrome)
def saturation_source(camera, guide):
    camera.press('back', navigation=True)
    wait_editor(camera, 2, 2)
    _change(camera, guide, 2, 2, 'right', 'Choose the next saturation source')
    assert editor(camera)['sources'][2] == 4  # PRO Neg. Hi follows CLASSIC CHROME.
    _change(camera, guide, 2, 2, 'left', 'Restore CLASSIC CHROME saturation')
    assert editor(camera)['sources'][2] == 3
