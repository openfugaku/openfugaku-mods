"""Action prerequisites are target settings, with every compiled choice retained."""
from copy import deepcopy
import unittest

from decomp.mods.lib.resources.stock_choices import apply_action_modes
from decomp.mods.lib.resources.stock_choice_inputs import StockInputError


class ActionModesTests(unittest.TestCase):
    def test_xe2s_advanced_filters_keep_all_choices_and_use_the_stock_drive_selection(self):
        from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
        from decomp.mods.lib.resources.stock_choices import catalog,rows
        target=StockInputs('xe2s-111')
        action=next(row for row in catalog('xe2s-111')if row['id']=='rec_adv_mode_filter')
        self.assertEqual(len(action['values']),13)
        mode=next(key for key,name in target.setting_names.items()if name=='UI_SETP_ADV_FILTER')
        self.assertEqual({(value['mode_setting'],value['mode_key'])for value in action['values']},{(mode,0)})
        drive=next(address for address in target.graph.roots if address and
            target.setting_names.get(target.native_node(address)[2])=='UI_SETP_CONTINUOUS')
        child=next(row['child']for row in rows(target,target.native_node(drive))if row['key']==13)
        self.assertEqual(target.native_node(child)[2],mode)
        self.assertEqual([row['key']for row in rows(target,target.native_node(child))],[0])

    def test_each_choice_uses_the_selected_targets_named_mode(self):
        actions=[dict(id='rate',values=[dict(key=10),dict(key=5)])]
        for setting in (613,1009):
            current=deepcopy(actions)
            apply_action_modes(current,{'UI_SETP_CONTINUOUS':setting},
                {'rate':dict(setting='UI_SETP_CONTINUOUS',key=17)})
            self.assertEqual([v['key']for v in current[0]['values']],[10,5])
            self.assertEqual([(v['mode_setting'],v['mode_key'])for v in current[0]['values']],[(setting,17)]*2)

    def test_missing_targets_malformed_keys_and_conflicting_modes_refuse(self):
        actions=[dict(id='rate',values=[dict(key=10)])]
        names={'UI_SETP_CONTINUOUS':613}
        for modes in ([],{'unknown':dict(setting='UI_SETP_CONTINUOUS',key=17)},
                      {'rate':dict(setting='UI_SETP_UNKNOWN',key=17)},
                      {'rate':dict(setting='UI_SETP_CONTINUOUS',key=-1)},
                      {'rate':dict(setting=['UI_SETP_CONTINUOUS'],key=17)},
                      {'rate':dict(setting='UI_SETP_CONTINUOUS',key=True)},
                      {'rate':dict(setting='UI_SETP_CONTINUOUS',key=17,hidden=True)}):
            with self.subTest(modes=modes),self.assertRaises(StockInputError):
                apply_action_modes(deepcopy(actions),names,modes)
        actions[0]['values'][0]['mode_setting']=17
        with self.assertRaisesRegex(StockInputError,'conflicts'):
            apply_action_modes(actions,names,{'rate':dict(setting='UI_SETP_CONTINUOUS',key=17)})


if __name__=='__main__':unittest.main()
