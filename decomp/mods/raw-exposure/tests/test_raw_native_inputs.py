"""Check that each target's native RAW policy inputs match its stock setters."""
import copy
from importlib import import_module
from types import SimpleNamespace

import pytest

from tools.bringup.locators.firmware_image import FirmwareImage

generator = import_module("decomp.mods.lib.exposure.exr2.added-photometry.raw-input.raw_input_target")


@pytest.mark.parametrize('firmware',generator.CONTRACTS)
def test_exact_scalar_abi_and_codec_refuse_changes(firmware):
    stock=generator.StockInputs(firmware);view=FirmwareImage(firmware)
    proof=generator.verify(stock,view)
    assert proof['native_photometry']['extra_choice_required']==(firmware!='x70-110')
    sites=[pin['address'] for pin in proof['fields'].values()]
    sites += [pin['address'] for pin in proof['native_photometry']['proof'].values()]
    for site in sites:
        changed=copy.copy(view);read=view.read
        def corrupt(address,size):
            raw=bytearray(read(address,size))
            if address<=site<address+size:raw[site-address]^=4
            return bytes(raw)
        changed.read=corrupt
        with pytest.raises(generator.StockInputError):generator.verify(stock,changed)


def test_unreviewed_scalar_target_refuses():
    with pytest.raises(generator.StockInputError,match='reviewed contract'):
        generator.verify(SimpleNamespace(firmware_id='unreviewed'))
