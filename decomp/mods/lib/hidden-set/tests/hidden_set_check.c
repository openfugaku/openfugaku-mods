#include <stdio.h>

#include "fm_hidden_set.h"

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

static const unsigned int keys[] = {2, 5, 9, 11, 40};
static unsigned int bits[1];

int main(void)
{
    CHECK(FM_hidden_index(keys, 5, 9) == 2);
    CHECK(FM_hidden_index(keys, 5, 40) == 4);
    CHECK(FM_hidden_index(keys, 5, 7) == -1);
    CHECK(!FM_hidden_has(keys, 5, bits, 5));
    int bit = FM_hidden_index(keys, 5, 5);
    CHECK(FM_hidden_update(bits, bit, 1, 0) == 1);
    CHECK(FM_hidden_has(keys, 5, bits, 5));
    CHECK(!FM_hidden_has(keys, 5, bits, 9));
    CHECK(FM_hidden_update(bits, bit, 1, 1) == 0);
    CHECK(FM_hidden_update(bits, bit, 0, 1) == 1);
    CHECK(!FM_hidden_has(keys, 5, bits, 5));
    CHECK(FM_hidden_update(bits, FM_hidden_index(keys, 5, 7), 1, 0) == -22);
    CHECK(FM_hidden_update(bits, bit, 1, 1) == -22);
    CHECK(!bits[0]);
    CHECK(FM_hidden_update(bits, bit, 0, 0) == 0);
    CHECK(FM_hidden_update(bits, bit, 2, 0) == 1);
    CHECK(FM_hidden_has(keys, 5, bits, 5));
    puts("ok");
    return 0;
}
