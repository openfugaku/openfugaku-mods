"""External scene loading shared by X70 walkthroughs, tests and benchmarks."""
from hashlib import sha256
from pathlib import Path
from io import BytesIO
import struct

from PIL import Image


def load_scene(board, asset):
    """Publish the original RAF to the sensor, or an explicitly selected RGB image."""
    asset = Path(asset)
    if asset.suffix.lower() == '.raf':
        from fujimod.scenes import default_scene_raf
        if asset.name == 'default-scene.raf':
            asset = default_scene_raf()
        selection = board.set_scene_raf(asset.read_bytes())
    else:
        with Image.open(asset) as image:
            rgb = image.convert('RGB')
            selection = board.set_scene_rgb(rgb.width, rgb.height, rgb.tobytes())
    return asset, selection


_digests = {}


def asset_digest(asset):
    """SHA-256 of a scene asset, computed once per file state in this process."""
    asset = Path(asset).resolve()
    stat = asset.stat()
    key = (str(asset), stat.st_size, stat.st_mtime_ns, stat.st_ino)
    if key not in _digests:
        _digests[key] = sha256(asset.read_bytes()).hexdigest()
    return _digests[key]


def reference_image(asset):
    """Read the RAF's embedded camera JPEG for image-content assertions."""
    asset = Path(asset)
    if asset.suffix.lower() == '.raf':
        data = asset.read_bytes()
        if data[:16] != b'FUJIFILMCCD-RAW ':
            raise ValueError('Invalid RAF header')
        offset, size = struct.unpack_from('>II', data, 84)
        if offset < 148 or offset + size > len(data):
            raise ValueError('Invalid RAF embedded JPEG extent')
        asset = BytesIO(data[offset:offset + size])
    with Image.open(asset) as image:
        return image.convert('RGB')
