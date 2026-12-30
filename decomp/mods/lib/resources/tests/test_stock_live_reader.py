"""The stock popup reader supplies Q/Fn rows from resident tables in DriverHarness."""
import importlib.util
from pathlib import Path
import struct
import unittest
from elftools.elf.elffile import ELFFile

LIB = Path(__file__).resolve().parents[1]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture

spec = importlib.util.spec_from_file_location(
    'stock_live_reader_generator', LIB / 'qfn-stock/generate.py')
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class StockLiveReaderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.curated_names = generator.stock_choices.curated_names()['stock']
        cls.actions = generator.stock_choices.curated('x70-110')
        cls.catalog = {action['id']: action
                       for action in generator.stock_choices.catalog('x70-110')}
        cls.popup_actions = [cls.catalog[name] for name in cls.curated_names
                             if cls.catalog[name]['source'] == 'menu']
        cls.field_groups = [cls.catalog[name] for name in cls.curated_names
                            if cls.catalog[name].get('fields')]
        cls.firmware = generator.stock_choices.inputs('x70-110')
        cls.build = modtest.runtime(LIB / 'tests/stock-actions-fixture')
        with (cls.build / 'mods.elf').open('rb') as stream:
            elf = ELFFile(stream)
            symbols = elf.get_section_by_name('.symtab')
            cls.symbols = {symbol.name: symbol['st_value']
                           for symbol in symbols.iter_symbols()}
            action_symbol = symbols.get_symbol_by_name('qfn_stock_actions')[0]
            cls.action_stride = action_symbol['st_size'] // len(cls.actions)
        cls.fixture = NativeFixture(
            cls.build, extra_sections=('overlay4a', 'overlay4b'),
            max_instructions=5_000_000)

    def _popup(self, setting):
        candidates = {}
        for pointer, node in sorted(self.firmware.graph.nodes.items()):
            if node['setting'] != setting or not node['rows']:
                continue
            if node['kind'] != 4 and any(row['child'] for row in node['rows']):
                continue
            prior = candidates.get(setting)
            if prior is None or (node['kind'] == 4 and prior[1]['kind'] != 4):
                candidates[setting] = (pointer, node)
        return candidates[setting]

    def _popup_tables(self, setting):
        pointer, _ = self._popup(setting)
        popup = self.firmware.native_node(pointer)
        q_catalog = self.firmware.native_node(
            self.firmware.symbol('ui_qfn_catalog_node'))
        q_children = q_records = 0
        for row in generator.stock_choices.rows(self.firmware, q_catalog):
            qnode = self.firmware.native_node(row['child'])
            if qnode[2] == setting:
                q_children, q_records = qnode[6], qnode[7]
        return pointer, popup[6], popup[7], q_children, q_records

    def _tree_popup_nodes(self):
        graph = self.firmware.graph
        roles = self.firmware.fact('menu_roots')['roles']
        result = []
        for surface in ('shooting', 'setup'):
            pending = [graph.roots[roles[surface]]]
            visited = set()
            while pending:
                pointer = pending.pop()
                if pointer in visited or pointer not in graph.nodes:
                    continue
                visited.add(pointer)
                node = graph.nodes[pointer]
                pending.extend(row['child'] for row in node['rows'] if row['child'])
            for pointer in sorted(visited):
                node = graph.nodes[pointer]
                if (node['setting'] == 5 or len(node['rows']) < 2 or
                        (node['kind'] != 4 and any(row['child'] for row in node['rows']))):
                    continue
                result.append((surface, pointer, node))
        return result

    def _generated_values(self, ordinal, count):
        action = self.symbols['qfn_stock_actions'] + ordinal * self.action_stride
        _, generated_count, values, _, _, popup_children, popup_records = struct.unpack(
            '<7I', self.fixture.h.read(action + 12, 28))
        self.assertEqual(generated_count, count)
        self.assertEqual((popup_children, popup_records), (0, 0))
        return [struct.unpack('<10I', self.fixture.h.read(values + index * 40, 40))
                for index in range(count)]

    def _generated_field_group(self):
        count = self.fixture.get(self.symbols['qfn_stock_field_group_count'])
        groups = self.symbols['qfn_stock_field_groups']
        return [struct.unpack('<6I', self.fixture.h.read(groups + index * 24, 24))
                for index in range(count)]

    def _generated_action(self, ordinal):
        address = self.symbols['qfn_stock_actions'] + ordinal * self.action_stride
        return struct.unpack('<7I', self.fixture.h.read(address + 12, 28))

    def _string(self, address):
        return self.fixture.h.read(address, 128).split(b'\0', 1)[0].decode('utf-8')

    def _expected_rows(self, action):
        return [(value['key'], value['caption'], value['text'], value['primary'],
                 value['secondary'], value['name'], value['apply_key'], value['flag'],
                 value.get('mode_setting', 0), value.get('mode_key', 0))
                for value in action['values']]

    def _decoded_rows(self, rows):
        return [(row[0], row[1], self._string(row[2]) if row[2] else None,
                 row[3], row[4], self._string(row[5]), row[6], row[7], row[8], row[9])
                for row in rows]

    def _assert_generated_rows(self, rows, action):
        actual = self._decoded_rows(rows)
        expected = self._expected_rows(action)
        self.assertEqual(len(actual), len(expected))
        for actual_row, expected_row in zip(actual, expected):
            if expected_row[7]:
                self.assertGreater(actual_row[3], 0)
                self.assertEqual(actual_row[:3] + actual_row[4:],
                                 expected_row[:3] + expected_row[4:])
            else:
                self.assertEqual(actual_row, expected_row)

    def _assert_live_popup(self, action, expected):
        pointer, children, records, q_children, q_records = self._popup_tables(
            action['setting'])
        _, node = self._popup(action['setting'])
        count = len(expected)
        self.assertEqual(self.fixture.call(self.symbols['FM_StockSettingsExr2_popupCount'],
                         (children, records, q_children, q_records)), count)
        output = self.fixture.h.alloc(count * 16)
        result = self.fixture.call(self.symbols['FM_StockSettingsExr2_popupRead'],
            (children, records, q_children, q_records, output, count),
            max_instructions=5_000_000)
        self.assertEqual(result, count)
        live = [struct.unpack('<4I', self.fixture.h.read(output + index * 16, 16))
                for index in range(count)]
        self.assertEqual(live, [(row[0], row[1], row[3], row[4]) for row in expected])
        self.assertEqual([row[0] for row in live], [row['key'] for row in node['rows']])
        for index in {0, count - 1}:
            output = self.fixture.h.alloc(16)
            self.assertEqual(self.fixture.call(self.symbols['FM_StockSettingsExr2_popupReadAt'],
                             (children, records, q_children, q_records,
                              index, output)), 1)
            self.assertEqual(struct.unpack('<4I', self.fixture.h.read(output, 16)),
                             live[index])

    def test_all_30_curated_stock_entries_use_live_tables_or_explicit_data(self):
        self.assertEqual(len(self.curated_names), 30)
        self.assertEqual(len(self.actions), 29)
        self.assertEqual(len(self.popup_actions), 25)
        self.assertEqual(len(self.field_groups), 1)
        self.assertEqual(self.fixture.get(self.symbols['qfn_stock_status']), 0)
        self.assertLessEqual(set(self.curated_names), set(self.catalog))
        generated_ids = {action['id'] for action in self.actions}
        generated_ids.update(action['id'] for action in self.field_groups)
        self.assertEqual(generated_ids, set(self.curated_names))

        # ISOAUTO_SET is a stock submenu of setting fields, not an assignable
        # value action. Generate only its popup identity and read the rows live.
        group = self.field_groups[0]
        with self.subTest(action=group['id']):
            generated_groups = self._generated_field_group()
            self.assertEqual(len(generated_groups), 1)
            setting, popup, children, records, q_children, q_records = generated_groups[0]
            pointer, expected_children, expected_records, expected_q_children, expected_q_records = self._popup_tables(group['setting'])
            _, node = self._popup(group['setting'])
            self.assertEqual(setting, group['setting'])
            self.assertEqual(popup, pointer)
            self.assertEqual((children, records, q_children, q_records),
                             (expected_children, expected_records,
                              expected_q_children, expected_q_records))
            self.assertEqual([self.firmware.graph.nodes[row['child']]['setting']
                              for row in node['rows']], group['fields'])
            expected = self._expected_rows(group)
            self._assert_live_popup(group, expected)

        for ordinal, action in enumerate(self.actions):
            with self.subTest(action=action['id']):
                expected = self._expected_rows(action)
                (setting, capacity, values, _, _, children, records) = self._generated_action(ordinal)
                self.assertEqual(setting, action['setting'])
                self.assertEqual(capacity, len(expected))
                if action['source'] == 'menu':
                    pointer, expected_children, expected_records, expected_q_children, expected_q_records = self._popup_tables(action['setting'])
                    self.assertEqual(values, 0)
                    self.assertEqual((children, records), (expected_children, expected_records))
                    self._assert_live_popup(action, expected)
                else:
                    self.assertEqual((children, records), (0, 0))
                    generated = self._generated_values(ordinal, len(expected))
                    self._assert_generated_rows(generated, action)

    def test_invalid_capacity_leaves_the_output_untouched(self):
        _, children, records, q_children, q_records = self._popup_tables(
            self.popup_actions[0]['setting'])
        original = b'unchanged-output'
        output = self.fixture.h.alloc(len(original), data=original)
        self.assertEqual(self.fixture.call(self.symbols['FM_StockSettingsExr2_popupRead'],
            (children, records, q_children, q_records, output, 0)), 0xfffffffe)
        self.assertEqual(self.fixture.h.read(output, len(original)), original)

    def test_action_key_lookup_is_linear_and_skips_blank_rows(self):
        self.assertEqual(self.fixture.call(
            self.symbols['stock_action_lookup_contract'], (),
            max_instructions=100_000), 0)

    def test_every_setup_and_shooting_popup_has_a_matching_stock_action(self):
        popup_nodes = self._tree_popup_nodes()
        settings = {node['setting'] for _, _, node in popup_nodes}
        self.assertEqual(len(settings), 139)
        self.assertEqual(len(popup_nodes), 151)
        self.assertEqual(self.fixture.get(self.symbols['qfn_stock_menu_popup_source_count']),
                         len(settings))
        q_catalog = self.firmware.native_node(
            self.firmware.symbol('ui_qfn_catalog_node'))
        q_nodes = {}
        for row in generator.stock_choices.rows(self.firmware, q_catalog):
            qnode = self.firmware.native_node(row['child'])
            q_nodes[qnode[2]] = qnode
        for surface, pointer, node in popup_nodes:
            binding = self.fixture.call(
                self.symbols['qfn_stock_binding_for_setting'], (node['setting'],))
            self.assertNotEqual(binding, 0,
                                f'{surface} popup {pointer:#x}, setting {node["setting"]:#x}')
            popup = self.firmware.native_node(pointer)
            qnode = q_nodes.get(node['setting'])
            q_children, q_records = (qnode[6], qnode[7]) if qnode else (0, 0)
            for first in range(0, len(node['rows']), 32):
                result = self.fixture.call(
                    self.symbols['stock_popup_action_compare'],
                    (binding, popup[6], popup[7], q_children, q_records, first, 32),
                    max_instructions=100_000_000)
                self.assertEqual(result, 0,
                                 f'{surface} popup {pointer:#x}, setting {node["setting"]:#x}, '
                                 f'choices {first}:{first + 32}; '
                                 'bitmask: count=1, key=2, caption=4, artwork=8, current=16')


if __name__ == '__main__':
    unittest.main()
