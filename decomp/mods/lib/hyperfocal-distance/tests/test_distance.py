"""The exact hyperfocal distance every camera shares (hyperfocal_distance.c)."""
from pathlib import Path
from fractions import Fraction
import random
import shutil
import subprocess

import pytest

LIBRARY = Path(__file__).resolve().parents[1]


def test_hyperfocal_mm_matches_exact_optical_formula_and_rounds_conservatively(tmp_path):
    cc=shutil.which('cc')
    if not cc:pytest.skip('needs a host C compiler')
    # Independent rational model in physical units; include the full native
    # halfword/positive-int32 domain and values straddling finite scalar limits.
    cases=[(f,n,c) for f in (1,10,185,230,550,1350,2000,8000,65534)
        for n in (1,80,95,100,140,280,560,800,1600,2200,65534)
        for c in (1,5,20,30,100,2147483647)]
    cases += [(230,808,1),(230,807,1)]  # finite-cap transition
    rng=random.Random(70)
    cases += [(rng.randint(1,65534),rng.randint(1,65534),rng.choice((1,20,100,rng.randint(1,2147483647))))
        for _ in range(1024)]
    expected=[]
    for f,n,c in cases:
        focal=Fraction(f,10);aperture=Fraction(n,100);coc=Fraction(c,1000)
        distance=focal*focal/(aperture*coc)+focal
        rounded=-(-distance.numerator//distance.denominator)
        expected.append((f,n,c,rounded if rounded<=65534 else 0))
    source=tmp_path/'hyper_scalar.c'
    source.write_text('''
#include <assert.h>
#include <limits.h>
#include "fm_hyperfocal.h"
struct sample { unsigned int f,n; int c; unsigned int expected; };
static const struct sample samples[]={
'''+''.join(f'{{{f},{n},{c},{value}}},\n' for f,n,c,value in expected)+'''
};
int main(void){
    struct { unsigned int before,value,after; } out;
    for(unsigned int i=0;i<sizeof samples/sizeof samples[0];++i){
        const struct sample *s=&samples[i];
        out.before=0x11223344;out.value=0xa5a5a5a5;out.after=0x55667788;
        assert(FM_hyperfocalMm(s->f,s->n,s->c,&out.value)==(s->expected!=0));
        assert(out.value==(s->expected?s->expected:0xa5a5a5a5));
        assert(out.before==0x11223344&&out.after==0x55667788);
    }
    const struct sample invalid[]={
        {0,560,20,0},{65535,560,20,0},{UINT_MAX,560,20,0},
        {230,0,20,0},{230,65535,20,0},{230,UINT_MAX,20,0},
        {230,560,0,0},{230,560,-1,0},{230,560,INT_MIN,0}
    };
    for(unsigned int i=0;i<sizeof invalid/sizeof invalid[0];++i){
        out.value=12345;
        assert(!FM_hyperfocalMm(invalid[i].f,invalid[i].n,invalid[i].c,&out.value));
        assert(out.value==12345);
    }
    assert(!FM_hyperfocalMm(230,560,20,0));
    out.value=0;
    assert(FM_hyperfocalMm(230,560,20,&out.value)&&out.value==4747);
    assert(FM_hyperfocalMm(185,280,20,&out.value)&&out.value==6131);
    return 0;
}
''')
    executable=tmp_path/'hyper_scalar'
    subprocess.run([cc,'-std=c11','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-I',str(LIBRARY/'include'),
        str(LIBRARY/'hyperfocal_distance.c'),str(source),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
