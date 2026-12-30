from types import SimpleNamespace

from decomp.mods.controls.walkthroughs import picker


def test_mod_choices_follow_compiled_binding_owner_order(monkeypatch):
    camera = SimpleNamespace(
        symbols={'bindings_action_row': 100},
        inventory=SimpleNamespace(
            binding_choices={100: {'mod_actions': [
                dict(kind='declared', action_id=0x3001, name='first'),
                dict(kind='legacy', binding_id=35, name='last')]}},
            items={201: {'name': 'item_first'}, 202: {'name': 'item_last'}}))
    monkeypatch.setattr(picker, 'action_candidates', lambda: ('first', 'not_bound', 'last'))

    assert picker.built_mod_actions(camera) == ['first', 'last']
    assert picker.row_value(camera, 'bindings_row_focus_mode_selector', picker.MOD_BASE + 2) == picker.MOD_BASE + 1


def test_binding_catalog_translation_does_not_change_control_position_values(monkeypatch):
    camera = SimpleNamespace(
        symbols={'bindings_action_row': 100},
        inventory=SimpleNamespace(
            binding_choices={100: {'mod_actions': [
                dict(kind='declared', action_id=0x3001, name='first'),
                dict(kind='legacy', binding_id=35, name='last')]}},
            items={201: {'name': 'item_first'}, 202: {'name': 'item_last'}}))
    monkeypatch.setattr(picker, 'action_candidates', lambda: ('first', 'not_bound', 'last'))

    assert picker.row_value(camera, 'bindings_position_0', picker.MOD_BASE + 2) == picker.MOD_BASE + 2
