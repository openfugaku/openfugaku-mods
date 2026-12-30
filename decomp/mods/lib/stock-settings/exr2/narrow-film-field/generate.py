"""Use the checked selected-body film setting identity for persistence."""
from pathlib import Path
ROOT=Path(__file__).resolve().parents[6]
from decomp.mods.lib.films.stock_inputs import native_setting,selected_stock,run_generator
from decomp.mods.lib.films.generate import FIRST,PROFILE_COUNT,USER_FIRST


def generate(out,firmware):
    if firmware not in ('xe2-411','xe2s-111'):raise ValueError('No checked packed film preference for this body')
    if PROFILE_COUNT!=10:raise ValueError('No stable persistence names for this builtin catalog')
    native=native_setting(firmware,'ui_film_picker_5_alternate_node',0)
    stock=selected_stock(firmware)
    base=stock.symbol('ui_setting_code_tables')
    brackets=[]
    for index in range(3):
        setting=(stock.symbol(f'ui_film_bracket_{index}_conversion_slot')-base)//4
        nodes=[f'ui_film_picker_{n}_node' for n in range(6)
               if stock.native_node(stock.symbol(f'ui_film_picker_{n}_node'))[2]==setting]
        if len(nodes)!=1:raise ValueError('BKT setting lacks one checked native occurrence')
        brackets.append(native_setting(firmware,nodes[0],index)['setting'])
    out.mkdir(parents=True,exist_ok=True)
    (out/'film_preference.generated.h').write_text(
        '/* Native identity from the paired setter and checked menu graph. */\n'
        f'#define FILM_PREFERENCE_SETTING {native["setting"]:#x}\n'
        f'#define FILM_PREFERENCE_BKT1_SETTING {brackets[0]:#x}\n'
        f'#define FILM_PREFERENCE_BKT2_SETTING {brackets[1]:#x}\n'
        f'#define FILM_PREFERENCE_BKT3_SETTING {brackets[2]:#x}\n'
        f'#define FILM_PREFERENCE_FIRST {FIRST}\n'
        f'#define FILM_PREFERENCE_BUILTIN_COUNT {PROFILE_COUNT}\n'
        f'#define FILM_PREFERENCE_CARD_KEY_FIRST {FIRST+PROFILE_COUNT}\n'
        f'#define FILM_PREFERENCE_CARD_ID_FIRST {USER_FIRST}\n')
    from hashlib import sha256
    stock.inputs[str(Path(__file__).relative_to(ROOT))]=sha256(Path(__file__).read_bytes()).hexdigest()
    canonical=ROOT/'decomp/mods/lib/films/generate.py'
    stock.inputs[str(canonical.relative_to(ROOT))]=sha256(canonical.read_bytes()).hexdigest()
    return stock.inputs


if __name__=='__main__':run_generator(generate)
