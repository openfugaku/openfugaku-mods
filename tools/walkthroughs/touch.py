"""Native touch event helpers shared by mod walkthroughs."""

TICKS_PER_SECOND = 12_000_000


def touch_down(camera, point):
    camera.touch_screen('start', *point)


def touch_move(camera, point):
    camera.touch_screen('move', *point)


def touch_up(camera, point):
    camera.touch_screen('end', *point)


def touch_wait(camera, seconds):
    target = camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
    camera.wait_until(
        lambda: camera.board.virtual_ticks >= target,
        'the touch gesture pacing',
        seconds=seconds + 2,
        until_tick=target,
    )


def touch_drag(camera, start, points, *, interval):
    touch_down(camera, start)
    touch_wait(camera, interval)
    for point in points:
        touch_move(camera, point)
        touch_wait(camera, interval)
