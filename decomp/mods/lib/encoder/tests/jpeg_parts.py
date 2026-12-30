"""The JPEG streams of a still: its marker segments, the FPXR preview and the Exif thumbnail."""
import struct


def segments(data):
    """(marker, payload offset, payload length) of the JPEG's header segments up to SOS."""
    position, result = 2, []
    while position + 4 <= len(data) and data[position] == 0xff:
        marker, length = data[position + 1], data[position + 2] << 8 | data[position + 3]
        result.append((marker, position + 4, length - 2))
        if marker == 0xda:
            break
        position += 2 + length
    return result


def fpxr_streams(data):
    """FPXR extension streams keyed by index, with checked fragment offsets."""
    streams = {}
    for marker, offset, length in segments(data):
        payload = data[offset:offset + length]
        if marker != 0xe2 or payload[:7] != b'FPXR\0\0\x02':
            continue
        index = int.from_bytes(payload[7:9], 'big')
        fragment_offset = int.from_bytes(payload[9:13], 'big')
        stream = streams.setdefault(index, bytearray())
        assert fragment_offset == len(stream), (index, fragment_offset, len(stream))
        stream.extend(payload[13:])
    return streams


def preview_properties(data):
    # Stock parser 0x02929348: endian byte, type u16, count u16,
    # then ten-byte records {id u16, attributes u32, value u32}.
    properties = fpxr_streams(data)[1]
    assert properties[0] == 1
    assert int.from_bytes(properties[1:3], 'big') == 0x100
    count = int.from_bytes(properties[3:5], 'big')
    assert 5 + 10 * count <= len(properties)
    values = {int.from_bytes(properties[5 + 10*i:7 + 10*i], 'big'):
              int.from_bytes(properties[11 + 10*i:15 + 10*i], 'big') for i in range(count)}
    return values[0x100], values[0x101]


def preview(data):
    """Decode only the JPEG bounded by the assembled FPXR preview stream."""
    stream = bytes(fpxr_streams(data)[2])
    start = stream.find(b'\xff\xd8')
    end = stream.find(b'\xff\xd9', start)
    assert 0 <= start < end
    return stream[start:end + 2]


def thumbnail(data):
    # TIFF IFD1 JPEGInterchangeFormat/Length are TIFF-relative, not file-relative.
    exif, = [data[offset:offset + length] for marker, offset, length in segments(data)
             if marker == 0xe1 and data[offset:offset + 6] == b'Exif\0\0']
    tiff = exif[6:]
    assert tiff[:4] == b'II*\0'
    ifd0, = struct.unpack_from('<I', tiff, 4)
    count, = struct.unpack_from('<H', tiff, ifd0)
    ifd1, = struct.unpack_from('<I', tiff, ifd0 + 2 + count * 12)
    count, = struct.unpack_from('<H', tiff, ifd1)
    tags = {}
    for i in range(count):
        tag, kind, count, value = struct.unpack_from('<HHII', tiff, ifd1 + 2 + i * 12)
        if tag in (0x201, 0x202):
            assert kind == 4 and count == 1
            tags[tag] = value
    start, length = tags[0x201], tags[0x202]
    assert start + length <= len(tiff)
    jpeg = tiff[start:start + length]
    assert jpeg[:2] == b'\xff\xd8' and jpeg[-2:] == b'\xff\xd9'
    return jpeg
