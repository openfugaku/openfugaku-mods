"""The camera picture frames that OSD capture (lib/osd-capture) publishes, read from memory."""
import struct

CAPTURE_CLIENT_SYMBOL = 'FM_osdCaptureClient'
CAPTURE_SLOTS_SYMBOL = 'FM_osdCaptureSlots'
CAPTURE_LATEST_SYMBOL = 'FM_osdCaptureLatest'
CAPTURE_UPDATES_SYMBOL = 'FM_osdCaptureUpdates'
CAPTURE_SLOTS = 2
CAPTURE_SLOT_BYTES = 16  # frame, capacity, pixels, pixel capacity
CAPTURE_CROSSES = 16
CAPTURE_CROSS = struct.Struct('<4hH4B')
CAPTURE_HEADER = struct.Struct('<6I')
CAPTURE_TEXTS, CAPTURE_TEXT_BYTES = 4, 64
CAPTURE_TEXTS_OFFSET = CAPTURE_HEADER.size + CAPTURE_CROSSES * CAPTURE_CROSS.size
CAPTURE_PIXELS_OFFSET = CAPTURE_TEXTS_OFFSET + 4 + CAPTURE_TEXTS * CAPTURE_TEXT_BYTES
CAPTURE_ITEMS_OFFSET = CAPTURE_PIXELS_OFFSET + 8  # the pixels' address and words
ITEM_TEXT = 4
CAPTURE_ITEM = struct.Struct('<hhHHhhhhBBHIHH12s')
STANDARD, INFORMATION_OFF, INFO = 8, 2, 5


def read_u16(raw, offset):
    return struct.unpack_from('<H', raw, offset)[0]


def read_u32(raw, offset):
    return struct.unpack_from('<I', raw, offset)[0]


def read_at(board, address, size):
    return bytes(board.read_memory(address & 0x3fffffff, size))


def copied_lists(camera):
    """The newest published frame's items."""
    board = camera.board
    frame_pointer = capture_frame_pointer(camera)
    assert frame_pointer, 'OSD capture frame is not active'
    generation, count, fallback, _width, _height, cross_count = CAPTURE_HEADER.unpack(
        read_at(board, frame_pointer, CAPTURE_HEADER.size))
    text_raw = read_at(board, frame_pointer + CAPTURE_TEXTS_OFFSET,
                       4 + CAPTURE_TEXTS * CAPTURE_TEXT_BYTES)
    texts = [text_raw[4 + i * CAPTURE_TEXT_BYTES:4 + (i + 1) * CAPTURE_TEXT_BYTES]
             .split(b'\0', 1)[0].decode('utf-8') for i in range(read_u32(text_raw, 0))]
    raw = read_at(board, frame_pointer + CAPTURE_ITEMS_OFFSET, count * CAPTURE_ITEM.size)
    objects = []
    for offset in range(0, len(raw), CAPTURE_ITEM.size):
        (x, y, width, height, clip_left, clip_top, clip_right, clip_bottom, item_type, tag,
         pitch, source, source_width, source_height, colors) = CAPTURE_ITEM.unpack_from(raw, offset)
        objects.append({
            'type': item_type, 'kind': tag, 'x': x, 'y': y, 'width': width, 'height': height,
            'clip': (clip_left, clip_top, clip_right, clip_bottom),
            'identifier': f'{source:#010x}', 'source_width': source_width,
            'source_height': source_height, 'pitch': pitch,
            'components_high_to_low': [list(colors[index:index + 4])
                                       for index in range(0, 12, 4)],
        })
    for item in objects:
        if item['type'] == ITEM_TEXT:
            item['text'] = texts[int(item['identifier'], 16)]
    return {'generation': generation, 'count': count, 'fallback': fallback,
            'cross_count': cross_count, 'texts': texts, 'objects': objects}


def capture_claimed(camera):
    return read_u32(read_at(camera.board, camera.symbols[CAPTURE_CLIENT_SYMBOL], 4), 0) != 0


def capture_frame_pointer(camera):
    """The newest published frame: publishing numbers frames, so it holds the
    highest generation, whether still in the latest slot or taken by the UI
    task."""
    if not capture_claimed(camera):
        return 0
    base = camera.symbols[CAPTURE_SLOTS_SYMBOL]
    pointers = [read_u32(read_at(camera.board, base + index * CAPTURE_SLOT_BYTES, 4), 0)
                for index in range(CAPTURE_SLOTS)]
    return max((pointer for pointer in pointers if pointer),
               key=lambda pointer: CAPTURE_HEADER.unpack(
                   read_at(camera.board, pointer, CAPTURE_HEADER.size))[0])


def published(camera):
    """The newest published frame's header: generation, count, fallback, output
    size and cross count, cheap enough to poll."""
    return CAPTURE_HEADER.unpack(read_at(camera.board, capture_frame_pointer(camera),
                                         CAPTURE_HEADER.size))


def capture_updates(camera):
    return read_u32(read_at(camera.board, camera.symbols[CAPTURE_UPDATES_SYMBOL], 4), 0)
