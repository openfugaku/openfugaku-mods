"""Focalized UI session counters, for guides that wait on a presented frame."""

SESSION_COUNTERS = (
    'FM_FocalHost_inputOverflowCount',
    'requested',
    'last_input',
    'laid_out',
    'presented',
)
UINT_MASK = 0xffffffff


def _session_counter_addresses(camera):
    addresses = getattr(camera, '_focalized_ui_session_counter_addresses', None)
    if addresses is None:
        from elftools.elf.elffile import ELFFile

        with (camera.inventory.build / 'mods.elf').open('rb') as stream:
            table = ELFFile(stream).get_section_by_name('.symtab')
            if table is None:
                raise ValueError('Focalized UI build has no ELF symbol table')
            addresses = {
                symbol.name: symbol['st_value']
                for symbol in table.iter_symbols()
                if symbol.name in ('FM_FocalHost_inputOverflowCount', 'FM_FocalHostStatus')
            }
        from tools.focalized_ui.host_status import host_status_addresses
        addresses.update(host_status_addresses(addresses))
        missing = set(SESSION_COUNTERS) - addresses.keys()
        if missing:
            raise ValueError('Focalized UI build lacks session counters: '
                             + ', '.join(sorted(missing)))
        camera._focalized_ui_session_counter_addresses = addresses
    return addresses


def session_counter_snapshot(camera):
    addresses = _session_counter_addresses(camera)
    counters = {
        name: camera.word(addresses[name]) for name in SESSION_COUNTERS
    }
    counters['displayed_frames'] = camera.focalized_ui_display.frame_count(camera.board)
    return counters


def counter_delta(before, after):
    return (after - before) & UINT_MASK


def input_presented(camera, before):
    """GL took an input after ``before`` and presented the frame showing it."""
    counters = session_counter_snapshot(camera)
    command = counters['last_input']
    advanced = counter_delta(before['last_input'], command)
    shown = counter_delta(command, counters['presented'])
    return 0 < advanced < 0x80000000 and shown < 0x80000000
