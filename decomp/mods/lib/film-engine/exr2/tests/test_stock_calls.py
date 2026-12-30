"""Film fallback calls must survive compilation as mapped stock dependencies."""
from pathlib import Path
import subprocess
import unittest

from decomp.tools import mod
from decomp.tools import stock_code
from decomp.tools import mod_port


def function_source(source, signature):
    start=source.index(signature)
    opening=source.index('{',start)
    depth=1
    for end in range(opening+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise ValueError('Unterminated film function: '+signature)


class StockCalls(unittest.TestCase):
    def test_both_fallbacks_retain_named_undefined_symbols(self):
        directory=Path(__file__).resolve().parent
        source=(directory.parent/'develop.c').read_text()
        # Compile the maintained functions with only their surrounding APIs
        # declared. No guest execution or copied implementation is involved.
        translation='''struct stage_state;
void scan_translate_kind_8_9_10(int *, int);
int capture_selected_setting_code(struct stage_state *);
typedef unsigned int FM_FilmId;
typedef struct { unsigned short maker_code; } FM_FilmLook;
enum { FM_FILM_STOCK };
int FM_FilmExr2_lookOf(unsigned int, FM_FilmId *, FM_FilmLook *);
unsigned int FM_FilmExr2_captureFilm(const void *);
int added_film(unsigned int, FM_FilmId *);
void prepare_recipe_context(void *, FM_FilmId);
volatile unsigned int film_capture_selected;
const void *volatile film_still_maker_stage;
'''
        translation+='\n'.join(function_source(source,signature) for signature in (
            'void film_translate_filter(', 'unsigned int film_metadata('))
        out=directory/'out/tests/stock-calls';out.mkdir(parents=True,exist_ok=True)
        obj=out/'fallbacks.o'
        subprocess.run([mod.build.CC,'-x','c','-marm','-mcpu=cortex-r4','-O1',
            '-ffunction-sections','-c','-','-o',str(obj)],input=translation.encode(),
            stdout=subprocess.PIPE,stderr=subprocess.PIPE,check=True)
        names,_=mod_port.object_inputs(obj)
        self.assertTrue({'scan_translate_kind_8_9_10','capture_selected_setting_code'}<=names,names)

    def test_sibling_mappings_follow_the_original_hook_callees(self):
        _,stocks,rows,_=mod_port.load_target('xe2s-111')
        source=stock_code.reader(mod_port.maps.registry.regions(mod_port.maps.registry.load('x70-110')))
        target=stock_code.reader([(s['base'],s['data']) for s in stocks])
        for caller,callee in [('scan_set_option_114','scan_translate_kind_8_9_10'),
                              ('capture_store_selected_setting','capture_selected_setting_code')]:
            for prefix,read in [('x70',source),('other',target)]:
                site=int(rows[caller][prefix+'_address'],0)+12
                word=int.from_bytes(read(site,4),'little')
                branch=mod.decode_branch(word,site)
                self.assertEqual(branch['target'],int(rows[callee][prefix+'_address'],0))


if __name__=='__main__':
    unittest.main()
