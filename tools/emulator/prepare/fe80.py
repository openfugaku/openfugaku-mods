"""Select the checked board's FE80 data engine independently of its uploads."""
def prepare(board, nodes, wires):
    selection = board.profile.board.get('fe80_processing')
    if selection is None:
        return
    from emulator.boards.profile import thaw
    engines = [node for node in nodes if node['model']['kind'] == 'companion']
    if len(engines) != 1:
        raise ValueError('FE80 processing requires exactly one upload transport')
    if selection['arithmetic'] != 'thresholded-horizontal-energy-unmeasured':
        raise ValueError('Unsupported FE80 processing arithmetic')
    engine = engines[0]
    engine['model'] = dict(kind='fe80-processing', transport=engine['model']['options'],
        options=thaw(selection['options']), frames='live_image', routes='imaging_routes')
    engine['dependencies'] = sorted(set(engine['dependencies']) |
                                    {'live_frames', 'image_output_0', 'image_output_1'})
