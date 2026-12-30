"""X70 session input identities and connection policy over FujiMod remote."""
import types
import weakref

from fujimod.remote import Camera, facts_from_selection
from fujimod.emulator.catalog import resolve_firmware


def facts():
    value=facts_from_selection(resolve_firmware('x70-110'))
    value['input_tasks']=dict(headers=[0xfff00364,0xfff003e8],entries=[0x943a90,0xf87a9c,0x19d77d4],
        address_mask=0x3fffffff,address_limit=0x20000000,max_count=128,stride=0x38,
        descriptor_offset=8,entry_offset=8,descriptor_size=0x28,state_offset=12,receive_state=0x12,busy=[dict(mode=4,address=0xcbcad0,width=8)])
    # MOVIEREC, MOVIEREC_EVF_H and MOVIEREC_STILL own the native movie
    # stop button while C_REC's parameter eligibility remains active.
    value['parameter_independent_inputs']=[dict(control='movie_record_button',conditions=[
        dict(address=0xcbd3e0,width=4,values=[3]),
        dict(address=0xca84e4,width=4,values=[1]),
        dict(address=0xc91c68,width=4,values=[0]),
        dict(address=0x18d10c8,width=2,values=[0xb8,0xb9,0xba])])]
    return value


def configure_board(io,board):
    value=facts();configure_positions(io,value)
    io.remote_ticks_per_second=12_000_000
    io.remote=board_remote(board,value)


def board_remote(board,value,*,observer=None):
    """Attach the remote to a board, connecting its checked contact panel first.

    observer, when given, runs before every remote wait (Camera.from_board)."""
    connect_controls(board)
    if isinstance(observer, types.MethodType):
        # gc cannot see the native remote's references, so an owner that keeps
        # this remote and is held by its observer would keep the board forever.
        method = weakref.WeakMethod(observer)
        observer = lambda: method()()
    return Camera.from_board(board.native,value,quantum=board.quantum,window_instructions=100_000,
        scanout_node='scanout',frame_counter_kind='display-timing',frame_counter_pointer='/0/banks/1/frames',
        observer=observer)


def control_for_key(value,key):
    """The physical control (or pad direction) that presses stock key ``key``."""
    for identifier,item in value['physical_controls']['controls'].items():
        behavior=item.get('behavior') or {}
        if behavior.get('kind')=='pad':
            for direction,binding in behavior['directions'].items():
                if binding and binding.get('name')==key:
                    return identifier+'.'+direction
        if (behavior.get('press') or {}).get('name')==key:
            return identifier+'.press' if behavior.get('kind')=='pad' else identifier
    raise ValueError('No physical control presses '+key)


def deliver_instruction_event(board):
    """Pass an instruction point the remote stopped at to the passive observer.

    Remote waits run outside RuntimeBoard.run, which otherwise delivers them.
    Returns the empty read set, so it can be a remote's wait observer."""
    event=board.native.instruction_event()
    if event is not None:
        core,pc=event
        if board.instruction_observer is None:
            raise RuntimeError('Instruction points require a host observer')
        board.instruction_observer(board.cpus[core],core,pc)
        board.native.instruction_resume(core,pc)
    return dict(stores=[],devices=[])


def compiled_controls(board, *, firmware_id=None):
    """FujiMod's catalog panel and confirmation for this board, before installation.

    A board opened from catalog inputs carries no firmware id; its caller names it."""
    import json
    from fujimod.emulator.controls import compile_controls
    from tools import firmware_registry as registry
    from tools.bringup.reference_inputs import calibration_image, control_selection
    native=board.native
    firmware_id=firmware_id or getattr(board,'firmware_id',None) or board.profile.firmware_id
    entry=registry.load(firmware_id)
    profile=getattr(board,'profile',None)
    resolved=getattr(profile,'resolved',None)
    selection=None if resolved is None else resolved.get('reference')
    selection=control_selection(entry,selection)
    nand=getattr(board,'nand',None)
    calibration=calibration_image(entry,read_nand=None if nand is None else nand.medium().read)
    return compile_controls(selection,json.loads(native.input_graph()),calibration)


def install_controls(board,controls,*,initial_positions=None):
    """Install FujiMod's compiled panel and confirmation on an unconnected board."""
    import json
    native=board.native
    if native.controls_connected():
        if initial_positions:
            raise ValueError('Initial control positions require an unconnected board')
        raise ValueError('Physical controls are already connected')
    wiring=controls['wiring']
    if initial_positions:
        rows={row['id']:row for row in wiring['controls']}
        for identifier,position in initial_positions.items():
            row=rows.get(identifier)
            if row is None or position not in row['positions']:
                raise ValueError('Retained control position is unavailable: '+identifier)
            row['initial']=position
    native.configure_controls(json.dumps(wiring))
    native.configure_contact_driver(json.dumps(controls['confirmation']))
    return json.loads(native.contact_driver_spec())


def connect_controls(board, *, initial_positions=None, firmware_id=None):
    """Return the installed contact driver, installing FujiMod's catalog panel first."""
    import json
    native=board.native
    if initial_positions:
        # A loader start already holds a provisional panel; FujiMod keeps these
        # positions for the panel the running firmware loads at REC.
        native.set_initial_control_positions(json.dumps(initial_positions))
    if not native.controls_connected():
        return install_controls(board,compiled_controls(board,firmware_id=firmware_id),
            initial_positions=initial_positions)
    return json.loads(native.contact_driver_spec())


def configure_camera(io,camera):
    value=facts();configure_positions(io,value)
    io.remote_ticks_per_second=1_000_000_000
    io.remote=Camera.from_ff80(camera.session,value,read_bytes=camera.limits.memory_read,
        write_bytes=camera.limits.memory_write,event_bytes=256,operation_scoped=True)


def configure_positions(io,value):
    io.selector_positions={}
    for identifier in ('shutter_speed_dial','exposure_compensation_dial'):
        for position in value['physical_controls']['controls'][identifier]['behavior']['motion']['positions']:
            io.selector_positions[position['key']['name']]=(identifier,position['id'])
