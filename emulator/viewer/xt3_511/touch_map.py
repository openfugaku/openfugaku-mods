"""X-T3 touch panel geometry: the touch chip reports Focal screen pixels, so the raw coordinates equal them.

Stock's touch task and dispatcher apply no scaling; the geometry is
`inputs.touch` in the body's walkthrough.json."""


def panel_point(touch, x, y):
    """Raw panel coordinates of screen pixel `x`, `y`: the pixel itself."""
    width, height = touch['screen']
    if touch['mapping'] != 'pixels':
        raise ValueError(f"Unknown touch mapping {touch['mapping']}")
    if type(x) is not int or type(y) is not int or not 0 <= x < width or not 0 <= y < height:
        raise ValueError(f'Touch point {x!r}, {y!r} is outside the {width}x{height} screen')
    return (x, y)
