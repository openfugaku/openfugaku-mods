"""Missing native log evidence must fail with actionable walkthrough diagnostics."""
from contextlib import nullcontext
import importlib.util
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch


spec = importlib.util.spec_from_file_location('event_log_walkthrough', Path(__file__).with_name('event_log.py'))
event_log = importlib.util.module_from_spec(spec)
spec.loader.exec_module(event_log)


class EventLogTests(unittest.TestCase):
    def test_missing_events_preserve_observations_and_identify_expected_match(self):
        records = [
            dict(sequence=11, event='Choice_Commit', owner='shape_aspect_item'),
            dict(sequence=12, event='MenuCallback_Enter', owner='shape_aspect_item', callback='FM_Projection_apply'),
            dict(sequence=13, event='MenuCallback_Exit', owner='shape_aspect_item', callback='FM_Projection_apply', invocation=12)]
        for missing, match in [('MenuCallback_Enter', 'shape_aspect_item'),
                               ('MenuCallback_Exit', "'invocation': 12"),
                               ('Choice_Commit', 'shape_aspect_item')]:
            with self.subTest(missing=missing):
                observed = [r for r in records if r['event'] != missing]
                decoder = Mock()
                camera = SimpleNamespace(inventory=SimpleNamespace(build=Path('.')),
                                         open_menu_item=Mock(), press=Mock())
                guide = SimpleNamespace(report={}, step=lambda *a, **kw: nullcontext())
                with patch.object(event_log._decode, 'Build', return_value=decoder), \
                     patch.object(event_log, '_snapshot', side_effect=[(10, b'', []), (13, b'', observed)]):
                    with self.assertRaises(AssertionError) as caught:
                        event_log.menu_callback(camera, guide)
                message = str(caught.exception)
                self.assertIn('Missing '+missing+' event', message)
                self.assertIn(match, message)
                self.assertIn('observed action records: '+repr(observed), message)
                self.assertEqual(guide.report['log_observations']['action_records'], observed)
                self.assertEqual(guide.report['log_observations']['after_sequence'], 10)
                decoder.close.assert_called_once_with()

    def test_empty_log_is_an_assertion_with_an_explicit_empty_observation(self):
        with self.assertRaisesRegex(AssertionError, r'Missing MenuCallback_Enter.*observed action records: \[\]'):
            event_log._require_event([], 'MenuCallback_Enter', owner='shape_aspect_item')

    def test_exit_must_correlate_with_the_expected_invocation(self):
        records = [dict(event='MenuCallback_Exit', invocation=3)]
        with self.assertRaisesRegex(AssertionError, "Missing MenuCallback_Exit.*'invocation': 12"):
            event_log._require_event(records, 'MenuCallback_Exit', invocation=12)

    def test_records_without_the_field_do_not_match(self):
        # Log_Text records carry no owner or callback.
        records = [dict(event='Log_Text', sequence=4, text='x'),
                   dict(event='MenuCallback_Enter', sequence=5, owner='shape_aspect_item')]
        self.assertEqual(event_log._require_event(records, 'MenuCallback_Enter',
                                                  owner='shape_aspect_item')['sequence'], 5)
        with self.assertRaisesRegex(AssertionError, 'Missing Log_Text'):
            event_log._require_event(records, 'Log_Text', owner='shape_aspect_item')

    def test_exit_must_name_the_callback_that_entered(self):
        records = [
            dict(sequence=11, event='Choice_Commit', owner='shape_aspect_item'),
            dict(sequence=12, event='MenuCallback_Enter', owner='shape_aspect_item',
                 callback='FM_Projection_apply'),
            dict(sequence=13, event='MenuCallback_Exit', owner='shape_aspect_item',
                 callback='other_apply', invocation=12)]
        camera = SimpleNamespace(inventory=SimpleNamespace(build=Path('.')),
                                 open_menu_item=Mock(), press=Mock())
        guide = SimpleNamespace(report={}, step=lambda *a, **kw: nullcontext())
        with patch.object(event_log._decode, 'Build', return_value=Mock()), \
             patch.object(event_log, '_snapshot', side_effect=[(10, b'', []), (13, b'', records)]):
            with self.assertRaisesRegex(AssertionError,
                                        "Missing MenuCallback_Exit.*'callback': 'FM_Projection_apply'"):
                event_log.menu_callback(camera, guide)

    def test_entry_must_identify_the_expected_callback(self):
        records = [dict(event='MenuCallback_Enter', owner='shape_aspect_item', callback='other_apply')]
        with self.assertRaisesRegex(AssertionError, "Missing MenuCallback_Enter.*'callback': 'aspect_apply'"):
            event_log._require_event(records, 'MenuCallback_Enter',
                                     owner='shape_aspect_item', callback='aspect_apply')


if __name__ == '__main__':
    unittest.main()
