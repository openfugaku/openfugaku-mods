#include "x70_record_half_press.h"
#include "x70mod.h"

X70_SHARED static x70_record_half_press_observer observers[4];
X70_SHARED static unsigned int count;

int x70_record_half_press_observe(x70_record_half_press_observer observer)
{
    unsigned int i;
    if (!observer) return -22;
    for (i = 0; i < count; i++) if (observers[i] == observer) return 0;
    if (count == 4) return -28;
    observers[count] = observer;
    __sync_synchronize();
    count++;
    return 0;
}

void x70_record_half_press_publish(const struct x70_record_half_press_event *event)
{
    unsigned int i, registered = count;
    if (!event) return;
    for (i = 0; i < registered; i++) observers[i](event);
}
