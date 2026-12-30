"""Consumer wiring for the #4473 X-T30 menu_tree shape, on synthetic ROM bytes.

The fixture mirrors menu_table_header.tree's published shape: an array root
table, roles naming array ordinals (setup, button_dial; no save_data), nodes
keyed by str(ordinal) with per-node hashes, and a descriptor carrying field
offsets but no children_offset/records_offset. It proves located_list and
StockInputs.graph accept that shape without a menu_roots fact, and that
SAVE DATA SET-UP refuses with the exact unavailable-role gap.
"""
import hashlib
import importlib.util
import struct
import unittest
from pathlib import Path

LIB = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('located_list', LIB / 'located_list.py')
located_list = importlib.util.module_from_spec(spec)
spec.loader.exec_module(located_list)
from decomp.mods.lib.resources.stock_choice_inputs import StockInputs  # noqa: E402

DESCRIPTOR = dict(
    size=0x20, pointer_bytes=4, child_bytes=8, record_bytes=48, end_key=0x7ffffffe,
    fields=dict(menu_id=0, type_code=2, setting_id=4, rows_per_page=8, flags_word=12,
                parent_pointer=16, item_array=20, handlers_pointer=24))

ROOTS, NODES_ADDR, CHILDREN_ADDR, RECORDS_ADDR = 0x1000, 0x2000, 0x3000, 0x4000
# ordinal -> (kind, parent ordinal or None, [(key, child ordinal)])
PLAN = {0: (0, None, [(10, 1)]), 1: (0, 0, [(20, 2)]), 2: (0, 1, [(30, 0), (31, 2)])}
ROLES = dict(setup=1, button_dial=2)


def synthetic_firmware():
    rom = bytearray(0x6000)

    def put32(addr, *words):
        struct.pack_into('<' + 'I' * len(words), rom, addr, *words)

    ptr = {i: NODES_ADDR + i * 0x100 for i in PLAN}
    child = {i: CHILDREN_ADDR + i * 0x100 for i in PLAN}
    records = {i: RECORDS_ADDR + i * 0x100 for i in PLAN}
    put32(ROOTS, *[ptr[i] for i in sorted(PLAN)])
    nodes = {}
    for i, (kind, parent, rows) in PLAN.items():
        put32(ptr[i] + 16, ptr[parent] if parent is not None else 0)   # parent_pointer
        put32(ptr[i] + 20, child[i])                                   # item_array
        put32(ptr[i] + 24, records[i])                                 # handlers_pointer
        struct.pack_into('<H', rom, ptr[i], i)                         # menu_id = ordinal
        rom[ptr[i] + 2] = kind                                         # type_code
        struct.pack_into('<I', rom, ptr[i] + 8, 8)                     # rows_per_page
        for n, (key, target) in enumerate(rows):
            put32(child[i] + n * 8, key, ptr[target])
        put32(child[i] + len(rows) * 8, 0x7ffffffe, 0)

        def digest(addr, size):
            return hashlib.sha256(bytes(rom[addr:addr + size])).hexdigest()

        nodes[str(i)] = dict(
            address=ptr[i], node_index=i, kind=kind, setting=9, rows_per_page=8,
            flags_word=0, parent=ptr[parent] if parent is not None else 0,
            children=child[i], records=records[i], table_id=i, row_count=len(rows),
            node_sha256=digest(ptr[i], 0x20),
            children_sha256=digest(child[i], (len(rows) + 1) * 8),
            records_sha256=digest(records[i], len(rows) * 48))
    tree = dict(roots_address=ROOTS, root_count=len(PLAN), roles=dict(ROLES),
                roots_layout='array', nodes=nodes, descriptor=dict(DESCRIPTOR))
    firmware = StockInputs('xt30-201')
    real_fact = firmware.fact

    def fact(name):
        return tree if name == 'menu_tree' else real_fact(name)

    firmware.fact = fact
    firmware.read = lambda addr, size: bytes(rom[addr:addr + size])
    firmware.word = lambda addr: struct.unpack_from('<I', rom, addr)[0]
    return firmware, ptr


class RolesWireTests(unittest.TestCase):
    def test_button_dial_role_resolves_through_array_tree_without_menu_roots(self):
        firmware, ptr = synthetic_firmware()
        self.assertIsNone(firmware.optional_fact('menu_roots'))
        value = located_list.contract(firmware, 'button_dial', 'BUTTON/DIAL')
        self.assertEqual(value['NODE'], ptr[2])
        self.assertEqual(value['STOCK_ROWS'], 2)
        self.assertEqual(value['FIRST_KEY'], 32)
        # Descriptor carries no *_offset keys (#4473); values come from fields.
        self.assertEqual((value['CHILDREN_OFFSET'], value['RECORDS_OFFSET']), (20, 24))

    def test_setup_role_resolves(self):
        firmware, ptr = synthetic_firmware()
        self.assertEqual(located_list.contract(firmware, 'setup', 'SET-UP')['NODE'], ptr[1])

    def test_missing_located_hash_refuses_instead_of_skipping(self):
        # The fallback hash verification requires every located hash (the
        # graph likewise requires node_sha256); a missing one refuses.
        for field in ('node_sha256', 'children_sha256', 'records_sha256'):
            with self.subTest(field=field):
                firmware, _ = synthetic_firmware()
                del firmware.fact('menu_tree')['nodes']['2'][field]
                with self.assertRaisesRegex(located_list.StockInputError,
                                            'BUTTON/DIAL menu tables differ from located list'):
                    located_list.contract(firmware, 'button_dial', 'BUTTON/DIAL')

    def test_save_data_absent_role_refuses_exactly(self):
        firmware, _ = synthetic_firmware()
        with self.assertRaisesRegex(located_list.StockInputError,
                                    'SAVE DATA SET-UP menu role unavailable'):
            located_list.save_data(firmware)

    def test_keyed_layout_refusal_is_not_weakened(self):
        # A keyed tree publishing no menu_roots fact is refused by the graph
        # path itself; the contract must not route it through the array
        # fallback.
        firmware, _ = synthetic_firmware()
        firmware.fact('menu_tree')['roots_layout'] = 'keyed'
        with self.assertRaisesRegex(located_list.StockInputError,
                                    'Menu roots require an explicit main-unit input'):
            located_list.contract(firmware, 'button_dial', 'BUTTON/DIAL')

    def test_menu_roots_unit_mismatch_propagates(self):
        # menu_roots present but not tagged main: graph refuses; array layout
        # alone must not trigger the fallback.
        firmware, _ = synthetic_firmware()
        real_optional = firmware.optional_fact

        def optional(name):
            if name == 'menu_roots':
                return {'unit': 'other'}
            return real_optional(name)

        firmware.optional_fact = optional
        with self.assertRaisesRegex(located_list.StockInputError,
                                    'Menu roots require an explicit main-unit input'):
            located_list.contract(firmware, 'button_dial', 'BUTTON/DIAL')


if __name__ == '__main__':
    unittest.main()
