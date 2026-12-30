"""What stock counts as the photographer's activity while the Focal menu is up on an
X-Processor Pro or X-Processor 4 body.

The menu keeps keys and touches from stock and draws through posts to stock's own UI task.
Stock must count the first two and not the third: its two timers, AUTO POWER OFF and the
one that dims the screen, restart for a key and a touch, and run out over the shooting
screen or an open menu that nobody touches."""

DRAG = [(360, y) for y in range(380, 240, -20)]
UNTOUCHED_SECONDS = 3


def check(camera, guide, *, restarts, open_menu, press, clock_hz):
    """From the shooting screen; leaves the menu open. `restarts` names the stock routines
    that restart AUTO POWER OFF and the dimming timer; `open_menu` opens the menu; `press`
    presses one menu key by its name (UP, DOWN); `clock_hz` is the rate of the camera's own
    clock in the board's ticks."""
    seen = {}
    guide.report['activity'] = seen

    def wait(seconds):
        end = camera.board.virtual_ticks + round(seconds * clock_hz)
        camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'the time to pass',
                          instruction_limit=20_000_000_000)

    def drag():
        camera.touch_screen('start', *DRAG[0])
        for point in DRAG[1:]:
            wait(1 / 60)
            camera.touch_screen('move', *point)
        wait(1 / 60)
        camera.touch_screen('end', *DRAG[-1])
        wait(0.1)

    def counted(name, act):
        with camera.count_entries(restarts) as calls:
            act()
        seen[name] = dict(calls)
        return calls.values()

    def untouched(name):
        wait(1)
        with guide.step(f'{name}: AUTO POWER OFF and the dimming timer run'):
            assert not any(counted(name, lambda: wait(UNTOUCHED_SECONDS))), seen

    untouched('Shooting screen left alone')
    open_menu()
    untouched('Menu left alone')
    for key in ('DOWN', 'UP'):
        with guide.step(f'{key} restarts both'):
            assert all(counted(key, lambda: press(key))), seen
    wait(1)
    with guide.step('A touch drag restarts both'):
        assert all(counted('drag', drag)), seen
    untouched('Menu left alone again')
