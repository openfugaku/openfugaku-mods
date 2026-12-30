/* The portable half of stock-diagnostics on the host: the window scan finds
 * a planted byte and names its address, reports a clean pass otherwise,
 * reads no more than its budget per step, and the stack's deepest use is
 * found from the low end, past an untouched byte inside the used part. */
#include "fm_stock_diagnostics.h"
#include "utest.h"

#include <string.h>

enum { BYTES = 64 * 1024 + 13 };
static unsigned char memory[BYTES + 64] __attribute__((aligned(16)));

/* Steps of `budget` until a pass ends; answers the steps, or -1 when one
 * read more than its budget or less than it while short of the end. */
static int one_pass(struct FM_StockDiagnosticsScan *scan, unsigned int budget)
{
    const unsigned int passes = scan->passes;
    int steps = 0;
    while (scan->passes == passes && steps < 100000) {
        const unsigned int left = (unsigned int)(scan->end - scan->next);
        const unsigned int read = FM_StockDiagnostics_scanStep(scan, budget);
        const unsigned int want = left < budget ? left : budget;
        if (read != want)
            return -1;
        ++steps;
    }
    return steps;
}

UTEST(stock_diagnostics, a_window_of_zeros_is_clean_pass_after_pass)
{
    struct FM_StockDiagnosticsScan scan;
    memset(memory, 0, sizeof memory);
    /* Odd ends: bytes before the first word and after the last. */
    FM_StockDiagnostics_scanStart(&scan, memory + 3, memory + 3 + BYTES);
    EXPECT_EQ(0u, scan.passes);
    EXPECT_EQ((BYTES + 4095) / 4096, one_pass(&scan, 4096));
    EXPECT_EQ(1u, scan.passes);
    EXPECT_EQ(0u, scan.last_found);
    EXPECT_TRUE(scan.last_first == 0);
    EXPECT_TRUE(scan.next == scan.start);
    EXPECT_EQ((BYTES + 999) / 1000, one_pass(&scan, 1000));
    EXPECT_EQ(2u, scan.passes);
    EXPECT_EQ(0u, scan.last_found);
}

UTEST(stock_diagnostics, a_planted_byte_is_found_with_its_address)
{
    static const unsigned int places[] = {0, 1, 7, 8, 4095, 4096, 30001, BYTES - 9, BYTES - 1};
    unsigned int place;
    for (place = 0; place < sizeof places / sizeof places[0]; ++place) {
        struct FM_StockDiagnosticsScan scan;
        const unsigned int at = places[place];
        memset(memory, 0, sizeof memory);
        memory[3 + at] = 0x5a;
        /* Bytes just outside the window are not its business. */
        memory[2] = memory[3 + BYTES] = 0xff;
        FM_StockDiagnostics_scanStart(&scan, memory + 3, memory + 3 + BYTES);
        ASSERT_GT(one_pass(&scan, 4096), 0);
        EXPECT_EQ(1u, scan.last_found);
        EXPECT_TRUE(scan.last_first == memory + 3 + at);
        /* The byte cleared: the next pass is clean again. */
        memory[3 + at] = 0;
        ASSERT_GT(one_pass(&scan, 4096), 0);
        EXPECT_EQ(0u, scan.last_found);
        EXPECT_TRUE(scan.last_first == 0);
    }
}

UTEST(stock_diagnostics, every_dirty_byte_counts_and_the_first_is_named)
{
    struct FM_StockDiagnosticsScan scan;
    memset(memory, 0, sizeof memory);
    memory[100] = 1;
    memory[101] = 2;
    memory[5000] = 3;
    memory[BYTES - 1] = 4;
    FM_StockDiagnostics_scanStart(&scan, memory, memory + BYTES);
    ASSERT_GT(one_pass(&scan, 64), 0);
    EXPECT_EQ(4u, scan.last_found);
    EXPECT_TRUE(scan.last_first == memory + 100);
    /* A pass under way counts on its own. */
    EXPECT_EQ(8u, FM_StockDiagnostics_scanStep(&scan, 0));
    EXPECT_EQ(0u, scan.found);
    EXPECT_EQ(96u, FM_StockDiagnostics_scanStep(&scan, 96));
    EXPECT_EQ(2u, scan.found);
    EXPECT_TRUE(scan.first == memory + 100);
}

UTEST(stock_diagnostics, an_empty_window_reads_nothing)
{
    struct FM_StockDiagnosticsScan scan;
    FM_StockDiagnostics_scanStart(&scan, memory + 8, memory + 8);
    EXPECT_EQ(0u, FM_StockDiagnostics_scanStep(&scan, 4096));
    EXPECT_EQ(0u, scan.passes);
    FM_StockDiagnostics_scanStart(&scan, memory + 8, memory);
    EXPECT_EQ(0u, FM_StockDiagnostics_scanStep(&scan, 4096));
}

UTEST(stock_diagnostics, the_deepest_stack_use_is_counted_from_the_low_end)
{
    struct FM_StockDiagnosticsStack stack = {memory + 5, 12288, 0xef};
    memset(memory, 0xef, sizeof memory);
    EXPECT_EQ(0u, FM_StockDiagnostics_stackUsed(&stack));
    /* The used top, and a frame below it whose middle was never written. */
    memset(memory + 5 + 12288 - 3000, 0x11, 3000);
    EXPECT_EQ(3000u, FM_StockDiagnostics_stackUsed(&stack));
    memory[5 + 12288 - 4000] = 0x22;
    EXPECT_EQ(4000u, FM_StockDiagnostics_stackUsed(&stack));
    memory[5 + 1] = 0;
    EXPECT_EQ(12288u - 1u, FM_StockDiagnostics_stackUsed(&stack));
    memory[5] = 0;
    EXPECT_EQ(12288u, FM_StockDiagnostics_stackUsed(&stack));
    /* Bytes below the stack are not its own. */
    memset(memory, 0xef, sizeof memory);
    memory[4] = 0;
    EXPECT_EQ(0u, FM_StockDiagnostics_stackUsed(&stack));
}

UTEST_MAIN()
