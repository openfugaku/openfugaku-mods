"""Saved identity allocation is independent of camera implementation evidence."""
import copy
import json
import tempfile
from pathlib import Path
import unittest

from .. import action_identities


class ActionIdentityTests(unittest.TestCase):
    def test_duplicate_names_and_changed_ordinals_refuse(self):
        original=json.loads(action_identities.PATH.read_text())
        for namespace in ('bindings','actions'):
            for field,value in (('name',original[namespace][0]['name']),('id',0)):
                document=copy.deepcopy(original)
                document[namespace][1][field]=value
                with self.subTest(namespace=namespace,field=field), tempfile.TemporaryDirectory() as d:
                    path=Path(d)/'identities.json'
                    path.write_text(json.dumps(document))
                    with self.assertRaises(ValueError):action_identities.load(path)

    def test_stock_names_must_have_allocated_saved_ids(self):
        document=json.loads(action_identities.PATH.read_text())
        document['stock_names'].append('misspelled_stock_action')
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/'identities.json'
            path.write_text(json.dumps(document))
            with self.assertRaises(ValueError):action_identities.load(path)
