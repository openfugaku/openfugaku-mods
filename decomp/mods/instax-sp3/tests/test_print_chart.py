"""The chart's own reading finds a correct print right and each kind of wrong print wrong."""
from importlib import import_module
import io

from PIL import Image

chart = import_module('decomp.mods.instax-sp3.tests.print_chart')


def square(image):
    side = min(image.size)
    left, top = (image.width - side) // 2, (image.height - side) // 2
    return image.crop((left, top, left + side, top + side)).resize((800, 800), Image.LANCZOS)


def test_reads_a_correct_and_each_wrong_print():
    photo = Image.open(io.BytesIO(chart.jpeg(chart.chart(1632, 1088))))
    good = square(photo)
    assert chart.problems(good) == []
    red, green, blue = good.split()
    wrong = dict(
        upside_down=good.transpose(Image.FLIP_TOP_BOTTOM), mirrored=good.transpose(Image.FLIP_LEFT_RIGHT),
        turned=good.transpose(Image.ROTATE_90), blue_first=Image.merge('RGB', (blue, green, red)),
        shifted=photo.crop((0, 0, 1088, 1088)).resize((800, 800)),
        wide=photo.resize((800, 800)))
    for name, image in wrong.items():
        assert chart.problems(image), name


def test_borrowed_exif_is_stored_upright():
    turned = Image.new('RGB', (8, 8))
    exif = turned.getexif()
    exif[0x010f], exif[0x0112] = 'MAKER', 6
    data = io.BytesIO()
    turned.save(data, 'JPEG', exif=exif.tobytes())
    file = chart.jpeg(chart.chart(96, 64), data.getvalue())
    made = Image.open(io.BytesIO(file))
    assert made.getexif()[0x0112] == 1 and made.getexif()[0x010f] == 'MAKER'
    assert file[2:4] == b'\xff\xe1' and file[6:10] == b'Exif'     # as a camera photo: Exif first, no JFIF header
