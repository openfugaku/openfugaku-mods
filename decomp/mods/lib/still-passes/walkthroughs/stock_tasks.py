"""Stacked still effects leave stock's UI task its turns.

EXR II: a capture worker runs the still passes at the priority of stock's UI
task (main_ui, the record dispatcher), and tasks of one priority do not preempt
each other. Before lib/tasks' FM_Tasks_defer the UI task waited for the whole
chain (X70 1.10 with these effects: 1.86 s). Its message pool filled while it
waited, and when a build ran the passes slower stock halted the camera. The
check measures that wait itself, so it holds however long the passes take.

X-Processor 4: the chain runs in the still JPEG begin handler on `comp`, a
ThreadX thread below the UI thread, on a kernel that preempts. The check is
that the main still ran the chain's passes (lib/still-passes' counters) and
that the UI thread was never left ready without a core for long while the
photograph was taken (`tools.walkthroughs.ready_waits`). The effects are
chosen through the body's stock menu adapter and the photograph is taken on
the board's still path."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_path_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice
from tools.walkthroughs.ready_waits import ready_waits
from tools.walkthroughs.still_chain import still_chain

EFFECTS = (
    ('film_grain_graininess_item', 2, 'STRONG'),
    ('film_grain_size_item', 1, 'LARGE'),
    ('color_chrome_effect_item', 2, 'STRONG'),
    ('smooth_skin_item', 2, 'STRONG'),
    ('clarity_item', 3, '+2'),
    ('halation_strength_item', 3, 'STRONG'),
    ('light_leaks_level_item', 2, 'STRONG'),
)
# The UI task's longest ready wait, and the shortest chain that makes the
# check mean something: one several times longer than the limit.
LONGEST_WAIT_MS = 100
SHORTEST_CHAIN_MS = 500


def _idle(camera):
    camera.return_to_shooting()
    if 'ui_idle' in camera.render_probe():
        camera.wait_until(lambda: camera.render_probe()['ui_idle'], 'REC idle', seconds=20)


@still_path_inputs
@walkthrough("Shoot with stacked still effects: stock's UI task keeps its turns")
def stacked_effects(camera, guide):
    if stacked_effects.walkthrough_still_path:
        camera.prepare_still_capture()
    chosen = [item for item, index, label in EFFECTS if item in camera.symbols]
    for item, index, label in EFFECTS:
        if item in chosen:
            apply_menu_choice(camera, guide, item, index, label)
    _idle(camera)
    chain = still_chain(camera)
    with guide.step('Take a photograph'):
        with ready_waits(camera, 'main_ui') as waits, chain.watching():
            camera.take_photo()
    shot = chain.shot()
    ran = shot.pop('ran')
    report = guide.report['stock_tasks'] = dict(
        effects=chosen, **shot, main_ui_longest_wait_ms=round(waits.longest_ms, 1), observations=waits.observations)
    if chain.kind == 'xpp':
        report.update(wait_resolution_ms=round(waits.resolution_ms, 1), main_ui_priority=waits.priority)
    print('STOCK TASKS', report, flush=True)
    assert ran, ('the photograph ran the still passes once', report)
    assert shot['chain_ms'] >= SHORTEST_CHAIN_MS, ('the passes ran too briefly to test the wait', report)
    assert waits.longest_ms < LONGEST_WAIT_MS, ("stock's UI task waited for the passes", report)
