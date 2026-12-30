"""RAW CONVERSION > FILM SIMULATION identity from the selected body's menu graph."""
from hashlib import sha256
from pathlib import Path
import struct
ROOT=Path(__file__).resolve().parents[5]
from decomp.mods.lib.films.stock_inputs import StockInputError,selected_stock,run_generator
from decomp.mods.lib.films.generate import (CHOICES,FIRST,PROFILE_COUNT,TARGET_FILMS_PATH,USER_CAPACITY,USER_FIRST,
                                            USER_LAST,builtin_ranges,stock_choices,target_films)

# Stock rows in display order: PROVIA, Velvia, ASTIA, CLASSIC CHROME,
# PRO Neg. Hi, PRO Neg. Std, MONOCHROME, +Ye, +R, +G, SEPIA.
STOCK_KEYS=[0,1,2,3,4,5,6,8,7,9,10]
END=0x7ffffffe


def generate(out,firmware,selection=()):
    stock=selected_stock(firmware)
    node=stock.symbol('ui_film_raw_conversion_node')
    descriptor=stock.native_node(node)
    children,records=stock.symbol('ui_film_raw_conversion_children'),stock.symbol('ui_film_raw_conversion_records')
    if descriptor[6:8]!=(children,records):
        raise StockInputError('RAW CONVERSION film node does not own its named tables')
    words=struct.unpack(f'<{2*len(STOCK_KEYS)+2}I',stock.read(children,8*len(STOCK_KEYS)+8))
    if list(words)!=[v for key in STOCK_KEYS for v in (key,0)]+[END,0]:
        raise StockInputError('RAW CONVERSION film choices changed')
    out.mkdir(parents=True,exist_ok=True)
    (out/'film_raw_conversion.generated.h').write_text(
        '/* Native identity from the checked RAW CONVERSION film node. */\n'
        f'#define FILM_RAW_SETTING {descriptor[2]:#x}\n'
        f'#define FILM_RAW_STOCK_ROWS {len(STOCK_KEYS)}\n'
        '#define FILM_RAW_STOCK_CHILDREN '+','.join(f'{v:#x}' for v in words)+'\n'
        f'#define FILM_RAW_FIRST {FIRST}\n'
        f'#define FILM_RAW_BUILTIN_COUNT {PROFILE_COUNT}\n'
        '/* X(first, count): the built-in intervals the shooting picker offers. */\n'
        '#define FILM_RAW_BUILTIN_RANGES(X) '+' '.join(f'X({first}, {count})' for first,count in
                                           builtin_ranges(target_films(firmware,stock_choices(stock).values())))+'\n'
        f'#define FILM_RAW_CARD_FIRST {USER_FIRST}\n'
        f'#define FILM_RAW_CARD_LAST {USER_LAST}\n'
        f'#define FILM_RAW_CAPACITY {len(CHOICES)+PROFILE_COUNT+USER_CAPACITY+1}\n'
        '/* Choices this build can list: film-sims registers the built-ins,\n'
        ' * card-films the card films. */\n'
        f'#define FILM_RAW_BUILTINS {int("film-sims" in selection)}\n'
        f'#define FILM_RAW_CARDS {int("card-films" in selection)}\n')
    for path in (Path(__file__),ROOT/'decomp/mods/lib/films/generate.py',TARGET_FILMS_PATH):
        stock.inputs[str(path.relative_to(ROOT))]=sha256(path.read_bytes()).hexdigest()
    return stock.inputs


if __name__=='__main__':run_generator(generate,selection=True)
