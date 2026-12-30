"""Geometry of the stock movie prompt canvas over completed scaler pixels."""


def canvas_receipt(scaled, pixels, dimensions):
    """Describe the stock preview canvas allocation and image rectangle.

    playback_prepare_display_strip_frames (0x1d2db1c) places 5%-height
    square tiles 2.5% inside the sides, symmetrically around the center.
    playback_sub_blend_tiles blends their black YYCbCr at opacity 64/128.
    The checked LCD prompt clears the scaler's three rounded bottom rows.
    """
    g = scaled['geometry']
    if (tuple(dimensions) != (1920, 1080)
            or (g['width'], g['height'], g['pitch'], g['mode']) != (720, 408, 1440, 1)
            or len(pixels) != 720*408*2):
        return None
    width, height = 720, 480
    image_height = width*dimensions[1]//dimensions[0]
    top = (height-image_height)//2
    return dict(source=(g['destination'] & 0x3fffffff)-top*g['pitch'],
        destination=g['destination'], width=width, height=height, pitch=g['pitch'],
        image_rectangle=dict(x=0, y=top, width=width, height=image_height),
        observed_tick=scaled['started_tick'],
        operation='stock movie preview filmstrip and black canvas')
