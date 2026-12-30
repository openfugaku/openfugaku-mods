#include <stdint.h>
#include <string.h>
#include "fm_json.h"

int main(void)
{
    const uint64_t values[] = {0, UINT64_C(2147483648), UINT64_C(4294967296), UINT64_MAX};
    const char *expected[] = {"0", "2147483648", "4294967296", "18446744073709551615"};
    unsigned int i;
    for (i = 0; i < sizeof values / sizeof values[0]; ++i) {
        char output[32];
        struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
        x70_json_uint64(&writer, values[i]);
        if (x70_json_finish(&writer) < 0 || strcmp(output, expected[i])) return 1;
    }
    {
        char output[4];
        struct x70_json_writer writer = X70_JSON_WRITER(output, sizeof output);
        x70_json_uint64(&writer, 1000);
        if (x70_json_finish(&writer) >= 0) return 1;
    }
    return 0;
}
