"""Live view keeps an added film's own colors through a half-press.

Stills of ETERNA and REALA ACE take other recipes (lib/films film_still_recipes), and stock builds live view and
stills with one routine. The film stage the image pipeline runs is read every few milliseconds from before a
half-press until after its release. Stock itself, with any film, runs one frame of PROVIA after the press and after
the release (dcfu_submit_profile_completion_packet names film 0) and then rebuilds live view: nothing else may
change it, and that frame always gives way to the stage from before."""
from fujimod.walkthroughs import walkthrough
from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.films.catalog import CARD_FILES
from tools.walkthroughs.films.choices import choose_added_film
from tools.walkthroughs.films.observe import committed_film_words, wait_loaded
from tools.walkthroughs.films.selection import selected_film
from tools.walkthroughs.fixtures import card_files, ordinary_still_inputs
from .prepared import CARD_FILMS

SAMPLE_SECONDS = 0.004      # several samples in every live view frame
HELD_SECONDS = 0.5
RELEASED_SECONDS = 0.5
STOCK_FRAME_SECONDS = 0.024 # stock's own PROVIA frame lasts 18 to 19 ms on the X70 and X-E2S


def _unchanged(camera, guide, phase, seconds, before, stock_frames=0):
    """The film stage is BEFORE's for SECONDS, except for at most STOCK_FRAMES frames of stock's own."""
    changes, start = [], None
    samples = round(seconds / SAMPLE_SECONDS)
    for sample in range(samples):
        words = committed_film_words(camera)
        if words != before and start is None:
            start = sample
            changes.append(dict(seconds=round(sample * SAMPLE_SECONDS, 3), lasted=None,
                                words=sum(words[offset] != before[offset] for offset in before)))
        elif words == before and start is not None:
            changes[-1]['lasted'] = round((sample - start) * SAMPLE_SECONDS, 3)
            start = None
        camera.advance_ticks(round(SAMPLE_SECONDS * TICKS_PER_SECOND))
    guide.report.setdefault('film_stage_changes', {})[phase] = changes
    assert len(changes) <= stock_frames, (f'Live view changed its film stage: {phase}', changes)
    assert all(change['lasted'] is not None and change['lasted'] <= STOCK_FRAME_SECONDS for change in changes), (
        f'Live view kept another film stage: {phase}', changes)


def _half_press(value, label):
    @card_files({**CARD_FILES, "FUJIMOD/SETTINGS.JSN": b'{"films":{"hidden":[]}}\n'})
    @ordinary_still_inputs
    @walkthrough(f'{label} live view through a half-press', role='test')
    def held(camera, guide):
        wait_loaded(camera, CARD_FILMS)
        camera.set_focus_mode('mf')
        camera.prepare_still_capture()
        choose_added_film(camera, guide, value)
        camera.return_to_shooting()
        with guide.step(f'View {label} in shooting'):
            assert selected_film(camera) == value
        camera.advance_ticks(round(0.3 * TICKS_PER_SECOND))
        before = committed_film_words(camera)
        _unchanged(camera, guide, 'before the half-press', 0.1, before)
        stage = camera._shutter_stages()
        with guide.action(capture=False), camera._input():
            stage('half_press')
            try:
                _unchanged(camera, guide, 'half-press held', HELD_SECONDS, before, stock_frames=1)
            finally:
                stage('released')
            _unchanged(camera, guide, 'half-press released', RELEASED_SECONDS, before, stock_frames=1)
        with guide.step(f'View {label} after the half-press'):
            assert selected_film(camera) == value
    held.walkthrough_factory = True
    return needs_linked('film_still_recipes')(held)


eterna = _half_press(14, 'ETERNA')
reala_ace = _half_press(18, 'REALA ACE')
