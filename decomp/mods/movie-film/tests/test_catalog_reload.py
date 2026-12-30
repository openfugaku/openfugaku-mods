"""Native Film Editor save/reload preserves the independent movie reference."""
import importlib
from pathlib import Path
import tempfile
import unittest
import pytest

from decomp.mods.lib.tests import modtest
from emulator.viewer.camera import Camera
from fujimod.walkthroughs import Walkthrough,walkthrough
from tools.walkthroughs.__main__ import run_walkthrough
from tools.walkthroughs.fixtures import movie_recording_inputs,card_files
from tools.walkthroughs.inventory import Inventory
from tools.walkthroughs.movies import record_native_movie
from tools.walkthroughs.target import selected as walkthrough_target
from tools.emulator.prepare.card import CardBusy, CardFiles
from tools.walkthroughs.films.catalog import EDITOR_FILES,catalog
from tools.walkthroughs.films.observe import (assert_recipe_applied,
    assert_saved_recipe,wait_editor,wait_loaded)
from tools.walkthroughs.films.selection import selected_film

helpers=importlib.import_module('decomp.mods.movie-film.walkthroughs.helpers')
editing=importlib.import_module('decomp.mods.film-editor.walkthroughs.editor')


class CatalogReload(unittest.TestCase):
    @pytest.mark.cpu_slots(1)
    def test_movie_reference_uses_the_recipe_reloaded_after_an_editor_save(self):
        build=modtest.shared('x70-release')
        inventory=Inventory(build)
        with walkthrough_target(inventory.manifest['target'], manifest=inventory.manifest):
            persistence=importlib.import_module('decomp.mods.movie-film.walkthroughs.persistence')
        root=modtest.out_dir('movie-film')/'tests/catalog-reload/runs'
        root.mkdir(parents=True,exist_ok=True)
        output=Path(tempfile.mkdtemp(prefix='run-',dir=root))
        expected={}

        @card_files(EDITOR_FILES)
        @movie_recording_inputs
        @walkthrough('Select the card film for movies')
        def selected(camera,guide):
            camera.set_focus_mode('mf')
            wait_loaded(camera,range(200,215))
            film=next(film for film in catalog(camera).films if film.value==200)
            children=next(symbol for symbol in inventory.manifest['symbols'] if symbol['name']=='film_children')
            keys=[camera.word(int(children['address'],16)+offset)
                  for offset in range(0,children['size'],8)]
            keys=keys[:keys.index(0x7ffffffe)]
            self.assertEqual(keys.count(film.key),1)
            index=keys.index(film.key)
            helpers.choose(camera,guide,index+1)
            media=CardFiles.for_board(camera.board)
            camera.wait_until(lambda:not media.state()['busy'],'saved movie preference')
            def movie_reference_saved():
                try:
                    return persistence._saved(camera).get('movie',{}).get('film_simulation')=='200.JSN'
                except CardBusy:
                    return False
            camera.wait_until(movie_reference_saved,
                              'the card movie reference to save',seconds=15)

        @walkthrough('Open the selected card film in Film Editor',start_from=selected)
        def opened(camera,guide):
            editing.film_list(camera,guide)
            editing.film_home(camera,guide)

        @walkthrough('Change the card film tone curve',start_from=opened)
        def changed(camera,guide):
            expected.update(editing._change_tone(camera,guide))

        @walkthrough('Save and reload the edited card film',start_from=changed)
        def saved(camera,guide):
            editing._exit_choice(camera,guide,0,'SAVE')
            wait_editor(camera,1)
            with guide.step('View the saved card film'):
                assert_saved_recipe(camera,camera.card_file('FUJIMOD/FILMS/200.JSN'),expected)
                assert persistence._saved(camera)['movie']['film_simulation']=='200.JSN'
            camera.press('back',navigation=True)
            camera.return_to_shooting()

        @walkthrough('Record with the reloaded movie recipe',start_from=saved)
        def recorded(camera,guide):
            def verify_recording(_encoder):
                assert selected_film(camera)==200
                automatic=camera.word(camera.symbols['ui_input_settings']+0xc)==1
                assert_recipe_applied(camera,expected,automatic=automatic,explicit_recipe=True)
                assert float(helpers.thumbnail(camera).std())>12

            record_native_movie(camera,guide,frames=2,while_recording=verify_recording)
            assert persistence._saved(camera)['movie']['film_simulation']=='200.JSN'

        camera=None
        completed=[]
        try:
            for function in (selected,opened,changed,saved,recorded):
                name='movie-film/catalog-reload/'+function.__name__
                destination=output/name
                if camera is None:
                    factory=Camera.open
                else:
                    camera.resume(camera.checkpoint(),destination)
                    factory=lambda *args,**options:camera
                item=Walkthrough(Path(__file__),function.__name__,function.walkthrough_title,function)
                error,camera=run_walkthrough(inventory,item,name,destination,factory,restored=completed)
                self.assertIsNone(error,str(output))
                completed.append(name)
        finally:
            if camera is not None:camera.board.close()
        print('Native catalog-reload evidence:',output)


if __name__=='__main__':unittest.main(verbosity=2)
