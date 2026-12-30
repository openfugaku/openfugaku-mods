"""The Q assignment page uses its checked stock identity and resources."""


def test_native_q_editor_uses_the_linkers_checked_stock_identity():
    from decomp.tools.stock_symbols import reference_names
    from emulator.viewer.camera_catalog import CameraCatalog

    symbols = reference_names()
    catalog = CameraCatalog.load('x70-110')
    assert symbols['ui_qfn_slot_picker_node'] == catalog.stock_symbols()['ui_edit_quick_menu_node']


def test_stock_q_editor_has_all_sixteen_assignment_tables():
    import sys
    from decomp.mods.lib.resources.stock_choices import inputs, rows

    firmware = inputs('x70-110')
    slots = rows(firmware, firmware.native_node(firmware.symbol('ui_qfn_slot_picker_node')))
    assert [slot['key'] for slot in slots] == list(range(16))
    for index, slot in enumerate(slots):
        node = firmware.native_node(slot['child'])
        assert node[2] == 0x14d + index
        choices = rows(firmware, node)
        assert len(choices) == 28 and len({row['key'] for row in choices}) == 28
        assert all(row['record'][0] for row in choices)
