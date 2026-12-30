"""Compiled movie selection, identity, persistence and shared hook regressions."""
from pathlib import Path
import json
import struct
import unittest
from elftools.elf.elffile import ELFFile

ROOT=Path(__file__).resolve().parents[4]
from decomp.mods.lib.tests import modtest
from decomp.mods.lib.tests.native_ui_fixture import NativeFixture
from decomp.mods.lib.films.native_records import identity


class MovieFilm(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build=modtest.runtime('movie-film')
        with (cls.build/'mods.elf').open('rb') as stream:
            cls.symbols={s.name:s['st_value'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols()}

    def setUp(self):
        self.f=NativeFixture(self.build,extra_sections=('overlay4a',))
        self.queued=[]
        self.f.h.stub(self.symbols['x70_menu_post'],lambda c:self.queued.append(c.arg(0)) or 0,
                      label='Observe queued UI work without running a UI task')

    def call(self,name,*args):return self.f.call(self.symbols[name],args)
    def tree_linked(self):return 'FM_modMenuNodes' in self.symbols
    def text(self,text):return self.f.h.alloc(len(text)+1,data=text.encode()+b'\0')
    def read_text(self,address):return self.f.h.read(address,64).split(b'\0',1)[0].decode()
    def select(self,name):
        import json
        text=json.dumps({'film_simulation':name})
        decoder=self.f.get(self.symbols['movie_film_settings']+8)
        self.assertEqual(self.f.call(decoder,(self.text(text),len(text))),1)

    def movie_film(self):
        """The film movies use while the camera's own setting holds PROVIA."""
        out=self.f.h.alloc(4)
        self.assertEqual(self.call('FM_Films_movieFilm',0,out),1)
        return self.f.get(out)

    def test_shared_identities_round_trip_stock_added_and_neutral(self):
        for ident in (0,3,1,13,12,11,7,9,8,10,5,14,15,16,17,18,19):
            name=identity(self.f,self.symbols['FM_Films_identity'],ident)
            self.assertIsNotNone(name)
            self.assertEqual(self.call('FM_Films_lookup',self.text(name)),ident)
        self.assertEqual(self.call('FM_Films_lookup',self.text('neutral')),19)
        self.assertEqual(self.call('FM_Films_lookup',self.text('not a film')),0xffffffff)

    def test_movie_publication_never_changes_the_stills_preference(self):
        base=self.symbols['ui_input_settings']
        self.f.put(base,0x23)
        self.call('film_movie_publish_stills_fsim',13)
        self.select('Neutral')
        self.call('film_movie_publish_record_mode',0x2c)
        self.call('film_movie_publish_fsim',0)
        self.assertEqual(self.f.get(base+0x8c),19)
        self.call('film_movie_publish_fsim',7)  # compatibility publication cannot erase the movie choice
        self.assertEqual(self.f.get(base+0x8c),19)
        self.f.put(0xccd620+0x8c,19)  # retained native input after recording
        self.f.put(base+0x73c,0x23)
        self.f.put(base+0x73c+0x8c,19)
        self.call('film_movie_select_backup',1)
        self.assertEqual(self.f.get(base),0x23)
        self.assertEqual(self.f.get(base+0x8c),13)
        self.call('ui_apply_available_fsim',0x23)
        # The fixture's saved profile is still PROVIA: ordinary availability
        # retains its stock decision instead of forcing the effective input.
        self.assertEqual(self.f.get(base+0x8c),0)
        self.select('same_as_stills')
        self.call('film_movie_publish_record_mode',0x2c)
        self.call('film_movie_publish_fsim',13)
        self.assertEqual(self.f.get(base+0x8c),13)

    def test_movie_exit_restores_the_native_input_snapshot(self):
        base=self.symbols['ui_input_settings']
        self.f.put(base,0x21)
        self.call('film_movie_publish_stills_fsim',13)
        snapshot=self.f.h.alloc(0x73c,data=self.f.h.read(base,0x73c))
        self.select('Neutral')
        self.call('film_movie_publish_record_mode',0x2c)
        self.call('film_movie_publish_fsim',0)
        self.assertEqual(self.f.get(base+0x8c),19)
        self.call('film_movie_restore_snapshot',base,snapshot)
        self.assertEqual(self.f.get(base),0x21)
        self.assertEqual(self.f.get(base+0x8c),13)
        self.assertEqual(self.f.get(snapshot+0x8c),13)

    def test_explicit_movie_recipe_admission_is_latched_per_context(self):
        from decomp.mods.lib.tests.film_fixture import Fixture
        f=Fixture(self.build)
        document=b'{"film_simulation":"Neutral"}'
        source=f.h.alloc(len(document)+1,data=document+b'\0')
        decoder=f.get(self.symbols['movie_film_settings']+8)
        self.assertEqual(f.call(decoder,(source,len(document))),1)
        f.options(19)
        normal=f.processing()
        f.call(self.symbols['film_export_value'],(f.dev,f.aux))
        self.assertEqual(f.h.read(f.aux,44),struct.pack('<22H',*([512]*22)))
        f.call(self.symbols['film_movie_publish_record_mode'],(44,))
        f.options(19,oec=1)
        self.assertEqual(f.get(f.dev+0xec),0)
        self.assertEqual(f.get(f.dev+0x114),19)
        self.assertEqual(f.processing(),normal)
        f.call(0x10a645c,(f.dev,1))  # DCF imports publish AUTO after the film ID.
        self.assertEqual(f.get(f.dev+0xec),0)
        self.assertEqual(f.processing(),normal)
        f.call(self.symbols['film_movie_publish_record_mode'],(33,))
        self.assertEqual(f.processing(),normal)  # Processing uses the captured context.
        f.call(0x10a6b0c,(f.dev,0))
        self.assertEqual(f.get(f.dev+0x114),0)
        f.options(19,oec=1)
        self.assertEqual(f.get(f.dev+0xec),1)
        self.assertEqual(f.get(f.dev+0x114),19)
        self.assertNotEqual(f.processing(),normal)  # Stills keeps its existing gate.

    def test_auto_completion_rebuilds_the_recipe_fields_and_preserves_stock(self):
        from decomp.mods.lib.tests.film_fixture import Fixture
        f=Fixture(self.build)
        f.dev=f.h.alloc(0x2000)
        document=b'{"film_simulation":"Neutral"}'
        source=f.h.alloc(len(document)+1,data=document+b'\0')
        f.call(f.get(self.symbols['movie_film_settings']+8),(source,len(document)))
        f.call(self.symbols['film_movie_publish_record_mode'],(44,))
        f.put(self.symbols['operation_callback_state'],1)
        record=f.h.alloc(0x80,data=bytes([23])*0x80)
        reference=f.h.alloc(0x1200)
        actual=f.dev+0x268
        for selected in (19,0):
            f.options(selected,oec=1)
            for output in (actual,reference):
                f.h.write(output+0x101c,bytes([31])*0x180)
            f.call(self.symbols['operation_callbacks_apply_record'],(record,reference))
            if selected==19:
                for name in ('scan_copy_configuration48','scan_copy_configuration24',
                             'scan_copy_configuration_parts','scan_copy_config_halfword_block_via_scratch16'):
                    f.call(self.symbols[name],(f.dev,reference+0x101c))
            self.assertEqual(f.call(self.symbols['film_apply_automatic_record'],(record,actual)),0)
            observed=f.h.read(actual+0x101c,0x180)
            expected=f.h.read(reference+0x101c,0x180)
            self.assertEqual(observed,expected,[(hex(i),a,b) for i,(a,b) in
                enumerate(zip(observed,expected)) if a!=b])

    def test_missing_reference_falls_back_and_survives_encoding(self):
        self.select('200WARM.JSN')
        self.assertEqual(self.movie_film(),0)
        self.assertEqual(self.read_text(self.symbols['movie_film_preferences']),'200WARM.JSN')
        # The declared row shows the saved name even though the picker does
        # not list it (its own text function, not a hand-written resource).
        # This image links no menu-tree provider, which drops the tree's text
        # table; the x70-110 builds exercise the row.
        if self.tree_linked():
            text=self.f.h.alloc(64)
            self.call('MovieFilm_rowText',text)
            self.assertEqual(self.read_text(text+4),'200WARM.JSN')
        output=self.f.h.alloc(192)
        writer=self.f.h.alloc(36,data=struct.pack('<9I',output,192,0,0,0,0,0,0,0))
        encoder=self.f.get(self.symbols['movie_film_settings']+12)
        self.f.call(encoder,(writer,))
        self.assertIn(b'200WARM.JSN',self.f.h.read(output,192))

    def test_stock_movie_values_reuse_stock_resources(self):
        if not self.tree_linked():
            self.skipTest('this image links no menu-tree provider, so the declared row is not built')
        from tools.film_sim_recipes import Firmware,DEFAULT_ELF
        from decomp.mods.lib.tests.film_fixture import gen
        fw=Firmware(DEFAULT_ELF)
        text=self.f.h.alloc(64)
        # The generated shooting rows reuse stock picker artwork as their
        # value resource. Compare the original picker records in stock order.
        for row,film in enumerate((0,3,1,13,12,11,7,9,8,10,5)):
            name=identity(self.f,self.symbols['FM_Films_identity'],film)
            self.select(name)
            resource=fw.u32(0xa98230+row*32)
            self.call('MovieFilm_rowText',text)
            self.assertEqual(self.f.get(text),resource)

    def test_native_film_description_plate_requires_description_content(self):
        selected=[0]
        self.f.h.stub(self.symbols['apply_menu_action_seven'],lambda c:selected[0],
                      label='Isolated selected description resource without a native UI session')
        forwarded=[]
        self.f.h.stub(self.symbols['overlay_draw_canvas_packet'],
                      lambda c:forwarded.append(c.arg(0)) or 0,
                      label='Observe the native description plate submission')
        packet=self.f.h.alloc(92)
        descriptions=self.symbols['film_descriptions']
        selected[0]=0
        self.call('film_description_background',packet)
        self.assertEqual(forwarded,[])
        # The plate follows the description's content: the same film's
        # resource is not drawn while its description reports no lines. (The
        # sixth entry's film gained a description in 9fd229df62; isolating
        # the count keeps the case independent of which films have text.)
        counted=self.symbols['film_description_count']
        self.f.h.stub(counted,lambda c:0,label='A film description with no lines')
        selected[0]=self.f.get(descriptions+5*20)
        self.call('film_description_background',packet)
        self.assertEqual(forwarded,[])
        self.f.h.unstub(counted)
        selected[0]=self.f.get(descriptions)
        self.call('film_description_background',packet)
        self.assertEqual(forwarded,[packet])

    def test_strict_movie_codec_default_and_invalid_input(self):
        out=self.f.h.alloc(64)
        self.assertEqual(self.call('json_parse_settings_movie_with_len',self.text('{}'),2,out),0)
        self.assertEqual(self.read_text(out),'same_as_stills')
        for text in ('{"film_simulation":""}','{"unknown":1}',
                     '{"film_simulation":4}','{"film_simulation":"Provia","film_simulation":"Neutral"}'):
            self.assertEqual(self.call('json_parse_settings_movie_with_len',self.text(text),len(text),out),1)

    def test_f_log_blocks_only_the_movie_picker_and_retains_selection(self):
        self.select('Monochrome STD')
        self.call('film_movie_publish_record_mode',0x2c)
        parent_id=self.f.get(self.symbols['ui_movie_menu_node']+8)
        manifest=modtest.load_manifest(self.build)
        # The declared row's key, so the row's disabled state is read where
        # the projection put it (only when this image links the tree).
        rows=json.loads((Path(self.build)/'menu-manifest.json').read_text())['items']
        row=next(item for item in rows if item['name']=='movie_film_item')
        for enabled in (0,1,0):
            self.call('f_log_set_enabled',enabled)
            self.assertEqual(self.call('FM_Films_movieBlocked'),enabled)
            if self.tree_linked():
                self.assertEqual(self.call('x70_mod_setting_availability',parent_id,row['key']),enabled*2)
            self.assertEqual(self.movie_film(),0 if enabled else 7)
            self.assertEqual(self.read_text(self.symbols['movie_film_preferences']),'Monochrome STD')
            self.call('film_movie_publish_fsim',7)
            self.assertEqual(self.f.get(self.symbols['ui_input_settings']+0x8c),0 if enabled else 7)
        addresses=[int(w['address'],16) for w in manifest['words']]
        for site in (0x911334,0x1045cb8,0x902ac4,0x104ede0,0x90f768,0x910914,0x90cd58,0x10838c4):
            self.assertEqual(addresses.count(site),1)


if __name__=='__main__':unittest.main(verbosity=2)
