"""The native report screen is painted into every frame stock presents; it retains no pixels."""
from fujimod.walkthroughs import walkthrough
from .report import dismiss,long_press,shortcut_name,wait,complete_report_captures,usb_debug_value
from .report_pixels import panel_frame_status


def panel(camera,guide):
    previous=usb_debug_value(camera)
    with complete_report_captures(camera):
        with guide.step(f'Hold the {shortcut_name(camera)}'):
            with guide.action():
                long_press(camera)
                wait(camera,lambda:camera.word('report_phase') in (4,5),30)
                assert camera.word('report_phase')==4,hex(camera.word('report_error'))
                wait(camera,lambda:camera.word('report_visible')==1,10)
        with guide.step('View the report panel'):
            wait(camera,lambda:camera.word('report_painted_frames')>0,10)
            # Long enough for several display publications; the X-E2 publishes
            # about 7 a second at 40 M instructions a second.
            camera.advance(48_000_000)
            status=panel_frame_status(camera,camera.capture())
            assert status['passed'],('Incomplete report screen',status['coverage'],status['panel_exact'],
                                     status['qr_exact'],status['barcode'])
            assert camera.word('report_paint_refused')==0,'a frame the painter does not know'
            assert camera.word('report_error')==0,hex(camera.word('report_error')&0xffffffff)
            guide.report['painted_report_frames']=camera.word('report_painted_frames')
        with guide.step('Press DISP/BACK'):
            with guide.action():
                dismiss(camera)
                wait(camera,lambda:usb_debug_value(camera)==previous,3)


@walkthrough('View a painted bug report')
def compositor(camera,guide):
    panel(camera,guide)
