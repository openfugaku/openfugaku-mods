#include "fm_register_filters.h"
#include <assert.h>

static unsigned int reg = 2;
static int enabled, calls;
static int active(void) { return enabled; }
static void observe(int table, void *base)
{
    assert(table == STILL_REGISTER_TABLE_MATRIX && base == &reg);
    ++calls;
}
static unsigned int add(volatile unsigned int *address, unsigned int value) { return *address + value; }
static unsigned int twice(volatile unsigned int *address, unsigned int value) { (void)address; return value * 2; }

int main(void)
{
    struct still_register_filter_state *list = 0, a = {0}, b = {0};
    const struct still_register_filter first = {active, add, observe, observe};
    const struct still_register_filter second = {active, twice, 0, 0};
    assert(!FM_Development_insertFilter(&list, &first, &a));
    assert(FM_Development_insertFilter(&list, &first, &a) == STILL_REGISTERS_REFUSED);
    assert(!FM_Development_insertFilter(&list, &second, &b));
    assert(!FM_Development_beginCopy(list, 0, 0));
    assert(!calls);
    enabled = 1;
    assert(FM_Development_beginCopy(list, STILL_REGISTER_TABLE_MATRIX, &reg));
    enabled = 0;
    assert(calls == 1 && FM_Development_filterWord(list, &reg, 3) == 10);
    FM_Development_endCopy(list, STILL_REGISTER_TABLE_MATRIX, &reg);
    assert(calls == 2);
    return 0;
}
