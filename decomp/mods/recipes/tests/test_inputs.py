"""Recipe inputs refuse changed fields, weak routines and reordered families."""
from copy import deepcopy
from types import SimpleNamespace
from unittest.mock import patch
import pytest
from decomp.mods.recipes import inputs
from decomp.mods.lib.films.stock_inputs import selected_stock
from tools.bringup.locators.firmware_image import FirmwareImage


@pytest.mark.parametrize('firmware,film,wb,save,selected',[
    ('x70-110',0x19a,0x173,0x27,0xcc1970),('xe2-411',0x198,0x171,0x26,0xcd8bac)])
def test_setting_families_and_native_state_come_from_selected_body(firmware,film,wb,save,selected):
    stock=selected_stock(firmware);settings=inputs.settings(stock);state,proof=inputs.state(stock)
    assert len(settings)==72
    assert settings['UI_SETP_FILM_SIM']==film and settings['UI_SETP_WB']==wb
    assert settings['UI_SETP_CUSTOM_SET_SAVE']==save
    assert state['SELECTED_CUSTOM_ADDRESS']==selected
    assert state['RECORD_MODE_ADDRESS']==stock.symbol('ui_input_settings')
    assert proof['record_mode_offset']==0


@pytest.mark.parametrize('name',['ui_restore_menu_setting_context','ui_input_set_record_mode'])
@pytest.mark.parametrize('firmware',['x70-110','xe2-411'])
def test_changed_last_instruction_refuses(firmware,name):
    stock=selected_stock(firmware);view=FirmwareImage(firmware);read=view.read
    poisoned=view.function_ranges(stock.symbol(name))[-1][1]-4
    def changed(address,size):
        raw=read(address,size)
        if address<=poisoned<address+size:
            n=poisoned-address;raw=raw[:n]+bytes([raw[n]^1])+raw[n+1:]
        return raw
    with patch.object(view,'read',side_effect=changed),pytest.raises(ValueError,match='whole native routine changed'):
        inputs.state(stock,view)


@pytest.mark.parametrize('family',['UI_SETP_WB_TUNING_B_AUTO','UI_SETP_ISOAUTO2_SET_MAX_PSAM'])
def test_changed_family_spacing_refuses(family):
    stock=selected_stock('xe2-411');names=dict(stock.setting_names)
    code=next(k for k,v in names.items() if v==family)
    del names[code];names[code+0x1000]=family
    with pytest.raises(ValueError,match='family spacing changed'):
        inputs.settings(SimpleNamespace(setting_names=names))


def test_missing_name_and_weak_native_field_owner_refuse():
    stock=selected_stock('xe2-411');names=dict(stock.setting_names)
    del names[0x198]
    with pytest.raises(ValueError,match='setting names unavailable'):
        inputs.settings(SimpleNamespace(setting_names=names))
    rows=deepcopy(stock.rows);rows['ui_restore_menu_setting_context']['tier']='weak'
    owner=SimpleNamespace(rows=rows,firmware_id=stock.firmware_id,entry=stock.entry,symbol=stock.symbol)
    with pytest.raises(ValueError,match='complete checked routine'):
        inputs.state(owner)


@pytest.mark.parametrize('firmware,setting,child',[
    ('x70-110',0x26,0xa8d0e8),('xe2-411',0x25,0xa98ca4)])
def test_default_recall_uses_the_native_q_child_and_fn_route(firmware,setting,child):
    stock=selected_stock(firmware)
    assert inputs.settings(stock)['UI_SETP_CUSTOM_SET_CALL']==setting
    values,proof=inputs.recall(stock,setting)
    assert values==dict(RECALL_FN_OPERATION=0x1f)
    assert proof==dict(q_key=0x68,q_child=child,fn_assignment_key=21,
        fn_operation=0x1f,fn_roots=[0x9a])


@pytest.mark.parametrize('ambiguous',[False,True])
def test_default_recall_refuses_missing_or_ambiguous_native_fn_owner(ambiguous):
    stock=selected_stock('xe2-411')
    from decomp.mods.lib.resources.stock_assignment_catalog import fn_routes
    routes=fn_routes(stock)
    changed=dict(routes)
    if ambiguous:changed[0]=routes[21]
    else:changed[21]=set()
    with patch('decomp.mods.lib.resources.stock_assignment_catalog.fn_routes',return_value=changed),pytest.raises(
            ValueError,match='one native Fn owner'):
        inputs.recall(stock,0x25)


def test_default_recall_refuses_a_different_native_q_setting():
    stock=selected_stock('xe2-411');read=stock.native_node
    def changed(address):
        node=read(address)
        return node[:2]+(0x26,)+node[3:] if address==0xa98ca4 else node
    with patch.object(stock,'native_node',side_effect=changed),pytest.raises(
            ValueError,match='one native Q owner'):
        inputs.recall(stock,0x25)
