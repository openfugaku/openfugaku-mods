#include "output.h"
#include <assert.h>

int main(void)
{
    struct FM_Xt20RawOutputFields f;

    /* Neutral (0,0) and invalid values leave the stock L/FINE record alone. */
    f.size_index = 7; f.quality_code = 7;
    assert(!FM_Xt20Raw_outputFields(0, 0, &f));
    assert(f.size_index == 7 && f.quality_code == 7);
    assert(!FM_Xt20Raw_outputFields(3, 0, &f));
    assert(!FM_Xt20Raw_outputFields(0, 2, &f));
    assert(!FM_Xt20Raw_outputFields(0, 0, 0));

    /* API size 0..2 -> stock size index; API FINE=0 -> stock quality code 1,
     * API NORMAL=1 -> stock quality code 0. */
    assert(FM_Xt20Raw_outputFields(0, 1, &f));
    assert(f.size_index == 0 && f.quality_code == 0);
    assert(FM_Xt20Raw_outputFields(1, 0, &f));
    assert(f.size_index == 1 && f.quality_code == 1);
    assert(FM_Xt20Raw_outputFields(1, 1, &f));
    assert(f.size_index == 1 && f.quality_code == 0);
    assert(FM_Xt20Raw_outputFields(2, 0, &f));
    assert(f.size_index == 2 && f.quality_code == 1);
    assert(FM_Xt20Raw_outputFields(2, 1, &f));
    assert(f.size_index == 2 && f.quality_code == 0);
    return 0;
}
