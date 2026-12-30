"""FILM EDITOR's copy sources on the X-T20 with default HIDE FILMS."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from . import _xpp

WALKTHROUGH_NEEDS_LINKED = ('film_editor_item', 'film_choice_key')


@card_files(_xpp.FILES)
@walkthrough('Copy SATURATION from every film with default HIDE FILMS', role='test', feature='film_editor')
def sources(camera, guide):
    _xpp.copy_every_source(camera, guide, _xpp.prepare(camera, guide))
