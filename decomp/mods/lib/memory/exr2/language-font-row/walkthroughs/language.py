"""The stock LANGUAGE list on the X30 FujiMod build: no BIG5 font language."""
from emulator.viewer.menu_rows import row_statuses
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.stock_language import language_route
from tools.walkthroughs.target import firmware_id

# Language 6 is the only value whose font row (BIG5) reaches the mod region.
LANGUAGE_BIG5 = 6
CMP_R0_6 = 0xe3500006


_MENU, _KEY, _STOCK = language_route(firmware_id())
_FONT_ACTION = _STOCK.symbol('flashloader_overlay_action')
language_setting = ref(menu=_MENU, key=_KEY)


@walkthrough('The LANGUAGE list offers no BIG5 font language')
def picker(camera, guide):
    hooked = int.from_bytes(bytes(camera.board.read_memory(_FONT_ACTION + 8, 4, 0)), 'little')
    assert hooked != CMP_R0_6 and hooked >> 24 == 0xea, ('font row hook not placed', hex(hooked))
    with guide.step('Open LANGUAGE'):
        camera.open_menu_item(language_setting)
    menu = camera.menu()
    rows = row_statuses(menu)
    guide.report['language_rows'] = {str(k): v for k, v in rows.items()}
    assert rows.get(LANGUAGE_BIG5, 0) >= 2, ('BIG5 language still offered', rows)
    assert all(status < 2 for value, status in rows.items() if value != LANGUAGE_BIG5), rows
