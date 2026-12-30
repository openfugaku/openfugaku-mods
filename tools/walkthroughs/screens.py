"""Memory-backed, illustrated menu screens and every Q-tile value display."""


from emulator.viewer.menu_rows import row_statuses


def hidden_rows(camera, menu, nodes):
    """Observe explicitly declared hidden rows in their native parent menu."""
    declared = [item for item in camera.inventory.items.values()
                if ('hidden-row', item['identity'], 0) in camera.inventory.screen_requirements]
    if not declared:
        return []
    statuses = row_statuses(menu)
    result = []
    for item in declared:
        key = ('hidden-row', item['identity'], 0)
        parent = item.get('parent') or nodes.get(item.get('parent_item'))
        if parent == menu['pointer'] and statuses.get(item['key']) == 3:
            result.append(key)
    return result


def record_screen(camera, frame):
    """Called only for the public screenshot boundary, after LCD settling."""
    guide = camera.guide
    if not guide._recording or not guide._inside_step:
        return
    report = guide.report
    # Navigation can capture several intermediate screens inside one step.
    # Guide.step captures once more before saving its illustration; only that
    # final capture can supply evidence for the still-pending step.
    step_index = len(report['steps'])
    if 'screen_observations' in report:
        report['screen_observations'] = [event for event in report['screen_observations']
                                         if event['step_index'] != step_index]
    source = camera._screen_input
    if source is None or any('passed' in fixture for fixture in report['fixtures'][source['fixture_count']:]):
        return
    edge = report['inputs'][source['index']]
    if edge['pressed'] is not True or edge['fixture'] is not False:
        return
    state = camera._walkthrough_screens()
    if state is None:
        return
    menu, observed = state
    capture = report['captures'][-1]
    canvas = {(surface, item): value for surface, item, value in observed if surface == 'canvas'}
    if canvas:
        # A mod canvas draws its own screen: the receipt published the host's
        # linked identity and the screen it showed, not stock's retained menu.
        (_, identity), screen = next(iter(canvas.items()))
        if identity != capture.get('canvas_identity') or screen != capture.get('canvas_screen'):
            raise RuntimeError('Canvas changed after screenshot publication')
        # The canvas state carries the display's raw cursor context, which
        # the receipt published too.
        if menu['pointer'] != capture.get('menu_pointer') or menu['cursor'] != capture.get('cursor'):
            raise RuntimeError('Canvas cursor changed after screenshot publication')
    elif menu['pointer'] != capture['menu_pointer'] or menu['cursor'] != capture['cursor']:
        raise RuntimeError('Menu changed after screenshot publication')
    for surface, item, value in observed:
        if (surface, item, value) not in camera.inventory.screen_requirements:
            raise RuntimeError('Displayed value is outside the linked screen inventory')
        report.setdefault('screen_observations', []).append(dict(surface=surface, item=item, value=value,
            input_index=source['index'], step_index=len(report['steps']), capture_index=len(report['captures'])-1,
            menu_pointer=menu['pointer'], cursor=menu['cursor'], instructions=camera.board.instructions))
        if surface == 'hidden-row':
            declaration = next(row for row in camera.inventory.items.values() if row['identity'] == item)
            row, status = next((row, status) for row, status in zip(menu['raw_items'], menu['item_statuses'])
                               if row['value'] == declaration['key'])
            report['screen_observations'][-1]['hidden_row'] = dict(key=row['value'], index=row['index'], status=status)


def checked_screens(report, required):
    covered = set()
    for event in report.get('screen_observations', []):
        value = event['value']
        key = event['surface'], event['item'], value
        if type(value) is not int or key not in required:
            raise ValueError('Unknown observed menu screen or Q-tile value')
        index = event['input_index']
        if type(index) is not int or not 0 <= index < len(report['inputs']):
            raise ValueError('Screen coverage lacks observed input')
        edge = report['inputs'][index]
        if edge.get('pressed') is not True or edge.get('fixture') is not False:
            raise ValueError('Screen coverage lacks non-fixture observed input')
        step, capture = event['step_index'], event['capture_index']
        if type(step) is not int or not 0 <= step < len(report['steps']):
            raise ValueError('Screen coverage lacks an illustrated step')
        illustrated = report['steps'][step].get('capture_index')
        if capture != illustrated:
            # A canvas keeps drawing while the step's illustration is made.
            # The observation still applies when the canvas on the illustrated
            # frame is the same host and screen the input published.
            own = (report['captures'][capture]
                   if type(capture) is int and 0 <= capture < len(report.get('captures', [])) else None)
            shown = (report['captures'][illustrated]
                     if type(illustrated) is int and 0 <= illustrated < len(report.get('captures', [])) else None)
            same_canvas = (isinstance(own, dict) and isinstance(shown, dict)
                           and own.get('canvas_identity')
                           and own.get('canvas_identity') == shown.get('canvas_identity')
                           and own.get('canvas_screen') == shown.get('canvas_screen'))
            if not same_canvas:
                raise ValueError('Screen coverage differs from its illustrated screenshot')
            capture = illustrated
        if type(capture) is not int or not 0 <= capture < len(report.get('captures', [])):
            raise ValueError('Screen coverage lacks a finished display frame')
        receipt = report['captures'][capture]
        if event['surface'] == 'canvas':
            if (not checked_display_frame(receipt)
                    or receipt.get('canvas_identity') != event['item']
                    or receipt.get('canvas_screen') != value):
                raise ValueError('Screen coverage differs from its finished display frame')
        elif event['surface'] == 'inline' and receipt.get('canvas_identity'):
            # An inline choice on a mod canvas has no stock cursor; the
            # step's canvas observation names the screen it was drawn on.
            if not checked_display_frame(receipt):
                raise ValueError('Screen coverage differs from its finished display frame')
        elif (not checked_display_frame(receipt)
                or receipt['menu_pointer'] != event['menu_pointer']
                or receipt['cursor'] != event['cursor']):
            raise ValueError('Screen coverage differs from its finished display frame')
        if event['surface'] == 'hidden-row':
            row = event.get('hidden_row', {})
            if (type(row.get('key')) is not int or type(row.get('index')) is not int
                    or row['index'] < 0 or row.get('status') != 3):
                raise ValueError('Hidden-row coverage lacks an observed hidden native row')
        covered.add(key)
    return covered


def checked_display_frame(capture):
    """Validate the display-owner receipt bound to this exact illustration."""
    if not isinstance(capture, dict):
        return False
    if checked_frame_memory(capture.get('frame_memory')):
        return True
    metadata = capture.get('output_metadata')
    if (not isinstance(metadata, dict)
            or metadata.get('source_kind') != 'settled display scanout'):
        return False
    from .display import SETTLED_FRAMES
    since, frame, quiet = (metadata.get(key) for key in ('since_frame', 'frame', 'quiet_frames'))
    return (all(type(value) is int for value in (since, frame, quiet))
            and quiet >= SETTLED_FRAMES and frame - quiet >= since)


def checked_frame_memory(receipt):
    """Validate the RAM-frame receipt bound to this exact illustration."""
    if not isinstance(receipt, dict):
        return False
    if receipt.get('completion') != 'stock-display-wait':
        return False
    before, after = (receipt.get(key) for key in ('wait_before','wait_after'))
    if any(not isinstance(wait, dict) for wait in (before,after)):
        return False
    for wait in (before,after):
        try:
            address, task = int(wait['address'],16), int(wait['task'],16)
        except (KeyError,TypeError,ValueError):
            return False
        if (not 0 < address < 0x20000000 or not 0 < task < 0x20000000
                or wait.get('owner') not in (1,2) or wait.get('pattern') != 0xfefe
                or wait.get('mode') not in (0,1)):
            return False
    request = before.get('display_request')
    if not isinstance(request,dict) or after.get('display_request') is not None:
        return False
    try:
        address, callback = int(request['address'],16), int(request['callback'],16)
    except (KeyError,TypeError,ValueError):
        return False
    if (not 0 < address < 0x20000000-16 or address & 3
            or not 0 < callback < 0x20000000 or callback & 3
            or type(request.get('handle')) is not int or not 0 < request['handle'] < 2**32
            or request.get('priority') != 2 or request.get('flags') != 0):
        return False
    sequence = before.get('request_sequence')
    if (type(sequence) is not int or not 0 <= sequence < 2**32
            or sequence == request['handle'] or after.get('request_sequence') != sequence):
        return False
    if (any(before.get(key) != after.get(key)
            for key in ('address','task','owner','pattern','mode'))
            or after.get('result') != 0
            or after.get('released',0) & 0xfefe != 0xfefe
            or type(before.get('result')) is not int or before['result'] <= 0):
        return False
    width, height, stride = (receipt.get(key) for key in ('width', 'height', 'stride'))
    if (any(type(value) is not int for value in (width, height, stride))
            or not 0 < width <= stride <= 4096 or not 0 < height <= 2160
            or receipt.get('bytes') != stride * height * 4):
        return False
    try:
        source = int(receipt['source'], 16)
        rendered = int(receipt['rendered_source'], 16)
    except (KeyError, TypeError, ValueError):
        return False
    return (receipt.get('instance') in (0, 1) and 0 < source == rendered < 0x20000000
            and source + stride * height * 4 <= 0x20000000)
