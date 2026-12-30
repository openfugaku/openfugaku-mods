"""Both native button action fields require an intact RESET caller."""
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import importlib.util
import pytest
from decomp.mods.lib.films.stock_inputs import selected_stock
from tools.bringup.locators.firmware_image import FirmwareImage

LIB=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('menu_dialog_action_inputs_test',LIB/'action_inputs.py')
inputs=importlib.util.module_from_spec(spec);spec.loader.exec_module(inputs)


@pytest.mark.parametrize('firmware,offset',[('x70-110',0xd0d4),('xe2-411',0xc004),('x30-103',0xc004)])
def test_whole_native_reset_uses_selected_body_action_field(firmware,offset):
    actual,proof=inputs.action_layout(selected_stock(firmware))
    assert actual==offset and proof['offset']==offset
    assert proof['function']['size']==276 and len(proof['function']['sha256'])==64


@pytest.mark.parametrize('firmware',['x70-110','xe2-411'])
def test_changed_caller_tail_is_rejected(firmware):
    stock=selected_stock(firmware);row=stock.rows['overlay_render_secondary_message_915']
    view=FirmwareImage(firmware,unit=row.get('other_unit','main'));read=view.read
    poisoned=int(row['other_address'],0)+272
    def changed(address,size):
        raw=read(address,size)
        if address<=poisoned<address+size:
            n=poisoned-address;raw=raw[:n]+bytes([raw[n]^1])+raw[n+1:]
        return raw
    with patch.object(view,'read',side_effect=changed),pytest.raises(ValueError,match='Instruction contract'):
        inputs.action_layout(stock,view)


def test_wrong_parameter_pointer_is_rejected():
    stock=selected_stock('xe2-411')
    owner=SimpleNamespace(rows=stock.rows,firmware_id=stock.firmware_id,
        symbol=lambda name:stock.symbol(name)+(4 if name=='ov48_parameters' else 0))
    with pytest.raises(ValueError,match='unexpected parameter pointer'):
        inputs.action_layout(owner)



def test_x30_undeclared_change_is_rejected():
    stock=selected_stock('x30-103');row=stock.rows['overlay_render_secondary_message_915']
    view=FirmwareImage('x30-103',unit=row['other_unit']);read=view.read
    entry=int(row['other_address'],0)
    assert entry==0x01a14880
    for poisoned in (entry+0x40,entry+0xa8):  # cmp r3,#4; renumbered resource 0x8df
        def changed(address,size,poisoned=poisoned):
            raw=read(address,size)
            if address<=poisoned<address+size:
                n=poisoned-address;raw=raw[:n]+bytes([raw[n]^1])+raw[n+1:]
            return raw
        with patch.object(view,'read',side_effect=changed),patch.object(view,'words',
                side_effect=lambda a,n:__import__('struct').unpack('<%dI'%n,changed(a,n*4))), \
                pytest.raises(ValueError,match='declared body differs'):
            inputs.action_layout(stock,view)
