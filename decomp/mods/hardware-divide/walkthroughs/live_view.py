"""Observe the installed history divide path during native live view."""
from tools.walkthroughs.card_json import card_json

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked


@needs_linked('FM_hardwareDivide32')
@walkthrough('Run history hardware divides in live view', role='test')
def live_view(camera, guide):
    camera.return_to_shooting()
    camera._settle_exposure()
    address = camera.symbols['FM_hardwareDivide32']
    size = camera.inventory.symbol_sizes['FM_hardwareDivide32']
    start = camera.board.virtual_ticks
    before = camera.board.instructions
    camera.board.native.start_guest_profile()
    while camera.board.virtual_ticks - start < 12_000_000:
        camera.advance(250_000)
    profile = card_json(camera.board.native.guest_profile())
    blocks = [dict(address=block['address'],
                   instructions=block['idle_instructions'] + block['key_instructions'])
              for core in profile['cores'] for block in core.get('blocks', [])
              if address <= (block['address'] & 0x3fffffff) < address + size]
    with guide.step('View normal shooting with history hardware divides active'):
        assert camera.session.sample(False)['ui']['mode'] == camera.catalog.modes['record']
        assert sum(block['instructions'] for block in blocks) > 0, blocks
    guide.report['history_hardware_divides'] = dict(
        entry=address, size=size, blocks=blocks,
        ticks=camera.board.virtual_ticks - start,
        guest_instructions=camera.board.instructions - before,
        limits='Passive emulator guest profile; no physical camera timing claim')
