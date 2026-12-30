"""XPP adapter lifecycle protocol; native hook/event coverage is separate."""
from pathlib import Path
import shutil
import subprocess

import pytest


def test_readback_acceptance_reset_and_stale_completion(tmp_path):
    compiler = shutil.which('cc')
    if not compiler:
        pytest.skip('needs a host C compiler')
    source = tmp_path / 'readback.c'
    source.write_text(r'''
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include "readback.h"
static struct FM_FocusReadback shared;
static unsigned int done, observed;
static void *reader(void *unused){
    (void)unused;
    while(!__atomic_load_n(&done,__ATOMIC_ACQUIRE)){
        struct FM_FocusReadbackSample sample;
        if(FM_FocusReadback_read(&shared,&sample)){
            assert(sample.context&&sample.serial);
            assert(sample.position==(int)(sample.serial%30000));
            assert(sample.context==(sample.serial-1)/1000+1);
            __atomic_store_n(&observed,sample.serial,__ATOMIC_RELEASE);
        }
    }
    return 0;
}
int main(void){
    struct FM_FocusReadback state={0};
    struct FM_FocusReadbackTicket first={9,9},second={8,8};
    struct FM_FocusReadbackSample sample={7,7,777};
    assert(!FM_FocusReadback_read(&state,&sample)&&sample.position==777);
    assert(!FM_FocusReadback_begin(&state,&first)&&first.epoch==9&&first.serial==9);
    FM_FocusReadback_reset(&state);
    assert(FM_FocusReadback_begin(&state,&first));
    assert(!FM_FocusReadback_begin(&state,&second)&&second.epoch==8&&second.serial==8);
    assert(!FM_FocusReadback_read(&state,&sample));
    assert(FM_FocusReadback_finish(&state,&first,1,-123));
    assert(FM_FocusReadback_read(&state,&sample));
    assert(sample.context==1&&sample.serial==1&&sample.position==-123);
    assert(!FM_FocusReadback_finish(&state,&first,1,333)); /* duplicate */
    assert(FM_FocusReadback_read(&state,&sample)&&sample.position==-123);

    assert(FM_FocusReadback_begin(&state,&second));
    assert(!FM_FocusReadback_read(&state,&sample)&&sample.position==-123);
    assert(!FM_FocusReadback_finish(&state,&first,1,333)); /* previous request */
    assert(FM_FocusReadback_finish(&state,&second,1,100));
    assert(FM_FocusReadback_read(&state,&sample));
    assert(sample.context==1&&sample.serial==2&&sample.position==100);

    assert(FM_FocusReadback_begin(&state,&first));
    FM_FocusReadback_reset(&state);
    assert(!FM_FocusReadback_read(&state,&sample));
    assert(FM_FocusReadback_begin(&state,&second));
    assert(!FM_FocusReadback_finish(&state,&first,1,333)); /* pre-reset reply */
    assert(FM_FocusReadback_finish(&state,&second,1,200));
    assert(FM_FocusReadback_read(&state,&sample)&&sample.context==2&&sample.position==200);

    const int rejected[]={-32768,-40000,32768,40000};
    for(unsigned int i=0;i<sizeof rejected/sizeof rejected[0];++i){
        assert(FM_FocusReadback_begin(&state,&first));
        assert(!FM_FocusReadback_finish(&state,&first,1,rejected[i]));
        assert(!FM_FocusReadback_read(&state,&sample)&&sample.position==200);
    }
    assert(FM_FocusReadback_begin(&state,&first));
    assert(!FM_FocusReadback_finish(&state,&first,0,300)); /* zero return is not acceptance */
    assert(!FM_FocusReadback_read(&state,&sample));
    assert(FM_FocusReadback_begin(&state,&first));
    assert(FM_FocusReadback_finish(&state,&first,1,-32767));
    assert(FM_FocusReadback_read(&state,&sample)&&sample.position==-32767);
    assert(FM_FocusReadback_begin(&state,&first));
    assert(FM_FocusReadback_finish(&state,&first,1,32767));
    assert(FM_FocusReadback_read(&state,&sample)&&sample.position==32767);

    assert(FM_FocusReadback_begin(&state,&first));
    FM_FocusReadback_invalidate(&state);
    assert(!FM_FocusReadback_finish(&state,&first,1,333));
    assert(!FM_FocusReadback_read(&state,&sample));
    assert(FM_FocusReadback_begin(&state,&second));
    assert(!FM_FocusReadback_finish(&state,&first,1,333));
    assert(FM_FocusReadback_finish(&state,&second,1,444));
    assert(FM_FocusReadback_read(&state,&sample)&&sample.context==2&&sample.position==444);

    /* Exhaustion never wraps to an identity held by an earlier gesture. */
    state.epoch=UINT_MAX;FM_FocusReadback_reset(&state);
    assert(!FM_FocusReadback_begin(&state,&first)&&!FM_FocusReadback_read(&state,&sample));
    state=(struct FM_FocusReadback){.epoch=1,.serial=UINT_MAX};
    assert(!FM_FocusReadback_begin(&state,&first)&&!FM_FocusReadback_read(&state,&sample));

    pthread_t thread;assert(!pthread_create(&thread,0,reader,0));
    for(unsigned int i=0;i<100000;++i){
        if(!(i%1000))FM_FocusReadback_reset(&shared);
        assert(FM_FocusReadback_begin(&shared,&first));
        assert(FM_FocusReadback_finish(&shared,&first,1,(int)(first.serial%30000)));
        if(i%1000==999){
            unsigned int spins=0;
            while(__atomic_load_n(&observed,__ATOMIC_ACQUIRE)!=first.serial&&spins++<100000)sched_yield();
            assert(__atomic_load_n(&observed,__ATOMIC_ACQUIRE)==first.serial);
        }
    }
    __atomic_store_n(&done,1,__ATOMIC_RELEASE);assert(!pthread_join(thread,0));
    return 0;
}
''')
    executable = tmp_path / 'readback'
    subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-pthread', '-I', str(Path(__file__).resolve().parents[1]),
                    str(source), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
