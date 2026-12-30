"""Native setup shared by stock still-photo workflows."""


def prepare(camera, guide):
    with guide.step('Switch to stills'):
        camera.prepare_still_capture()
    camera.start_scene()
    with guide.step('Set manual focus'):
        camera.set_focus_mode('mf')


def picture_playback(camera, guide):
    """One still from the shutter, then the same file in playback: the release smoke's photo
    check (`fujimod/photo/picture_playback`, or the replacement a body declares in
    tools/walkthroughs/release-smoke.json)."""
    from tools.walkthroughs.photos import saved_photos
    prepare(camera, guide)
    with guide.step('Record a picture'):
        photo = camera.take_photo()
        assert photo['width'] > 0 and photo['height'] > 0, photo
        saved = saved_photos(camera.board, strict=True)
        assert saved[photo['path']]['dimensions'] == (photo['width'], photo['height'])
    with guide.step('Review the picture in playback'):
        shown = camera.enter_playback(photo)
        assert shown['path'].upper() == photo['path'].upper()
        assert tuple(shown['dimensions']) == (photo['width'], photo['height'])
