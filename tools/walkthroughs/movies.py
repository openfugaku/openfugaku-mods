"""Read actual MOV media and qualify native AVC input without changing it."""
from tools.walkthroughs.card_json import card_json
from io import BytesIO
import re
import struct
import subprocess

from PIL import Image

_ANNEXB_START = re.compile(rb'\x00\x00(?:\x00)?\x01')


class DifferentMovieInput(AssertionError):
    """A valid coded picture belongs to another saved movie."""


def atoms(data, start=0, end=None, *, depth=0, recurse=True):
    """Bounded ISO BMFF traversal; offsets always refer to the original file."""
    end = len(data) if end is None else end
    if not 0 <= start <= end <= len(data) or depth > 8:
        raise ValueError('Invalid MOV atom range')
    count = 0
    while start < end:
        if end-start < 8:
            raise ValueError('Truncated MOV atom header')
        size = int.from_bytes(data[start:start+4], 'big')
        kind = data[start+4:start+8]
        header = 8
        if size == 1:
            if end-start < 16:
                raise ValueError('Truncated extended MOV atom header')
            size, header = int.from_bytes(data[start+8:start+16], 'big'), 16
        elif size == 0:
            size = end-start
        if size < header or start+size > end or count >= 10000:
            raise ValueError('Invalid MOV atom size or count')
        yield kind, start, start+header, start+size
        if recurse and kind in (b'moov', b'trak', b'mdia', b'minf', b'stbl', b'dinf', b'udta'):
            yield from atoms(data, start+header, start+size, depth=depth+1)
        start += size
        count += 1


def movie_thumbnail(data):
    """Require the saved version-1 MVTG IFD's complete JPEG thumbnail."""
    candidates = [row for row in atoms(data) if row[0] == b'MVTG']
    if len(candidates) != 1:
        raise ValueError('MOV must have one MVTG metadata atom')
    _, atom, body, end = candidates[0]
    if data[body:body+8] != b'\0\0\0\0\0\0\0\1' or data[body+12:body+16] != b'\1\0\0\0':
        raise ValueError('Unsupported MVTG version or byte order')
    base = body+16
    if base+2 > end:
        raise ValueError('Truncated MVTG IFD')
    count = int.from_bytes(data[base:base+2], 'little')
    if not 0 < count <= 256 or base+2+count*12+4 > end:
        raise ValueError('Invalid MVTG IFD extent')
    values = {}
    for index in range(count):
        tag, kind, length, value = struct.unpack_from('<HHII', data, base+2+index*12)
        if tag in (0x201, 0x202):
            if kind != 4 or length != 1 or tag in values:
                raise ValueError('Invalid MVTG thumbnail field')
            values[tag] = value
    offset, length = base+values.get(0x201, 0), values.get(0x202, 0)
    if offset <= base or length < 4 or offset+length > end:
        raise ValueError('MVTG thumbnail is outside its atom')
    jpeg = data[offset:offset+length]
    if not jpeg.startswith(b'\xff\xd8') or not jpeg.endswith(b'\xff\xd9'):
        raise ValueError('MVTG thumbnail lacks complete JPEG markers')
    with Image.open(BytesIO(jpeg)) as image:
        image.load()
        if image.format != 'JPEG' or image.width <= 0 or image.height <= 0:
            raise ValueError('MVTG thumbnail is not a decoded JPEG')
        dimensions = image.size
    return dict(offset=offset, bytes=length, dimensions=dimensions, atom_offset=atom)


_MOVIE_DIMENSIONS = frozenset({(640, 480), (320, 240), (1280, 720),
                               (1920, 1080), (3840, 2160)})


def _mov_children(data, row):
    return list(atoms(data, row[2], row[3], recurse=False))


def _mov_one(rows, kind):
    matches = [row for row in rows if row[0] == kind]
    if len(matches) != 1:
        raise ValueError(f'MOV must have exactly one {kind.decode("latin1")}')
    return matches[0]


def _mov_u32(data, at, end):
    if at < 0 or at+4 > end:
        raise ValueError('MOV field is outside its atom')
    return int.from_bytes(data[at:at+4], 'big')


def _mov_counts(data, atom, width):
    body, end = atom[2], atom[3]
    count = _mov_u32(data, body+4, end)
    if body+8+count*width > end:
        raise ValueError('MOV table exceeds its atom')
    return count, body+8


def _mov_nal(data, at, end):
    if at+2 > end:
        raise ValueError('MOV avcC lacks a NAL length')
    size = int.from_bytes(data[at:at+2], 'big')
    at += 2
    if not 0 < size <= end-at:
        raise ValueError('MOV avcC NAL length is outside the atom')
    return data[at:at+size], at+size


def _mov_avcc(data, atom):
    body, end = atom[2], atom[3]
    if body+7 > end or data[body] != 1 or data[body+4] & 0xfc != 0xfc:
        raise ValueError('MOV avcC header is unsupported')
    length_size = (data[body+4] & 3)+1
    at, sps = body+6, []
    for _ in range(data[body+5] & 31):
        nal, at = _mov_nal(data, at, end)
        sps.append(nal)
    if at >= end:
        raise ValueError('MOV avcC lacks PPS count')
    pps = []
    for _ in range(data[at]):
        at += 1
        size = int.from_bytes(data[at:at+2], 'big')
        # The stock Fuji writer leaves one zero byte before the PPS length.
        if size == 0 and at+3 <= end and int.from_bytes(data[at+1:at+3], 'big') > 0:
            at += 1
            size = int.from_bytes(data[at:at+2], 'big')
        at += 2
        if not 0 < size <= end-at:
            raise ValueError('MOV avcC NAL length is outside the atom')
        pps.append(data[at:at+size])
        at += size
    if not sps or not pps or at != end:
        raise ValueError('MOV avcC must contain one SPS and one PPS')
    return dict(profile=data[body+1], compatibility=data[body+2], level=data[body+3],
                length_size=length_size, sps=sps, pps=pps)


def _mov_track(data, trak):
    rows = _mov_children(data, trak)
    mdia = _mov_one(rows, b'mdia')
    hdlr = _mov_one(_mov_children(data, mdia), b'hdlr')
    if hdlr[2]+12 > hdlr[3]:
        raise ValueError('MOV hdlr is truncated')
    handler = data[hdlr[2]+8:hdlr[2]+12]
    minf = _mov_one(_mov_children(data, mdia), b'minf')
    stbl = _mov_one(_mov_children(data, minf), b'stbl')
    return handler, stbl, _mov_children(data, stbl)


def _mov_samples(data, stbl_rows, avcc):
    sizes_atom = _mov_one(stbl_rows, b'stsz')
    body, end = sizes_atom[2], sizes_atom[3]
    fixed = _mov_u32(data, body+4, end)
    count = _mov_u32(data, body+8, end)
    if fixed:
        sizes = [fixed]*count
    else:
        if body+12+count*4 > end:
            raise ValueError('MOV stsz exceeds its atom')
        sizes = [int.from_bytes(data[body+12+4*i:body+16+4*i], 'big')
                 for i in range(count)]
    if not count or any(size <= 0 for size in sizes):
        raise ValueError('MOV stsz must contain positive sample sizes')

    stco = _mov_one(stbl_rows, b'stco')
    chunks, at = _mov_counts(data, stco, 4)
    if not chunks:
        raise ValueError('MOV stco must contain a chunk')
    offsets = [int.from_bytes(data[at+4*i:at+4*i+4], 'big') for i in range(chunks)]

    stsc = _mov_one(stbl_rows, b'stsc')
    entries, at = _mov_counts(data, stsc, 12)
    mapping = [struct.unpack_from('>III', data, at+12*i) for i in range(entries)]
    if not mapping or mapping[0][0] != 1 or mapping[0][2] != 1:
        raise ValueError('MOV stsc must start at chunk 1 and use sample description 1')
    if any(left[0] >= right[0] for left, right in zip(mapping, mapping[1:])):
        raise ValueError('MOV stsc chunk numbers must increase')

    sample_offsets, index = [], 0
    for chunk, offset in enumerate(offsets, 1):
        per_chunk = next((row[1] for row in reversed(mapping) if row[0] <= chunk), None)
        if per_chunk is None:
            raise ValueError('MOV stsc does not cover every chunk')
        for _ in range(per_chunk):
            if index >= len(sizes):
                raise ValueError('MOV stsc describes more samples than stsz')
            sample_offsets.append(offset)
            offset += sizes[index]
            index += 1
    if index != len(sizes):
        raise ValueError('MOV stsc describes fewer samples than stsz')

    stts = _mov_one(stbl_rows, b'stts')
    entries, at = _mov_counts(data, stts, 8)
    timing = [struct.unpack_from('>II', data, at+8*i) for i in range(entries)]
    if sum(row[0] for row in timing) != count or any(row[1] == 0 for row in timing):
        raise ValueError('MOV stts does not time every sample')

    stss_row = next((row for row in stbl_rows if row[0] == b'stss'), None)
    if stss_row is None:
        key_frames = list(range(1, count+1))
    else:
        entries, at = _mov_counts(data, stss_row, 4)
        key_frames = [int.from_bytes(data[at+4*i:at+4*i+4], 'big') for i in range(entries)]
        if (not key_frames or key_frames[0] != 1
                or any(not 0 < value <= count for value in key_frames)
                or any(left >= right for left, right in zip(key_frames, key_frames[1:]))):
            raise ValueError('MOV stss key frames are not increasing sample numbers')
    return dict(sizes=sizes, offsets=sample_offsets, key_frames=key_frames,
                timing=timing, chunks=chunks)


def _mov_access_unit(sample, length_size):
    nals, at = [], 0
    while at < len(sample):
        if at+length_size > len(sample):
            raise ValueError('MOV sample ends inside a NAL length')
        size = int.from_bytes(sample[at:at+length_size], 'big')
        at += length_size
        if not 0 < size <= len(sample)-at or sample[at] & 0x80:
            raise ValueError('MOV sample has an invalid length-prefixed NAL')
        nals.append(sample[at:at+size])
        at += size
    return nals


def _mov_video(data):
    top = list(atoms(data, recurse=False))
    _mov_one(top, b'ftyp')
    moov = _mov_one(top, b'moov')
    mdat = _mov_one(top, b'mdat')
    tracks = [row for row in _mov_children(data, moov) if row[0] == b'trak']
    video = [(trak, *_mov_track(data, trak)) for trak in tracks]
    video = [row for row in video if row[1] == b'vide']
    if len(video) != 1:
        raise ValueError('MOV must have exactly one video track')
    _, _, stbl, stbl_rows = video[0]

    stsd = _mov_one(stbl_rows, b'stsd')
    if _mov_u32(data, stsd[2]+4, stsd[3]) != 1:
        raise ValueError('MOV stsd must describe one sample entry')
    entry_start = stsd[2]+8
    if data[entry_start+4:entry_start+8] != b'avc1':
        raise ValueError('MOV video sample entry must be avc1')
    entry_body = entry_start+8
    width = int.from_bytes(data[entry_body+0x18:entry_body+0x1a], 'big')
    height = int.from_bytes(data[entry_body+0x1a:entry_body+0x1c], 'big')
    avcc = _mov_one(list(atoms(data, entry_body+78, entry_start +
                              int.from_bytes(data[entry_start:entry_start+4], 'big'),
                              recurse=False)), b'avcC')
    return mdat, stbl_rows, _mov_avcc(data, avcc), width, height


def movie_samples(data):
    """Demux the one length-prefixed AVC video track from a saved MOV.

    The returned access units are ready for Annex B decoding. The first unit
    carries the avcC SPS/PPS because MOV samples normally omit them.
    """
    mdat, stbl_rows, avcc, width, height = _mov_video(data)
    samples = _mov_samples(data, stbl_rows, avcc)
    sample_data = []
    for offset, size in zip(samples['offsets'], samples['sizes']):
        if offset < mdat[2] or offset+size > mdat[3]:
            raise ValueError('MOV sample is outside its mdat atom')
        sample_data.append(data[offset:offset+size])

    nals = [_mov_access_unit(sample, avcc['length_size']) for sample in sample_data]
    units = [b''.join(b'\0\0\0\1'+nal for nal in row) for row in nals]
    headers = b''.join(b'\0\0\0\1'+nal for nal in avcc['sps']+avcc['pps'])
    if not units[0].startswith(headers):
        units[0] = headers+units[0]
    return dict(dimensions=(width, height), avcc=avcc, samples=sample_data,
                sample_nals=nals, access_units=units, **samples)


# The X-T20 2.11 guest writer expands a 0x868-byte logical header into a fixed
# physical layout at 0x03820000 (1 MiB).  The serializer is 0xC2EB14 /
# 0xC2EBCC / 0xC2EE38 over the atom tree at 0xEC8750; the four large free
# atoms reserve table capacity and the final free pads moov so mdat never
# moves.  These offsets are the same for every stock X-T20 clip, independent
# of size, frame rate and thumbnail.
_WRITER_MOOV_START = 0x14
_WRITER_MOOV_SIZE = 0xF85E4
_WRITER_MDAT_START = 0xF85F8
_WRITER_HEADER_LENGTH = 0xF8600
_WRITER_LAYOUT = {
    b'stsz': 0x28C,       # video stsz
    b'stco': 0xD31A0,     # video stco
    b'stss': 0xDA230,     # video stss
    b'trak': 0xE12C0,     # audio trak
    b'stsz_audio': 0xE1449,
    b'stco_audio': 0xE145D,
    b'udta': 0xE84ED,
}
_WRITER_VIDEO_STSZ_CAPACITY = 0x34BC0   # 216000 samples -> 0xD2F00 bytes
_WRITER_CHUNK_CAPACITY = 0x1C20          # 7200 chunks -> 0x7080 bytes
_WRITER_VIDEO_SAMPLE_ALIGNMENT = 64


def _free_fill(length):
    """The guest free-atom payload: 00 80 01 81 02 82 ..."""
    return bytes(((index // 2) if index % 2 == 0 else 0x80 + index // 2) & 0xFF
                 for index in range(length))


def _mov_media_timescale(data, trak):
    mdia = _mov_one(_mov_children(data, trak), b'mdia')
    mdhd = _mov_one(_mov_children(data, mdia), b'mdhd')
    body, end = mdhd[2], mdhd[3]
    if body+12 > end:
        raise ValueError('MOV mdhd is truncated')
    if data[body] == 1:
        at = body+20
    elif data[body] == 0:
        at = body+12
    else:
        raise ValueError('MOV mdhd version is unsupported')
    return _mov_u32(data, at, end)


def movie_audio_chunk_samples(video_timescale, frame_delta, video_frames, audio_rate):
    """Audio samples committed with one video chunk.

    The guest commits one audio chunk before every video chunk (0x167D684
    then 0x167D720).  A chunk is ``video_frames`` frames of ``frame_delta``
    ticks at ``video_timescale``, so the audio chunk spans the same media
    time.  The rate table at 0x1A2842C stores 48000 for exact 24/25/50 fps
    rows and 48048 for the 1001-tick 23.98/29.97/59.94 rows; 48048 is
    48000 * 1001 / 1000, which keeps one second of audio aligned with one
    nominal second of NTSC video.
    """
    if min(video_timescale, frame_delta, video_frames, audio_rate) <= 0:
        raise ValueError('audio chunk law requires positive timing values')
    numerator = audio_rate * frame_delta * video_frames
    if numerator % video_timescale:
        raise ValueError('audio chunk law is not an integer sample count')
    return numerator // video_timescale


def _writer_track(data, trak):
    handler, stbl, rows = _mov_track(data, trak)
    stsz = _mov_one(rows, b'stsz')
    body, end = stsz[2], stsz[3]
    fixed = _mov_u32(data, body + 4, end)
    count = _mov_u32(data, body + 8, end)
    sizes = [fixed] * count if fixed else [
        _mov_u32(data, body + 12 + 4 * index, end) for index in range(count)]
    stco = _mov_one(rows, b'stco')
    chunks, at = _mov_counts(data, stco, 4)
    offsets = [_mov_u32(data, at + 4 * index, stco[3]) for index in range(chunks)]
    stsc = _mov_one(rows, b'stsc')
    entries, at = _mov_counts(data, stsc, 12)
    mapping = [struct.unpack_from('>III', data, at + 12 * index) for index in range(entries)]
    return dict(handler=handler, stbl=stbl, rows=rows, stsz=stsz, sizes=sizes,
                fixed=fixed, count=count, stco=stco, offsets=offsets,
                chunks=chunks, stsc=mapping,
                timescale=_mov_media_timescale(data, trak))


def _pcm_sample_entry(data, rows):
    """Read the writer's fixed stereo 16-bit little-endian PCM description."""
    stsd = _mov_one(rows, b'stsd')
    body, end = stsd[2], stsd[3]
    if _mov_u32(data, body + 4, end) != 1 or body + 8 + 0x24 > end:
        raise ValueError('MOV audio stsd must describe one sample entry')
    entry = body + 8
    if (data[entry + 4:entry + 8] != b'sowt'
            or _mov_u32(data, entry, end) != 0x24
            or data[entry + 8:entry + 14] != bytes(6)
            or int.from_bytes(data[entry + 14:entry + 16], 'big') != 1):
        raise ValueError('MOV audio sample entry must be the stock 0x24 sowt entry')
    version, revision = struct.unpack_from('>HH', data, entry + 16)
    channels = int.from_bytes(data[entry + 24:entry + 26], 'big')
    bits = int.from_bytes(data[entry + 26:entry + 28], 'big')
    rate = int.from_bytes(data[entry + 32:entry + 36], 'big') >> 16
    if version or revision or (channels, bits, rate) != (2, 16, 48000):
        raise ValueError('MOV audio must be stereo 16-bit 48 kHz')
    return dict(format=b'sowt', channels=channels, bits=bits, rate=rate)


def movie_writer_layout(data):
    """Validate the X-T20 guest writer's fixed physical MOV layout.

    The guest serializer compacts the logical template (hdlr 0x24 -> 0x21,
    the 0x10 gap before dinf, avc1 0xA0 -> 0x9B, stsd 0xB0 -> 0xAB), emits
    the large free atoms that reserve 216000 video sample sizes and 7200
    chunks/keyframes, and pads moov to 0xF85E4 so mdat starts at 0xF85F8.
    Video samples are 64-byte aligned with a big-endian size-4 prefix.

    Each audio chunk carries A+0xC6 stsz samples.  The movie start claims the
    created audio slot, whose +0x18C rate is set once by 0x1675D88 from the
    frame-rate selector: 48000 for 24/25/50 and 48048 for 23.98/29.97/59.94.
    48048 = 48000 * 1001/1000 because one chunk is also one video second at
    the 1001-tick NTSC frame duration.  The count is therefore
    audio_rate * video_frame_delta * video_frames / video_timescale and does
    not depend on the output mode.  A+0xC8 is always 2 and A+0xDC is
    A+0xC6 * 2 * 2 mdat bytes.  The `sowt` sample description stores one
    16-bit channel sample per stsz sample; mdat interleaves the stereo pair
    left then right.  stsz keeps the per-channel 2-byte sample size while
    mdat writes both channels, so mdat audio bytes are exactly twice the
    stsz byte count.  The file has no channel-layout atom, so "left then
    right" is the container order from the `sowt` sample description; the
    physical microphone-to-channel mapping is not recorded.  The flush at
    0x167D684 commits one audio chunk before the matching video chunk at
    0x167D720; stsz count, stco offset and stts count all advance by whole
    chunks.  The stop path never calls either flush, so a partial chunk is
    not flushed.
    """
    errors = []

    def require(condition, message):
        if not condition:
            errors.append(message)

    try:
        top = list(atoms(data, recurse=False))
        ftyp = _mov_one(top, b'ftyp')
        moov = _mov_one(top, b'moov')
        mdat = _mov_one(top, b'mdat')
        require(ftyp[1] == 0 and ftyp[3] - ftyp[1] == 0x14, 'ftyp must be the stock 0x14 atom')
        require(moov[1] == _WRITER_MOOV_START, 'moov must start at 0x14')
        require(moov[3] - moov[1] == _WRITER_MOOV_SIZE, 'moov must be the fixed 0xF85E4 bytes')
        require(mdat[1] == _WRITER_MDAT_START, 'mdat must start at 0xF85F8')
        require(mdat[2] == _WRITER_HEADER_LENGTH, 'mdat data must start at 0xF8600')

        moov_rows = _mov_children(data, moov)
        traks = [row for row in moov_rows if row[0] == b'trak']
        require(len(traks) == 2, 'moov must contain two traks')
        tracks = [_writer_track(data, trak) for trak in traks]
        video = next((row for row in tracks if row['handler'] == b'vide'), None)
        audio = next((row for row in tracks if row['handler'] == b'soun'), None)
        require(video is not None and audio is not None, 'moov must contain video then audio')

        if video is not None and audio is not None:
            require(video['stsz'][1] == _WRITER_LAYOUT[b'stsz'], 'video stsz must be at 0x28C')
            require(video['stco'][1] == _WRITER_LAYOUT[b'stco'], 'video stco must be at 0xD31A0')
            stss = _mov_one(video['rows'], b'stss')
            require(stss[1] == _WRITER_LAYOUT[b'stss'], 'video stss must be at 0xDA230')
            require(audio['stsz'][1] == _WRITER_LAYOUT[b'stsz_audio'],
                    'audio stsz must be at 0xE1449')
            require(audio['stco'][1] == _WRITER_LAYOUT[b'stco_audio'],
                    'audio stco must be at 0xE145D')
            require(traks[1][1] == _WRITER_LAYOUT[b'trak'], 'audio trak must be at 0xE12C0')
            udta = next((row for row in moov_rows if row[0] == b'udta'), None)
            require(udta is not None and udta[1] == _WRITER_LAYOUT[b'udta'],
                    'udta must be at 0xE84ED')

            require(video['count'] <= _WRITER_VIDEO_STSZ_CAPACITY,
                    'video stsz exceeds its 216000-sample reservation')
            require(video['chunks'] <= _WRITER_CHUNK_CAPACITY,
                    'video stco exceeds its 7200-chunk reservation')
            require(audio['chunks'] <= _WRITER_CHUNK_CAPACITY,
                    'audio stco exceeds its 7200-chunk reservation')
            require(len(video['stsc']) == 1 and video['stsc'][0][0] == 1,
                    'video stsc must be one chunk-1 mapping')
            require(len(audio['stsc']) == 1 and audio['stsc'][0][0] == 1,
                    'audio stsc must be one chunk-1 mapping')
            audio_entry = _pcm_sample_entry(data, audio['rows'])
            require(audio['fixed'] == audio_entry['bits'] // 8,
                    'audio stsz must declare one two-byte channel sample')
            require(all(size > 0 and size % _WRITER_VIDEO_SAMPLE_ALIGNMENT == 0
                        for size in video['sizes']),
                    'video samples must be positive 64-byte multiples')

            by_start = {row[1]: row for row in atoms(data)}

            def reserved(atom_start, atom_end, header, width, capacity, message):
                free = by_start.get(atom_end)
                require(free is not None and free[0] == b'free', f'{message} free atom is missing')
                if free is not None and free[0] == b'free':
                    expected = header + capacity * width - (atom_end - atom_start)
                    require(free[3] - free[1] == expected,
                            f'{message} free atom has the wrong size')

            reserved(video['stsz'][1], video['stsz'][3], 0x14, 4,
                     _WRITER_VIDEO_STSZ_CAPACITY, 'video stsz')
            reserved(video['stco'][1], video['stco'][3], 0x10, 4,
                     _WRITER_CHUNK_CAPACITY, 'video stco')
            reserved(stss[1], stss[3], 0x10, 4, _WRITER_CHUNK_CAPACITY, 'video stss')
            reserved(audio['stco'][1], audio['stco'][3], 0x10, 4,
                     _WRITER_CHUNK_CAPACITY, 'audio stco')
            for start, free in by_start.items():
                if free[0] == b'free' and free[3] - free[1] > 8:
                    payload = min(free[3] - free[1] - 8, 64)
                    require(data[free[2]:free[2] + payload] == _free_fill(payload),
                            f'free atom at {start:#x} has the wrong fill pattern')
            udta_rows = _mov_children(data, udta) if udta is not None else []
            require(moov_rows[-1][0] == b'udta' and udta_rows
                    and udta_rows[-1][0] == b'free' and udta_rows[-1][3] == moov[3],
                    'the last free atom must pad moov to 0xF85F8')

            samples = movie_samples(data)
            require(samples['offsets'] and samples['sizes'] == video['sizes'],
                    'video stsz must match the demuxed samples')
            for offset, size in zip(samples['offsets'], samples['sizes']):
                require(offset + size <= mdat[3], 'video sample leaves mdat')
                require(int.from_bytes(data[offset:offset + 4], 'big') == size - 4,
                        'video sample must carry a big-endian size-4 prefix')

            video_mapping = video['stsc'][0]
            audio_mapping = audio['stsc'][0]
            audio_chunk_bytes = (audio_mapping[1] * audio_entry['channels']
                                 * (audio_entry['bits'] // 8))
            require(audio['chunks'] == video['chunks'],
                    'audio and video chunks must pair one-to-one')
            require(audio['count'] == audio['chunks'] * audio_mapping[1],
                    'audio must commit whole stsc chunks; a partial chunk is never flushed')
            require(video['count'] == video['chunks'] * video_mapping[1],
                    'video must commit whole stsc chunks; a partial chunk is never flushed')

            timing = []
            for track in (video, audio):
                stts = _mov_one(track['rows'], b'stts')
                entries, at = _mov_counts(data, stts, 8)
                timing.append([struct.unpack_from('>II', data, at + 8 * index)
                               for index in range(entries)])
            video_timing, audio_timing = timing
            require(len(video_timing) == 1 and video_timing[0][0] == video['count']
                    and video_timing[0][1] > 0,
                    'video stts must time every sample in one entry')
            require(audio_timing == [(audio['count'], 1)],
                    'audio stts must time every sample at the 48 kHz sample rate')
            if len(video_timing) == 1 and video_timing[0][1] > 0:
                expected_samples = movie_audio_chunk_samples(
                    video['timescale'], video_timing[0][1], video_mapping[1],
                    audio_entry['rate'])
                require(audio_mapping[1] == expected_samples,
                        'audio samples per chunk must match the paired video chunk duration')

            position = mdat[2]
            for index in range(max(video['chunks'], audio['chunks'])):
                if index < audio['chunks']:
                    require(audio['offsets'][index] == position,
                            f'audio chunk {index} is out of place')
                    position += audio_chunk_bytes
                if index < video['chunks']:
                    require(video['offsets'][index] == position,
                            f'video chunk {index} is out of place')
                    position += sum(video['sizes'][index * video_mapping[1]:
                                                    (index + 1) * video_mapping[1]])
            require(position == mdat[3], 'mdat must end at the last chunk')
            require(audio['offsets'][0] == mdat[2],
                    'the first mdat sample must be the first audio chunk')
            require(video['offsets'][0] == mdat[2] + audio_chunk_bytes,
                    'the first video chunk must follow the first audio chunk')
            require(mdat[3] - mdat[2] == sum(video['sizes']) + audio['chunks'] * audio_chunk_bytes,
                    'mdat payload must equal video bytes plus stereo audio chunks')
            require(audio['count'] * audio['fixed'] * audio_entry['channels']
                    == audio['chunks'] * audio_chunk_bytes,
                    'audio mdat bytes must equal the declared channel samples')

        if errors:
            raise ValueError('; '.join(errors))
    except ValueError as error:
        if not errors:
            errors.append(str(error))
        raise ValueError('; '.join(errors))

    return dict(moov_start=moov[1], moov_bytes=moov[3] - moov[1],
                mdat_start=mdat[1], mdat_body=mdat[2],
                first_audio_sample=audio['offsets'][0],
                first_video_sample=samples['offsets'][0],
                audio_format=audio_entry['format'],
                audio_channels=audio_entry['channels'],
                audio_bits=audio_entry['bits'],
                audio_rate=audio_entry['rate'],
                audio_samples_per_chunk=audio_mapping[1],
                video_samples_per_chunk=video_mapping[1],
                video_timescale=video['timescale'],
                audio_channel_order='LR',
                audio_chunk_bytes=audio_chunk_bytes,
                audio_declared_bytes=audio['count'] * audio['fixed'],
                audio_mdat_bytes=audio['count'] * audio['fixed'] * audio_entry['channels'],
                audio_timing=audio_timing, video_timing=video_timing,
                audio_offsets=audio['offsets'],
                video_samples=video['count'], audio_samples=audio['count'],
                video_chunks=video['chunks'], audio_chunks=audio['chunks'],
                reserved_video_samples=_WRITER_VIDEO_STSZ_CAPACITY,
                reserved_chunks=_WRITER_CHUNK_CAPACITY,
                moov=moov)


def movie_contract(data):
    """Report why a saved MOV differs from the stock X-T20 Fuji header.

    The offsets are the stock writer/index layout recorded by the X-T20
    parser tables. The reader walks the same atoms in table order. This is a
    host contract check; it does not prove camera acceptance.
    """
    errors, result = [], {}
    try:
        thumbnail = movie_thumbnail(data)
        result['thumbnail'] = thumbnail
        if thumbnail['dimensions'] != (160, 120):
            errors.append('MVTG thumbnail must be 160x120')
    except ValueError as error:
        errors.append(str(error))

    def one(rows, kind):
        matches = [row for row in rows if row[0] == kind]
        if len(matches) != 1:
            errors.append(f'MOV must have exactly one {kind.decode("latin1")}')
            return None
        return matches[0]

    try:
        top = list(atoms(data, recurse=False))
        ftyp, moov, mdat = one(top, b'ftyp'), one(top, b'moov'), one(top, b'mdat')
        if ftyp is not None:
            if (ftyp[1] != 0 or ftyp[3]-ftyp[1] != 0x14 or data[8:12] != b'qt  '
                    or int.from_bytes(data[0xc:0x10], 'big') != 0):
                errors.append('ftyp must be the 0x14-byte stock qt header with zero minor version')
        if moov is not None:
            if moov[1] != 0x14:
                errors.append('moov must start at 0x14')
            if data[moov[1]+4:moov[1]+8] != b'moov':
                errors.append('moov tag is not at its size field')
            moov_rows = _mov_children(data, moov)
            result['moov_start'] = moov[1]
            mvhd = one(moov_rows, b'mvhd')
            if mvhd is not None and mvhd[1] != moov[1]+0x08:
                errors.append('mvhd must start at moov+0x8')
            traks = [row for row in moov_rows if row[0] == b'trak']
            handlers = []
            for trak in traks:
                try:
                    handler, _, _ = _mov_track(data, trak)
                except ValueError as error:
                    errors.append(str(error))
                    continue
                handlers.append((handler, trak[1]))
            if len(handlers) < 2 or handlers[0][0] != b'vide' or handlers[1][0] != b'soun':
                errors.append('moov must order video trak then audio trak')
            if len(handlers) > 3:
                errors.append('moov has more than three trak slots')
            udta = one(moov_rows, b'udta')
            if udta is not None:
                if moov_rows and moov_rows[-1][0] != b'udta':
                    errors.append('udta must be the last moov child')
                udta_rows = _mov_children(data, udta)
                fmt = one(udta_rows, b'\xa9fmt')
                ffmv = one(udta_rows, b'FFMV')
                mvtg = one(udta_rows, b'MVTG')
                order = [row[0] for row in udta_rows]
                if (fmt is not None and ffmv is not None and mvtg is not None
                        and not order.index(b'\xa9fmt') < order.index(b'FFMV')
                        < order.index(b'MVTG')):
                    errors.append('udta must order ©fmt, FFMV, MVTG')
                if ffmv is not None:
                    if (ffmv[2]+20 > ffmv[3]
                            or data[ffmv[2]:ffmv[2]+20] != b'FUJIFILM MOV STREAM '):
                        errors.append('FFMV stream identifier differs')
                    if data[ffmv[1]+0x1c:ffmv[1]+0x22] not in (b'0100\0\0', b'0110\0\0'):
                        errors.append('FFMV EXIF version must be 0100 or 0110')
            result['moov_bytes'] = moov[3]-moov[1]
        if mdat is not None:
            result['mdat_start'] = mdat[1]
    except ValueError as error:
        errors.append(str(error))

    try:
        _, _, avcc, width, height = _mov_video(data)
        result.update(dimensions=(width, height), avcc=avcc)
        if (width, height) not in _MOVIE_DIMENSIONS:
            errors.append('avc1 dimensions are not a supported stock movie size')
        if avcc['profile'] != 100 or avcc['level'] not in (40, 42):
            errors.append('avcC must declare profile 100, level 40 or 42')
        if len(avcc['sps']) != 1 or len(avcc['pps']) != 1:
            errors.append('avcC must contain one SPS and one PPS')
        result['key_frames'] = movie_samples(data)['key_frames']
    except ValueError as error:
        errors.append(str(error))
    return dict(ok=not errors, errors=errors, **result)


def annexb_nals(data):
    """Split Annex B NAL units, excluding start codes and trailing_zero_8bits.

    H.264 byte_stream_nal_unit syntax puts trailing zero bytes outside the
    NAL. The supported Baseline/CAVLC RBSP ends in a stop bit, so its final
    byte is nonzero.
    The exact consumed DMA span remains separately hashed without changes.
    """
    starts = [(match.start(), match.end()) for match in _ANNEXB_START.finditer(data)]
    if not starts or starts[0][0] != 0:
        raise ValueError('AVC input has no initial Annex B start code')
    nals = tuple(data[start:starts[i+1][0] if i+1 < len(starts) else len(data)].rstrip(b'\0')
                 for i, (_, start) in enumerate(starts))
    if any(not nal or nal[0] & 0x80 for nal in nals):
        raise ValueError('AVC input has an empty or forbidden NAL')
    return nals


def movie_nals(path):
    """Independently demux the exact saved MOV; never supplies device input."""
    data = subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-xerror', '-i', str(path),
        '-map', '0:v:0', '-c:v', 'copy', '-bsf:v', 'h264_mp4toannexb', '-f', 'h264', '-'],
        check=True, capture_output=True).stdout
    return annexb_nals(data)


def assert_movie_input(compressed, expected):
    """Every actually latched decoder NAL must occur in the saved MOV."""
    actual = annexb_nals(compressed)
    members = set(expected)
    if not any(nal[0] & 31 in (1, 5) for nal in actual):
        raise AssertionError('Native AVC input has no coded movie picture')
    if any(nal not in members for nal in actual):
        raise DifferentMovieInput('Native AVC input differs from the selected saved movie')
    return dict(bytes=len(compressed), nal_count=len(actual))


def displayed_thumbnail(camera, consumer):
    """Read the proven video rectangle from native main-plane RAM for an oracle."""
    import numpy as np
    from tools.walkthroughs.framing.memory import main_image
    frame = main_image(camera)
    if frame is None or frame.rgb is None or frame.state['source'] != consumer['main']['source']:
        raise RuntimeError('Native movie display allocation changed')
    rectangle = consumer['image_rectangle']
    x, y, width, height = (rectangle[key] for key in ('x', 'y', 'width', 'height'))
    rgb = frame.rgb[y:y+height, x:x+width]
    if rgb.shape[:2] != (height, width):
        raise RuntimeError('Native movie rectangle exceeds the selected main plane')
    return np.asarray(Image.fromarray(rgb).resize((48, 32), Image.Resampling.BOX), dtype=float)


def avc_state(camera):
    """The native H.264 codec's state: frames, output bytes and its register file."""
    import json
    state, = card_json(camera.board.native.device_states('exr2-isp-avc-codec'))
    return state


def avc_register(state, offset):
    """One codec register word (offset from 0xFFF60000) from avc_state()."""
    return state['registers'][offset // 4]


def rec_controller_idle(camera):
    """The native REC controller idles in the REC UI: no pending mode change, no
    REC parameter request, the REC input handler in its idle state and the
    system mode 1. Every address comes from the body's located facts."""
    observation = camera.catalog.data['observation']
    read = camera.board.read_memory
    if hasattr(camera, 'plan'):
        # Located native catalogs (X30, X-E2): probe plan and REC input lifecycle.
        from tools.bringup.ui_readiness import state
        lifecycle = observation['record_input']
        if lifecycle['state_width'] != 2 or not lifecycle['states']:
            raise ValueError('REC idle requires a checked halfword REC-input state binding')
        record_input = int.from_bytes(read(lifecycle['state_address'], 2, 0), 'little')
        return (camera.word(camera.plan['ui_mode']) == camera.catalog.modes['record']
                and not camera.word(camera.plan['pending_ui_mode'])
                and not state(read, camera.plan['ui_readiness'])['pending']
                and record_input in lifecycle['states']
                and camera.word(observation['system_mode']) == 1)
    # X70: its viewer's checked render map and the menu-parity REC idle protocol.
    import json
    from tools import firmware_registry as registry
    from emulator.viewer.x70_110.input_readiness import record_parameters_pending
    entry = camera.catalog.entry
    facts = card_json(registry.path(entry, 'menu_parity').read_bytes())
    if facts.get('firmware_id') != entry['id'] or facts.get('firmware_sha256') != entry['source']['sha256']:
        raise ValueError('Menu parity facts differ from the selected firmware')
    idle = facts['protocol']['record_idle']
    probe = camera.render_probe()
    return (probe['ui_mode'] == camera.catalog.modes['record'] and not probe['ui_pending']
            and not probe['ui_busy']
            and int.from_bytes(read(idle['address'], idle['width'], 0), 'little') == idle['value']
            and camera.word(observation['system_mode']) == idle['system_mode']
            and not record_parameters_pending(camera.board))


def _card_movies(entries):
    for entry in entries:
        if entry['kind'] == 'directory':
            yield from _card_movies(entry['children'])
        elif entry['path'].lower().endswith('.mov'):
            yield entry['path']


def press_movie_button(camera, guide, predicate, description, seconds, *, capture, start):
    with guide.action(capture=capture), camera.movie_record_input():
        if start:
            camera.start_movie_recording(predicate, description, seconds)
        else:
            camera._record_key_contact('movie_record_button')
            camera.wait_until(predicate, description, seconds=seconds)


def card_movie_paths(camera):
    """The MOV files on the drained SD card."""
    from tools.emulator.prepare.card import CardFiles
    card = CardFiles.for_board(camera.board)
    camera.wait_until(lambda: not card.state()['busy'], 'drained SD media')
    return frozenset(_card_movies(card.tree()['entries']))


def saved_movie(camera, existing, frames):
    """A predicate for one new MOV beside ``existing`` whose video track holds
    at least ``frames`` samples on idle media. Its ``saved`` dict receives the
    path, bytes and sample count. Reads the card at most every half second of
    camera time."""
    from tools.emulator.prepare.card import CardFiles
    from emulator.testbed.timing import TICKS_PER_SECOND
    card = CardFiles.for_board(camera.board)
    saved = {}
    next_check = [0]

    def written():
        if camera.board.virtual_ticks < next_check[0] or card.state()['busy']:
            return False
        next_check[0] = camera.board.virtual_ticks + TICKS_PER_SECOND // 2
        tree = card.tree()
        paths = set(_card_movies(tree['entries'])) - existing
        if len(paths) != 1:
            return False
        path, = paths
        raw = card.read(path, revision=tree['revision'])
        try:
            count = len(movie_samples(raw)['sizes'])
        except (ValueError, IndexError, KeyError, struct.error):
            return False
        if count < frames:
            return False
        saved.update(path=path, raw=raw, samples=count)
        return True
    written.saved = saved
    return written


def record_native_movie(camera, guide, *, frames=60, while_recording=None):
    """Start and stop one movie with the body's movie-record button.

    Body-agnostic: recording is observed through the native codec's encoded
    frames, and saving through the card (a new MOV whose video track holds at
    least ``frames`` samples once the media is idle). ``while_recording`` runs
    after ``frames`` frames are encoded, before the stop press. Returns the
    saved path and bytes plus the codec state sampled while recording.
    """
    from .waits import wait_focalized_ui_started
    existing = card_movie_paths(camera)
    wait_focalized_ui_started(camera)
    start = avc_state(camera)
    written = saved_movie(camera, existing, frames)
    saved = written.saved
    # One guide step: stock keeps a REC request pending for the whole recording
    # (X30 category-two bit 9), so the UI reports idle again only once the
    # movie is saved. The step's screenshot is that idle frame; while recording
    # the presented display composition is recorded instead.
    from .display import sample_memory_recording
    with guide.step('Record a movie', 'Press the movie-record button to start, and again to stop'):
        press_movie_button(camera, guide, lambda: avc_state(camera)['frames'] > start['frames'],
                            'native movie encoding starts', 15, capture=False, start=True)
        sample_memory_recording(camera, force=True)
        camera.wait_until(lambda: avc_state(camera)['frames'] - start['frames'] >= frames,
                          f'{frames} encoded movie frames', seconds=30)
        recording = avc_state(camera)
        if while_recording is not None:
            while_recording(recording)
        press_movie_button(camera, guide, written, 'recorded movie saved to the card', 45, capture=True, start=False)
    stopped = avc_state(camera)
    return dict(saved, encoder=recording, encoded_frames=stopped['frames'] - start['frames'],
                encoded_bytes=stopped['output_bytes'] - start['output_bytes'])


def probe_movie(path):
    """ffprobe facts of a saved movie's video stream (codec, size, frame count, rate)."""
    import json
    probe = subprocess.run(['ffprobe', '-v', 'error', '-count_frames', '-select_streams', 'v:0',
        '-show_entries', 'stream=codec_name,width,height,nb_read_frames,r_frame_rate,duration,bit_rate',
        '-of', 'json', str(path)], check=True, capture_output=True, text=True)
    stream, = card_json(probe.stdout)['streams']
    return stream
