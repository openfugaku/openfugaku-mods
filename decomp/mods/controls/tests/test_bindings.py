"""Execute native bindings with explicit UI RAM and isolated action sinks."""
import json
import os
import re
from pathlib import Path
import struct
import unittest

import pytest

ROOT = Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from tools.walkthroughs.inventory import Inventory


class NativeBindingsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = modtest.shared('x70-release')
        cls.inventory = Inventory(cls.build)

    def controls_fixture(self):
        # The stock Q/Fn catalog is registered at FM_BootBackground. The
        # isolated harness does not run the camera's storage boot or its
        # settings timer, and has no UI task: tests run posts explicitly.
        return NativeFixture(
            self.build, extra_sections=('overlay4a', 'overlay4b'),
            max_instructions=100_000_000, max_init_instructions=100_000_000,
            stages=('overlays',), menu_posts='record',
            skip_initializers=(('fujimod', 'fujimod_settings_boot'), ('fujimod', 'fujimod_init'),
                               ('lib-settings', 'background')),
        )

    def binding_id(self, fixture, name):
        text = fixture.h.alloc(len(name) + 1)
        fixture.h.write(text, name.encode() + b'\0')
        value = fixture.call(self.inventory.symbols['fujimod_binding_from_name'], (text,))
        self.assertNotEqual(fixture.call(self.inventory.symbols['bindings_action'], (value,)),
                            0xffffffff)
        return value

    def control_place(self, row):
        """A control's place among the rows, from the row handle its FUNCTION has."""
        from decomp.tools.mod_menu_control_rows import place_of
        symbols = self.inventory.symbols
        controls = self.inventory.binding_choices[symbols['bindings_action_row']]['accepted_apply']['controls']
        return next(place_of(control['function_item']) for control in controls
                    if control['row_owner'] == symbols[row])

    def action_record(self, fixture, name):
        """The enrollment record a binding's saved name resolves to."""
        text = fixture.h.alloc(len(name) + 1)
        fixture.h.write(text, name.encode() + b'\0')
        return fixture.call(self.inventory.symbols['x70_qfn_binding_named'], (text,))

    def action_record_for(self, fixture, binding):
        name = fixture.call(self.inventory.symbols['fujimod_binding_name'], (binding,))
        return fixture.call(self.inventory.symbols['x70_qfn_binding_named'], (name,))

    def test_native_menu_declarations_initialize(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        self.assertEqual(fixture.get(symbols['x70_menu_status']), 0)
        self.assertEqual(fixture.get(symbols['x70_mod_settings_status']), 0)
        self.assertEqual(fixture.get(symbols['qfn_stock_status']), 0)
        # The standard set must retain both pages after adding the bindings
        # editor; Fn transport cannot permanently consume a card-page slot.
        for name in ('bindings_control_page', 'recipes_slot_page'):
            if name in symbols:
                self.assertNotEqual(fixture.call(symbols['x70_menu_item_node'], (symbols[name],)), 0)

    def test_native_action_captions_come_from_the_camera_resource(self):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        text = fixture.h.alloc(64, data='HIGHLIGHT TONE\0'.encode('utf-16le'))
        fixture.h.stub(symbols['ov48b_resource_text'], lambda call: text,
            label='Explicit native language-catalog caption for the action label regression')
        index = next(i for i, action in enumerate(stock_actions('x70-110'),1)
                     if action['id']=='highlight')
        caption = fixture.call(symbols['x70_menu_internal_choice_name'],
            (symbols['bindings_row_af_ae_lock_button'], index))
        self.assertEqual(fixture.h.read(caption,64).split(b'\0',1)[0],b'HIGHLIGHT TONE')

    def test_control_picker_uses_assignable_action_ids_in_registry_order(self):
        fixture=self.controls_fixture()
        symbols=self.inventory.symbols
        # FUNCTION's record names the choices; a button's own row lists them.
        choices=self.inventory.binding_choices[symbols['bindings_action_row']]
        owner=symbols['bindings_row_af_ae_lock_button']
        count=fixture.call(symbols['x70_menu_internal_choice_count'],(owner,))
        self.assertEqual(count,choices['count'])
        first=1+len(choices['native_owners'])
        for offset,action in enumerate(choices['mod_actions']):
            binding=self.binding_id(fixture,action['name'])
            action_id=fixture.call(symbols['bindings_action'],(binding,))
            if action['kind']=='declared':
                self.assertEqual(action_id,action['action_id'],action['name'])
            else:
                self.assertEqual(binding,action['binding_id'],action['name'])
            caption=fixture.call(symbols['x70_menu_internal_choice_name'],(owner,first+offset))
            label=fixture.h.alloc(48)
            self.assertEqual(fixture.call(symbols['bindings_action_label'],(binding,label,48)),1)
            self.assertEqual(fixture.h.read(caption,48).split(b'\0',1)[0],
                             fixture.h.read(label,48).split(b'\0',1)[0],action['name'])

    def test_function_list_identity_queries_do_not_read_action_values(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        expected = self.inventory.binding_choices[symbols['bindings_action_row']]
        place = self.control_place('bindings_row_af_ae_lock_button')
        selected = fixture.call(symbols['FM_ControlBinding_function'], (place,))
        self.assertGreaterEqual(selected, 0)
        self.assertLess(selected, expected['count'])
        reads = []
        fixture.h.stub(symbols['FM_Action_get'],
            lambda ctx: reads.append(ctx.arg(0)) or 1,
            label='Action value queries are not needed to enumerate identities')
        fixture.h.stub(symbols['FM_Action_find'],
            lambda ctx: reads.append(ctx.arg(0)) or 0xffffffff,
            label='Known action IDs do not search provider name catalogs')
        count = fixture.call(symbols['FM_ControlBinding_functionCount'], (place,))
        self.assertEqual(count, expected['count'])
        self.assertEqual(fixture.call(symbols['FM_ControlBinding_function'], (place,)), selected)
        self.assertEqual(reads, [])

    def test_computed_function_apply_emits_menu_change_without_native_redraw(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        fixture.put(symbols['frame_policy'] + 0xce08, 3)
        settings = symbols['fujimod_bindings_settings']
        saves, redraws, changes = [], [], []
        fixture.h.stub(symbols['FM_NativeSettingsRequestSave'],
            lambda ctx: saves.append(ctx.arg(0)) or len(saves),
            label='Explicit SD save-request sink')
        fixture.h.stub(symbols['x70_menu_refresh'],
            lambda ctx: redraws.append(True) or 0,
            label='Native-menu redraw boundary')
        fixture.h.stub(symbols['FM_MenuChanged_emit'],
            lambda ctx: changes.append(True) or 0,
            label='Focalized menu-change notification')

        # Controls_item(0, 0) is the first real computed control row. The
        # action id carries that row handle in its high half, as FM_Id_make
        # does for every computed action item.
        item = fixture.call(symbols['Controls_item'], (0, 0))
        self.assertNotEqual(item, 0)
        action = fixture.call(symbols['FM_Action_find'],
                              (fixture.h.alloc(19, data=b'bindings_function\0'),))
        self.assertNotEqual(action, 0xffffffff)
        action = (item << 16) | (action & 0xffff)
        self.assertEqual(fixture.call(symbols['FM_Action_apply'], (action, 1)), 0)
        self.assertEqual(fixture.get(symbols['fujimod_bindings']), self.binding_id(fixture, 'af_mode'))
        self.assertEqual(saves, [settings])
        self.assertEqual(changes, [True])
        self.assertEqual(redraws, [], 'computed tree rows use FM_MenuChanged, not stock redraw')

        # Stock's record for the row commits through the same action. Only a row
        # of a control's page redraws the menu: its function decides which
        # positions the page lists.
        from tools.focalized_ui.observation import MenuChoices, MenuItem
        owner = symbols['bindings_row_af_ae_lock_button']
        choices = fixture.get(owner + MenuItem.dynamic_choices.offset)
        callback = fixture.get(choices + MenuChoices.apply.offset)
        self.assertNotEqual(callback, 0)
        fixture.call(callback, (owner, 0))
        self.assertEqual(saves, [settings, settings])
        self.assertEqual(changes, [True, True])
        commit = fixture.get(choices + MenuChoices.commit.offset)
        fixture.call(commit, (owner, 0))
        self.assertEqual(redraws, [])
        fixture.call(commit, (symbols['bindings_action_row'], 0))
        self.assertEqual(redraws, [True])

    def test_ring_extra_choice_has_one_persistence_owner_and_survives_bindings_load(self):
        declarations=modtest.mod.check_stock_choice_persistence((self.build/'mods.elf').read_bytes())
        ring=next(value for value in declarations if value['settings_key']=='control_ring')
        key=ring['first_key']+ring['values'].index('exposure_compensation')
        fixture=self.controls_fixture()
        symbols={**self.inventory.camera_catalog.stock_symbols(),**self.inventory.symbols}
        settings=symbols['x70_stock_choice_settings']
        bindings=symbols['fujimod_bindings_settings']
        fixture.call(symbols['ui_apply_setting'],(ring['setting'],key))

        def encode(owner):
            output=fixture.h.alloc(8192)
            writer=fixture.h.alloc(36,data=struct.pack('<9I',output,8192,0,0,1,0,0,0,0))
            self.assertEqual(fixture.call(fixture.get(owner+12),(writer,)),0)
            length=fixture.call(symbols['x70_json_finish'],(writer,))
            return fixture.h.read(output,length)

        snapshot=encode(settings)
        self.assertIn({'setting':'control_ring','value':'exposure_compensation'},
                      json.loads(snapshot)['current']['values'])
        self.assertNotIn('control_ring',json.loads(encode(bindings)))
        raw=b'{}';pointer=fixture.h.alloc(len(raw)+1,data=raw+b'\0')
        self.assertEqual(fixture.call(fixture.get(bindings+8),(pointer,len(raw))),1)
        self.assertEqual(fixture.call(symbols['ui_setting_current_value'],(ring['setting'],)),key)
        # The old per-binding route cannot publish an extra native choice.
        raw=b'{"control_ring":{"action":"exposure_compensation"}}'
        pointer=fixture.h.alloc(len(raw)+1,data=raw+b'\0')
        self.assertEqual(fixture.call(fixture.get(bindings+8),(pointer,len(raw))),0xffffffea)
        self.assertEqual(fixture.call(symbols['ui_setting_current_value'],(ring['setting'],)),key)

    def test_ring_rows_resolve_to_their_saved_action_names(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        declarations = modtest.mod.check_stock_choice_persistence((self.build / 'mods.elf').read_bytes())
        ring = next(value for value in declarations if value['settings_key'] == 'control_ring')
        owner = symbols['bindings_action_row']
        declared = [action['name'] for action in self.inventory.binding_choices[owner]['mod_actions']
                    if action['kind'] == 'declared']
        names = ring['values'][1:]
        self.assertEqual(names, [*declared, 'snap_focus', 'snap_focus_distance'])
        bindings = symbols['fujimod_ring_bindings']
        for slot, name in enumerate(names):
            expected = fixture.get(bindings + slot * 4)
            saved_name = fixture.call(symbols['fujimod_binding_name'], (expected,))
            self.assertNotEqual(expected, 0, name)
            self.assertEqual(fixture.h.read(saved_name, len(name) + 1), name.encode() + b'\0', name)

        # This focused build includes controls' own declared actions. Other
        # ring rows remain hidden until their implementing mods are selected.
        available = 0
        for name in names:
            slot = names.index(name)
            expected = fixture.get(bindings + slot * 4)
            if not fixture.call(symbols['bindings_action_present'], (expected,)):
                continue
            available += 1
            key = ring['first_key'] + ring['values'].index(name)
            fixture.call(symbols['ui_apply_setting'], (ring['setting'], key))
            self.assertEqual(fixture.get(symbols['bindings_ring_value']), key, name)
            self.assertEqual(fixture.call(symbols['ui_setting_current_value'],
                                         (ring['setting'],)), key, name)
        self.assertGreater(available, 0)

    def test_native_editor_commits_request_save_and_encode_the_selected_control(self):
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        fixture.put(symbols['frame_policy'] + 0xce08, 3)
        settings = symbols['fujimod_bindings_settings']
        requests = []
        fixture.h.stub(symbols['FM_NativeSettingsRequestSave'],
            lambda ctx: requests.append(ctx.arg(0)) or len(requests),
            label='Explicit SD save-request sink; native editor and codecs execute')
        fixture.h.stub(symbols['x70_menu_redraw'], lambda ctx: 0,
            label='Explicit redraw boundary: a stock-parent row posts to the UI task')
        # The AE/AF button defaults to SNAP FOCUS. Start explicitly at STOCK
        # so accepting STOCK exercises an unchanged native transaction.
        initial = b'{"af_ae_lock_button":{"action":"stock"}}'
        text = fixture.h.alloc(len(initial) + 1, data=initial + b'\0')
        self.assertEqual(fixture.call(fixture.get(settings + 8), (text, len(initial))), 1)
        white_balance = self.binding_id(fixture, 'white_balance')

        def open_control(name):
            fixture.put(symbols['menu_cursor'], symbols['ui_button_dial_menu_node'])
            owner = symbols['bindings_row_' + name]
            self.assertEqual(fixture.call(symbols['x70_menu_internal_prepare_open'], (owner,)), 1)

        def commit(name, option, changed=True):
            owner = symbols[name]
            if (name == 'bindings_action_row' or name.startswith('bindings_row_')) and option:
                # Persisted vocabulary IDs include actions from sibling bodies;
                # native picker keys are indices of this build's visible rows.
                choices = symbols['fujimod_binding_choices']
                count = fixture.call(symbols['x70_menu_internal_choice_count'], (owner,))
                for index in range(count):
                    # struct x70_setting_choice is {name, value, description}.
                    if fixture.get(choices + 12 * index + 4) == option:
                        option = index
                        break
                else:
                    self.fail(f'Assigned binding {option} is absent from native picker')
            node = fixture.call(symbols['x70_menu_item_node'], (owner,))
            fixture.put(symbols['menu_cursor'], node)
            fixture.put(symbols['menu_cursor'] + self.inventory.menu['cursor_active'], 1)
            setting = fixture.call(symbols['x70_menu_item_setting'], (owner,))
            count = len(requests)
            fixture.call(symbols['x70_mod_setting_apply'], (setting, option))
            fixture.call(symbols['x70_mod_setting_input'], (2, 0, 0x1d, setting))
            self.assertEqual(requests[count:], [settings] if changed else [], name)

        def value_name(choice):
            key = fixture.call(symbols['action_key'], (action, choice))
            name = fixture.call(symbols['action_name'], (action, key))
            return fixture.h.read(name, 64).split(b'\0', 1)[0].decode()

        def encoded():
            output = fixture.h.alloc(8192)
            writer = fixture.h.alloc(36, data=struct.pack('<9I', output, 8192, 0, 0, 1, 0, 0, 0, 0))
            self.assertEqual(fixture.call(fixture.get(settings + 12), (writer,)), 0)
            length = fixture.call(symbols['x70_json_finish'], (writer,))
            return json.loads(fixture.h.read(output, length))

        # Buttons choose their function directly in the row's own popup.
        commit('bindings_row_af_ae_lock_button', 0, changed=False)
        self.assertEqual(encoded(), {'version': 3, 'af_ae_lock_button': {'action': 'stock'}})
        commit('bindings_row_af_ae_lock_button', white_balance)
        action = self.action_record(fixture, 'white_balance')
        setting = fixture.get(action + self.inventory.qfn['setting'])
        fixture.h.stub(fixture.get(setting + 32), 0, label='Explicit choice-row availability')
        unavailable = [False]
        fixture.h.stub(fixture.get(setting + 36), lambda ctx: 2 if unavailable[0] else 0,
                       label='Explicit choice-value availability')
        document = encoded()
        self.assertEqual(document['af_ae_lock_button'], {'action': 'white_balance'})
        self.assertNotIn('exposure_compensation_dial', document)
        commit('bindings_row_af_ae_lock_button', white_balance, changed=False)
        self.assertEqual(encoded(), document)
        # A position row has its own chosen value but shares the same save owner.
        fixture.put(symbols['menu_cursor'], 0)
        open_control('exposure_compensation_dial')
        commit('bindings_action_row', white_balance)
        current = fixture.call(symbols['x70_menu_internal_choice_current'], (symbols['bindings_position_0'],))
        choice = (current + 1) % fixture.call(symbols['action_count'], (action,))
        commit('bindings_position_0', choice)
        document = encoded()
        self.assertEqual(document['exposure_compensation_dial']['action'], 'white_balance')
        self.assertEqual(len(document['exposure_compensation_dial']['positions']), 19)
        self.assertEqual(document['exposure_compensation_dial']['positions'][0], value_name(choice))
        # Metering on the EV dial may reuse another stop's value even if the
        # live camera currently reports that value unavailable.
        fixture.put(symbols['menu_cursor'], 0)
        open_control('exposure_compensation_dial')
        photometry = self.binding_id(fixture, 'photometrymode')
        commit('bindings_action_row', photometry)
        action = self.action_record(fixture, 'photometrymode')
        setting = fixture.get(action + self.inventory.qfn['setting'])
        current = fixture.call(symbols['x70_menu_internal_choice_current'], (symbols['bindings_position_0'],))
        duplicate = fixture.call(symbols['x70_menu_internal_choice_current'], (symbols['bindings_position_18'],))
        self.assertNotEqual(current, duplicate)
        unavailable[0] = True
        self.assertEqual(fixture.call(symbols['x70_menu_internal_choice_allowed'],
                                      (symbols['bindings_position_0'], duplicate)), 1)
        commit('bindings_position_0', duplicate)
        positions = encoded()['exposure_compensation_dial']['positions']
        self.assertEqual(positions[0], positions[18])

    def test_change_indicator_uses_native_iso_renderer_and_registered_value_artwork(self):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(),**self.inventory.symbols}
        requests,resources = [],[]
        for name in ('overlay_set_palette_components','overlay_select_panel_font',
                     'x70_osd_image_in_group','x70_menu_redraw'):
            fixture.h.stub(symbols[name],lambda call:0,
                label='Explicit indicator drawing boundary: '+name)
        handled = [1]
        def render(call):
            requests.append(struct.unpack('<3I',call.read(call.arg(0),12)))
            return handled[0]
        fixture.h.stub(symbols['overlay_draw_general_choice_value'],render,
            label='Explicit native value-renderer sink; inspect its setting and key')
        fixture.h.stub(symbols['x70_resources_tree_item'],
            lambda call:resources.append(struct.unpack('<I',call.read(call.arg(0)+4,4))[0]) or 0,
            label='Explicit fallback resource-renderer sink')
        # The indicator's timeout is the fixture's recorded kernel timer start.
        fixture.put(symbols['frame_policy']+0xce08,3)
        fixture.put(symbols['menu_cursor']+self.inventory.menu['cursor_active'],0)
        # Whether Focal's shooting layer is on screen: nothing of Focal's is
        # drawn over live view here, so its subscriber declines the change and
        # the stock indicator draws it.
        layer = [0]
        fixture.h.stub(symbols['Focalized_shootingLayerShown'],lambda call:layer[0],
            label='Shooting layer on screen or not')
        actions = stock_actions('x70-110')
        for name,indices in (('iso',(0,-1)),('highlight',(0,))):
            action = next(action for action in actions if action['id']==name)
            # The indicator is told the action by its id and the option by its key.
            id = fixture.call(symbols['bindings_action'],(self.binding_id(fixture,name),))
            self.assertNotEqual(id,0xffffffff)
            for index in indices:
                index %= len(action['values'])
                fixture.call(symbols['bindings_indicate'],(id,index))
                self.assertEqual(fixture.get(symbols['bindings_indicator_shown']),1)
                fixture.call(symbols['raster_indicator'])
                self.assertEqual(requests[-1][1:],(action['setting'],action['values'][index]['key']))
                self.assertEqual(fixture.get(symbols['bindings_indicator_key']),index)
            handled[0] = 0
        self.assertTrue(resources,'A native-only assignment must still have indicator artwork')
        highlight = next(action for action in actions if action['id']=='highlight')
        self.assertIn(highlight['values'][0]['primary'],resources)
        self.assertEqual(fixture.call(symbols['Focal_BannersShown']),0)
        # With the layer up, Focal presents the change as a banner and the
        # stock indicator hides instead of drawing it again.
        layer[0] = 1
        id = fixture.call(symbols['bindings_action'],(self.binding_id(fixture,'highlight'),))
        fixture.call(symbols['bindings_indicate'],(id,0))
        self.assertEqual(fixture.get(symbols['Focalized_observedSettingChange']),highlight['setting'])
        self.assertEqual(fixture.get(symbols['Focalized_observedSettingChangeKey']),
                         highlight['values'][0]['key'])
        self.assertEqual(fixture.get(symbols['bindings_indicator_shown']),0)
        self.assertEqual(fixture.call(symbols['Focal_BannersShown']),1)

    def test_stock_value_query_keeps_its_result_and_bounded_dispatch_cost(self):
        fixture = self.controls_fixture()
        result = fixture.h.alloc(4, data=struct.pack('<I', 0x12345678))
        # Every stock value read visits this receiver. Its cost must remain
        # small with the full enrolled catalog, and leave stock fallback alone.
        self.assertEqual(fixture.call(self.inventory.symbols['x70_qfn_current'],
                                     (0x43, result), max_instructions=512), 0)
        self.assertEqual(fixture.get(result), 0x12345678)

    def test_last_action_queries_fit_a_native_menu_event(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        owner = symbols['bindings_row_af_ae_lock_button']
        setting = fixture.call(symbols['x70_menu_item_setting'], (owner,))
        count = fixture.call(symbols['x70_menu_internal_choice_count'], (owner,))
        # Query the far end with the full catalog loaded. Recounting all
        # dynamic choices at every key comparison prevents a menu from settling.
        self.assertEqual(fixture.call(symbols['x70_mod_setting_availability'],
                                     (setting, count - 1), max_instructions=500_000), 0)
        self.assertNotEqual(fixture.call(symbols['x70_mod_setting_value_resource'],
                                        (setting, count - 1), max_instructions=500_000), 0)

    def test_largest_choice_catalog_supports_bounded_value_lookups(self):
        fixture = self.controls_fixture()
        symbols, layout = self.inventory.symbols, self.inventory.qfn
        choices = []
        for index in range(fixture.get(layout['used'])):
            action = fixture.get(layout['bindings'] + 4 * index)
            if fixture.get(action + layout['choices']):
                count = fixture.call(symbols['action_count'], (action,))
                choices.append((count, action))
        count, action = max(choices)
        self.assertLessEqual(count, self.inventory.items[symbols['bindings_position_0']]['choice_capacity'])
        key = fixture.call(symbols['action_key'], (action, count - 1), max_instructions=500_000)
        self.assertEqual(fixture.call(symbols['action_index'], (action, key),
                                      max_instructions=500_000), count - 1)
        # struct x70_qfn_binding: action (8), owner (4), name (4).
        id = fixture.call(symbols['FM_Action_find'], (fixture.get(action + 12),))
        self.assertNotEqual(id, 0xffffffff)
        # The same lookups by id stay bounded: finding an option by its key
        # or its saved name does not read every option of the action.
        self.assertEqual(fixture.call(symbols['FM_Action_optionIndex'], (id, key),
                                      max_instructions=500_000), count - 1)
        name = fixture.h.alloc(64)
        self.assertEqual(fixture.call(symbols['action_option_name_at'], (id, count - 1, name, 64),
                                      max_instructions=500_000), 1)
        self.assertEqual(fixture.call(symbols['action_named_key'], (id, name),
                                      max_instructions=500_000), key)

    def test_value_picker_can_hold_every_enrolled_choice_catalog(self):
        capacity = self.inventory.items[self.inventory.symbols['bindings_position_0']]['choice_capacity']
        enrolled = [item['choice_capacity'] for item in self.inventory.items.values()
                    if 'fn' in item['surfaces'] and 'native' not in item]
        self.assertGreaterEqual(capacity, max(enrolled))

    def test_fn_transport_and_card_page_activate_their_own_root(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        roots = self.inventory.camera_catalog.stock_symbols()['menu_tree_roots']
        fn_root = roots + 4 * 0xa6
        page_owner = symbols['bindings_control_page']
        opener = symbols['bindings_row_focus_mode_selector']
        self.assertTrue(self.inventory.items[page_owner]['page'])
        page_node = fixture.call(symbols['x70_menu_item_node'], (page_owner,))
        menu_id = self.inventory.camera_catalog.menu_layout.fields['menu_id']
        self.assertEqual(fixture.call(symbols['x70_menu_internal_prepare_open'], (opener,)), 1)
        page_root = roots + 4 * fixture.get(page_node + menu_id)
        self.assertNotEqual(page_root, fn_root, 'A card page must not claim the reserved Fn transport slot')
        self.assertEqual(fixture.get(page_root), page_node)
        self.assertEqual(fixture.get(fn_root), symbols['x70_qfn_fn_view'])
        name = b'surround_view\0' if 'shape_surround_item' in symbols else b'iso\0'
        key = fixture.h.alloc(len(name))
        fixture.h.write(key, name)
        binding = fixture.call(symbols['x70_qfn_binding_named'], (key,))
        requests = []
        fixture.h.stub(symbols['x70_qfn_native_open_picker'],
            lambda ctx: requests.append(ctx.arg(0)) or 0,
            label='Isolated native picker activation sink; root ownership runs unchanged')
        self.assertEqual(fixture.call(symbols['x70_qfn_open_picker'], (binding, 0)), 0)
        self.assertEqual(requests, [0xa6])
        self.assertEqual(fixture.get(fn_root), symbols['x70_qfn_fn_view'])
        self.assertEqual(fixture.get(page_root), page_node, 'Fn activation must leave the card root intact')
        self.assertEqual(fixture.call(symbols['x70_menu_internal_prepare_open'], (opener,)), 1)
        self.assertEqual(fixture.get(page_root), page_node)
        self.assertEqual(fixture.get(fn_root), symbols['x70_qfn_fn_view'], 'Opening the card must leave Fn transport intact')
        self.assertEqual(fixture.get(symbols['x70_menu_status']), 0)

    def test_enrolled_mod_captions_use_their_text_resources(self):
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        for name, owner, expected in (('aspect_ratio', 'shape_aspect_item', 'ASPECT RATIO'),
                                      ('surround_view', 'shape_surround_item', 'SURROUND VIEW')):
            if owner not in symbols:
                continue
            key = fixture.h.alloc(len(name) + 1)
            fixture.h.write(key, name.encode() + b'\0')
            binding = fixture.call(symbols['x70_qfn_binding_named'], (key,))
            self.assertNotEqual(binding, 0)
            caption = fixture.call(symbols['action_label'], (binding,))
            self.assertEqual(fixture.h.read(caption, len(expected) + 1), expected.encode() + b'\0')
            if name == 'surround_view':
                node = fixture.call(symbols['x70_menu_item_node'], (symbols[owner],))
                layout = self.inventory.camera_catalog.menu_layout
                children = fixture.get(node + layout.fields['item_array'])
                records = fixture.get(node + layout.fields['handlers_pointer'])
                row = next(index for index in range(4)
                           if fixture.get(children + index * layout.row_size + layout.row_key) == 0)
                resource = fixture.get(records + row * layout.caption_words * 4 + 4)
                caption = fixture.call(
                    symbols['x70_action_resource_caption'], (resource, 0))
                self.assertEqual(fixture.h.read(caption, 6), b'BLACK\0')

    def test_position_pickers_draw_text_not_artwork(self):
        # Artwork-only position values drew as blank rows on the camera.
        fixture = self.controls_fixture()
        symbols = self.inventory.symbols
        name = 'surround_view' if 'shape_surround_item' in symbols else 'iso'
        binding_id = self.binding_id(fixture, name)
        fixture.call(symbols['fujimod_binding_set'], (6, binding_id))
        binding = self.action_record(fixture, name)
        key = fixture.call(symbols['action_key'], (binding, 0))
        node = fixture.get(binding + self.inventory.qfn['choices'])
        layout = self.inventory.camera_catalog.menu_layout
        children = fixture.get(node + layout.fields['item_array'])
        records = fixture.get(node + layout.fields['handlers_pointer'])
        row = next(index for index in range(25)
                   if fixture.get(children + index * layout.row_size + layout.row_key) == key)
        artwork = fixture.get(records + row * layout.caption_words * 4)
        resources = {fixture.call(symbols['x70_menu_choice_resource'], (symbols[name], 0))
                     for name in ('bindings_position_0', 'bindings_position_1', 'bindings_position_2')}
        self.assertEqual(len(resources), 1)
        self.assertNotIn(artwork, resources | {0})

    def test_manual_virtual_position_and_return_to_physical_position(self):
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        def call(name, *args):
            return fixture.call(symbols[name], args)
        table = symbols['fujimod_controls']
        # Generated struct fujimod_control is 16 bytes on ARM. Find the two-key
        # group, rather than depending on its order among compiled controls.
        count = self.inventory.symbol_sizes['fujimod_controls'] // 16
        index = next(i for i in range(count)
                     if fixture.h.read(table + i * 16 + 2, 1)[0] == 2)
        call('ui_setting_mode_flag_set', 0x535)
        name = fixture.h.alloc(16)
        fixture.h.write(name, b'iso\0')
        binding = call('fujimod_binding_from_name', name)
        self.assertNotEqual(binding, 0)
        call('fujimod_binding_set', index, binding)
        self.assertEqual(call('ui_setting_mode_flag_is_set', 0x534), 0)
        self.assertEqual(call('ui_setting_mode_flag_is_set', 0x535), 1)
        key_filter = symbols['FM_Input_keyFilterDispatch']
        for key in (0x534, 0x535, 0x534):
            self.assertEqual(fixture.call(key_filter, (key, 0, 0)), 1)
            for _ in range(3):
                self.assertEqual(call('ui_setting_mode_flag_is_set', 0x534), 0)
                self.assertEqual(call('ui_setting_mode_flag_is_set', 0x535), 1)
        # Returning STOCK restores the remembered physical AUTO notch.
        call('fujimod_binding_set', index, 0)
        self.assertEqual(call('ui_setting_mode_flag_is_set', 0x534), 1)
        self.assertEqual(call('ui_setting_mode_flag_is_set', 0x535), 0)
        self.assertEqual(fixture.call(key_filter, (0x534, 0, 0)), 0)
        # A later STOCK move is still physical input. Rebinding and restoring
        # must use that new notch, not the last position seen while assigned.
        self.assertEqual(fixture.call(key_filter, (0x535, 0, 0)), 0)
        call('ui_setting_mode_flag_clear', 0x534)
        call('ui_setting_mode_flag_set', 0x535)
        call('fujimod_binding_set', index, binding)
        call('fujimod_binding_set', index, 0)
        self.assertEqual(call('ui_setting_mode_flag_is_set', 0x534), 0)
        self.assertEqual(call('ui_setting_mode_flag_is_set', 0x535), 1)

    def test_virtual_shutter_aperture_and_focus_follow_native_values(self):
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        def call(name, *args):
            return fixture.call(symbols[name], args)
        table = symbols['fujimod_controls']
        size = self.inventory.symbol_sizes['fujimod_controls']
        controls = {}
        for index in range(size // 16):
            kind, own, count, source, keys, codes, decrease, increase = struct.unpack(
                '<BbBBIIHH', fixture.h.read(table + 16 * index, 16))
            controls[source] = (index, count, keys)
        def flags(source, expected):
            _, count, keys = controls[source]
            values = struct.unpack('<' + str(count) + 'H', fixture.h.read(keys, count * 2))
            self.assertEqual([key for key in values if call('ui_setting_mode_flag_is_set', key)], [expected])
        for source in (2, 3, 4):
            call('fujimod_binding_set', controls[source][0], self.binding_id(fixture, 'iso'))
        call('ui_setting_mode_flag_set', 0x31b)
        call('ui_setting_mode_flag_set', 0x400)
        fixture.h.write(symbols['g_00c9bef0'] + 0x180, b'\x7f')
        fixture.put(symbols['ui_input_settings'] + 0xb0, call('configuration_encode_numeric_setting', 25000))
        flags(2, 0x31b)  # Metered speed cannot move the virtual A notch.
        call('ui_setting_mode_flag_clear', 0x31b)
        flags(2, 0x320)  # 1/250 from the native exposure code.
        # Preserve a two-thirds correction without moving the base notch or
        # compounding the correction on repeated native flag reads.
        speed = call('configuration_encode_numeric_setting', 25000)
        fixture.h.write(symbols['g_00c9bef0'] + 0x180, b'\x81')
        fixture.put(symbols['ui_input_settings'] + 0xb0, speed + 2)
        for _ in range(3):
            flags(2, 0x320)
            self.assertEqual(fixture.get(symbols['ui_input_settings'] + 0xb0), speed + 2)
            self.assertEqual(fixture.h.read(symbols['g_00c9bef0'] + 0x180, 1), b'\x81')
        fixture.h.write(symbols['g_00c9bef0'] + 0x180, b'\x7f')
        _, shutter_count, shutter_keys = controls[2]
        shutter_codes = struct.unpack('<I', fixture.h.read(table + 16 * controls[2][0] + 8, 4))[0]
        for notch in range(1, shutter_count):
            key = struct.unpack('<H', fixture.h.read(shutter_keys + 2 * notch, 2))[0]
            raw = struct.unpack('<i', fixture.h.read(shutter_codes + 4 * notch, 4))[0]
            if raw in (-1, -200):
                call('ui_setting_mode_flag_set', key)
                # The logical B/T mode survives an arbitrary current speed.
                fixture.put(symbols['ui_input_settings'] + 0xb0, 41)
                flags(2, key)
                call('ui_setting_mode_flag_clear', key)
            else:
                fixture.put(symbols['ui_input_settings'] + 0xb0,
                            call('configuration_encode_numeric_setting', raw & 0xffffffff))
                flags(2, key)
        flags(3, 0x400)
        call('ui_setting_mode_flag_clear', 0x400)
        # Explicit profile RAM input: this isolated routine test has no RTOS
        # storage worker. The getter itself still executes unmodified stock.
        fixture.h.write(symbols['g_00c9bef0'] + 0x1c, struct.pack('<H', 800))
        self.assertEqual(call('ui_setting_get_current_profile_value_forward', 0x289, 0), 800)
        flags(3, 0x506)  # f/8 from the native aperture value.
        _, aperture_count, aperture_keys = controls[3]
        aperture_codes = struct.unpack('<I', fixture.h.read(table + 16 * controls[3][0] + 8, 4))[0]
        for notch in range(1, aperture_count):
            key = struct.unpack('<H', fixture.h.read(aperture_keys + 2 * notch, 2))[0]
            raw = fixture.h.read(aperture_codes + 4 * notch, 4)
            fixture.h.write(symbols['g_00c9bef0'] + 0x1c, raw[:2])
            flags(3, key)
        for mode, key in ((0, 0x20), (1, 0x1e), (4, 0x1e), (5, 0x1f), (8, 0x1f)):
            fixture.put(symbols['ui_input_settings'] + 0x54, mode)
            flags(4, key)

    def test_bound_button_consumes_repeats_and_paired_release_across_menu_entry(self):
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        # Isolate key ownership from setting dispatch/timers. Whole-workflow
        # effects are checked separately by the illustrated native guides.
        binding = self.binding_id(fixture, 'iso')
        presses=[]
        fixture.h.stub(symbols['bindings_action_open'],
            lambda ctx: presses.append((ctx.arg(0),1)) or 0, label='Isolated key-ownership picker sink')
        fixture.h.stub(symbols['bindings_indicate'], label='Isolated button indicator sink')
        table = symbols['fujimod_controls']
        size = self.inventory.symbol_sizes['fujimod_controls']
        index = next(i for i in range(size // 16)
                     if struct.unpack('<H', fixture.h.read(table + 16 * i + 14, 2))[0] == 529)
        fixture.call(symbols['fujimod_binding_set'], (index, binding))
        fixture.put(symbols['frame_policy'] + 0xce08, 3)
        key_filter = symbols['FM_Input_keyFilterDispatch']
        applied = symbols['fujimod_binding_actions_applied']
        for phase in (0, 0x40, 0):
            self.assertEqual(fixture.call(key_filter, (529, 0, phase)), 1)
            self.assertEqual(presses, [(binding,1)])
        fixture.put(symbols['menu_cursor'] + 0x1368, 1)
        self.assertEqual(fixture.call(key_filter, (529, 0, 0x40)), 1)
        fixture.call(symbols['fujimod_binding_set'], (index, 0))
        self.assertEqual(fixture.call(key_filter, (529, 0, 0x40)), 1)
        self.assertEqual(presses, [(binding,1)])
        self.assertEqual(fixture.call(key_filter, (529, 0, 0x80)), 1)
        self.assertEqual(fixture.call(key_filter, (529, 0, 0)), 0)
        self.assertEqual(presses, [(binding,1)])
        fixture.put(symbols['menu_cursor'] + 0x1368, 0)
        fixture.call(symbols['fujimod_binding_set'], (index, binding))
        self.assertEqual(fixture.call(key_filter, (529, 0, 0)), 1)
        self.assertEqual(fixture.call(key_filter, (529, 0, 0x80)), 1)
        self.assertEqual(presses, [(binding,1),(binding,1)])

    def test_reassigned_turning_control_consumes_companion_messages_without_another_action(self):
        # Native controls run 39382744798 emitted MF 528 before/after CW 526;
        # forwarding MF moved the lens away from the completed ring snap.
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        binding = self.binding_id(fixture, 'iso')
        actions = []
        fixture.h.stub(symbols['bindings_action_step'],
            lambda ctx: actions.append((ctx.arg(0), ctx.arg(1))) or 0,
            label='Isolated turning-control action sink')
        table = symbols['fujimod_controls']
        size = self.inventory.symbol_sizes['fujimod_controls']
        index = next(i for i in range(size // 16)
                     if struct.unpack('<H', fixture.h.read(table + 16 * i + 14, 2))[0] == 526)
        fixture.call(symbols['fujimod_binding_set'], (index, binding))
        fixture.put(symbols['frame_policy'] + 0xce08, 3)
        key_filter = symbols['FM_Input_keyFilterDispatch']
        for key in (528, 57, 58, 59, 60):
            for phase in (0, 0x40, 0x80):
                self.assertEqual(fixture.call(key_filter, (key, 0, phase)), 1)
        self.assertEqual(actions, [])
        self.assertEqual(fixture.call(key_filter, (526, 0, 0)), 1)
        self.assertEqual(actions, [(binding, 1)])
        fixture.put(symbols['menu_cursor'] + 0x1368, 1)
        self.assertEqual(fixture.call(key_filter, (528, 0, 0)), 0)
        fixture.put(symbols['menu_cursor'] + 0x1368, 0)
        fixture.call(symbols['fujimod_binding_set'], (index, 0))
        for key in (528, 57, 58, 59, 60):
            self.assertEqual(fixture.call(key_filter, (key, 0, 0)), 0)
        self.assertEqual(actions, [(binding, 1)])

    def test_bound_picker_reports_only_a_changed_accepted_commit(self):
        fixture=self.controls_fixture()
        symbols=self.inventory.symbols
        def call(name,*args):return fixture.call(symbols[name],args)
        binding=self.binding_id(fixture,'white_balance')
        action=self.action_record(fixture,'white_balance')
        setting=fixture.get(action+self.inventory.qfn['setting'])
        owner=fixture.get(action+self.inventory.qfn['owner'])
        identifier=call('x70_mod_setting_id_for_owner',owner)
        keys=[call('action_key',action,i) for i in range(2)]
        applied=[];indicated=[]
        fixture.h.stub(fixture.get(setting+16),keys[0],label='Isolated committed picker entry')
        fixture.h.stub(fixture.get(setting+32),0,label='Isolated picker row availability')
        fixture.h.stub(fixture.get(setting+36),0,label='Isolated picker value availability')
        fixture.h.stub(fixture.get(setting+40),lambda ctx:applied.append(ctx.arg(1)) or 0,
                       label='Isolated picker setting apply sink')
        fixture.h.stub(symbols['bindings_indicate'],lambda ctx:indicated.append(ctx.arg(1)) or 0,
                       label='Isolated change indicator sink')
        fixture.h.stub(symbols['x70_qfn_native_open_picker'],0,
                       label='Isolated native picker activation sink')
        count=fixture.get(symbols['fujimod_binding_actions_applied'])
        for kind,key,expected in ((0x1c,keys[1],0),(0x1e,keys[1],0),
                                  (0x1f,keys[0],0),(0x1f,keys[1],1)):
            self.assertEqual(call('bindings_action_open',binding),0)
            call('x70_qfn_context',1,0xa6,0,identifier,0)
            call('x70_qfn_apply',identifier,key)
            self.assertEqual(call('x70_qfn_context',2,0xa6,kind,identifier,1),expected)
            self.assertEqual(call('x70_qfn_context',2,0xa6,kind,identifier,1),0)
            self.assertEqual(fixture.get(symbols['fujimod_binding_actions_applied']),count+expected)
            self.assertEqual(applied,keys[1:] if expected else [])
            self.assertEqual(indicated,applied)
        # A subsequent ordinary Fn session belongs to its own controller.
        call('x70_qfn_context',1,0xa6,0,identifier,0)
        call('x70_qfn_apply',identifier,keys[1])
        self.assertEqual(call('x70_qfn_context',2,0xa6,0x1f,identifier,1),1)
        self.assertEqual(applied,[keys[1],keys[1]])
        self.assertEqual(indicated,[keys[1]])
        self.assertEqual(fixture.get(symbols['fujimod_binding_actions_applied']),count+1)

    def test_choice_order_availability_position_maps_and_button_picker(self):
        fixture=self.controls_fixture()
        symbols={**self.inventory.camera_catalog.stock_symbols(),**self.inventory.symbols}
        def call(name,*args):return fixture.call(symbols[name],args)
        exposure = self.binding_id(fixture, 'exposure_compensation')
        white_balance = self.binding_id(fixture, 'white_balance')
        contract=self.inventory.qfn
        action=self.action_record_for(fixture, exposure)
        setting=fixture.get(action+contract['setting'])
        def keys(binding):
            owner=self.action_record_for(fixture, binding)
            return [call('action_key',owner,i)
                    for i in range(call('action_count',owner))]
        ev, wb = keys(exposure), keys(white_balance)
        current=[ev[-1]]; disabled=[-1]; applied=[]; opened=[]
        fixture.h.stub(fixture.get(setting+16),lambda ctx:current[0],label='Isolated committed choice')
        fixture.h.stub(fixture.get(setting+32),0,label='Isolated row availability')
        fixture.h.stub(fixture.get(setting+36),lambda ctx:2 if ctx.arg(1)==disabled[0] else 0,
                       label='Isolated value availability')
        fixture.h.stub(fixture.get(setting+40),lambda ctx:applied.append(ctx.arg(1)) or 0,
                       label='Isolated choice apply sink')
        fixture.h.stub(symbols['bindings_indicate'],0,label='Isolated indicator sink')
        fixture.h.stub(symbols['ui_apply_record_params_after_avout'],0,
                       label='Isolated record-parameter publication; no live view task is running')
        fixture.h.stub(symbols['x70_qfn_open_picker'],lambda ctx:opened.append(ctx.arg(0)) or 0,
                       label='Isolated picker request sink')
        # Values belong to the compiled declarations, never enum ordinals.
        call('bindings_action_step',exposure,1);self.assertEqual(applied,[])
        call('bindings_action_step',exposure,-1);self.assertEqual(applied,[ev[-2]])
        current[0]=wb[-1]
        call('bindings_action_step',white_balance,1);self.assertEqual(applied[-1],wb[0])
        current[0]=wb[0]
        call('bindings_action_step',white_balance,-1);self.assertEqual(applied[-1],wb[-1])
        current[0]=wb[-1];disabled[0]=wb[0]
        call('bindings_action_step',white_balance,1);self.assertEqual(applied[-1],wb[1])
        disabled[0]=-1
        call('fujimod_binding_set',6,white_balance)
        chosen=[wb[4],wb[7],wb[1]]
        for position,value in enumerate(chosen):call('bindings_position_set',6,position,value)
        self.assertEqual([call('bindings_position_value',6,i) for i in range(3)],chosen)
        fixture.put(symbols['frame_policy']+0xce08,3)
        key_filter=symbols['FM_Input_keyFilterDispatch']
        for key,value in ((0x20,chosen[2]),(0x1e,chosen[0]),(0x1f,chosen[1]),(0x20,chosen[2])):
            before=len(applied);fixture.call(key_filter,(key,0,0))
            self.assertEqual(applied[before:],[value])
        disabled[0]=chosen[1];before=len(applied)
        fixture.call(key_filter,(0x1f,0,0));self.assertEqual(len(applied),before)
        disabled[0]=-1
        # A bound button opens a valued setting's native picker.
        call('fujimod_binding_set',7,white_balance);current[0]=wb[4]
        before=len(applied)
        fixture.call(key_filter,(529,0,0));fixture.call(key_filter,(529,0,0x40))
        fixture.call(key_filter,(529,0,0x80))
        self.assertEqual(applied[before:],[])
        self.assertEqual(len(opened),1)

    def test_default_positions_follow_fixed_rules(self):
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        fixture = self.controls_fixture()
        symbols=self.inventory.symbols
        def call(name,*args):return fixture.call(symbols[name],args)
        table=symbols['fujimod_controls']
        counts=[fixture.h.read(table+16*i+2,1)[0] for i in range(self.inventory.symbol_sizes['fujimod_controls']//16)]
        catalog={action['id']:action for action in stock_actions('x70-110')}
        def defaults(control,name):
            binding=self.binding_id(fixture,name)
            call('fujimod_binding_set',control,binding)
            # Runtime value keys are catalog indices.
            values=catalog[name]['values']
            return [values[call('bindings_position_value',control,i)] for i in range(counts[control])]
        ev,lever,focus=counts.index(19),counts.index(2),counts.index(3)
        # EV dial (+3 first): 1/3 stops from ISO 200 at -3, AUTO1 at +3.
        iso=defaults(ev,'iso')
        self.assertEqual(iso[0]['key'],28)
        self.assertEqual([value['number'] for value in iso[1:]][::-1],
                         [200,250,320,400,500,640,800,1000,1250,1600,2000,2500,3200,4000,5000,6400,12800,25600])
        # Shutter dial (A, 1/4000 ... 1s, T, B): A is AUTO1, B is ISO 200.
        shutter=defaults(counts.index(16),'iso')
        self.assertEqual((shutter[0]['key'],shutter[1]['number'],shutter[-1]['number']),(28,5000,200))
        exposure=[value['number'] for value in defaults(ev,'exposure_compensation')]
        self.assertEqual(exposure[9],0.0);self.assertEqual(exposure[0],3.0);self.assertEqual(exposure[-1],-3.0)
        # More dial stops than metering options must spread every option
        # evenly, in physical order, instead of filling the end with one value.
        metering = defaults(ev, 'photometrymode')
        choices = catalog['photometrymode']['values']
        self.assertGreater(len(metering), len(choices))
        self.assertEqual(metering, [choices[(len(metering) - 1 - i) * len(choices) // len(metering)]
                                    for i in range(len(metering))])
        # A different stop may be assigned the same option as another stop.
        duplicate = call('bindings_position_value', ev, len(metering) - 1)
        call('bindings_position_set', ev, 0, duplicate)
        self.assertEqual(call('bindings_position_value', ev, 0), duplicate)
        self.assertEqual(call('bindings_position_value', ev, len(metering) - 1), duplicate)
        # Auto lever (AUTO, MANUAL): ISO AUTO and base ISO 200.
        self.assertEqual([value['key'] for value in defaults(lever,'iso')],[28,8])
        # Unordered lists take menu order from the first value.
        films=catalog['film_simulation']['values']
        self.assertEqual(defaults(focus,'film_simulation'),films[:3])
        # Saved defaults are materialized at assignment.
        output=fixture.h.alloc(8192)
        writer=fixture.h.alloc(36,data=struct.pack('<9I',output,8192,0,0,1,0,0,0,0))
        settings=symbols['fujimod_bindings_settings']
        self.assertEqual(fixture.call(fixture.get(settings+12),(writer,)),0)
        document=json.loads(fixture.h.read(output,call('x70_json_finish',writer)))
        self.assertEqual(len(document['focus_mode_selector']['positions']),3)

    def test_settings_load_posts_bound_positions_to_the_ui_task(self):
        """Once the boot is in the background, a SETTINGS.JSN decode (an SD
        card swap) applies the bound lever's value from one posted UI-task
        callback, once per change."""
        from elftools.elf.elffile import ELFFile
        from decomp.mods.lib.bindings.gen_catalog import stock_actions
        fixture = self.controls_fixture()
        symbols = {**self.inventory.camera_catalog.stock_symbols(), **self.inventory.symbols}
        with (self.build / 'mods.elf').open('rb') as stream:
            notches = next(s for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()
                           if s.name == 'fujimod_binding_notch')
        # Every position control rests on its first notch (as read at power-on).
        fixture.h.replace_payload(notches['st_value'], bytes(notches['st_size']),
                                  reason='physical notches remembered at power-on')
        posts, applied = fixture.posts, []
        current = [0xffffffff]
        iso = next(action for action in stock_actions('x70-110') if action['id'] == 'iso')
        iso_3200 = next(value for value in iso['values'] if value['number'] == 3200)
        fixture.h.stub(symbols['action_option_count'], 19,
                       label='Action read: the enrolled ISO action lists its options')
        fixture.h.stub(symbols['action_named_key'], iso_3200['key'],
                       label='Action read: the saved ISO name maps to its key')
        fixture.h.stub(symbols['action_current_key'], lambda ctx: current[0],
                       label='Action read: the live ISO value')
        fixture.h.stub(symbols['FM_Action_apply'], lambda ctx: applied.append(ctx.arg(1)) or 0,
                       label='Action sink: the stock setting engine path is covered by the walkthroughs')
        own_posts = lambda: [p for p in posts if p == symbols['apply_posted_positions']]
        self.assertEqual(len(own_posts()), 1, 'the boot applies the configuration')
        fixture.call(posts.pop(posts.index(own_posts()[0])))
        applied.clear()
        document = json.dumps({'version': 3, 'exposure_compensation_dial': {
            'action': 'iso', 'positions': [iso_3200['name']] * 19}}).encode('ascii')
        decode = fixture.get(symbols['fujimod_bindings_settings'] + 8)
        text = fixture.h.alloc(len(document) + 1, data=document + b'\0')
        self.assertEqual(fixture.call(decode, (text, len(document))), 1)
        self.assertEqual(applied, [], 'nothing is applied on the settings task')
        self.assertEqual(len(own_posts()), 1)
        self.assertEqual(fixture.call(decode, (text, len(document))), 1)
        self.assertEqual(len(own_posts()), 1, 'a load while one is pending is covered by it')
        fixture.call(own_posts()[0])
        self.assertEqual(len(applied), 1, 'the posted callback applies the EV dial\'s ISO')
        self.assertEqual(fixture.call(decode, (text, len(document))), 1)
        self.assertEqual(len(own_posts()), 2, 'the next load (a card swap) posts again')
        current[0] = applied[0]  # ISO already at the dial's value
        fixture.call(own_posts()[1])
        self.assertEqual(len(applied), 1, 'a value already in place is not applied again')


if __name__ == '__main__':
    unittest.main()


def test_ring_sees_snap_actions_registered_after_its_startup_handler():
    build = modtest.shared('x70-release')
    inventory = Inventory(build)
    fixture = NativeFixture(build, extra_sections=('overlay4a', 'overlay4b'),
                            stages=('overlays',), menu_posts='drain')
    symbols = inventory.symbols
    ring = inventory.native_settings[symbols['bindings_ring_native']]
    declarations = modtest.mod.check_stock_choice_persistence((build / 'mods.elf').read_bytes())
    names = next(row['values'] for row in declarations if row['settings_key'] == 'control_ring')
    for name in ('snap_focus', 'snap_focus_distance'):
        encoded = name.encode() + b'\0'
        text = fixture.h.alloc(len(encoded), data=encoded)
        binding = fixture.call(symbols['fujimod_binding_from_name'], (text,))
        assert fixture.call(symbols['bindings_action_present'], (binding,)) == 1
        key = ring['keys'][-len(names) + names.index(name)]
        assert fixture.call(symbols['ui_setting_availability'], (ring['setting'], key)) < 2
        fixture.call(symbols['ui_apply_setting'], (ring['setting'], key))
        assert fixture.get(symbols['bindings_ring_value']) == key
