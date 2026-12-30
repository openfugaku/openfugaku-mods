"""Stock film profile codecs retain adjacent fields; X-E2 requires external storage."""
import pytest

from decomp.mods.lib.films.stock_inputs import native_setting,selected_stock
from emulator.boards.boot_profile import resolve_boot
from tools.bringup.emulator_target import RECIPES
from tools.emulator.prepare.harness import FirmwareHarness


@pytest.mark.parametrize('firmware',['x70-110','xe2-411'])
@pytest.mark.parametrize('custom',[0,7])
@pytest.mark.parametrize('image',[0,1])
def test_native_profile_film_roundtrip_and_target_neighbor_bits(firmware,custom,image):
    stock=selected_stock(firmware)
    field=native_setting(firmware,'ui_film_picker_5_alternate_node',0)['setting']
    if firmware=='x70-110':
        h=FirmwareHarness(firmware=firmware,sections=('kernel0','section4'),ram_fixture=(),fetch_guard=True)
        bank,stride,offset,bits=0xc9bef0,0x170c,0xd9 if custom==7 else 0xf2a,8
    else:
        recipe=RECIPES[firmware]
        profile=resolve_boot(firmware,configuration_id=recipe.configuration_id,overlays=recipe.overlays)
        sections=tuple(s['name'] for s in profile.manifest['sections'])+('kernel0',)
        h=FirmwareHarness(profile=profile,sections=sections,stock_units=('kernel0',),
            ram_fixture=(),fetch_guard=True)
        bank,stride,offset,bits=0xcb67a0,0x450,0x167 if custom==7 else 0x248,4
    address=bank+stride*image+offset
    try:
        for value in (0,3,13,14,15,16,17,18,19,20,21,22,23,200,215):
            h.write(address,b'\xa5')
            result=h.call(stock.symbol('ui_profile_setting_write'),(field,value,image,custom),max_instructions=5000)
            assert result['returned'] and result['failure'] is None,result
            result=h.call(stock.symbol('ui_profile_setting_read'),(field,image,0,custom),max_instructions=5000)
            assert result['returned'] and result['failure'] is None,result
            assert result['return_value']==value&((1<<bits)-1)
            actual=h.read(address,1)[0]
            if bits==4:assert actual&0xf0==0xa0,'Native film write changed its neighboring field'
            else:assert actual==value
    finally:
        h.board.close()
