"""X-T20 2.11: a DESQUEEZE JPEG still keeps its width and loses height, with both Exif dimensions
and the stock-sized playback preview following; OFF saves stock's dimensions."""
from io import BytesIO

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.framing.outcomes import DESQUEEZES, apply_menu_choice

FACTOR = 4   # 1.60x


def preview_jpeg(data):
    """The FPXR stream playback decodes before the photo."""
    position, stream = 2, bytearray()
    while data[position] == 0xff and data[position + 1] != 0xda:
        length = int.from_bytes(data[position + 2:position + 4], 'big')
        payload = data[position + 4:position + 2 + length]
        if data[position + 1] == 0xe2 and payload[:7] == b'FPXR\0\0\x02' and payload[7:9] == b'\0\x02':
            assert int.from_bytes(payload[9:13], 'big') == len(stream)
            stream += payload[13:]
        position += 2 + length
    start = stream.find(b'\xff\xd8')
    return bytes(stream[start:stream.find(b'\xff\xd9', start) + 2])


@needs_built('lib-picture-shape/xpp/stretched-still')
@walkthrough('DESQUEEZE JPEG on the X-T20', role='test')
def xt20_desqueeze_jpeg(camera, guide):
    apply_menu_choice(camera, guide, 'shape_desqueeze_item', FACTOR, DESQUEEZES[FACTOR])
    for index, label, size in ((1, 'OFF', (6000, 4000)), (0, 'ON', (6000, 2504))):
        apply_menu_choice(camera, guide, 'shape_jpeg_item', index, label)
        camera.return_to_shooting()
        data = camera.card_file(camera.take_photo()['path'])
        with Image.open(BytesIO(data)) as image:
            assert image.size == size, (label, image.size)
            exif = image.getexif().get_ifd(0x8769)
            assert (exif[0xa002], exif[0xa003]) == size
        with Image.open(BytesIO(preview_jpeg(data))) as preview:
            assert preview.size == (320, 240)
