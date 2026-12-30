"""Passive request-time LCD and stock local-clock oracles for saved reports."""
from tools.walkthroughs.card_json import card_json
from contextlib import contextmanager
from datetime import datetime,timedelta
from io import BytesIO
from PIL import Image
from tools.walkthroughs.display import capture_display


def request_evidence(camera):
    # Stock calendar_context.current (calendar_context.h) and profile clock
    # fields (profile_clock_fields.c). Read independently of the report codec.
    fields=camera.board.read_memory(0xfff00e04+0x20,6,0)
    year,month,day,hour,minute,second=fields
    clock=datetime(2000+year,month,day,hour,minute,second)
    subtract,hours,quarters,local=camera.board.read_memory(0x40d083bb,4,0)
    if local==1:
        delta=timedelta(hours=hours if hours<=23 else 0,
                        minutes=quarters*15 if quarters<=3 else 0)
        clock=clock-delta if subtract==1 else clock+delta
    frame=capture_display(camera)
    assert frame is not None and (frame.width,frame.height)==(720,480)
    return dict(tick=camera.board.virtual_ticks,captured_at=clock.isoformat(),
                pixels=frame.pixels(),scanout=card_json(frame.state),
                shadow=camera.board.read_memory(camera.symbols['display_saved_bank']+0x1a4,0xb8,0).hex())


@contextmanager
def observe_request(camera):
    """Observe the real request entry without advancing or changing execution."""
    board=camera.board;previous=board.instruction_observer
    address=camera.symbols['report_request']
    def observe(cpu,core,pc):
        if previous is not None:previous(cpu,core,pc)
        if pc==address:camera._bug_report_request=request_evidence(camera)
    board.instruction_observer=observe
    # Register the point with the camera: its menu observers re-arm the board's
    # points from `_probes` (the X-E2 camera does around every input), which
    # would drop an address only this observer knows.
    probes=getattr(camera,'_probes',None)
    added=probes is not None and address not in probes
    if added:probes[address]=[]
    for core in (0,1):board.native.instruction_points(core,sorted(set(probes or {})|{address}))
    try:yield
    finally:
        board.instruction_observer=previous
        if added:probes.pop(address,None)
        for core in (0,1):board.native.instruction_points(core,sorted(probes or {}))


def assert_archive_capture(archive,manifest,evidence,output):
    assert manifest['captured_at']==evidence['captured_at'],(manifest['captured_at'],evidence['captured_at'])
    if 'screen.bmp' not in archive.getnames():
        screen=next((item for item in manifest['files'] if item['path']=='screen.bmp'),None)
        raise AssertionError(f"screen.bmp was omitted: {screen}; request shadow={evidence.get('shadow')}; "
                             f"scanout={evidence.get('scanout')}")
    raw=archive.extractfile('screen.bmp').read()
    assert len(raw)==66+720*480*2
    image=Image.open(BytesIO(raw))
    assert image.format=='BMP' and image.size==(720,480) and image.mode=='RGB'
    expected=Image.frombytes('RGB',(720,480),evidence['pixels'])
    expected.save(output/'request-lcd.png');image.save(output/'archive-screen.png')
    import numpy as np
    source=np.frombuffer(expected.tobytes(),dtype=np.uint8).reshape(480,720,3).astype(np.uint16)
    quantized=np.stack(((source[:,:,0]>>3)*255//31,(source[:,:,1]>>2)*255//63,
                        (source[:,:,2]>>3)*255//31),axis=-1).astype(np.uint8)
    assert np.array_equal(np.asarray(image),quantized),\
        'screen.bmp differs from the RGB565 frame at the request'
