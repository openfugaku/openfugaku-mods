"""The code unit that holds X70's stock UI overlay (ov48 code) on each body.

X70 1.10 links that code into main. The other EXR II bodies load it as a
separately registered bank: overlay48 on X-E2, X-E2S, X100T and X-T10,
overlay47 (semaphore 0x47) on X30, and overlay46 on X-T1, whose overlay48
holds image and EXIF code instead.
"""

UNITS = {'xe2-411': 'overlay48', 'xe2s-111': 'overlay48', 'x30-103': 'overlay47',
         'x100t-111': 'overlay48', 'xt1-552': 'overlay46', 'xt10-131': 'overlay48'}


def unit(firmware_id):
    """The UI overlay unit of a checked body; refuse a body without one."""
    try:
        return UNITS[firmware_id]
    except KeyError:
        raise ValueError(f'{firmware_id}: no checked stock UI overlay unit') from None
