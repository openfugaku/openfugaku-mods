"""What tests on a built EXR II image pass to and read from lib/films and lib/film-engine."""
import struct

IDENTITY = 32                        # FM_FILMS_IDENTITY
STILL = 8                            # struct film_still_record: stage, order, then the FM_FilmStill
_LAYOUT = struct.Struct('<2I2B2x5IB3xI')


def identity(function, address, film):
    """The identity FM_Films_identity (at address) gives a film id, or None. `function` is a built image's fixture."""
    text = function.h.alloc(IDENTITY)
    if not function.call(address, (film, text)):
        return None
    return function.h.read(text, IDENTITY).split(b'\0')[0].decode()


def still(film=0, detail=0, iso_class=0, noise_reduction=2, *, chosen=None, toned=0, color_level=128, adobe_rgb=0,
          working=0, converts=0):
    """An FM_FilmStill (fm_film_still.h)."""
    codes = 0 if not working else 2 if adobe_rgb else 1
    return _LAYOUT.pack(film if chosen is None else chosen, film, detail, toned, iso_class, noise_reduction,
                        color_level, adobe_rgb, codes, converts, 0)


def record(harness, address):
    """The film, detail, ISO class, NOISE REDUCTION and toning of a record film_still_encode returned."""
    values = _LAYOUT.unpack(harness.read(address + STILL, _LAYOUT.size))
    return dict(film=values[1], detail=values[2], toned=values[3], iso_class=values[4], noise_reduction=values[5])


def stub_still(function, symbols, answer, label):
    """Every photo's record is the bytes answer() returns."""
    def read(context):
        function.h.write(context.arg(1), answer())
        return 1
    function.h.stub(symbols['FM_FilmStill_read'], read, label=label)
