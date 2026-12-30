"""Boot a built release in the emulator to its shooting screen, with the camera its walkthroughs use.

    python -m tools.walkthroughs.boot --target x100t-111 --build out/firmware/x100t-111/release/mods [--picture screen.png]

The board refuses undeclared hardware. The boot passes once the stock firmware is ready to shoot with the
release's mods running; a camera without a walkthrough catalog is refused.
"""
import argparse
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace


# After the shooting screen is ready, mods still start and draw for a moment.
SETTLE_INSTRUCTIONS = 400_000_000


def save_picture(camera, picture):
    """The camera's screen, live view and everything drawn over it, as a PNG."""
    from .display import capture_display
    if hasattr(camera, 'settled_picture'):  # X-Processor Pro and 4 keep the frames the display scans out
        frame = camera.settled_picture(SETTLE_INSTRUCTIONS)
    else:
        camera.advance(SETTLE_INSTRUCTIONS)
        frame = capture_display(camera)
    if frame is None:
        raise RuntimeError('The camera shows no picture on its screen')
    frame.save(picture)


def boot(build, manifest, output, picture=None):
    """The instructions the camera ran to reach its shooting screen."""
    from emulator.viewer.camera import Camera
    from .inventory import Inventory
    from .stage import catalog_inventory
    inventory, open_camera = (catalog_inventory(SimpleNamespace(build=build), manifest)
                              or (Inventory(build), Camera.open))
    camera = open_camera(inventory, output)
    board = camera.board
    try:
        instructions = board.instructions
        if picture is not None:
            save_picture(camera, picture)
        return instructions
    finally:
        if hasattr(board, 'close'):
            board.close()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--target', required=True, help='firmware ID of the build')
    parser.add_argument('--build', required=True, type=Path, help='mods directory of the release build')
    parser.add_argument('--picture', type=Path, help="save the camera's screen as this PNG")
    options = parser.parse_args(argv)
    manifest = json.loads((options.build / 'manifest.json').read_bytes())
    if manifest['target'] != options.target:
        parser.error(f'{options.build} is a build for {manifest["target"]}')
    with tempfile.TemporaryDirectory() as output:
        instructions = boot(options.build, manifest, Path(output), options.picture)
    print(f'{options.target} reached its shooting screen after {instructions:,} instructions')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
