"""Native XPP RAW conversion and passive observation of the stock JPEG requests."""
from contextlib import contextmanager
import struct

R0 = '{"Arm32":{"R":0}}'


def _wait_table(camera, table_id):
    def visible():
        current = camera.menu_graph.current()
        if current is not None and current['table']['table_id'] == table_id:
            return current

    return camera.wait_until(visible, f'stock menu table {table_id}')


def _select(camera, state, key):
    rows = [row for row in state['table']['rows'] if row['value'] == key]
    if len(rows) != 1:
        raise ValueError(f'Menu has no unique row for key {key}')
    # The conversion picker can autorepeat inside a fixed instruction hold.
    camera._move_menu_cursor(rows[0]['index'], acknowledge_press=True)


@contextmanager
def _compression_requests(camera, site):
    """Snapshot the channel argument at the stock encoder's table-preparation entry."""
    board = camera.board
    native = board.native
    run = camera._run
    requests = []

    def observe(instructions):
        end = board.instructions + instructions
        while board.instructions < end:
            run(end - board.instructions)
            while (event := native.instruction_event()) is not None:
                core, pc = event
                channel = native.reg_read(core, R0)
                pitch, x, y, width, height, source = struct.unpack(
                    '<6I', board.read_memory(channel, 24, core))
                requests.append(dict(mode=camera.mode(), width=width, height=height,
                                     plane_address=source, pitch=pitch, x=x, y=y))
                native.instruction_resume(core, pc)

    for core in (0, 1):
        native.instruction_points(core, [site])
    camera._run = observe
    try:
        yield requests
    finally:
        camera._run = run
        for core in (0, 1):
            native.instruction_points(core, [])


def _open_conversion(camera):
    """Open RAW CONVERSION for the photo already shown in PLAY."""
    route = camera.catalog.data['native_menu']['raw_conversion']
    state = camera._press_until('menu_ok',
        lambda current: current is not None and current['table']['table_id'] == route['playback_table'],
        'the PLAYBACK MENU')
    _select(camera, state, route['conversion_row'])
    camera._press_menu_key('menu_ok')
    return _wait_table(camera, route['conversion_table'])


def open_film_picker(camera):
    """Open RAW CONVERSION's film picker for the photo already shown in PLAY."""
    route = camera.catalog.data['native_menu']['raw_conversion']
    state = _open_conversion(camera)
    camera._settle_lcd()
    _select(camera, state, route['film_row'])
    camera._press_menu_key('menu_ok')
    return _wait_table(camera, route['film_table'])


def commit_film(camera, state, film_key):
    """Commit a film through native input and reopen the picker on that choice."""
    route = camera.catalog.data['native_menu']['raw_conversion']
    _select(camera, state, film_key)
    camera._press_menu_key('menu_ok')
    _wait_table(camera, route['conversion_table'])
    camera._press_menu_key('menu_ok')
    state = _wait_table(camera, route['film_table'])
    if state['selected']['value'] != film_key:
        raise RuntimeError(f'RAW conversion film {film_key} did not commit')
    return state


def develop(camera, raw, film_key):
    """Open the exposure in PLAY and save the conversion, optionally changing film."""
    route = camera.catalog.data['native_menu']['raw_conversion']
    if not raw['path'].endswith('.RAF'):
        raise ValueError('RAW conversion requires a RAF source')
    playback = camera.enter_playback(raw.get('jpeg') or raw)
    before = set(camera._photos())
    with camera.guide.action():
        if film_key is None:
            _open_conversion(camera)
        else:
            state = open_film_picker(camera)
            commit_film(camera, state, film_key)
            camera._press_menu_key('back')
            _wait_table(camera, route['conversion_table'])

        with _compression_requests(camera, route['metadata_prepare_tables']) as requests:
            camera._press_menu_key('quick')
            camera.wait_until(
                lambda: camera.stock_screens.read(camera.board, 'page') == route['preview_screen'],
                'the developed RAW preview', seconds=20)
            camera._press_menu_key('menu_ok')

            def saved():
                new = [photo for path, photo in camera._photos().items() if path not in before]
                if not new:
                    return None
                if len(new) != 1 or not new[0]['path'].endswith('.JPG'):
                    raise RuntimeError(f'RAW conversion saved unexpected files: {new}')
                return new[0]

            photo = camera.wait_until(saved, 'the JPEG saved by RAW conversion', seconds=20)

    camera.guide.report.setdefault('raw_developments', []).append(
        dict(raw=raw['path'], photo=photo, film_key=film_key, playback=playback,
             compression_requests=requests))
    camera._last_photo = photo
    # The developed JPEG, as every processor's develop_raw_photo returns it, with this
    # conversion's source, film and observed compression requests beside its fields.
    return dict(photo, raw=raw['path'], film_key=film_key, compression_requests=requests)
