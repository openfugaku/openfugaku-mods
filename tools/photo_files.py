"""Read and validate saved camera photos without changing modeled card state."""
import io
import json
import re
import struct

from tools.emulator.prepare.card import InvalidFile


def exif_previews(payload):
    """Locate TIFF IFD1 JPEG thumbnails inside a validated JPEG's APP1 data.

    Keep their exact byte ranges. A matching image elsewhere in a
    file is not an EXIF preview and cannot establish playback provenance.
    """
    import struct
    result = []
    at = 2
    while at + 4 <= len(payload) and payload[at] == 0xff:
        marker = payload[at + 1]
        if marker in (0xda, 0xd9):
            break
        size = int.from_bytes(payload[at + 2:at + 4], 'big')
        end = at + 2 + size
        if size < 2 or end > len(payload):
            break
        if marker == 0xe1 and payload[at + 4:at + 10] == b'Exif\0\0':
            base = at + 10
            tiff = payload[base:end]
            endian = {b'II': '<', b'MM': '>'}.get(tiff[:2])
            def u16(offset):
                return struct.unpack_from(endian + 'H', tiff, offset)[0]
            def u32(offset):
                return struct.unpack_from(endian + 'I', tiff, offset)[0]
            try:
                if endian is not None and u16(2) == 42:
                    first = u32(4)
                    second = u32(first + 2 + u16(first) * 12)
                    fields = {}
                    if second:
                        for index in range(u16(second)):
                            row = second + 2 + index * 12
                            if u16(row + 2) == 4 and u32(row + 4) == 1:
                                fields[u16(row)] = u32(row + 8)
                    offset, length = fields.get(0x201, 0), fields.get(0x202, 0)
                    thumbnail = tiff[offset:offset + length]
                    if (offset > 0 and length > 4 and len(thumbnail) == length
                            and thumbnail.startswith(b'\xff\xd8') and thumbnail.endswith(b'\xff\xd9')):
                        result.append(dict(kind='exif-thumbnail', offset=base + offset,
                            bytes=length))
            except struct.error:
                pass  # A malformed optional thumbnail cannot prove playback.
        at = end
    return result


def camera_files(card, *, include_paired_raw=False):
    """Read existing short-directory entries; never invent a filename."""
    from fujimod._native.emulator import NativeError
    try:
        tree = json.loads(card.tree())
    except NativeError as error:
        raise InvalidFile(str(error)) from error
    dcim = [entry for entry in tree if entry['path'] == '/DCIM' and entry['kind'] == 'directory']
    if not dcim:
        return []
    folders = [entry for entry in dcim[0]['children'] if entry['kind'] == 'directory'
               and re.fullmatch(r'[1-9][0-9]{2}[A-Z0-9_]{5}', entry['name'])]
    if len(folders) > 32:
        raise InvalidFile('Camera directory listing exceeds 32-folder bound')
    result = [dict(path='C:'+entry['path'], bytes=entry['bytes']) for folder in folders
              for entry in folder['children'] if entry['kind'] == 'file'
              and re.fullmatch(r'(?:DSCF|_DSF)[0-9]{4}\.(?:JPG|RAF)',entry['name'])]
    # Stills at COLOR SPACE Adobe RGB are named _DSF (X70 1.10, color-chrome/stock_adobe).
    # RAW+JPEG is one exposure; its JPEG is the primary playback file. RAW-only
    # exposures use the RAF's real embedded preview for decoder provenance.
    if not include_paired_raw:
        jpegs = {entry['path'][:-4] for entry in result if entry['path'].endswith('.JPG')}
        result = [entry for entry in result if entry['path'].endswith('.JPG')
                  or entry['path'][:-4] not in jpegs]
    if len(result) > 1024:
        raise InvalidFile('Camera file listing exceeds 1024-file bound')
    return sorted(result, key=lambda entry: entry['path'])


def photo_bytes(card, path, *, max_bytes=96 * 1024 * 1024):
    """Validate existing media bytes, without invoking any guest filesystem API."""
    from fujimod._native.emulator import NativeError
    try:
        payload = card.read(path, max_bytes=max_bytes)
    except NativeError as error:
        raise InvalidFile(str(error)) from error
    return payload, photo_metadata(payload, path)


def photo_metadata(payload, path):
    """Validate host-supplied file bytes; no card model or guest state access."""
    if payload.startswith(b'FUJIFILMCCD-RAW '):
        return raf_photo_metadata(payload, path)
    image, metadata = decode_jpeg(payload, path)
    image.close()
    return metadata


def decode_jpeg(payload, path):
    """Validate one complete JPEG and return its loaded image and metadata."""
    if not payload.startswith(b'\xff\xd8') or not payload.endswith(b'\xff\xd9'):
        raise InvalidFile('Media file lacks complete JPEG SOI/EOI markers')
    from PIL import Image
    image = None
    try:
        image = Image.open(io.BytesIO(payload))
        if image.format != 'JPEG':
            raise InvalidFile('Media file is not a JPEG')
        image.load()
        width, height = image.size
    except InvalidFile:
        if image is not None:
            image.close()
        raise
    except (OSError, ValueError) as error:
        if image is not None:
            image.close()
        raise InvalidFile('Media JPEG cannot be decoded') from error
    return image, dict(path=path, bytes=len(payload), jpeg_bytes=len(payload),
                       width=width, height=height, jpeg_width=width, jpeg_height=height,
                       previews=exif_previews(payload))


def raf_photo_metadata(payload, path):
    """Validate a complete RAF and retain the embedded JPEG's dimensions."""
    if len(payload) < 108:
        raise InvalidFile('RAF header is incomplete')
    preview, preview_size, tags, tags_size, raw, raw_size = struct.unpack_from('>6I', payload, 84)
    if not (108 <= preview < preview + preview_size <= tags < tags + tags_size <= raw
            and raw + raw_size == len(payload) and raw_size > 0):
        raise InvalidFile('RAF sections are incomplete or overlap')
    image = payload[preview:preview + preview_size]
    metadata = photo_metadata(image, path)
    # Native PLAY reports the RAF's active sensor dimensions. Its decoder
    # consumes the embedded JPEG, whose independent dimensions/hash stay below.
    cursor = tags + 4
    if tags_size < 4:
        raise InvalidFile('RAF tag count is incomplete')
    count, = struct.unpack_from('>I', payload, tags)
    active = None
    for _ in range(count):
        if cursor + 4 > tags + tags_size:
            raise InvalidFile('RAF tag header is incomplete')
        tag, length = struct.unpack_from('>2H', payload, cursor)
        cursor += 4
        if cursor + length > tags + tags_size:
            raise InvalidFile('RAF tag value is incomplete')
        if tag == 0x111 and length == 4:
            active = struct.unpack_from('>2H', payload, cursor)[::-1]
        cursor += length
    if cursor != tags + tags_size or active is None or not all(active):
        raise InvalidFile('RAF active dimensions are missing or malformed')
    metadata['previews'] = [dict(kind='raf-preview', offset=preview, bytes=preview_size,
        width=metadata['jpeg_width'], height=metadata['jpeg_height'])]
    metadata.update(bytes=len(payload), width=active[0], height=active[1],
                    jpeg_bytes=preview_size, jpeg_width=metadata['jpeg_width'],
                    jpeg_height=metadata['jpeg_height'])
    return metadata


def photo_sources(photo):
    """JPEG payload sizes and dimensions a playback decoder can consume."""
    result = [dict(kind='primary', primary=True, bytes=photo['jpeg_bytes'],
                   width=photo['jpeg_width'], height=photo['jpeg_height'])]
    result.extend(dict(kind=preview['kind'], primary=False, bytes=preview['bytes'],
                       width=preview.get('width'), height=preview.get('height'))
                  for preview in photo.get('previews', ()))
    return result


READ_ONLY = 0x01


def read_only_photos(card):
    """Paths ('C:/DCIM/...') of camera files whose FAT short entry is read-only.

    Reads the medium's directory sectors (FAT32 geometry from the card model);
    the native tree lists names and sizes but not attributes."""
    geometry = json.loads(card.geometry())
    def sector(number):
        return bytes(card.sector(number))
    def chain(cluster):
        while 2 <= cluster < 0x0ffffff8:
            yield cluster
            offset = cluster * 4
            entry = sector(geometry['fat_start'] + offset // 512)
            cluster = struct.unpack_from('<I', entry, offset % 512)[0] & 0x0fffffff
    def entries(cluster):
        for number in chain(cluster):
            first = geometry['data_start'] + (number - 2) * geometry['sectors_per_cluster']
            for index in range(geometry['sectors_per_cluster']):
                data = sector(first + index)
                for at in range(0, 512, 32):
                    row = data[at:at + 32]
                    if row[0] == 0:
                        return
                    if row[0] == 0xe5 or row[11] == 0x0f or row[11] & 0x08:
                        continue
                    name = row[:8].decode('ascii').rstrip()
                    extension = row[8:11].decode('ascii').rstrip()
                    child = struct.unpack_from('<H', row, 20)[0] << 16 | struct.unpack_from('<H', row, 26)[0]
                    yield (name + '.' + extension if extension else name), row[11], child
    result = set()
    for name, attributes, cluster in entries(geometry['root_cluster']):
        if name != 'DCIM' or not attributes & 0x10:
            continue
        for folder, folder_attributes, folder_cluster in entries(cluster):
            if folder in ('.', '..') or not folder_attributes & 0x10:
                continue
            for file, file_attributes, _ in entries(folder_cluster):
                if not file_attributes & 0x10 and file_attributes & READ_ONLY:
                    result.add(f'C:/DCIM/{folder}/{file}')
    return result
