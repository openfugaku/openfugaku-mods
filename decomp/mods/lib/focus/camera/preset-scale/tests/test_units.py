"""Production settings/scalar codec; optical mapping is checked separately."""
from pathlib import Path
import shutil
import subprocess

import pytest

MOD = Path(__file__).resolve().parents[1]


def test_meter_scalar_codec_preserves_infinity_and_refuses_unrepresentable_distances(tmp_path):
    cc = shutil.which('cc')
    if not cc: pytest.skip('needs a host C compiler')
    source = tmp_path/'units_test.c'
    source.write_text(r'''
#include <assert.h>
#include <math.h>
#include "fm_focus_scale_units.h"
int main(void){
    const double presets[]={0,0.3,1,1.5,2,2.5,3.5,5};
    const unsigned int expected[]={65535,300,1000,1500,2000,2500,3500,5000};
    for(unsigned int i=0;i<8;++i){
        unsigned int scalar=12345;double meters=-1;
        assert(FM_FocusScale_metersToScalar(presets[i],&scalar)&&scalar==expected[i]);
        assert(FM_FocusScale_scalarToMeters(scalar,&meters)&&meters==presets[i]);
    }
    for(unsigned int input=1;input<=65534;++input){
        double meters=-1;unsigned int output=0;
        assert(FM_FocusScale_scalarToMeters(input,&meters));
        assert(FM_FocusScale_metersToScalar(meters,&output)&&output==input);
    }
    const double invalid[]={NAN,INFINITY,-INFINITY,-1,0.00049,65.5341,65.5344,65.5345,65.535,100};
    for(unsigned int i=0;i<sizeof invalid/sizeof invalid[0];++i){
        unsigned int scalar=12345;
        assert(!FM_FocusScale_metersToScalar(invalid[i],&scalar)&&scalar==12345);
    }
    unsigned int scalar=0;double meters=-1;
    assert(FM_FocusScale_metersToScalar(0.0005,&scalar)&&scalar==1);
    assert(FM_FocusScale_metersToScalar(1.2345,&scalar)&&scalar==1235);
    assert(FM_FocusScale_metersToScalar(-0.0,&scalar)&&scalar==65535);
    assert(!FM_FocusScale_metersToScalar(1,0));
    assert(!FM_FocusScale_scalarToMeters(1000,0));
    assert(!FM_FocusScale_scalarToMeters(0,&meters)&&meters==-1);
    assert(!FM_FocusScale_scalarToMeters(65536,&meters)&&meters==-1);
    /* Input-domain cap precedes rounding: values above65.534m refuse. */
    assert(FM_FocusScale_metersToScalar(65.534,&scalar)&&scalar==65534);
    return 0;
}
''')
    executable = tmp_path/'units_test'
    subprocess.run([cc,'-std=c11','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer','-I',str(MOD/'include'),
        str(MOD/'units.c'),str(source),'-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
