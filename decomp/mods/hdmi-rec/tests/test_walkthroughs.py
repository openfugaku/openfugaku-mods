"""Producer completion must not qualify an HDMI frame before its video commit."""
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools.walkthroughs.__main__ import walkthroughs


class LiveViewReadinessTests(unittest.TestCase):
    def test_running_producer_waits_for_enabled_video_and_its_source(self):
        guide = next(item for name, item in walkthroughs(['hdmi-rec'], target='x70-110')
                     if name == 'hdmi-rec/output/live_view')
        ready = guide.function.__globals__['_live_view_ready']
        registers = {0: 0, 0x2c: 0}
        words = {0x101c: 4, 0x2010: 1, 0x2004: 10, 0x302c: 0, 0x4014: 7, 0x4030: 2}
        camera = SimpleNamespace(board=object(), word=words.__getitem__,
            symbols=dict(operation_preview_state=0x1000, hdmi_rec_follow_log=0x2000,
                         display_configuration_selection=0x3000, hdmi_runtime=0x4000),
            session=SimpleNamespace(state_reader=lambda board: {'ui': {'busy': 0, 'pending': 0}}))
        with patch.dict(ready.__globals__, register_banks=lambda board:[registers]):
            self.assertFalse(ready(camera))
            registers[0] = 1
            self.assertFalse(ready(camera))
            registers[0x2c] = 0x060545c0
            self.assertTrue(ready(camera))

    def test_idle_rec_waits_for_the_selected_lcd_video_plane(self):
        guide = next(item for name, item in walkthroughs(['hdmi-rec'], target='x70-110')
                     if name == 'hdmi-rec/output/live_view')
        recovered = guide.function.__globals__['_lcd_recovered']
        registers = {0: 0, 0x2c: 0}
        words = {0x302c: 0, 0x3010: 0}
        camera = SimpleNamespace(board=object(), symbols={'display_configuration_selection': 0x3000},
            catalog=SimpleNamespace(modes={'record': 3}),
            word=words.__getitem__,
            session=SimpleNamespace(sample=lambda pixels: {'ui': {'mode': 3, 'busy': 0, 'pending': 0}}))
        with patch.dict(recovered.__globals__, register_banks=lambda board:[{},registers]):
            self.assertFalse(recovered(camera))
            registers.update({0: 1, 0x2c: 0x060545c0})
            self.assertTrue(recovered(camera))
            words[0x3010] = 1
            self.assertFalse(recovered(camera))


class NativeSinkScenarioTests(unittest.TestCase):
    def test_movie_stop_policy_uses_the_selected_firmware_observation_addresses(self):
        from tools.raw_exposure.remote import facts
        selected = facts()
        state = selected['firmware']['state']
        policy, = selected['parameter_independent_inputs']
        self.assertEqual(policy['control'], 'movie_record_button')
        conditions = {row['address']: row for row in policy['conditions']}
        for name, value in (('ui_mode', state['rec_mode']), ('system_mode', 1), ('menu_active', 0)):
            self.assertEqual(conditions[state[name]],
                dict(address=state[name], width=4, values=[value]))
        self.assertEqual(conditions[0x18d10c8], dict(address=0x18d10c8, width=2,
            values=[0xb8, 0xb9, 0xba]))


class EdidReadTests(unittest.TestCase):
    def setUp(self):
        guide = next(item for name, item in walkthroughs(['hdmi-rec'], target='x70-110')
                     if name == 'hdmi-rec/output/playback_only')
        self.names = guide.function.__globals__
        self.register = self.names['HdmiRegister']

    def _transaction(self, address, operation, value, accepted=True):
        from tools.emulator.prepare.exr2 import BusOperation, BusTransaction
        return BusTransaction(core=0, pc=0, address=int(address), width=4,
                              operation=getattr(BusOperation, operation), value=value,
                              accepted=accepted, tick=0)

    def _blocks(self, rows, control=0, segment=0):
        names = self.names
        return names['_completed_edid_blocks'](
            tuple(self._transaction(*row) for row in rows),
            control=names['DdcControl'](control), segment=names['EdidSegment'](segment))

    def test_ordered_completed_blocks(self):
        r = self.register
        blocks = self._blocks([
            (r.EDID_CONTROL, 'WRITE', 6), (r.EDID_SEGMENT, 'WRITE', 0),
            (r.EDID_OFFSET, 'WRITE', 0), (r.INT_STATUS, 'READ', 0), (r.INT_STATUS, 'READ', 4),
            (r.EDID_OFFSET, 'WRITE', 128), (r.INT_STATUS, 'READ', 4)])
        block, segment, offset = (self.names[name] for name in ('DdcBlock', 'EdidSegment', 'EdidOffset'))
        self.assertEqual(blocks, (block(segment.LOWER, offset.FIRST), block(segment.LOWER, offset.SECOND)))

    def test_offset_write_without_read_control_starts_no_block(self):
        r = self.register
        self.assertEqual(self._blocks([(r.EDID_OFFSET, 'WRITE', 0), (r.INT_STATUS, 'READ', 4)]), ())

    def test_incomplete_or_rejected_reads_fail(self):
        r = self.register
        with self.assertRaises(AssertionError):
            self._blocks([(r.EDID_OFFSET, 'WRITE', 0), (r.INT_STATUS, 'READ', 2)], control=6)
        with self.assertRaises(AssertionError):
            self._blocks([(r.EDID_OFFSET, 'WRITE', 0, False)], control=6)


if __name__ == '__main__':
    unittest.main()
