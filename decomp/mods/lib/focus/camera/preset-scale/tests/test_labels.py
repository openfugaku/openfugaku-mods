"""Actual XPP caption formatter: native-unit domain and real glyph repertoire."""
from pathlib import Path
import json
import shutil
import subprocess

import pytest

SCALE=Path(__file__).resolve().parents[1]
GLYPHS=SCALE.with_name('preset-mark')/'assets/glyphs.json'


def test_every_scalar_label_fits_the_shared_eight_byte_buffer_and_existing_glyphs(tmp_path):
    cc=shutil.which('cc')
    if not cc:pytest.skip('needs host C compiler')
    glyphs=''.join(g['ch'] for g in json.loads(GLYPHS.read_text())['glyphs'])
    source=tmp_path/'labels.c'
    source.write_text(f'#include "{SCALE/"labels.c"}"\nconst char glyphs[]={json.dumps(glyphs)};\n'+r'''
#include <assert.h>
#include <string.h>
int main(void){
    const int targets[]={1,50,100,300,500,1000,1500,2000,3000,5000,10000,65534,65535};
    const char *labels[]={"1mm","50mm","0.1m","0.3m","0.5m","1m","1.5m","2m","3m","5m","10m","66m","INF"};
    char out[10];
    assert(FM_FocusPreset_hasTargetText());
    for(unsigned int i=0;i<sizeof targets/sizeof *targets;++i){
        assert(FM_FocusPreset_targetText(targets[i],0,out)==out&&!strcmp(out,labels[i]));
    }
    for(int hyper=0;hyper<2;++hyper)
    for(int target=1;target<=65535;++target){
        memset(out,0xa5,sizeof out);
        assert(FM_FocusPreset_targetText(target,hyper,out+1)==out+1);
        assert(strlen(out+1)<8&&(unsigned char)out[0]==0xa5&&(unsigned char)out[9]==0xa5);
        if(hyper)assert(out[1]=='H'&&out[2]==' ');
        for(const char *p=out+1;*p;++p)assert(strchr(glyphs,*p));
    }
    for(int target=-1;target<=65536;target+=65537){
        memset(out,0xa5,sizeof out);assert(!FM_FocusPreset_targetText(target,0,out+1));
        for(unsigned int i=0;i<sizeof out;++i)assert((unsigned char)out[i]==0xa5);
    }
    memset(out,0xa5,sizeof out);assert(!FM_FocusPreset_targetText(0,1,out+1));
    for(unsigned int i=0;i<sizeof out;++i)assert((unsigned char)out[i]==0xa5);
    assert(!FM_FocusPreset_targetText(1000,0,0));
    return 0;
}
''')
    exe=tmp_path/'labels'
    subprocess.run([cc,'-std=c11','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-I',str(SCALE/'include'),
        str(source),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
