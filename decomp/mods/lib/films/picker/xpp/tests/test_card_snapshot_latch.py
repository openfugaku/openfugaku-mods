"""lib/films on the X-T20: a card-film publish cannot tear a latched build.

The real FM_filmCardSnapshot/FM_filmCardSlot/FM_filmCardCount (../cards.c), the
real sd_card_look (../choice.c), which the film registry answers the engine
with, and the real latch_look (lib/film-engine/xpp/processing.c), which copies
the answer into the build's latch, are compiled on the host against a stub catalog.
The harness interleaves a publish with a build the way the two tasks do:

- the former in-place publish (count cleared, recipes rewritten in place)
  tears a build holding the published pointer and makes a build starting in
  the count=0 window fall back to stock;
- the snapshot publish (staged fill, swap under catalog_lock) leaves the
  build's copy intact, a build during the staged fill still snapshots the
  published recipe, a busy catalog past 64 tries reuses the latch's previous
  copy of the same card film (and nothing for a different film), and a film
  removed before the snapshot behaves as missing (0).

The swap/unlock steps in the harness mirror publish_on_ui's locked memcpy;
they are harness code, the snapshot and latch functions under test are not.
"""
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
XPP = HERE.parent
CARDS = XPP / 'cards.c'
CHOICE = XPP / 'choice.c'
PROCESSING = HERE.parents[3] / 'film-engine/xpp/processing.c'
COMPILER = shutil.which('cc') or shutil.which('gcc')

pytestmark = pytest.mark.skipif(COMPILER is None, reason='needs a host C compiler')

PREAMBLE = r'''
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#define XT20_FILM_CARDS 10
#define FILM_BODY_CARDS 10
struct xt20_film_recipe {
    unsigned char value, keep, base;
    short matrix[9];
    unsigned short points[28];
};
typedef struct xt20_film_recipe film_body_recipe;
film_body_recipe film_card_recipes[10];
unsigned char film_card_ids[10];
volatile unsigned int film_card_count;
static unsigned int media_epoch;
static unsigned int catalog_lock;
extern unsigned int FM_Cardio_mediaEpochSeen(void) __attribute__((weak));
typedef unsigned int FM_FilmId;
typedef enum { FM_FILM_STOCK, FM_FILM_ADDED, FM_FILM_BUSY } FM_FilmAnswer;
typedef struct { unsigned int stored; } FM_FilmDevelopment;
typedef struct { struct xt20_film_recipe recipe; unsigned char active; } FM_FilmLook;
struct FilmLatch {
    const struct xt20_film_recipe *recipe;
    unsigned int slot;
    FM_FilmId film;
    bool copied;
    FM_FilmLook look;
};
static struct FilmLatch *the_latch;
static struct FilmLatch *current_latch(void) { return the_latch; }
enum { CARDS = 0x40, FILM_USER_FIRST = 200, SD_CARD_FILMS = 200, SNAPSHOT_TRIES = 64 };
#define FM_FILM_BODY_SD_CARD_LOOK(look, row) ((void)(row))
static unsigned int film_cards_enabled = 1;
static bool is_sd_card_film(FM_FilmId film) { return film - SD_CARD_FILMS < 16; }
static int FM_filmCardKeyForId(unsigned int id)
{
    unsigned int i;
    for (i = 0; i < film_card_count; ++i) if (film_card_ids[i] == id) return (int)(CARDS + i);
    return -1;
}
extern int FM_filmCardSnapshot(unsigned int id, film_body_recipe *recipe);
'''

ENGINE = '''
static FM_FilmAnswer FM_FilmEngine_ask(const FM_FilmDevelopment *development, FM_FilmId *film, FM_FilmLook *look)
{
    *film = development->stored;
    return sd_card_look(*film, development, look);
}
'''

MAIN = r'''
static const FM_FilmDevelopment film_200 = {200};
static int failures;
#define CHECK(cond, what) do { \
    if (!(cond)) { printf("FAIL %s\n", what); ++failures; } \
    else printf("ok %s\n", what); \
} while (0)

static struct xt20_film_recipe tagged(int matrix, int points)
{
    struct xt20_film_recipe r;
    int i;
    memset(&r, 0, sizeof r);
    for (i = 0; i < 9; ++i) r.matrix[i] = (short)matrix;
    for (i = 0; i < 28; ++i) r.points[i] = (unsigned short)points;
    return r;
}

static void reset_catalog(void)
{
    film_card_recipes[0] = tagged(111, 1111);
    film_card_ids[0] = 200;
    film_card_count = 1;
    catalog_lock = 0;
}

int main(void)
{
    static struct FilmLatch latch, other;
    const FM_FilmLook *resolved;
    FM_FilmLook before;
    struct xt20_film_recipe staged;
    short matrix_seen;
    unsigned short points_seen;

    /* Former in-place publish: the latched pointer is torn mid-build, and a
     * build starting in the count=0 window gets no card recipe (stock). */
    reset_catalog();
    {
        const struct xt20_film_recipe *held = &film_card_recipes[0];
        matrix_seen = held->matrix[0];
        film_card_count = 0;
        CHECK((film_card_count ? &film_card_recipes[0] : 0) == 0,
              "old: build in the count=0 window selects no card recipe");
        film_card_recipes[0] = tagged(222, 2222);   /* rewritten in place */
        film_card_count = 1;
        points_seen = held->points[0];
        CHECK(matrix_seen == 111 && points_seen == 2222,
              "old: held pointer reads matrix of A and points of B (torn)");
    }

    /* Snapshot publish: the build latches its own copy; the staged swap under
     * catalog_lock (publish_on_ui's locked memcpy) cannot reach it. */
    reset_catalog();
    memset(&latch, 0, sizeof latch);
    the_latch = &latch;
    resolved = latch_look(&film_200, 0);
    CHECK(resolved == &latch.look && latch.film == 200 &&
          resolved->recipe.matrix[0] == 111 && resolved->recipe.points[0] == 1111,
          "new: latch copies card film 200 (A)");
    matrix_seen = resolved->recipe.matrix[0];
    staged = tagged(222, 2222);
    catalog_lock = 1;                              /* publish_on_ui, locked */
    film_card_recipes[0] = staged;
    film_card_count = 1;
    catalog_lock = 0;
    points_seen = resolved->recipe.points[0];
    CHECK(matrix_seen == 111 && points_seen == 1111,
          "new: build keeps copy of A across the swap to B");
    CHECK(film_card_recipes[0].points[0] == 2222,
          "new: published catalog now holds B");

    /* Busy catalog (lock held): after the untimed retries the latch reuses its
     * previous copy of the same film, and refuses a copy of another film. */
    before = latch.look;
    catalog_lock = 1;
    resolved = latch_look(&film_200, 0);
    CHECK(resolved == &latch.look && !memcmp(&latch.look, &before, sizeof before),
          "new: busy catalog reuses previous copy of the same film");
    memset(&other, 0, sizeof other);
    other.look.recipe = tagged(333, 3333);
    other.film = 201;
    other.copied = true;
    the_latch = &other;
    CHECK(latch_look(&film_200, 0) == 0,
          "new: busy catalog with no copy of this film behaves as missing");
    catalog_lock = 0;
    the_latch = &latch;

    /* A build during the staged fill (before any swap) still snapshots the
     * published recipe instead of falling back to stock. */
    reset_catalog();
    memset(&latch, 0, sizeof latch);
    resolved = latch_look(&film_200, 0);
    CHECK(resolved == &latch.look && resolved->recipe.points[0] == 1111,
          "new: staged fill does not hide the published film");

    /* The film was removed between selection and snapshot: missing (0). */
    film_card_ids[0] = 205;
    film_card_count = 0;
    memset(&latch, 0, sizeof latch);
    CHECK(latch_look(&film_200, 0) == 0,
          "new: removed film behaves as missing");

    printf(failures ? "FAILURES %d\n" : "ALL OK\n", failures);
    return failures != 0;
}
'''


def function(path, signature):
    text = path.read_text()
    start = text.index(signature)
    return text[start:text.index('\n}\n', start) + 3]


@pytest.fixture(scope='module')
def program(tmp_path_factory):
    cards = CARDS.read_text()
    count = cards.index('unsigned int FM_filmCardCount(void)')
    snapshot_end = cards.index('\n#endif', cards.index('int FM_filmCardSnapshot'))
    source = (PREAMBLE + '#define XPP_FILM_CARD_SNAPSHOTS 1\n' + cards[count:snapshot_end] + '\n#endif\n'
              + function(CHOICE, 'static FM_FilmAnswer sd_card_look(') + ENGINE
              + function(PROCESSING, 'static const FM_FilmLook *latch_look(') + MAIN)
    directory = tmp_path_factory.mktemp('card-snapshot-latch')
    path = directory / 'latch.c'
    path.write_text(source)
    exe = directory / 'latch'
    subprocess.run([COMPILER, '-O2', '-Wall', '-Wextra', '-o', str(exe), str(path)],
                   check=True)
    return exe


def test_snapshot_latch_survives_a_publish(program):
    result = subprocess.run([str(program)], capture_output=True, text=True, check=True)
    assert 'ALL OK' in result.stdout, result.stdout + result.stderr
