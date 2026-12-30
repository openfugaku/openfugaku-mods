"""The check of this library's drive events on an X-Processor 4 card run (the X-S10 3.11): the shared
lens-bus-capture guide with the adapter's fitted stock lens. The catalog board models no lens, so the guide declares
`fitted_lens` (the XF16-80 on the X-mount lens link); with it, the shared guide's steps run unchanged: the aperture
half press, one AF-S half press, then the FujiMod event log's drive and position-read records against the drives the
stock lens walkthrough observes. It lives here, not in lens-bus-capture, because a feature has no per-generation
folder; the X-S10 walkthrough catalog maps lens-bus-capture to it. That mod is a probe no release contains, and without
it nothing logs a drive, so the guide is offered only by a build that has it."""
from fujimod.walkthroughs import walkthrough

from decomp.mods.lens_bus_capture.walkthroughs import capture as shared
from emulator.viewer.xe4_201.walkthrough import fitted_lens
from tools.walkthroughs.applicability import needs_built


@fitted_lens
@needs_built('lens-bus-capture')
@walkthrough('Capture the lens bus around one AF-S half press on the fitted lens')
def capture(camera, guide):
    shared.capture(camera, guide)
