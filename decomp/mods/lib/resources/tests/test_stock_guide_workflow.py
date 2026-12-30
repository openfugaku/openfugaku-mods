"""Guide readback rejects staged-only values while reusing an inspected picker.

This is a small controller oracle, not native execution or camera evidence.
Native walkthroughs independently exercise the real input and Apply paths.
"""
from contextlib import contextmanager
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools.walkthroughs.__main__ import walkthroughs


class StockGuideWorkflowTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        guides = dict(walkthroughs(['lib-resources/qfn-stock-menu'],target='x70-110'))
        cls.namespace = guides['lib-resources/qfn-stock-menu/choices/quality_values'].function.__globals__

    def exercise(self, *, fn, commit=True, close=True):
        state = dict(active=False,saved=0,selected=0,opens=0)
        session_state = dict(ui=dict(mode=3))
        sampled_states = []
        checks,screens = [],[]
        item = 'qfn_stock_quality'
        def sample(force):
            snapshot = {'ui': dict(session_state['ui'])}
            sampled_states.append((force,snapshot))
            return snapshot
        camera = SimpleNamespace(symbols={item:100,'menu_cursor':200},
            inventory=SimpleNamespace(items={100:dict(choice_capacity=3,surfaces=['fn'] if fn else [])},
                                      menu=dict(cursor_active=0),qfn=dict(session=201),
                                      manifest=dict(target='x70-110')),
            session=SimpleNamespace(state=session_state,sample=sample),
            catalog=SimpleNamespace(data=dict(observation=dict(fn_assignment_session=1))))
        def open_picker():
            state.update(active=True,selected=state['saved'],opens=state['opens']+1)
        def press(key,**kwargs):
            if key == 'menu':
                self.assertTrue(state['active'])
                if commit: state['saved'] = state['selected']
                if close: state['active'] = False
            elif key == 'back':
                state['active'] = False
            else:
                self.fail('Unexpected logical input: '+key)
        def open_function_picker(picker,control):
            self.assertEqual(picker,('picker',item))
            self.assertFalse(state['active'],'An open picker is closed before its control opens it again')
            self.assertEqual(control is None,fn,'Only an item without an Fn surface needs a press control')
            open_picker()
        camera.press = press
        camera.focalized_ui_menu = None
        camera.menu_active = lambda:state['active']
        camera.function_shows = lambda shown:state['active'] and shown == item
        camera.function_picker = lambda picked:('picker',picked)
        camera.open_function_picker = open_function_picker
        camera.return_to_shooting = lambda:press('back') if state['active'] else None
        camera.word = lambda address:int(state['active'])
        camera.setting_id = lambda declaration:10
        camera.menu = lambda:dict(setting_id=10,selected_item=dict(value=state['selected']),
                                  cursor=state['selected'],wraps_navigation=False,
                                  item_statuses=[0]*3,
                                  raw_items=[dict(index=index,value=index) for index in range(3)])
        camera.render_probe = lambda:dict(ui_idle=True)
        def wait(predicate,description): self.assertTrue(predicate(),description)
        camera.wait_until = wait
        def until(key,predicate,limit):
            for _ in range(limit):
                state['selected'] += 1 if key=='down' else -1
                if predicate(camera.menu()): return
            if predicate(camera.menu()): return
            self.fail('Choice was not reachable')
        camera.until = until
        @contextmanager
        def step(title):
            yield
            screens.append((title,state['active'],state['saved']))
        guide = SimpleNamespace(step=step)
        def verify(owner,index,callback):
            self.assertEqual(owner,item)
            callback(camera,guide)
            checks.append(index)
        camera.verify_option = verify
        with patch.dict(self.namespace,_assign_picker=lambda *args:None):
            self.namespace['_run'](camera,guide,'quality')
        self.assertEqual(checks,[1,2,0])
        self.assertTrue(sampled_states)
        self.assertTrue(all(force is False and snapshot['ui']['mode']==3
                            for force,snapshot in sampled_states))
        self.assertFalse(state['active'])
        self.assertEqual(state['opens'],4,'Each Apply needs a fresh readback, but the next edit reuses it')
        self.assertEqual([(active,saved) for title,active,saved in screens
                          if title=='View the setting in shooting'],[(False,1),(False,2),(False,0)])
        self.assertEqual([(active,saved) for title,active,saved in screens
                          if title=='Open the committed choice'],[(True,1),(True,2),(True,0)])

    def test_the_advanced_filter_is_a_mode_dial_position_only_where_stock_sends_its_key(self):
        filter_dial = self.namespace['_filter_dial']
        self.assertEqual(filter_dial('x30-103'), ('mode_dial', 'Filter', 6))
        self.assertIsNone(filter_dial('x70-110'))

    def test_every_choice_commits_and_gets_a_fresh_readback_on_both_input_paths(self):
        for fn in (False,True):
            with self.subTest(fn=fn): self.exercise(fn=fn)

    def test_a_discarded_apply_cannot_pass_as_a_retained_staged_value(self):
        for fn in (False,True):
            for close in (False,True):
                with self.subTest(fn=fn,close=close),self.assertRaises(AssertionError):
                    self.exercise(fn=fn,commit=False,close=close)


if __name__=='__main__': unittest.main()
