#include <assert.h>
#include <stddef.h>
#include <string.h>

#include "fm_stock_aspect.h"

void FM_StockAspectSettings_copy(void *record, const void *store, size_t bytes);
void FM_StockAspectCustom_copy(void *record, const void *store, size_t bytes);
unsigned int FM_StockAspectApply_code(unsigned int requested, uint64_t caller);

void fuji_copy(void *to, const void *from, size_t bytes);
void fuji_copy(void *to, const void *from, size_t bytes)
{
    memcpy(to, from, bytes);
}

/* Every stock code in every byte of the store: only 4 and 6 at the listed
 * offsets reach the record as 3:2, every other byte is copied as it is, and the
 * store keeps what it holds. */
static void check(void (*copy)(void *, const void *, size_t),
                  const unsigned int *slots, unsigned int count)
{
    for (unsigned int code = 0; code < 256; ++code) {
        uint8_t store[12], before[12], record[12];
        for (unsigned int i = 0; i < sizeof store; ++i)
            store[i] = code;
        memcpy(before, store, sizeof store);
        copy(record, store, sizeof store);
        for (unsigned int i = 0; i < sizeof store; ++i) {
            int slot = 0;
            for (unsigned int j = 0; j < count; ++j)
                slot |= slots[j] == i;
            assert(record[i] == (slot && (code == 4 || code == 6) ? 1 : code));
        }
        assert(!memcmp(store, before, sizeof store));
    }
}

int main(void)
{
    static const unsigned int settings[] = {2};
    static const unsigned int custom[] = {0, 5, 9};

    check(FM_StockAspectSettings_copy, settings, 1);
    check(FM_StockAspectCustom_copy, custom, 3);
    /* The code stock takes into use is not changed by the library. */
    for (unsigned int code = 0; code < 8; ++code)
        assert(FM_StockAspectApply_code(code, 0) == code);
    return 0;
}
