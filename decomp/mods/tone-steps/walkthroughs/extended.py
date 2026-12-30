"""Native Q selection, capture and playback for all three extended tone axes.

Individual value guides keep capture/playback checks independently runnable.
The COLOR hero combines its nine menu choices. The Q guides start from one
that assigns the tile."""
import struct
from emulator.viewer.x70_110.focalized_ui_menu import Q_PAGE_ASSIGNMENT
from emulator.viewer.stock_menu import descriptor
from fujimod.walkthroughs import walkthrough, ref
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import select_choice
from tools.walkthroughs.framing.size import choose_size
from tools.walkthroughs.waits import wait_focalized_ui_started
from tools.walkthroughs.photos import keep_photo

from ._values import NAMES, diagnostics, selected

VALUES=((4,3.5,3,2.5,2,1.5,1,.5,0,-.5,-1,-1.5,-2),)*2+((4,3,2,1,0,-1,-2,-3,-4),)
COLOR=ref(menu='ui_shooting_menu_node',key=3)


def tile(camera,axis):
    node=camera.word(NAMES[axis]+'_quick')
    if cursor_free_q(camera):
        assert focal_q_grid(camera)
        # Focal Q uses the live assignment table even with stock's cursor closed.
        menus = camera.catalog.data['menus']
        roots = camera.symbols[menus['roots_symbol']]
        pointer = camera.word(roots + 4 * camera.catalog.grid['menu_code'])
        rows = descriptor(camera.board.read_memory, pointer, camera.catalog.menu_layout,
                          root_count=menus['root_count'])['raw_items']
    else:
        rows = camera.menu()['raw_items']
    return next((row['index'] for row in rows if row['child_pointer']==node),None)


def cursor_free_q(camera):
    return 'x70_menu_style_focalized_only' in camera.symbols


def open_quick(camera):
    wait_focalized_ui_started(camera)
    camera.press('q', navigation=True)
    if cursor_free_q(camera):
        ui = camera.focalized_ui_menu
        if ui.q_page(camera.board) == Q_PAGE_ASSIGNMENT:
            camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: focal_q_grid(camera), 'Focalized Q shows its tiles',
                          seconds=5, track_frames=False)


def focal_q_grid(camera):
    ui = camera.focalized_ui_menu
    return ui.native_q(camera.board) and ui.q_page(camera.board) == 0


def focus_q_tile(camera, row, column):
    if not cursor_free_q(camera):
        camera.select_q_tile(row, column)
        return

    grid = camera.catalog.grid
    rows, columns = grid['rows'], grid['columns']
    target = (row - 1, column - 1)
    ui = camera.focalized_ui_menu
    page = ui.q_page(camera.board)
    assert ui.native_q(camera.board) and page in (0, Q_PAGE_ASSIGNMENT)
    for _ in range(rows + columns - 1):
        focus = ui.q_focus(camera.board)
        assert 0 <= focus < rows * columns, focus
        current = divmod(focus, columns)
        if current == target:
            return
        if current[0] != target[0]:
            key = 'down' if current[0] < target[0] else 'up'
        else:
            key = 'right' if current[1] < target[1] else 'left'
        camera.press_and_wait(key, lambda: ui.native_q(camera.board)
                              and ui.q_page(camera.board) == page
                              and ui.q_focus(camera.board) != focus,
                              'Focalized Q tile focus after ' + key)
    raise AssertionError(f'Focalized Q did not focus row {row}, column {column}')


def q_state(camera):
    ui = camera.focalized_ui_menu
    probe = camera.render_probe()
    return dict(phase=camera.word('Focalized_sessionPhase'),
                app=camera.word('Focalized_sessionAppChoice'), q_page=ui.q_page(camera.board),
                q_focus=ui.q_focus(camera.board), ui_mode=probe['ui_mode'], scene=probe['current_page'])


def wait_for_q_close(camera):
    if cursor_free_q(camera):
        try:
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board)
                              and camera.render_probe()['ui_mode'] == camera.catalog.modes['record'],
                              'Q closes to live view', seconds=5, track_frames=False)
        except TimeoutError as error:
            raise AssertionError(q_state(camera)) from error
    camera.return_to_shooting()


def quick_key(camera,axis):
    """The Q catalog key of the axis's stock Q node: the value its row has in
    the Q tile assignment list (which carries no setting IDs)."""
    node=camera.word(NAMES[axis]+'_quick')
    children=camera.word(camera.symbols['ui_qfn_catalog_node']+0x18)
    for index in range(256):
        key,child=camera.word(children+8*index),camera.word(children+8*index+4)
        if key==0x7ffffffe:break
        if child==node:return key
    raise AssertionError(('No Q catalog row for',NAMES[axis]))


def assign(camera,guide,axis):
    camera.return_to_shooting()
    with guide.step('Hold Q to edit the tile'):
        camera.hold_until('q',lambda menu:menu['pointer']==camera.address('edit_quick_menu'))
    with guide.step('Choose row 2, column 4'):
        focus_q_tile(camera, 2, 4)
    camera.press('menu',navigation=True)
    with guide.step('Assign '+NAMES[axis].upper()):
        key=quick_key(camera,axis)
        camera.until('up',lambda menu:menu['selected_item']['value']==key,60)
    camera.press('menu')
    if cursor_free_q(camera):
        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.native_q(camera.board)
                          and camera.focalized_ui_menu.q_page(camera.board) == 0,
                          'Focalized Q returns to its tiles', seconds=5, track_frames=False)
        assert tile(camera, axis) == 7
        camera.press('back', navigation=True, capture=False)
    wait_for_q_close(camera)


def outcome(axis,value):
    def verify(camera,guide):
        camera.return_to_shooting()
        with guide.step(f'{NAMES[axis].upper()} {value:+g} in REC'):
            assert selected(camera,axis)==value
        photo=camera.take_photo()
        keep_photo(camera,photo,f'{NAMES[axis].upper()} {value:+g}')
        with guide.step('Save and view the tone photograph'):
            latched=struct.unpack('<3i',bytes(camera.board.read_memory(camera.symbols['tone_steps_pass'],12,0)))
            expected=int(value*2) if axis<2 else int(value) if abs(value)>2 else 0
            assert latched[axis]==expected,(latched,axis,value,diagnostics(camera))
            words=guide.report['capture_still_registers'][-1][0]
            assert any(words.get(hex(0xfff44104+4*i),0) for i in range(11)),words
            camera.enter_playback(photo)
            assert camera.check(camera.session.state_reader(camera.board))['ui']['mode']==camera.playback_ui_mode
        camera.half_press_shutter();camera.return_to_shooting()
    return verify


def choose_quick(camera,guide,axis,index):
    value=VALUES[axis][index]
    focal = cursor_free_q(camera)
    if not focal or not focal_q_grid(camera):
        open_quick(camera)
    position=tile(camera,axis);assert position is not None
    row, column = divmod(position, camera.catalog.grid['columns'])
    focus_q_tile(camera, row + 1, column + 1)
    for _ in range(20):
        current=VALUES[axis].index(selected(camera,axis))
        if current==index:break
        direction = 1 if current < index else -1
        if focal:
            before = VALUES[axis][current]
            # The tile's setting commits as the dial turns.
            with guide.action(capture=False), camera._input():
                camera.turn_control('command_control', direction,
                                    result=lambda: selected(camera, axis) != before)
        else:
            camera.dial(direction)
    else:raise AssertionError(('Q tone choice',axis,value))
    with guide.step(f'{NAMES[axis].upper()} Q {value:+g}'):
        assert selected(camera,axis)==value
    camera.half_press_shutter()
    wait_for_q_close(camera)
    assert selected(camera, axis) == value


def quick_tile(axis):
    @still_capture_inputs
    @walkthrough('Show '+NAMES[axis].upper()+' on a Q tile')
    def run(camera,guide):
        camera.set_focus_mode('mf');camera.prepare_still_capture();camera.return_to_shooting()
        open_quick(camera)
        present=tile(camera,axis) is not None
        camera.press('q');camera.return_to_shooting()
        # The default grid may already hold the tile. With TONE CURVE built,
        # HIGHLIGHT (Q key 29, the SHOOTING MENU row TONE CURVE replaces) is not
        # offered for assignment, so use the existing tile then.
        if not present:assign(camera,guide,axis)
        open_quick(camera)
        with guide.step('Q menu with '+NAMES[axis].upper()):
            assert tile(camera,axis) is not None
        camera.press('q');camera.return_to_shooting()
    run.walkthrough_factory=True
    return run


def quick_value(axis,index,start):
    value=VALUES[axis][index]
    @still_capture_inputs
    @walkthrough(f'Apply {NAMES[axis].upper()} {value:+g} in Q',start_from=start)
    def run(camera,guide):
        # 0 is the default: move away first, then reselect it for a native commit.
        if value==0:choose_quick(camera,guide,axis,index-1)
        choose_quick(camera,guide,axis,index)
        camera.verify_option(NAMES[axis]+'_quick',index,outcome(axis,value))
    run.walkthrough_factory=True
    return run


def color_value(index,start):
    value=VALUES[2][index]
    @still_capture_inputs
    @walkthrough(f'Apply COLOR {value:+g} in SHOOTING MENU',start_from=start)
    def run(camera,guide):
        # 0 is the default: move away first, then reselect it for a native commit.
        for row in ((index-1,index) if value==0 else (index,)):
            camera.select_menu_item(COLOR);camera.open_menu_item(COLOR)
            # Refuse missing, additional or repeated choices rather than
            # silently recording only part of the native COLOR picker.
            keys=[item['value'] for item in camera.menu()['raw_items']]
            assert len(keys)==len(VALUES[2]) and len(set(keys))==len(keys),keys
            # Preserve COLOR's nonnumeric native key order.
            key=keys[row]
            with guide.step(f'COLOR {VALUES[2][row]:+g}'):select_choice(camera,key)
            camera.press('menu')
        camera.verify_option('color_menu',index,outcome(2,value))
    run.walkthrough_factory=True
    return run


highlight_q=quick_tile(0)
shadow_q=quick_tile(1)
color_q=quick_tile(2)


@still_capture_inputs
@walkthrough('Focus manually before choosing COLOR')
def color_ready(camera,guide):
    with guide.step('Set the focus switch to MF'):
        camera.set_focus_mode('mf')
    camera.prepare_still_capture()


@still_capture_inputs
@walkthrough('Choose every COLOR value', start_from=color_ready,
             role='hero', feature='tone_steps', hero=COLOR)
def color(camera,guide):
    # Run the same native commit and illustrated REC/capture/playback checks
    # as the individual guides, in this hero's own recorded segment.
    # The tone steps are applied in the capture registers and saved file; a
    # small JPEG keeps nine full capture/playback cycles inside the CPU budget.
    choose_size(camera,guide,2)
    camera.prepare_still_capture()
    for index in range(len(VALUES[2])):
        color_value(index,color_ready)(camera,guide)


for _axis,_start in ((0,highlight_q),(1,shadow_q),(2,color_q)):
    for _index in range(len(VALUES[_axis])):
        globals()[f'{NAMES[_axis]}_q_{_index}']=quick_value(_axis,_index,_start)
for _index in range(9):
    globals()[f'color_menu_{_index}']=color_value(_index,color_ready)
del _axis,_start,_index
