"""The release's ULTRAFINE flow (tools/walkthroughs/release-heroes.json) counts every option of stock's
IMAGE QUALITY row with the ones the mod adds. On an X-Processor 4 body stock's options come from its captured menu tree
(tools/walkthroughs/stock_choices.py, `paths.menu_tree`), so a body without one is not offered the flow. Its own guides
choose every option of the row and read the camera's setting back, without that count."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_firmware_path


@needs_firmware_path('menu_tree')
@walkthrough('ULTRAFINE: jpeg sizes', role='test')
def jpeg_sizes(camera, guide):
    raise AssertionError('Write this flow for the captured menu tree')
