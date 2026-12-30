"""Case-cache invalidation and retained evidence, without firmware execution."""
import json
from pathlib import Path
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu.tests.conformance.case_cache import CaseCache, content_key, image_inputs, copy_prefix_evidence,relocate_json_file,relocate


class CaseCacheTests(unittest.TestCase):
    def test_failed_record_is_retained_but_rerun_can_publish_a_pass(self):
        with tempfile.TemporaryDirectory() as root:
            root=Path(root);source=root/'source';source.mkdir()
            (source/'proof.json').write_text('{"passed":false}')
            cache=CaseCache(root/'cache')
            cache.save(self.inputs(),source,{'passed':False})
            self.assertIsNone(cache.load_passed(self.inputs()))
            (source/'proof.json').write_text('{"passed":true}')
            cache.save(self.inputs(),source,{'passed':True})
            self.assertTrue(cache.load_passed(self.inputs())['passed'])
            self.assertEqual(len(list(cache.root.glob('*-superseded-*'))),1)

    def inputs(self):
        return dict(firmware='fw', image='image', theme='default', case='card',
                    script='script', emulator='identity', seed=70, settle_budget=90000000)

    def test_each_execution_input_invalidates(self):
        base = self.inputs()
        for name in base:
            self.assertNotEqual(content_key(base), content_key(dict(base, **{name: 'changed'})), name)
        self.assertEqual(content_key(base), content_key(dict(reversed(list(base.items())))))

    def test_publish_retains_failed_case_and_relocates_evidence(self):
        with tempfile.TemporaryDirectory() as root:
            root = Path(root);source = root / 'original';source.mkdir()
            (source / 'frame.png').write_bytes(b'frame bytes')
            (source / 'key.json').write_text(json.dumps({'png': str(source / 'frame.png'), 'source_head': 'old'}))
            cache = CaseCache(root / 'cache')
            result = cache.save(self.inputs(), source, {'passed': False, 'failure_png': str(source / 'frame.png')})
            self.assertFalse(result['passed']);self.assertTrue(result['cache_hit'])
            import shutil
            shutil.rmtree(source)
            hit = cache.load(self.inputs());self.assertIsNotNone(hit)
            self.assertEqual(Path(hit['failure_png']).read_bytes(), b'frame bytes')
            receipt = json.loads((Path(hit['cache_artifacts']) / 'key.json').read_text())
            self.assertEqual(receipt['source_head'], 'old')
            self.assertEqual(receipt['png'], hit['failure_png'])

    def test_changed_or_missing_receipt_is_not_a_hit(self):
        with tempfile.TemporaryDirectory() as root:
            root = Path(root);source = root / 'original';source.mkdir()
            (source / 'frame.png').write_bytes(b'frame')
            cache = CaseCache(root / 'cache');hit = cache.save(self.inputs(), source, {'passed': True})
            frame = Path(hit['cache_artifacts']) / 'frame.png'
            frame.write_bytes(b'corrupt');self.assertIsNone(cache.load(self.inputs()))
            frame.unlink();self.assertIsNone(cache.load(self.inputs()))

    def test_partial_entry_is_not_a_hit(self):
        with tempfile.TemporaryDirectory() as root:
            cache = CaseCache(root);folder = Path(root) / content_key(self.inputs());folder.mkdir()
            self.assertIsNone(cache.load(self.inputs()))

    def test_metadata_corruption_is_recomputed_and_original_quarantined(self):
        with tempfile.TemporaryDirectory() as root:
            root = Path(root);source = root / 'source';source.mkdir()
            (source / 'frame.png').write_bytes(b'frame')
            cache = CaseCache(root / 'cache')
            cache.save(self.inputs(), source, {'passed': False})
            entry = cache.root / content_key(self.inputs()) / 'entry.json'
            data = json.loads(entry.read_text());data['result']['passed'] = True
            entry.write_text(json.dumps(data))
            self.assertIsNone(cache.load(self.inputs()))
            actual = cache.save(self.inputs(), source, {'passed': False})
            self.assertFalse(actual['passed'])
            self.assertEqual(len(list(cache.root.glob('*-corrupt-*'))), 1)

    def test_actual_image_and_placement_invalidate_but_head_metadata_does_not(self):
        with tempfile.TemporaryDirectory() as root:
            root=Path(root);(root/'region.bin').write_bytes(b'code')
            manifest={'regions':[{'file':'region.bin','addr':'0x1988000'}],
                      'words':[{'address':'0x90','value':'0x1234'}],
                      'mods':[{'sources':{'code.c':'old source'}}],
                      'build_source':{'head':'old'},'built_utc':'old'}
            path=root/'manifest.json';path.write_text(json.dumps(manifest))
            original=content_key(image_inputs(root))
            manifest['build_source']['head']='new';manifest['built_utc']='new'
            manifest['mods'][0]['sources']['code.c']='changed comments'
            path.write_text(json.dumps(manifest))
            self.assertEqual(content_key(image_inputs(root)),original)
            manifest['words'][0]['value']='0x5678';path.write_text(json.dumps(manifest))
            self.assertNotEqual(content_key(image_inputs(root)),original)

            manifest['words'][0]['value']='0x1234';path.write_text(json.dumps(manifest))
            (root/'region.bin').write_bytes(b'changed code')
            self.assertNotEqual(content_key(image_inputs(root)),original)

    def test_prefix_keeps_every_key_proof_without_copying_board_buffers(self):
        with tempfile.TemporaryDirectory() as root:
            root=Path(root);prefix=root/'prefix';case=root/'case';prefix.mkdir()
            (prefix/'keys').mkdir();(prefix/'card-checkpoint').mkdir()
            (prefix/'card-checkpoint/ram').write_bytes(b'large board')
            (prefix/'entry.png').write_bytes(b'LCD')
            (prefix/'scanout').mkdir();(prefix/'scanout/copy.json').write_text('{}')
            key={'passed':True,'png':str(prefix/'entry.png'),'stores':[{'pc':0x9bf728}],
                 'copy':str(prefix/'scanout/copy.json')}
            (prefix/'keys/0001.json').write_text(json.dumps(key))
            copy_prefix_evidence(prefix,case)
            reference=json.loads((case/'prefix-reference.json').read_text())
            self.assertEqual(Path(reference['source']),prefix.resolve())
            actual=json.loads((prefix/'keys/0001.json').read_text())
            self.assertEqual(actual['stores'],key['stores'])
            self.assertEqual(Path(actual['png']).read_bytes(),b'LCD')
            self.assertFalse((case/'keys').exists())
            self.assertFalse((case/'card-checkpoint').exists())
            self.assertEqual(Path(actual['copy']),prefix/'scanout/copy.json')
            self.assertTrue(Path(actual['copy']).exists())
            # This is the real session's mkdir contract (exist_ok=False).
            (case/'scanout').mkdir()

            cache=CaseCache(root/'cache');cache.save(self.inputs(),case,{'passed':True})
            self.assertIsNotNone(cache.load(self.inputs()))
            (prefix/'keys/0001.json').write_text('{}')
            self.assertIsNone(cache.load(self.inputs()))

    def test_receipt_relocation_matches_graph_semantics_without_mutating_keys(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);old=root/'old"dir';new=root/'new';path=root/'receipt.json'
            value={str(old/'key'):str(old/'frame.png'),'exact':str(old),
                   'nested':[str(old)+'other',str(old/'quoted"file'),42,None,True]}
            path.write_text(json.dumps(value,indent=2))
            relocate_json_file(path,old,new)
            self.assertEqual(json.loads(path.read_text()),relocate(value,old,new))


if __name__ == '__main__':
    unittest.main()
