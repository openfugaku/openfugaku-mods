"""Connect declared physical focus, pixels, contrast arithmetic and DMA clocks."""
def prepare(board, nodes, wires):
    selection = board.profile.board.get('focus_imaging')
    if selection is None:
        return
    sources = [node for node in nodes if node['model']['kind'] == 'external-frames']
    if not sources:
        return
    if len(sources) != 1:
        raise ValueError('Optical scene requires one external frame source')
    from emulator.boards.profile import thaw
    optics = selection['optics']
    lens = [(node, route['endpoint']) for node in nodes
            if node['model']['kind'] == 'spi-controller'
            for route in node['model']['routes'] if route['endpoint']['kind'] == 'lens-unit']
    if len(lens) != 1:
        raise ValueError('Optical scene requires one physical lens unit')
    lens_node, endpoint = lens[0]
    endpoint['position'] = 'focus_position'
    wires['focus_position'] = 'optical-position'
    source = sources[0]
    source['model']['position'] = 'focus_position'
    source['model']['options']['optics'] = thaw(optics)
    source['dependencies'].append(lens_node['name'])
    statistics = next(node for node in nodes if node['model']['kind'] == 'statistics')
    statistics['model']['options']['contrast'] = thaw(selection['contrast'])
    statistics['model']['options']['metering'] = selection['metering']
    statistics['model']['options']['pixels_per_tick'] = selection.get('statistics_pixels_per_tick')

    for node in nodes:
        if node['model']['kind'] in ('statistics', 'output-channel'):
            node['model']['options']['clock'] = dict(kind='throughput',
                bytes_per_tick=selection['memory_bytes_per_tick'])
    face = next(node for node in nodes if node['model']['kind'] in ('face-detector', 'face-results'))
    if face['model']['kind'] == 'face-detector':
        face['model']['options'] = thaw(selection['face_detector'])
    image_input = next(node for node in nodes if node['model']['kind'] == 'image-input')
    clock = image_input['model']['options']['clock']
    if clock is not None:
        clock['mode'] = selection['input_clock_mode']
    if 'input_period_ticks' in selection:
        if clock is not None and clock['source']['kind'] == 'periodic':
            clock['source']['period_ticks'] = selection['input_period_ticks']
        source['model']['options']['period_ticks'] = selection['input_period_ticks']
    if 'input_command' in selection:
        image_input['model']['options']['command'] = selection['input_command']
    phase = selection.get('frame_phase')
    if phase is not None:
        source['model']['options']['phase_source'] = phase
        source['model']['phase_edges'] = image_input['model']['edges']
        # A radiometric live view already depends on the image input.
        if image_input['name'] not in source['dependencies']:
            source['dependencies'].append(image_input['name'])
