#include <assert.h>
#include <stdlib.h>
#include <string.h>

struct entry { unsigned key, serial; char payload[33]; };

static int compare(const void *a, const void *b)
{
    const struct entry *left = a, *right = b;
    return (left->key > right->key) - (left->key < right->key);
}

int main(void)
{
    struct entry entries[4096];
    static const unsigned counts[] = {
        1, 2, 3, 5, 17, 23, 24, 31, 32, 33, 127, 128, 129,
        1023, 1024, 1025, 4095, 4096
    };
    unsigned count, test, i;
    qsort(NULL, 0, sizeof entries[0], compare);
    for (test = 0; test < sizeof counts / sizeof counts[0]; ++test) {
        count = counts[test];
        for (i = 0; i < count; ++i) {
            entries[i].key = (i * 113) % 19;
            entries[i].serial = i;
            memset(entries[i].payload, (int)(i % 127), sizeof entries[i].payload);
        }
        qsort(entries, count, sizeof entries[0], compare);
        for (i = 0; i < count; ++i) {
            char expected[33];
            assert(entries[i].key == (entries[i].serial * 113) % 19);
            memset(expected, (int)(entries[i].serial % 127), sizeof expected);
            assert(memcmp(entries[i].payload, expected, sizeof expected) == 0);
            if (i) {
                assert(entries[i-1].key <= entries[i].key);
                if (entries[i-1].key == entries[i].key)
                    assert(entries[i-1].serial < entries[i].serial);
            }
        }
    }
    return 0;
}
