"""Passive publication arguments and owned state; no guest writes or calls."""
from contextlib import contextmanager
from elftools.elf.elffile import ELFFile
from fujimod.emulator import registers
from emulator.viewer.probe_table import ProbeTable
from tools.walkthroughs.stock_settings import offset
from tools.walkthroughs.target import stock_setting_ids


@contextmanager
def film_publications(camera,guide):
    with (camera.inventory.build/'mods.elf').open('rb') as stream:
        symbols={symbol.name:symbol['st_value']
                 for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}
    names=('film_movie_publish_record_mode','film_movie_select_backup',
           'film_movie_publish_stills_fsim','film_movie_publish_fsim',
           'film_movie_restore_snapshot')
    points={name:symbols[name] for name in names}
    # Stock functions at the body's own addresses.
    points.update({name:camera.symbols[name] for name in (
        'ui_input_set_fsim','ui_input_swap_state','ui_input_set_record_mode',
        'ui_copy_input_snapshot','ui_setting_set_current_profile_value_forward')
        if name in camera.symbols})
    film_offset=offset(camera,'fsim')
    film_setting=stock_setting_ids(camera.catalog.firmware_id)['UI_SETP_FILM_SIM']
    rows=guide.report.setdefault('film_publications',[])
    previous=set(camera._probes)
    if not hasattr(camera,'_observation_probes'):camera._observation_probes=ProbeTable()
    callbacks=[]
    for name,address in points.items():
        def observe(cpu,name=name):
            r0=cpu.reg_read(registers.R0)
            if name=='ui_setting_set_current_profile_value_forward' and r0!=film_setting:return
            if len(rows)>=128:
                guide.report['film_publications_overflow']=guide.report.get('film_publications_overflow',0)+1
                return
            base=camera.symbols['ui_input_settings']
            rows.append(dict(event=name,r0=r0,r1=cpu.reg_read(registers.R1),
                caller=hex(cpu.reg_read(registers.LR)),mode=camera.word(base),
                film=camera.word(base+film_offset),saved=camera.word(symbols['stills_film'])))
        camera._probes.setdefault(address,[])
        camera._observation_probes.setdefault(address,[]).append(observe)
        callbacks.append((address,observe))
    for core in (0,1):camera.board.native.instruction_points(core,sorted(camera._probes))
    try:
        yield
    finally:
        from tools.raw_exposure.remote import deliver_instruction_event
        deliver_instruction_event(camera.board)
        for address,callback in callbacks:
            camera._observation_probes[address].remove(callback)
            if not camera._observation_probes[address]:del camera._observation_probes[address]
            if address not in previous and not camera._probes[address]:del camera._probes[address]
        for core in (0,1):camera.board.native.instruction_points(core,sorted(camera._probes))
