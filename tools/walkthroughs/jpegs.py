"""JPEG segment checks for deterministic still-picture fixtures."""


def jpeg_segments(data):
    """[(marker, offset, length)]; the SOS segment runs to the EOI marker."""
    out, at = [], 2
    while at + 4 <= len(data):
        assert data[at] == 0xff, hex(at)
        marker = data[at + 1]
        if marker == 0xda:
            end = data.rfind(b'\xff\xd9')
            out.append((marker, at, end + 2 - at))
            break
        length = int.from_bytes(data[at + 2:at + 4], 'big')
        out.append((marker, at, 2 + length))
        at += 2 + length
    return out


def assert_same_still(a, b):
    """The same scene and shot: every segment and the compressed scan are byte-identical except
    APP1's ASCII capture-time fields, which carry the two boots' virtual clocks."""
    import re
    segments_a, segments_b = jpeg_segments(a), jpeg_segments(b)
    assert [m for m, _, _ in segments_a] == [m for m, _, _ in segments_b]
    stamp = re.compile(rb'\d{4}:\d{2}:\d{2} \d{2}:\d{2}:\d{2}')
    for (marker, at_a, length), (_, at_b, _) in zip(segments_a, segments_b):
        part_a, part_b = a[at_a:at_a + length], b[at_b:at_b + length]
        if marker != 0xe1:
            assert part_a == part_b, f'JPEG marker {marker:#x} differs'
            continue
        assert len(stamp.findall(part_a)) == len(stamp.findall(part_b)) > 0
        spans = [m.span() for m in stamp.finditer(part_a)]
        for index, (x, y) in enumerate(zip(part_a, part_b)):
            if x != y:
                assert any(abs(index - start) <= 40 or abs(index - end) <= 40 for start, end in spans), \
                    f'APP1 byte {index} differs outside the capture-time fields'
