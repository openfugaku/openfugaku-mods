#include <assert.h>
#include "../../../include/fm_cardio.h"

unsigned int host_tokens[16], host_media_busy, host_media_last = 77;
static int since, asked;

int dispatch_elapsed_milliseconds(int start) { asked = start; return since; }

int main(void)
{
    since = 2000;
    assert(!FM_Cardio_stockBusy() && asked == 77);
    for (int i = 0; i < 16; i++) {
        host_tokens[i] = 1;
        assert(FM_Cardio_stockBusy());
        host_tokens[i] = 0;
    }
    host_media_busy = 1;
    assert(FM_Cardio_stockBusy());
    host_media_busy = 0;
    since = 1999;
    assert(FM_Cardio_stockBusy());
    since = 2000;
    assert(!FM_Cardio_stockBusy());
    return 0;
}
