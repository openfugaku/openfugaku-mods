"""Unmodified native BKT profile codecs: width and adjacent-byte ownership."""
import pytest
from decomp.mods.lib.films.stock_inputs import native_setting,selected_stock
from emulator.boards.boot_profile import resolve_boot
from tools.bringup.emulator_target import RECIPES
from tools.emulator.prepare.harness import FirmwareHarness

@pytest.mark.parametrize('firmware',['x70-110','xe2-411'])
@pytest.mark.parametrize('slot',[0,1,2])
@pytest.mark.parametrize('custom',[0,7])
@pytest.mark.parametrize('image',[0,1])
def test_native_bracket_profile_width_and_packed_neighbor_ownership(firmware,slot,custom,image):
    stock=selected_stock(firmware)
    # The named bracket occurrence is selected by its checked slot, never by
    # the stock menu ID shared by other occurrences.
    matches=[]
    field=(stock.symbol(f'ui_film_bracket_{slot}_conversion_slot')-stock.symbol('ui_setting_code_tables'))//4
    for n in range(6):
        name=f'ui_film_picker_{n}_node'
        node=stock.native_node(stock.symbol(name))
        if node[2]==field:
            matches.append(native_setting(firmware,name,slot))
    assert matches and len({r['setting'] for r in matches})==1
    field=matches[0]['setting']
    if firmware=='x70-110':
        h=FirmwareHarness(firmware=firmware,sections=('kernel0','section4'),ram_fixture=(),fetch_guard=True)
        bank,stride,bits=0xc9bef0,0x170c,8
    else:
        recipe=RECIPES[firmware]
        profile=resolve_boot(firmware,configuration_id=recipe.configuration_id,overlays=recipe.overlays)
        sections=tuple(s['name'] for s in profile.manifest['sections'])+('kernel0',)
        h=FirmwareHarness(profile=profile,sections=sections,stock_units=('kernel0',),ram_fixture=(),fetch_guard=True)
        bank,stride,bits=0xcb67a0,0x450,4
    original=b'\xa5'*(stride*2)
    changed=set()
    try:
        for value in (0,15,16,17,200,215):
            h.write(bank,original)
            written=h.call(stock.symbol('ui_profile_setting_write'),(field,value,image,custom),max_instructions=5000)
            assert written['returned'] and written['failure'] is None,written
            read=h.call(stock.symbol('ui_profile_setting_read'),(field,image,0,custom),max_instructions=5000)
            assert read['returned'] and read['failure'] is None,read
            assert read['return_value']==value&((1<<bits)-1)
            actual=h.read(bank,len(original))
            differences=[(index,before^after) for index,(before,after) in enumerate(zip(original,actual)) if before!=after]
            assert len(differences)<=1,'BKT profile write changed another byte'
            assert sum(delta.bit_count() for _,delta in differences)<=bits,'BKT write escaped its packed field'
            changed.update(index for index,_ in differences)
        assert len(changed)==1,'BKT profile writes did not stay in one field'
    finally:h.board.close()
