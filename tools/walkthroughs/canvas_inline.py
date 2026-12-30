"""Passive accepted-input observation for manifest-declared inline choices."""

def callback(camera, cpu, rows):
    from fujimod.emulator import registers
    if not camera.guide._recording or not camera._input_scope or camera.input_index is None:
        return
    edge = camera.guide.report['inputs'][camera.input_index]
    if edge['name'] not in ('selector.left', 'selector.right') or edge['fixture'] or not edge['pressed']:
        return
    canvas = camera.inventory.canvas
    host = camera.word(canvas['live_host'])
    screen = camera.word(canvas['live_screen'])
    if not host or not screen:
        return
    id = camera.word(screen+canvas['id'])
    for row in rows:
        if (row['host'] == host and row['screen'] == id
                and row['row'] == cpu.reg_read(registers.R0)
                and cpu.reg_read(registers.R1) == {'selector.left':4, 'selector.right':5}[edge['name']]):
            camera._inline_candidates.setdefault(row['owner'],
                (row, camera.word(row['value_address']), camera.board.instructions))


def finish_input(camera):
    for row, before, instructions in camera._inline_candidates.values():
        value = camera.word(row['value_address'])
        if value == before:
            continue
        if value not in row['accepted_values']:
            raise RuntimeError('Accepted inline choice is outside its compiled inventory')
        camera._option_candidates.append(dict(item=row['identity'],
            option=row['accepted_values'].index(value), input_index=camera.input_index,
            instructions=instructions, fixture_count=len(camera.guide.report['fixtures']),
            native_callback=row['callback'], native_value_address=row['value_address'],
            native_value=value, canvas_host=row['host'], canvas_screen=row['screen'], canvas_row=row['row']))


def screens(camera, host, id):
    result = []
    for row in getattr(camera.inventory, 'inline_choices', {}).values():
        if row['host'] == host and row['screen'] == id:
            value = camera.word(row['value_address'])
            # Fine adjustment has an explicit unset source; it is not a choice.
            if value in row['accepted_values']:
                result.append(('inline', row['identity'], row['accepted_values'].index(value)))
    return result
