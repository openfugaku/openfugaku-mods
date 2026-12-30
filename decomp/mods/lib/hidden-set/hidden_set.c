#include "fm_hidden_set.h"

int FM_hidden_index(const unsigned int *keys, unsigned int count, unsigned int key)
{
    unsigned int low = 0, high = count;
    while (low < high) {
        unsigned int middle = (low + high) / 2;
        if (keys[middle] == key) return (int)middle;
        if (keys[middle] < key) low = middle + 1; else high = middle;
    }
    return -1;
}

int FM_hidden_has(const unsigned int *keys, unsigned int count, const unsigned int *bits,
                  unsigned int key)
{
    int index = FM_hidden_index(keys, count, key);
    return index >= 0 && FM_hidden_bit(bits, index);
}

int FM_hidden_update(unsigned int *bits, int index, int hidden, int last)
{
    unsigned int *word, mask;
    if (index < 0) return -22;
    word = &bits[(unsigned int)index / 32];
    mask = 1u << ((unsigned int)index % 32);
    if (*word & mask) {
        if (hidden) return 0;
    } else {
        if (!hidden) return 0;
        if (last) return -22;
    }
    *word ^= mask;
    return 1;
}
