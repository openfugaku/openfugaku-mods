"""A runtime catalog refusal preserves every hooked stock row/resource table."""
import json
import time
from pathlib import Path

from tools import firmware_registry as registry
from decomp.mods.lib.menu.xpp.tests.xt20_camera import Camera, available
from decomp.mods.lib.menu.xpp.tests.xt20_menu import NODE, FUNC_SET_TABLE, open_func_list
from tools import stock_facts


def test_refused_menu_keeps_stock_rows_and_fn_labels(tmp_path):
    import pytest
    reason = available()
    if reason:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    from tools import verify_sd_boot_v1_xpp_emulator as verify
    mods = (str(Path(__file__).with_name('refused_test')), 'menu-order', 'f-log')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(mods, target='xt20-211', region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    assert all(row['available'] for row in manifest['availability']), manifest['availability']
    xpp_mods.compose_card('xt20-211', build, tmp_path / 'sd-card')
    board, options, result = verify.ready_board(
        'xt20-211', (tmp_path / 'sd-card/ffboot.bin').read_bytes(), 600_000_000,
        settle_instructions=400_000_000)
    assert result['failure'] is None and result['rec_reached_at'] is not None, result
    entry = registry.load('xt20-211')
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    symbols = {name: int(value, 16) for name, value in {**target['symbols'], **manifest['symbols']}.items()}
    spans = [(s['address'], (registry.ROOT / s['file']).read_bytes())
             for s in registry.mapped_manifest(entry)['sections']]
    def stock(address, size):
        for base, data in spans:
            if base <= address and address + size <= base + len(data):
                return data[address-base:address-base+size]
        raise AssertionError(hex(address))
    camera = Camera(board, facts, options['xpp_adc']['samples'])
    camera.frame = board.latest_frames.get(0)
    root = registry.ROOT / 'out/menu-refusal-graphs' / str(time.time_ns())
    root.mkdir(parents=True)
    print(f'Refusal screenshots: {root}', flush=True)
    try:
        open_func_list(camera)
        assert camera.word(symbols['xpp_menu_status']) & 1
        checked = {}
        for name in ('setup_func_set', 'quick_menu_item', 'quick_selectable', 'setup_save',
                     'recmenu_image', 'setup', 'setup_button', 'recmenu_movie'):
            table = symbols[name + '_table']
            source_rows, source_resources = symbols[name + '_rows'], symbols[name + '_resources']
            for count in range(128):
                if int.from_bytes(stock(source_rows + 8 * count, 4), 'little') == 0x7ffffffe:
                    break
            else:
                raise AssertionError(name)
            row_data = bytes(board.read_physical(camera.word(table + 0x10), 8 * (count + 1)))
            resource_data = bytes(board.read_physical(camera.word(table + 0x14), 48 * count))
            assert row_data == stock(source_rows, len(row_data)), name + ' rows'
            assert resource_data == stock(source_resources, len(resource_data)), name + ' resources'
            checked[name] = count
        assert camera.word(NODE) == FUNC_SET_TABLE
        assert camera.word(NODE + 0x18) == 35
        resources = camera.word(FUNC_SET_TABLE + 0x14)
        assert all(camera.word(resources + row * 48 + 8) for row in range(35))
        camera.run(300_000_000)
        camera.save(root / 'fn-chooser-stock-labels.png')
        (root / 'tables.json').write_text(json.dumps(checked, indent=2))
    finally:
        board.close()
