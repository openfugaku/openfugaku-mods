"""The release's Film simulations flow (tools/walkthroughs/release-heroes.json) counts every option of stock's
FILM SIMULATION row with the ones the mod adds. On an X-Processor 4 body stock's options come from its captured menu tree
(tools/walkthroughs/stock_choices.py, `paths.menu_tree`), so a body without one is not offered the flow. Its own guides
choose every option of the row and read the camera's setting back, without that count."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_firmware_path


@needs_firmware_path('menu_tree')
@walkthrough('Film simulations: film simulation', role='test')
def film_simulation(camera, guide):
    raise AssertionError('Write this flow for the captured menu tree')
