"""Native inputs and published values of the recipe adjustment column."""


def observation(camera):
    state = camera.focalized_ui_menu.observed(camera.board)
    return state if state is not None and state.recipe_count else None


def value_at(camera, index):
    state = observation(camera)
    return state.recipe_rows[index].current if state is not None else None


def focus_row(camera, index):
    state = observation(camera)
    assert state is not None
    current = state.recipe_focused
    direction = 1 if index > current else -1
    while current != index:
        current += direction
        camera.press_and_wait('down' if direction > 0 else 'up',
                              lambda: (shown := observation(camera)) is not None
                              and shown.recipe_focused == current,
                              f'focus adjustment row {current}')


def choose(camera, index, value, *, dial=False):
    current = value_at(camera, index)
    while current != value:
        step = 1 if current < value else -1
        current += step
        def selected():
            return value_at(camera, index) == current
        if dial:
            camera.turn_control('command_control', step, result=selected)
        else:
            camera.press_and_wait('right' if step > 0 else 'left', selected,
                                  f'row {index} changes to choice {current}')


def exercise_rows(camera, guide, rows):
    """Reach every step first with the pad and then by turning the rear dial."""
    for index, label, count in rows:
        focus_row(camera, index)
        state = observation(camera)
        assert state.recipe_rows[index].count == count, (label, state.recipe_rows[index].count)
        with guide.step(f'{label} through all {count} values'):
            choose(camera, index, 0)
            choose(camera, index, count - 1)
            choose(camera, index, 0, dial=True)
            assert value_at(camera, index) == 0
            if label == 'Grain roughness':
                # The size is carried while grain is enabled.
                choose(camera, index, 1)


# X70 shooting settings in the product's image-quality order. Custom IDs are
# the carried fields in custom_settings.generated.h.
ROWS = (
    ('Film simulation', -1), ('Grain roughness', 0), ('Grain size', 1),
    ('Color Chrome Effect', 2), ('Color Chrome FX Blue', 3), ('White balance', -1),
    ('White balance red', -1), ('White balance blue', -1), ('Dynamic range', -1),
    ('D Range Priority', 10), ('Highlight', -1), ('Shadow', -1), ('Color', -1),
    ('Sharpness', -1), ('High ISO NR', -1), ('Clarity', 6), ('Halation strength', 4),
    ('Halation color', 5), ('Light leaks', 7), ('Light leaks color', 8),
    ('Light leaks expired', 9), ('Film borders', 11), ('Film borders style', 12),
    ('Negative', 13), ('Date stamp', 14), ('Date stamp style', 15),
    ('Date stamp format', 16), ('Date stamp corner', 17),
)
CHOICE_COUNTS = (11, 3, 2, 3, 3, 10, 19, 19, 4, 4, 5, 5, 5, 5, 5, 11,
                 5, 3, 3, 3, 2, 2, 5, 2, 2, 3, 4, 2)
SCALES = {6, 7, 10, 11, 12, 13, 14, 15}
GROUP_MEMBERS = {2, 6, 7, 11, 17, 19, 20, 22, 25, 26, 27}
CONTROLLED = {name: 'from_custom_setting' for name in ('film_borders', 'negative', 'date_stamp')}


def complete_rows(camera, start, end):
    state = observation(camera)
    assert state is not None and state.recipe_count == len(ROWS)
    for index, (label, custom) in enumerate(ROWS):
        row = state.recipe_rows[index]
        assert (row.custom, bool(row.scale)) == (custom, index in SCALES), (label, row.custom, row.scale)
        assert bool(row.continues) == (index in GROUP_MEMBERS), label
        assert row.count == CHOICE_COUNTS[index], (label, row.count)
        if start <= index < end:
            yield index, label, CHOICE_COUNTS[index]
