"""No stock menu frame while Focalized UI is the menu style.

In the FUJIMOD menu style only Fn and MENU STYLE may show stock's own menu.
A walkthrough wraps a Focalized UI action in `no_stock_menu_frames` to fail at the
first run boundary or input acknowledgment at which stock's menu is on the
display: its navigation is active and Focalized UI does not own the display.
"""
from contextlib import contextmanager

FUJIMOD_STYLE = 5  # tools/walkthroughs/menu_style.py LABELS


def gl_menu_style(camera):
    """Focalized UI is in the image and selected."""
    return ('Focalized_sessionPhase' in camera.symbols
            and camera.focalized_ui_display is not None
            and 'x70_menu_style_selected' in camera.symbols
            and camera.word(camera.symbols['x70_menu_style_selected']) == FUJIMOD_STYLE)


def stock_menu_frame(camera):
    """Stock's own menu is on the display."""
    if camera.focalized_ui_display.owns_display(camera.board):
        return False
    cursor = camera.symbols['menu_cursor'] + camera.inventory.menu['cursor_active']
    return bool(camera.word(cursor))


@contextmanager
def no_stock_menu_frames(camera, description):
    """Assert continuously, while the block runs, that no stock menu shows.
    A block inside another one is already covered by it."""
    if not gl_menu_style(camera) or getattr(camera, '_no_stock_menu_frames', False):
        yield
        return

    def check():
        assert not stock_menu_frame(camera), f'{description} showed a stock menu frame'

    check()
    if not hasattr(camera.board, '_run_observers'):
        camera.board._run_observers = []
    observers = camera.board._run_observers
    observers.append(check)
    camera._no_stock_menu_frames = True
    try:
        with camera.observe_input(check):
            yield
    finally:
        camera._no_stock_menu_frames = False
        observers.remove(check)


# enum Focalized_PageDialog (focalized-ui/menu_modal.h)
GL_DIALOGS = {0: None, 1: 'confirm', 2: 'notice', 3: 'review'}


def gl_text(value):
    return bytes(value.utf8).split(b'\0', 1)[0].decode('utf-8', 'replace')


def gl_modal(camera):
    """The dialog or keyboard Focalized UI presents over a hosted mod page: a dict
    of `dialog` (confirm, notice, review or None), its focused action,
    `keyboard`, its focused `key`, and the `title` and `text` GL draws.
    None while Focalized UI is not the menu."""
    if not gl_menu_style(camera):
        return None
    modal = camera.focalized_ui_menu.modal(camera.board)
    if modal is None:
        return None
    return dict(dialog=GL_DIALOGS.get(modal.dialog, modal.dialog), focus=modal.focus,
                keyboard=bool(modal.keyboard), key=modal.key,
                title=gl_text(modal.title), text=gl_text(modal.text))


def gl_shown(camera, *, title=False):
    """The texts Focalized UI draws that tools can read: Q's title while Focalized UI
    shows Q, an open dialog's or keyboard's title and text, else the
    screen's title, its focused row's label and value and the focused option
    of the choices presented over it. Titles only, with `title`."""
    if camera.focalized_ui_menu.native_q(camera.board):
        # Focalized UI draws Q over stock's Q transaction: its title.
        title_shown = bytes(camera.board.read_memory(camera.symbols['Focalized_qTitleShown'], 192, 0))
        texts = [title_shown.split(b'\0', 1)[0].decode('utf-8', 'replace')]
        return [text for text in texts if text]
    modal = gl_modal(camera)
    if modal is not None and (modal['dialog'] or modal['keyboard']):
        texts = [modal['title']] if title else [modal['title'], modal['text']]
    else:
        snapshot = camera.focalized_ui_menu.snapshot(camera.board)
        texts = [] if snapshot is None else [gl_text(snapshot.title)] if title else [
            gl_text(snapshot.title), gl_text(snapshot.focused_label),
            gl_text(snapshot.focused_value), gl_text(snapshot.popup_focused_label)]
    return [text for text in texts if text]
