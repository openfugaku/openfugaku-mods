#include "api.h"
#include "x70_metering_record.h"

extern const unsigned int metering_stock_snapshot_available;
void metering_stock_snapshot(struct highlight_fast_snapshot *snapshot);

const unsigned int metering_stock_snapshot_available = 1;

/* X70 1.10 uncached aliases: exposure summary, grid request, the ISO
 * record's pointer, CREC, S1 count, UI and system modes. */
void metering_stock_snapshot(struct highlight_fast_snapshot *snapshot)
{
    unsigned int pointer;
    interface_copy_memory(snapshot->summary,(void *)0x415c028c,0x30);
    interface_copy_memory(snapshot->request,(void *)0x415c0400,0x2c);
    pointer=*(volatile unsigned int *)0x40c62dd0 & 0x3fffffffU;
    snapshot->iso=pointer>=0x100000 && pointer<=0x1ffffea8 && !(pointer&3)?
        *(volatile short *)((pointer+0x154)|0x40000000):0;
    snapshot->crec=*(volatile unsigned short *)0x415e4f48;
    snapshot->s1_count=*(volatile unsigned char *)0x4162dbac;
    snapshot->ui_mode=*(volatile unsigned int *)0x40cbd3e0;
    snapshot->system_mode=*(volatile unsigned int *)0x40ca84e4;
}
