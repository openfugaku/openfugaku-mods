"""Run a Companion trial against an image and its own live loopback endpoint."""

from pathlib import Path
import tempfile

from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD
from emulator.viewer.camera import Camera
from emulator.viewer.x70_110 import builder
from fujimod.walkthroughs import Guide
from tools import ota_server
from tools.walkthroughs.inventory import Inventory

SSID, PASSWORD = 'Test Hotspot', 'test1234'


def _returned(camera, guide):
    with guide.step('Verify return to REC'):
        camera.return_to_shooting()


def run_loopback(image, name, title, exercise, *, port, host_port, files=None):
    gateway = (192, 168, 4, 1)
    network = ota_server.access_point(port, ssid=SSID, passphrase=PASSWORD, host=gateway,
                                      gateway=gateway, host_port=host_port)
    profile = dict(configuration_id=builder.CONFIGURATION, overlays=[builder.BROWSER_OVERLAY])
    with tempfile.TemporaryDirectory() as directory:
        output = Path(directory) / 'capture'
        guide = Guide(None, output, identity=dict(walkthrough=f'rec-delivery/{name}'), title=title)
        guide.report['mode'] = 'integration'
        # A cached boot cannot own this trial's live socket.
        camera = Camera.open(Inventory(image), output, card_files={**WRITABLE_CARD, **(files or {})},
                             board_profile=profile, access_point=network, shared_boot=False)
        try:
            guide.camera = camera
            # The prerequisite can include a QR raster. Only record the return to REC.
            guide.run(_returned, prerequisites=[(name, exercise)])
        finally:
            camera.board.close()
