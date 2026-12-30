"""The display's task gets its next run from the frame schedule alone.

Every other post of it names why it cannot repeat itself. A draw that posts
the next one holds the processor above the UI and USB tasks
(frame_schedule_check.c runs the schedule against them)."""
from pathlib import Path
import re

DISPLAY = Path(__file__).resolve().parents[1] / 'display.c'
RENDERER = DISPLAY.parents[1] / 'focal-host/camera/gl/renderer.c'
POSTERS = {
    'run_next', 'run_next_or_wait',  # the schedule's answer
    'queue_render',
    'output_frame',                  # the timing calibration, once a boundary
    'open_gl', 'open_poll', 'close_poll',  # UI task: opening, and closing's cleanup
    'render_on_stack',               # closing found while the view was created
    'FM_GLDisplay_matchOutput', 'FM_GLDisplay_close',  # UI task
}


def functions(source):
    """Each top-level function's name and body."""
    for match in re.finditer(r'^(?:[A-Za-z_][\w \*]*?)\b(\w+)\([^;{]*\)\n\{\n(.*?)^\}', source, re.M | re.S):
        yield match[1], re.sub(r'/\*.*?\*/', '', match[2], flags=re.S)


def test_only_the_schedule_posts_the_display_task_again():
    posts = r'\b(?:queue_render|x70_compositor_request_render|x70_compositor_post_render)\('
    found = {name: body for name, body in functions(DISPLAY.read_text()) if re.search(posts, body)}
    assert set(found) == POSTERS
    body = found['render_on_stack']
    assert len(re.findall(posts, body)) == 1 and 'session_state == FM_GL_CLOSING' in body


def test_the_ui_task_never_sleeps_for_the_next_draw():
    """Key presses wait behind a UI task callback that sleeps."""
    found = dict(functions(DISPLAY.read_text()))
    steps = {name: body for name, body in found.items() if 'follow_up' in name or name.startswith('run_next')}
    assert {'post_follow_up', 'follow_up_poll', 'follow_up_due', 'follow_up_draw'} <= set(steps)
    for name, body in steps.items():
        assert not re.search(r'delay|sleep|wait\(', body), name
    assert 'FM_Work_scheduleAfter(' in steps['follow_up_poll']


def test_the_renderer_asks_for_images_only_through_their_progress():
    body = dict(functions(RENDERER.read_text()))['FM_FocalRenderer_submit']
    asks = r'\bFM_GLDisplay_requestFrame\('
    assert len(re.findall(asks, body)) == 2
    assert re.search(r'if \(more_images\) \{[^}]*' + asks, body)
    assert re.search(r'if \(s->panel_artwork_dirty\) \{.*?' + asks + r'.*?\n    \}\n', body, re.S)
