"""The X-T3 menu walk judges Focal by its own behavior: categories, the MY MENU outcome rule, Focal's Q grid
and the rear dial sweep, none of them read from the stock menu."""
from types import SimpleNamespace

import pytest

from . import xt3_menu_walk as walk
from tools.walkthroughs.menu_crawl import FAIL, PASS, SKIP, NodeResult


def node(kind='picker', status=PASS, reason='', **detail):
    return NodeResult('I.Q.', (0,), 'ROW', kind, status, reason, detail=detail)


@pytest.mark.parametrize('result, category', [
    (node('tab'), 'tab shows its title and rows'),
    (node(status=SKIP, reason='destructive or wireless row'), 'skipped with a recorded reason'),
    (node(status=FAIL, reason='a row Focal shows dimmed responded to OK', dimmed=True, observed='picker'),
     'rows Focal shows dimmed ignore OK'),
    (node(observed='stock-screen'), 'rows that leave Focal hand off to a stock screen'),
    (node(status=FAIL, observed='closed'), 'rows that leave Focal hand off to a stock screen'),
    (node(status=FAIL, observed='nothing'), 'enabled rows respond to OK'),
    (node(observed='picker'), 'pickers open and every choice applies and is restored'),
    (node(observed='page'), 'pages open and BACK restores the parent'),
    (node(observed='keyboard'), 'the keyboard opens and closes'),
    (node(status=FAIL, reason='Focal died: x'), 'rows open and return to the page'),
])
def test_categories_name_focal_behavior(result, category):
    assert walk._category(result) == category
    assert 'stock' not in category or 'hand off to a stock screen' in category


def test_my_menu_rows_act_as_focal_shows_them():
    assert walk._consistent((True, 'nothing')) and walk._consistent((False, 'stock-screen'))
    assert not walk._consistent((True, 'stock-screen')) and not walk._consistent((False, 'nothing'))
    assert not walk._consistent((False, 'closed'))


def test_q_grid_wraps_rows_and_columns():
    assert [walk._grid_move(0, key, 16) for key in ('left', 'right', 'up', 'down')] == [3, 1, 12, 4]
    assert [walk._grid_move(15, key, 16) for key in ('left', 'right', 'up', 'down')] == [14, 12, 11, 3]


def keys(*labels):
    return [(label, index) for index, label in enumerate(labels)]


def test_sweep_of_a_wrapping_tile_retraces_in_reverse():
    a, b, c = keys('0', '+1', '+2')
    assert walk._sweep_problems(a, [b, c, a], 'wrap', [c, b, a], 'wrap', True) == []
    assert walk._sweep_problems(a, [b, c, a], 'wrap', [b, c, a], 'wrap', True)
    assert walk._sweep_problems(a, [b, b, a], 'wrap', [b, b, a], 'wrap', True)
    assert walk._sweep_problems(a, [b, c, a], 'wrap', [c, b, a], 'wrap', False) == ['Q closed during a rear dial turn']


def test_sweep_of_a_stopping_tile_retraces_then_reaches_the_other_end():
    a, b, c, d = keys('0', '+1', '+2', '-1')
    assert walk._sweep_problems(a, [b, c], 'stop', [b, a, d], 'stop', True) == []
    assert walk._sweep_problems(a, [b, c], 'stop', [a, d], 'stop', True)
    assert walk._sweep_problems(a, [], 'stop', [], 'stop', True) == ['the rear dial never changed the tile']
    assert walk._sweep_problems(a, [], 'stop', [d], 'stop', True) == []
    assert walk._sweep_problems(a, [b], None, [], 'stop', True)


def test_no_stock_fixture_is_read():
    source = walk.__file__ and open(walk.__file__).read()
    assert 'xt3_stock_q' not in source and 'like stock' not in source
    assert not hasattr(walk, 'STOCK_Q')


def test_dial_walk_stops_where_a_detent_applies_nothing():
    state = SimpleNamespace(apply_count=0, current=0)
    values = ['0', '+1', '+2']

    class Camera:
        def quick_state(self):
            return SimpleNamespace(apply_count=state.apply_count, current=state.current,
                                   values=[value.encode() for value in values[state.current:state.current + 1]] * 16)

        def turn_dial(self, control, steps, until=None, description=None):
            if 0 <= state.current + steps < len(values):
                state.current += steps
                state.apply_count += 1
            if until is not None and not until():
                raise TimeoutError(description)

        class focalized_ui_menu:
            @staticmethod
            def state(board):
                return SimpleNamespace(open_page=walk.PAGE_QUICK_OPEN)

        board = None

    plus, end, open_always = walk._dial_walk(Camera(), 0, 1)
    assert [k[1] for k in plus] == [1, 2] and end == 'stop' and open_always
    minus, end, _ = walk._dial_walk(Camera(), 0, -1)
    assert [k[1] for k in minus] == [1, 0] and end == 'stop'


def test_manual_focus_lever_fails_with_the_reason():
    camera = SimpleNamespace(control_position=lambda control: 'M')
    with pytest.raises(AssertionError, match='focus mode lever to S or C'):
        walk._require_autofocus_lever(camera)
    assert walk._require_autofocus_lever(SimpleNamespace(control_position=lambda control: 'S')) == 'S'


def test_dial_timeout_names_tile_and_quick_state():
    state = SimpleNamespace(apply_refused=1, apply_count=3, property=856,
                            titles=[b'AF MODE', walk.FILM_TITLE.encode()], values=[b'S', b'ACROS'])
    camera = SimpleNamespace(quick_state=lambda: state, control_position=lambda control: 'C')
    error = walk._timeout_context(camera, 'AF MODE', TimeoutError('the rear dial'))
    assert isinstance(error, TimeoutError)
    assert all(part in str(error) for part in ('AF MODE', 'apply_refused=1', 'focus_mode=C', 'property=856', "film='ACROS'"))
    assert 'allowed_count' not in str(error)


def test_q_menu_reads_the_film_first_makes_it_color_before_color_and_restores_by_value():
    source = open(walk.__file__).read()
    body = source[source.index("def q_menu("):]
    assert body.index('film_start = _film_value(camera)') < body.index('_step_tiles(')
    assert 'slot != color_tile' in body and body.index('_off_monochrome(camera)') < body.index('_step_tiles(')
    assert 'finally:' in body and body.index('_step_tiles(') < body.index('finally:')
    restore = body[body.index('finally:'):]
    assert '_quick_open(camera)' in restore and '_restore_film(camera, film_start)' in restore
    assert 'the film was restored after the tile steps' in restore
    assert 'original_effective=film_start, final_effective=now' in restore


class FilmCamera:
    """A film tile whose list position differs from its stock value, as on the physical X-T3 (live rebuilt list)."""
    # list position -> stock effective value of property 764, in the physical order (PRO Neg. Std not listed)
    VALUES = [0, 3, 1, 14, 13, 15, 17, 19, 18, 20, 8, 10, 9, 11, 5]

    def __init__(self, position):
        self.state = SimpleNamespace(current=position, apply_count=0, value=0)
        self.steps = 0

    def quick_state(self):
        return SimpleNamespace(apply_count=self.state.apply_count, current=self.state.current,
                               value=self.state.value)

    def turn_dial(self, control, steps, until=None, description=None):
        nxt = self.state.current + steps
        if 0 <= nxt < len(self.VALUES):
            self.state.current = nxt
            self.state.apply_count += 1
            self.state.value = self.VALUES[nxt]
            self.steps += 1


@pytest.mark.parametrize('start', [6, 7, 10, 13, 14])
def test_off_monochrome_steps_back_to_a_color_film_by_value(start):
    camera = FilmCamera(start)
    assert walk._off_monochrome(camera)
    assert camera.quick_state().value not in walk.MONOCHROME_FILMS
    assert FilmCamera.VALUES[camera.state.current] == 15


def test_film_value_reads_the_original_without_moving_the_film():
    for start in (0, 6, 14):
        camera = FilmCamera(start)
        assert walk._film_value(camera) == FilmCamera.VALUES[start] and camera.state.current == start


@pytest.mark.parametrize('start, moved', [(6, 3), (13, 5), (3, 14), (0, 9)])
def test_restore_film_matches_the_original_value_not_the_list_position(start, moved):
    camera = FilmCamera(start)
    original = FilmCamera.VALUES[start]
    # the list is rebuilt: the same value now sits at another position
    camera.state.current = moved
    camera.state.value = FilmCamera.VALUES[moved]
    restored, now = walk._restore_film(camera, original)
    assert restored and now == original and FilmCamera.VALUES[camera.state.current] == original


def test_restore_film_reports_a_value_it_cannot_reach():
    restored, now = walk._restore_film(FilmCamera(3), 99)
    assert not restored and now in FilmCamera.VALUES


def test_monochrome_films_are_acros_monochrome_and_sepia_by_value():
    assert [i for i, value in enumerate(FilmCamera.VALUES) if value in walk.MONOCHROME_FILMS] == list(range(6, 15))
