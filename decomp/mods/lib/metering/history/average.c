#include "FM_metering_history.h"

int FM_metering_history_average(const struct FM_metering_history *history,
                               short output[FM_METERING_HISTORY_CELLS])
{
    unsigned int i, cell;
    int divisor;
    if(!history || !history->rows || !history->valid || !output ||
       history->cursor>=FM_METERING_HISTORY_ROWS ||
       history->count>FM_METERING_HISTORY_ROWS) return 0;
    divisor=(int)history->current_weight+(int)history->count;
    if(divisor<=0 || !history->valid[history->cursor]) return 0;
    for(i=0;i<history->count;++i)
        if(!history->valid[(history->cursor-i)&(FM_METERING_HISTORY_ROWS-1)]) return 0;
    for(cell=0;cell<FM_METERING_HISTORY_CELLS;++cell) {
        int sum=history->current_weight*(int)history->rows[history->cursor][cell];
        for(i=0;i<history->count;++i)
            sum+=history->rows[(history->cursor-i)&(FM_METERING_HISTORY_ROWS-1)][cell];
        /* Keep translation wide enough for any int shift before s16 wrap. */
        output[cell]=(short)((long long)(sum/divisor)+history->shift);
    }
    return 1;
}
