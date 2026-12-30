"""The native resource objects the stock renderer drew (ov48b_object_lists)."""
import struct


def native_objects(camera):
    """(resource, kind, box) for every drawn native resource object, vector
    resources included; box is (left, top, right, bottom) in screen units."""
    for bank in range(20):
        node = camera.word(camera.symbols['ov48b_object_lists'] + bank * 8)
        for _ in range(128):
            if not node:
                break
            raw = bytes(camera.board.read_memory(node, 0x3c, 0))
            following, _, resource, _, _, kind = struct.unpack_from('<6I', raw)
            width, height = struct.unpack_from('<2H', raw, 0x2a)
            x, y = struct.unpack_from('<2h', raw, 0x30)
            yield resource, kind, (x, y, x + width, y + height)
            node = following
        else:
            raise AssertionError('Unbounded shooting resource list')


def overlaps(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def _drawn_in(camera, plate):
    objects = list(native_objects(camera))
    boxes = [box for resource, _, box in objects if resource == plate]
    if not boxes:
        return None
    return [(resource, box) for resource, kind, box in objects
            if resource not in (plate, 0, 0xff000000) and kind != 1 and overlaps(box, boxes[0])]


def plate_contents(camera, plate):
    """The drawn objects inside the first object with resource id `plate`
    (an information-screen plate), the plate, backgrounds and text aside.

    The screen draws a plate and then its value over later frames (X70), so
    this waits until the plate holds something and two reads agree."""
    reads = []

    def settled():
        reads.append(_drawn_in(camera, plate))
        return len(reads) > 1 and reads[-1] and reads[-1] == reads[-2]

    camera.wait_until(settled, f'information-screen plate {plate:#x} and its value')
    return reads[-1]
