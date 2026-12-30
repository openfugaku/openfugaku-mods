#ifndef FM_REGISTER_FILTERS_H
#define FM_REGISTER_FILTERS_H

enum still_register_table {
    STILL_REGISTER_TABLE_C50C,
    STILL_REGISTER_TABLE_EXTENDED_CONFIG,
    STILL_REGISTER_TABLE_C5CC,
    STILL_REGISTER_TABLE_MATRIX,
    STILL_REGISTER_TABLE_C614,
    STILL_REGISTER_TABLE_AUX_CONFIG,
    STILL_REGISTER_TABLE_CONFIG,
    STILL_REGISTER_TABLE_C6A4,
    STILL_REGISTER_TABLE_C848,
    STILL_REGISTER_TABLE_C5A8,
    STILL_REGISTER_TABLE_C6EC,
    STILL_REGISTER_TABLE_COUNT
};
#define STILL_REGISTER_TABLE_UNKNOWN (-1)

/* Any callback may be null except active. word(address, value) returns the
 * value stored at the register address; address is the destination register. */
struct still_register_filter {
    int (*active)(void);
    unsigned int (*word)(volatile unsigned int *address, unsigned int value);
    void (*before)(int table, void *base);
    void (*after)(int table, void *base);
};

/* Owned by the library: the filter is set on registration, and selected is
 * recomputed from active() at every copy. The caller supplies persistent storage. */
struct still_register_filter_state {
    const struct still_register_filter *filter;
    struct still_register_filter_state *next;
    int selected;
};

#define STILL_REGISTERS_REFUSED (-16)

int FM_Development_insertFilter(struct still_register_filter_state **link,
                                const struct still_register_filter *filter,
                                struct still_register_filter_state *state);
int FM_Development_beginCopy(struct still_register_filter_state *filters, int table, void *base);
unsigned int FM_Development_filterWord(struct still_register_filter_state *filters,
                                       volatile unsigned int *address, unsigned int value);
void FM_Development_endCopy(struct still_register_filter_state *filters, int table, void *base);

#endif
