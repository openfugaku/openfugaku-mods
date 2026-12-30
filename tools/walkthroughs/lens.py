"""The lensless still-capture fixture for guides that photograph."""
from tools.walkthroughs.applicability import has_capability


def declare_lens(camera):
    """Declare the lensless sensor fixture on a body that needs one.

    A body with an interchangeable lens drops the shutter half-press and every
    exposure without a lens mounted (stock's SHOOT WITHOUT LENS), so a guide
    that photographs declares the fixture before its first shot. A body with a
    fixed lens needs none. It is declared once per guide run: the camera object
    and its board are reused across guides, each starting from a restored state
    without it.
    """
    if getattr(camera.guide, '_lens_declared', False):
        return
    if has_capability(camera, 'interchangeable_lens'):
        camera.prepare_still_capture()
        camera.guide._lens_declared = True


def take_photo(camera, **options):
    """`camera.take_photo`, after declaring the lensless sensor fixture."""
    declare_lens(camera)
    return camera.take_photo(**options)
