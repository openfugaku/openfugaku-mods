"""The runtime sets up its release stores only through x70_ota_running_store_init.

That function is what keeps a healthy boot from rewriting STATE.JSN (seconds of
SD card time after every start on EXR II); lib/sd-boot-v2-store's
running_store_healthy_boot scenario proves it for the store the function
returns. A store filled in by hand here would escape that guard."""
from pathlib import Path
import re

SOURCE = Path(__file__).resolve().parents[1] / 'runtime.c'


def test_runtime_stores_come_from_the_running_store_setup():
    text = SOURCE.read_text()
    stores = set(re.findall(r'struct x70_ota_store (\w+);', text))
    assert stores, 'runtime.c declares no release store'
    assert len(re.findall(r'\bx70_ota_running_store_init\(', text)) == 2
    # Each store names its SD card once per attempt, so a refusal never lasts.
    assert len(re.findall(r'\bx70_cardio_store_bind\(', text)) == 2
    by_hand = re.findall(r'store\.(files|sha256|base|firmware|reuse_confirmed_boot)\s*=[^=]', text)
    assert not by_hand, f'release store fields assigned by hand: {by_hand}'
