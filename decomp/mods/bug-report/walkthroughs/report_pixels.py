"""Independent pixel expectations for the native report screen."""
from io import BytesIO
from pathlib import Path
import zxingcpp

import numpy as np
from PIL import Image


def panel_reference(read, symbols, disable_debug):
    with Image.open(Path(__file__).parents[1]/'docs/report-panel.png') as image:
        panel = np.array(image.convert('RGB')).copy()
    # Reconstruct the entire wordmark, including the final column and
    # descender rows. The old screenshot reference clipped its right edge.
    panel[:70] = 0
    brand = np.frombuffer(read(symbols['report_brand'],14*57),dtype=np.uint8).reshape(14,57)[:,:56]
    brand = np.repeat(np.repeat((brand==ord('#'))*255,3,axis=0),3,axis=1)
    panel[:42,20:188] = brand[:,:,None]
    # The line that says what EXIT does is complete by itself: the stock hint
    # below it is not part of the panel on every output (the viewfinder).
    panel[390:] = 0
    build = read(symbols['report_build'], 64).split(b'\0', 1)[0]
    font = read(symbols['report_font'], 95*9)
    for top, text in ((48, build), (390, b'EXIT ends debug' if disable_debug else b'')):
        for cell, ch in enumerate(text):
            for y in range(9):
                for x in range(6):
                    color = 255 if x < 5 and font[(ch-32)*9+y] & (1 << (4-x)) else 0
                    panel[top+y*2:top+2+y*2, 20+(cell*6+x)*2:22+(cell*6+x)*2] = color
    return panel


def qr_reference(read, symbols):
    # The QR code starts the leased report_link_memory (link_memory.h); spare
    # memory lends uncached addresses, so drop the 0x40000000 alias bit.
    packed = read(int.from_bytes(read(symbols['report_link_memory'], 4), 'little') & 0x3fffffff, 3918)
    n = packed[0]
    scale = 480//(n+8)
    margin = (480-n*scale)//2
    matrix = np.unpackbits(np.frombuffer(packed[1:], dtype=np.uint8), bitorder='little')[:n*n].reshape(n, n)
    expected = np.full((480, 480, 3), 255, dtype=np.uint8)
    modules = np.repeat(np.repeat(255*(1-matrix), scale, axis=0), scale, axis=1)
    expected[margin:margin+n*scale, margin:margin+n*scale] = modules[:, :, None]
    return expected


def loading_reference(camera, displayed):
    import numpy as np
    if not camera.word('report_loading_frames'):
        return None
    # Preserve stock pixels outside the regions the loading painter covers,
    # including the menu footer below the report panel.
    expected=displayed.copy()
    expected[24:432,:240]=panel_reference(camera.board.read_memory,camera.symbols,False)
    expected[:,240:]=0
    fill=camera.word('report_loading_frame_fill')
    x,y,width,height=319,237,322,6
    bar=expected[y:y+height,x:x+width]
    for by in range(height):
        for bx in range(width):
            if bx in (0,width-1) or by in (0,height-1) or 1<=bx<=fill:
                bar[by,bx]=255
            else:bar[by,bx]=48
    return expected


def wait_for_loading(camera,capture):
    import numpy as np
    deadline=camera.board.virtual_ticks+2_000_000
    last_loading=None
    while True:
        frame=capture()
        if camera.word('report_loading'):
            last_loading=frame
            pixels=np.array(Image.open(BytesIO(frame.png())).convert('RGB'))
            expected=loading_reference(camera,pixels)
            if expected is not None:
                if np.array_equal(pixels,expected):return frame
        if camera.board.virtual_ticks>=deadline:
            diagnostic=last_loading or frame
            Image.open(BytesIO(diagnostic.png())).save(camera.output/'report-loading-actual.png')
            if camera.word('report_loading_frames'):
                pixels=np.array(Image.open(BytesIO(diagnostic.png())).convert('RGB'))
                expected=loading_reference(camera,pixels)
                if expected is not None:
                    Image.fromarray(expected).save(camera.output/'report-loading-expected.png')
        assert camera.board.virtual_ticks<deadline,'Loading report screen did not render exactly'
        camera.advance(200_000)


def panel_frame_status(camera,frame):
    import numpy as np
    url=camera.board.read_memory(camera.word('report_url')&0x3fffffff,4096,0).split(b'\0',1)[0].decode()
    # Closing the panel releases the leased URL; wait_for_dismissal checks
    # the display against the URL the panel last showed.
    camera._bug_report_url=url
    expected=panel_reference(camera.board.read_memory,camera.symbols,camera.word('usb_previous')==0)
    image=Image.open(BytesIO(frame.png())).convert('RGB')
    pixels=np.array(image)
    coverage=[]
    for x,y,w,h in ((0,0,240,70),(20,96,126,27),(20,126,108,27)):
        mask=(expected[y:y+h,x:x+w]==255).all(axis=2)
        visible=(pixels[y+24:y+24+h,x:x+w]>240).all(axis=2)
        coverage.append(float(visible[mask].mean()) if mask.any() else 0)
    barcode=zxingcpp.read_barcode(image)
    footer=int((pixels[432:480,:240]>240).all(axis=2).sum())
    disable_hint=int((pixels[390:432,:240]>240).all(axis=2).sum())
    hint_rows=np.flatnonzero((pixels[390:432,:240]>240).all(axis=2).any(axis=1))
    footer_rows=np.flatnonzero((pixels[432:480,:240]>240).all(axis=2).any(axis=1))
    gap=432+int(footer_rows[0])-390-int(hint_rows[-1])-1 if len(hint_rows) and len(footer_rows) else None
    full_height=bool((pixels[0,240:]>240).all() and (pixels[-1,240:]>240).all())
    panel_exact=bool(np.array_equal(pixels[24:432,:240],expected))
    qr_exact=bool(np.array_equal(pixels[:,240:720],qr_reference(camera.board.read_memory,camera.symbols)))
    passed=(barcode is not None and barcode.text==url and min(coverage)>.95 and footer>50 and
            full_height and panel_exact and qr_exact)
    return dict(url=url,expected=expected,image=image,coverage=coverage,footer=footer,
                disable_hint=disable_hint,gap=gap,full_height=full_height,panel_exact=panel_exact,
                qr_exact=qr_exact,barcode=barcode.text if barcode else None,passed=passed)


def wait_for_loading_or_panel(camera,capture):
    """Capture either report phase while requiring its exact rendered pixels."""
    import numpy as np
    deadline=camera.board.virtual_ticks+2_000_000
    while True:
        frame=capture()
        if camera.word('report_loading'):
            pixels=np.array(Image.open(BytesIO(frame.png())).convert('RGB'))
            expected=loading_reference(camera,pixels)
            if expected is not None and np.array_equal(pixels,expected):return frame
        status=panel_frame_status(camera,frame)
        if status['passed']:return frame
        if camera.board.virtual_ticks>=deadline:
            status['image'].save(camera.output/'report-panel-actual.png')
            Image.fromarray(status['expected']).save(camera.output/'report-panel-expected.png')
        assert camera.board.virtual_ticks<deadline,('Incomplete report screen',status['coverage'],status['footer'],status['disable_hint'],status['gap'],status['full_height'],status['panel_exact'],status['qr_exact'],status['barcode'])
        camera.advance(200_000)


def wait_for_panel(camera,capture):
    # A decoded QR alone does not establish that the instructions rendered.
    deadline=camera.board.virtual_ticks+3*12_000_000
    while True:
        frame=capture()
        status=panel_frame_status(camera,frame)
        if status['passed']:return frame
        if camera.board.virtual_ticks>=deadline:
            status['image'].save(camera.output/'report-panel-actual.png')
            Image.fromarray(status['expected']).save(camera.output/'report-panel-expected.png')
        assert camera.board.virtual_ticks<deadline,('Incomplete report screen',status['coverage'],status['footer'],status['disable_hint'],status['gap'],status['full_height'],status['panel_exact'],status['qr_exact'],status['barcode'])
        camera.advance(1_000_000)


def wait_for_dismissal(camera,capture):
    url=camera._bug_report_url
    deadline=camera.board.virtual_ticks+3*12_000_000
    while True:
        frame=capture()
        barcode=zxingcpp.read_barcode(Image.open(BytesIO(frame.png())))
        if barcode is None or barcode.text!=url:return frame
        assert camera.board.virtual_ticks<deadline,'Dismissed report remains on the native display'
        camera.advance(1_000_000)


