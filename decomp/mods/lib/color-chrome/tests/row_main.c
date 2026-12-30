/* Host driver for row.c: reads map (128 * 128 words), gates (256 words), a
 * pair count and the pairs from stdin, runs x70_chrome_row and writes the
 * pairs to stdout. */
#include <stdio.h>
#include <stdlib.h>

void x70_chrome_row(unsigned int *pairs, unsigned int count, const unsigned int *map,
                    const unsigned int *gates);

int main(void)
{
    static unsigned int map[128 * 128], gates[256];
    unsigned int count, *pairs;
    if (fread(map, sizeof map, 1, stdin) != 1 || fread(gates, sizeof gates, 1, stdin) != 1
            || fread(&count, sizeof count, 1, stdin) != 1)
        return 2;
    pairs = malloc((count ? count : 1) * sizeof *pairs);
    if (!pairs || fread(pairs, sizeof *pairs, count, stdin) != count) return 2;
    x70_chrome_row(pairs, count, map, gates);
    return fwrite(pairs, sizeof *pairs, count, stdout) == count ? 0 : 3;
}
