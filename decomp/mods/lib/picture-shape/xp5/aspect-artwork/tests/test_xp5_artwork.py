"""Host-only round trip for the original X-E5 ratio and size artwork."""

from decomp.mods.lib.picture_shape.xp5.aspect_artwork.xp5_artwork import pictures
from tools.gvff import GVFF


def test_pictures_round_trip():
    entries = pictures()
    expected = [
        (f'fn_aspect_ratio_{ratio}', 36, 36)
        for ratio in ('65_24', '7_6')
    ]
    expected += [
        (f'{surface}_image_size_{letter}_{ratio}', width, height)
        for surface, width, height in (('fn', 72, 36), ('q', 80, 48), ('row', 150, 42))
        for letter in 'lms'
        for ratio in ('65_24', '7_6')
    ]
    assert [entry[:3] for entry in entries] == expected

    for name, width, height, blob in entries:
        vector = GVFF.parse(blob)
        assert vector.size == (width, height), name
        assert vector.serialize() == blob, name
        print(f'{name}: {len(blob)} bytes')
    for first, second in zip(entries[::2], entries[1::2], strict=True):
        assert first[3] != second[3], first[0]
    print(f'Total: {sum(len(entry[3]) for entry in entries)} bytes')
