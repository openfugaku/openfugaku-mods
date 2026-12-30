"""lib/films on the X-T20 2.11: the card-film curve refit (../include/film_cards_body_xt20.h), on the host.

A card film whose combined curve uses other segment widths than the X-T20's standard
2,2,3,4,5,5,5,6,6 is refitted when it is published, with integer arithmetic (the mod build
links no libgcc). The marked part of film_cards_body_xt20.h is compiled with the host compiler and compared
with lib/films/picker/xpp/generate.py's fit_standard, the fit the built-in films use.
"""
from importlib import import_module
import json
import shutil
import subprocess
from pathlib import Path

import pytest

MODS = Path(__file__).resolve().parents[5]
CARDS = MODS / 'lib' / 'films' / 'xt20-choice' / 'include' / 'film_cards_body_xt20.h'
FIXTURE = MODS / 'card-films' / 'tests' / 'fixtures' / '212CNCV3.JSN'
COMPILER = shutil.which('cc') or shutil.which('gcc')

pytestmark = pytest.mark.skipif(COMPILER is None, reason='needs a host C compiler')

MAIN = r'''
#include <stdio.h>
int main(void)
{
    unsigned char exponents[9];
    unsigned short points[28], out[28];
    unsigned int i, v;
    for (i = 0; i < 9; ++i) { if (scanf("%u", &v) != 1) return 1; exponents[i] = (unsigned char)v; }
    for (i = 0; i < 28; ++i) { if (scanf("%u", &v) != 1) return 1; points[i] = (unsigned short)v; }
    refit(exponents, points, out);
    for (i = 0; i < 28; ++i) printf("%u\n", out[i]);
    return 0;
}
'''


@pytest.fixture(scope='module')
def refit_program(tmp_path_factory):
    text = CARDS.read_text()
    begin = text.index('/* refit: begin')
    end = text.index('/* refit: end */')
    directory = tmp_path_factory.mktemp('refit')
    source = directory / 'refit.c'
    source.write_text(text[begin:end] + MAIN)
    program = directory / 'refit'
    subprocess.run([COMPILER, '-O2', '-Wall', '-Werror', '-o', str(program), str(source)], check=True)
    return program


def _refit(program, exponents, points):
    stdin = ' '.join(str(v) for v in [*exponents, *points])
    result = subprocess.run([str(program)], input=stdin, capture_output=True, text=True, check=True)
    return [int(line) for line in result.stdout.split()]


@pytest.fixture(scope='module')
def generate():
    return import_module('decomp.mods.lib.films.picker.xpp.generate')


def _error(generate, points, target):
    return max(abs(generate.evaluate(generate.STANDARD, points, j / 4096) - target(j / 4096))
               for j in range(4097))


def test_the_fixture_curve_refits_as_the_generator_fits(refit_program, generate):
    curve = json.loads(FIXTURE.read_text())['tone_curve']['combined']
    widths, source = curve['widths'], curve['points']
    assert widths != generate.STANDARD
    target = lambda x: generate.evaluate(widths, source, x)  # noqa: E731
    reference, reference_error = generate.fit_standard(target)
    points = _refit(refit_program, widths, source)
    assert len(points) == 28 and all(0 <= v <= 16383 for v in points)
    assert points[0] == reference[0] and points[-1] == reference[-1]
    # Ends of every segment are samples of the source curve, as the generator takes them.
    assert all(abs(points[i] - reference[i]) <= 1 for i in range(0, 28, 3))
    # 64 samples per segment instead of 512: the fit stays within 0.1% of full scale of
    # the generator's own error.
    assert _error(generate, points, target) <= reference_error + 16


def test_a_standard_curve_is_reproduced(refit_program, generate):
    """A curve already on the standard segments refits onto itself (within rounding)."""
    source = generate.fit_standard(lambda x: 16383 * x ** 0.8)[0]
    points = _refit(refit_program, generate.STANDARD, source)
    assert max(abs(a - b) for a, b in zip(points, source)) <= 3
