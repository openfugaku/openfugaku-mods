"""The film simulation of the shot is printed along the edge of the 35 mm
styles: choose each film through the native picker, take a photograph and
read the frame's label, with 35-TO-120 on. A filtered MONOCHROME prints as plain MONOCHROME."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.films.catalog import CARD_FILES, catalog
from tools.walkthroughs.films.choices import choose_film
from tools.walkthroughs.films.observe import wait_loaded
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import apply_menu_choice, manual_focus

ARROW = '\x01'
FULL, NEGATIVE = 4, 0
# Film value -> the simple base name the 35-to-120 conversion prints.
NAMES = {13: 'CLASSIC CHROME', 0: 'PROVIA', 18: 'REALA ACE', 9: 'MONOCHROME'}   # 9: MONOCHROME + Ye FILTER


def _bottom(camera):
    data = bytes(camera.board.read_memory(camera.symbols['borders_last_bottom'], 64, 0))
    return data.split(b'\0', 1)[0].decode('latin-1')


def _films(camera, guide, values):
    manual_focus(camera, guide)
    wait_loaded(camera, range(200, 216))
    apply_menu_choice(camera, guide, 'borders_enabled_item', 1, 'ON')
    apply_menu_choice(camera, guide, 'borders_style_item', FULL, '35-TO-120')
    films = catalog(camera).films
    for value in values:
        choose_film(camera, guide, next(i for i, film in enumerate(films) if film.value == value))
        camera.return_to_shooting()
        camera.take_photo()
        with guide.step(f'Read the edge printing of a {NAMES[value]} photograph'):
            assert camera.word(camera.symbols['borders_last_status']) == 0
            label = _bottom(camera)
            assert label.startswith(NAMES[value]+'  '), (value, label)
            assert label.endswith('A '+ARROW), label


# No hidden films, so the picker lists every film the walkthrough orders by.
# Two guides, each inside the 60 CPU-second limit (FILM BORDERS is one page
# deeper under FILM EFFECTS; the four films took 56 to 60+ CPU-s in one).
@card_files({**CARD_FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Print the film simulation on the film border')
def film_simulation_name(camera, guide):
    _films(camera, guide, (13, 18))


@card_files({**CARD_FILES, 'FUJIMOD/SETTINGS.JSN': b'{"films":{"hidden":[]}}\n'})
@still_capture_inputs
@walkthrough('Print PROVIA and plain MONOCHROME on the film border')
def film_simulation_name_mono(camera, guide):
    _films(camera, guide, (0, 9))
