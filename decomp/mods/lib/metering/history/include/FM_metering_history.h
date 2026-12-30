#ifndef FM_METERING_HISTORY_H
#define FM_METERING_HISTORY_H

#define FM_METERING_HISTORY_ROWS 64U
#define FM_METERING_HISTORY_CELLS 256U

/* Synchronous borrowed view of unclipped rows, all in one coordinate frame.
 * The current row occurs in both the weighted term and the count-row sum.
 * Native adapters own request identity, reset/retained-row provenance and
 * lifetime. They must invalidate unavailable rows before calling this helper.
 * Averaging precedes the common report-frame shift. Native signed-halfword
 * representation is retained; this helper does not impose clipping limits.
 */
struct FM_metering_history {
    const short (*rows)[FM_METERING_HISTORY_CELLS];
    const unsigned char *valid;
    unsigned int cursor, count;
    short current_weight;
    int shift;
};

/* Returns zero without touching output for missing rows or invalid bounds.
 * Output must not overlap rows. No firmware state, allocation or retained data.
 */
int FM_metering_history_average(const struct FM_metering_history *history,
                               short output[FM_METERING_HISTORY_CELLS]);

#endif
