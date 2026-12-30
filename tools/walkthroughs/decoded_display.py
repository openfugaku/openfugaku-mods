"""Join completed decoder, scaler and scanout receipts without content digests.

The native observers validate each completed transfer while the guest is
stopped. This consumer checks that the same allocations, geometry and
ordering reach the selected display; the illustrated pixel assertions remain
the outcome check for the displayed image itself.
"""


def decoded_display_canvas_consumer(camera, decoded, scaled, *, image_transfers=()):
    """Join a completed CPU canvas to its display source and DMA ordering."""
    canvas = scaled.get('cpu_canvas')
    if canvas is None:
        return None
    state = camera.check(camera.session.state_reader(camera.board))
    if state['ui']['mode'] != camera.playback_ui_mode or state['ui']['pending'] or state['ui']['busy']:
        return None
    from .framing.memory import main_image
    selected = main_image(camera, pixels=False)
    if selected is None:
        return None
    main, rectangle = selected.state, canvas['image_rectangle']
    source = int(main['source'], 16) & 0x3fffffff
    if ((source, main['width'], main['height'], main['stride']) !=
            (canvas['source'] & 0x3fffffff, canvas['width'], canvas['height'], canvas['pitch'])
            or scaled['kind'] != 'dma'
            or not scaled['started_tick'] <= scaled['completed_tick'] <= camera.board.virtual_ticks
            or canvas['observed_tick'] != scaled['started_tick']
            or source+rectangle['y']*main['stride']+rectangle['x']*2 != (canvas['destination'] & 0x3fffffff)
            or not 0 <= rectangle['x'] <= main['width']-rectangle['width']
            or not 0 <= rectangle['y'] <= main['height']-rectangle['height']
            or not 0 < rectangle['width'] <= canvas['width']
            or not 0 < rectangle['height'] <= canvas['height']):
        return None
    image_transfers = [transfer for transfer in image_transfers
                       if transfer['completed_tick'] <= camera.board.virtual_ticks]
    surfaces = _transferred_surfaces(decoded, image_transfers)
    if not any(_contains(surface, scaled['geometry']['source'])
               for surface, _ in surfaces):
        return None
    return dict(decoder=decoded, resize=scaled, main=main, image_rectangle=rectangle,
        provenance=[dict(kind='decoder', **decoded), dict(scaled, kind='resize'),
                    dict(canvas, kind='cpu-canvas')])


def decoded_display_consumer(camera, decoded, resize, *, image_transfers=()):
    """Join a completed decoder DMA to ordered scaler RAM and scanout."""
    if ('completed_tick' not in decoded or resize.pending is not None or resize.last is None):
        return None
    state = camera.check(camera.session.state_reader(camera.board))
    if state['ui']['mode'] != camera.playback_ui_mode or state['ui']['pending'] or state['ui']['busy']:
        return None
    from .framing.memory import main_image
    selected = main_image(camera, pixels=False)
    main = None if selected is None else selected.state
    if not main:
        return None
    image_transfers = [transfer for transfer in image_transfers
                       if transfer['completed_tick'] <= camera.board.virtual_ticks]
    surfaces = _transferred_surfaces(decoded, image_transfers)
    # The newest DMA can target the inactive buffer. Prove the actual scanout.
    for surface, ancestry in reversed(surfaces):
        if surface['packing'] != 'yycbcr':
            continue
        for index, scaled in enumerate((resize.last, *reversed(resize.operations))):
            if index and scaled == resize.last:
                continue
            if (scaled['kind'] != 'dma' or 'started_tick' not in scaled
                    or scaled['started_tick'] < surface['completed_tick']):
                continue
            consumer = _resize_consumer(camera, surface, scaled, main, resize)
            if consumer is not None:
                if ancestry:
                    consumer['decoder'] = decoded
                    consumer['provenance'] = [dict(kind='decoder', **decoded), *ancestry,
                        *(entry for entry in consumer['provenance'] if entry['kind'] != 'decoder')]
                return consumer
    return None


def _transferred_surfaces(decoded, transfers):
    """Follow completed I420-to-packed image conversions by allocation and time."""
    if len(transfers) > 16:
        raise ValueError('Too many image-transfer receipts')
    surfaces = [(decoded, [])]
    for transfer in sorted(transfers, key=lambda receipt: receipt['completed_tick']):
        for source, ancestry in tuple(surfaces):
            width, height = source['width'], source['height']
            if ((transfer['source_packing'], transfer['packing']) != ('i420', 'yycbcr')
                    or transfer['source_packing'] != source['packing']
                    or (transfer['source'] & 0x3fffffff) != (source['destination'] & 0x3fffffff)
                    or (transfer['width'], transfer['height'], transfer['source_pitch'], transfer['source_bytes']) !=
                       (width, height, source['pitch'], source['output_bytes'])
                    or width % 2 or height % 2 or source['pitch'] != width
                    or source['output_bytes'] != width*height*3//2
                    or transfer['pitch'] != width*2 or transfer['bytes'] != width*height*2
                    or not source['completed_tick'] <= transfer['started_tick'] <= transfer['completed_tick']):
                continue
            start = transfer['destination'] & 0x3fffffff
            if not 0 < start < start+transfer['bytes'] <= 0x20000000:
                continue
            surface = dict(source, destination=transfer['destination'], packing=transfer['packing'],
                pitch=transfer['pitch'], output_bytes=transfer['bytes'],
                completed_tick=transfer['completed_tick'])
            surfaces.append((surface, [*ancestry, dict(kind='image-conversion', **transfer)]))
            break
    return surfaces


def _contains(surface, address):
    if 'destination' in surface:
        start = surface['destination'] & 0x3fffffff
        size = surface['output_bytes']
    else:
        geometry = surface['geometry']
        start = geometry['destination'] & 0x3fffffff
        size = (geometry['height'] - 1) * geometry['pitch'] + geometry['width'] * 2
    return start <= (address & 0x3fffffff) < start + size


def _display_rectangle(board, geometry, main):
    """Locate the decoded image DMA in the displayed raster, verifying any black bars."""
    base = int(main['source'], 16) & 0x3fffffff
    destination = geometry['destination'] & 0x3fffffff
    width, height, stride = main['width'], main['height'], main['stride']
    if destination == base and width <= geometry['width'] and height <= geometry['height']:
        return dict(x=0, y=0, width=width, height=height)
    offset = destination-base
    if offset < 0:
        return None
    y, column_bytes = divmod(offset, stride)
    x = column_bytes//2
    w, h = geometry['width'], geometry['height']
    if column_bytes % 4 or x+w > width or y+h > height:
        return None
    # Stock clears the rest of this packed YYCbCr frame to black. Require
    # neutral chroma and black/near-black luma, rather than attributing an
    # arbitrary larger allocation to the decoded image.
    for row in range(height):
        spans = ((0, width),) if not y <= row < y+h else ((0, x), (x+w, width))
        for left, right in spans:
            raw = bytes(board.inspect_memory(base+row*stride+left*2, (right-left)*2, 0))
            if (len(raw) != (right-left)*2 or any(value > 24 for value in raw[0::4]+raw[1::4])
                    or any(value != 128 for value in raw[2::4]+raw[3::4])):
                return None
    return dict(x=x, y=y, width=w, height=h)


def _resize_ancestry(decoded, scaled, operations, *, seen=None):
    """Find the ordered scaler operations that produced this output allocation."""
    seen = set() if seen is None else seen
    key = (scaled['started_tick'], scaled['geometry']['destination'])
    if key in seen:
        return None
    seen.add(key)
    source = scaled['geometry']['source'] & 0x3fffffff
    source_bytes = scaled['geometry'].get('source_bytes', 1)
    if (_contains(decoded, source) and _contains(decoded, source + source_bytes - 1)
            and decoded['completed_tick'] <= scaled['started_tick']):
        return [dict(kind='decoder', source=decoded['destination'] & 0x3fffffff,
            bytes=decoded['output_bytes'], completed_tick=decoded['completed_tick'])]
    for previous in reversed(operations):
        if (previous is scaled or previous['kind'] != 'dma'
                or previous['started_tick'] < decoded['completed_tick']
                or previous['started_tick'] >= scaled['started_tick']
                or previous['completed_tick'] > scaled['started_tick']):
            continue
        canvas = scaled.get('source_canvas')
        canvas_match = (canvas is not None and canvas['observed_tick'] == scaled['started_tick']
            and canvas['source'] == scaled['geometry']['source']
            and canvas['source_bytes'] == source_bytes
            and canvas['producer_started_tick'] == previous['started_tick']
            and canvas['producer_destination'] == previous['geometry']['destination'])
        if ((_contains(previous, source) and _contains(previous, source + source_bytes - 1))
                or canvas_match or _framed(previous, scaled) is not None):
            chain = _resize_ancestry(decoded, previous, operations, seen=seen)
            if chain is not None:
                return chain + [dict(previous, kind='resize')]
    return None


def _framed(previous, scaled):
    """(x, y) of an earlier scaler output placed whole inside this scaler's
    source frame (same pitch), or None.

    X30 playback scales the photo into a pillarboxed 720x480 frame (40-pixel
    side bars); its photo-information page then scales that whole frame to
    the 240x160 thumbnail, so the source starts at the frame, not the photo."""
    inner, outer = previous['geometry'], scaled['geometry']
    offset = (inner['destination'] & 0x3fffffff) - (outer['source'] & 0x3fffffff)
    if inner['pitch'] != outer['source_pitch'] or offset < 0:
        return None
    y, column_bytes = divmod(offset, outer['source_pitch'])
    x = column_bytes//2
    if (column_bytes % 2 or x+inner['width'] > outer['source_width']
            or y+inner['height'] > outer['source_height']):
        return None
    return x, y


def _resize_consumer(camera, decoded, scaled, main, resize):
    geometry = scaled['geometry']
    destination = geometry['destination'] & 0x3fffffff
    source = geometry['source'] & 0x3fffffff
    destination_end = destination + (geometry['height'] - 1) * geometry['pitch'] + geometry['width']*2
    display_source = int(main['source'], 16) & 0x3fffffff
    display_stride = main['stride']
    display_end = display_source + (main['height'] - 1) * display_stride + main['width']*2
    source_bytes = geometry.get('source_bytes')
    if (source_bytes is not None and (not isinstance(source_bytes, int) or source_bytes <= 0
                                     or source + source_bytes > 0x20000000)):
        return None
    if (min(geometry['source_width'], geometry['source_height'], geometry['source_pitch'],
            geometry['width'], geometry['height'],
            main['width'], main['height']) <= 0
            or (geometry['source_pitch'] < geometry['source_width']*2
                and ('source_bytes' not in geometry or geometry['source_bytes'] <= 0))
            or geometry['pitch'] < geometry['width']*2
            or geometry['pitch'] != display_stride
            or display_stride < main['width']*2
            or not 0 < source <= source + geometry['source_pitch']*geometry['source_height'] <= 0x20000000
            or not 0 < destination < destination_end <= 0x20000000
            or not 0 < display_source < display_end <= 0x20000000
            or not decoded['completed_tick'] <= scaled['started_tick']):
        return None
    rectangle = _display_rectangle(camera.board, geometry, main)
    if rectangle is None:
        return None
    provenance = _resize_ancestry(decoded, scaled, resize.operations)
    if provenance is None:
        return None
    frame = rectangle
    framed = provenance[-1]['kind'] == 'resize' and _framed(provenance[-1], scaled)
    if framed:
        # The photo is the earlier output inside the scaled frame; map its
        # placement through this scaler's ratio (bars are not the photo).
        inner = provenance[-1]['geometry']
        sx, sy = geometry['width']/geometry['source_width'], geometry['height']/geometry['source_height']
        rectangle = dict(x=rectangle['x']+round(framed[0]*sx), y=rectangle['y']+round(framed[1]*sy),
                         width=round(inner['width']*sx), height=round(inner['height']*sy))
    return dict(decoder=decoded, resize=scaled, main=main, image_rectangle=rectangle,
        provenance=provenance + [dict(scaled, kind='resize', display_rectangle=frame)])
