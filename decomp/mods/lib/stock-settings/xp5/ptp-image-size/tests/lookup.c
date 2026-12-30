#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "descriptor.h"

enum { STOCK_ROWS = 293, ADVERTISED = 292 };

bool FM_TetherEnabled(void)
{
    /* The fix depends on build selection, not a UI or settings callback. */
    abort();
}

static const struct fm_ptp_property_record *lookup(const struct fm_ptp_property_record *stock,
                                                    uint16_t property)
{
    for (; stock->property != 0xffff; ++stock)
        if (stock->property == property)
            return stock;
    return FM_StockSettingsXp5Ptp_missing(property);
}

int main(int argc, char *argv[])
{
    assert(argc == 2);
    FILE *fixture = fopen(argv[1], "rb");
    assert(fixture);
    struct fm_ptp_property_record stock[STOCK_ROWS + 1];
    uint16_t advertised[ADVERTISED];
    assert(fread(stock, sizeof *stock, STOCK_ROWS + 1, fixture) == STOCK_ROWS + 1);
    assert(fread(advertised, sizeof *advertised, ADVERTISED, fixture) == ADVERTISED);
    assert(fgetc(fixture) == EOF);
    assert(fclose(fixture) == 0);
    assert(stock[STOCK_ROWS].property == 0xffff);

    for (size_t i = 0; i < STOCK_ROWS; ++i) {
        assert(lookup(stock, stock[i].property) == &stock[i]);
        assert(FM_StockSettingsXp5Ptp_missing(stock[i].property) == NULL);
    }
    const struct fm_ptp_property_record *extra = FM_StockSettingsXp5Ptp_missing(0x5003);
    assert(extra && sizeof *extra == 76);
    assert(extra->property == 0x5003 && extra->datatype == 0xffff && extra->access == 1);
    assert(extra->form == 2 && extra->setting == 0x7a3);
    size_t recovered = 0;
    for (size_t i = 0; i < ADVERTISED; ++i) {
        const struct fm_ptp_property_record *row = lookup(stock, advertised[i]);
        assert(row && row->property == advertised[i]);
        recovered += row == extra;
    }
    assert(recovered == 1);
    assert(lookup(stock, 0x5001) == NULL);
    return 0;
}
