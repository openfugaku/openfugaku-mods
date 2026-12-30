"""Recipe-specific checks on the shared stock RAM render barrier."""


def key(session, name, expected, rows_ready, frame_ready=None):
    from tools.start_setup_viewer import require_running

    state = require_running(session.press(name, render=True))
    settled = state.get('navigation', {}).get('render_settle', {})
    if settled.get('status') != 'finished-memory-frame':
        raise RuntimeError('No completed stock OSD memory frame: ' + str(settled))
    menu = state.get('navigation', {}).get('current_menu', {})
    if menu.get('pointer') != expected or not rows_ready():
        raise RuntimeError('Recipe menu rows did not reach the expected node')
    if frame_ready is not None:
        state = require_running(session.sample())
        if not frame_ready(session.png):
            raise RuntimeError('Recipe menu frame failed its pixel predicate')
    return state
