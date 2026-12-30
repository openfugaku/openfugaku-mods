"""Observe every stock display publication on HDMI during retained-overlay holds.

The guide boots with the body's declared HDMI display, unplugged. Its capture
steps are checked on the X70 only.
"""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import hdmi_inputs
from tools.walkthroughs.target import firmware_id

if firmware_id() == 'x70-110':
    @hdmi_inputs
    @walkthrough('Keep retained windows on every HDMI presentation')
    def hdmi(camera, guide):
        windows = import_module('decomp.mods.lib.screen-cache.walkthroughs.windows')
        output = import_module('decomp.mods.hdmi-rec.walkthroughs.output')
        output._declare_sink(camera, guide)
        with guide.step('Connect HDMI for live shooting'):
            output._connector(camera, guide, connected=True, predicate=lambda: output._live_view_ready(camera))
            frame = output._hdmi_frame(camera, guide, live=True)
            (camera.output/'hdmi-live.png').write_bytes(frame.png)
        with guide.step('View live shooting on HDMI'):
            windows.hold(camera, guide, 'HDMI live view', 0)
        camera.shooting_menu()
        with guide.step('View the menu on HDMI'):
            frame = output._hdmi_frame(camera, guide, live=False)
            (camera.output/'hdmi-menu.png').write_bytes(frame.png)
            windows.hold(camera, guide, 'HDMI shooting menu', 0)
