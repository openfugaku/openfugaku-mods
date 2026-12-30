/* SD0 only. Use the stock timeline probe's four-word format and event IDs.
 * The interrupt path consumes stock's status sample, never reads or clears
 * a device register itself. No allocation, waiting or file I/O here. */
#include "../../../include/fm_capture_events.h"
#include "fm_hook.h"
#include "fm_critical_sections.h"

#include "fm_trace.h"

static X70_SHARED unsigned blocks;
static X70_SHARED volatile unsigned active;
extern int nand_write_blocks(int, unsigned, unsigned, unsigned);
extern int nand_read_blocks(int, unsigned, unsigned, unsigned);
extern int sdhc_write_blocks(unsigned, unsigned, unsigned);
extern int sdhc_read_blocks(unsigned, unsigned, unsigned);
static int writing(unsigned sector, unsigned count, unsigned buffer)
{
    FM_Trace_mark(FM_TRACE_sd_write, count, sector);
    int result = sdhc_write_blocks(sector, count, buffer);
    FM_Trace_mark(FM_TRACE_sd_write_end, count, result);
    return result;
}
static int reading(unsigned sector, unsigned count, unsigned buffer)
{
    FM_Trace_mark(FM_TRACE_sd_read, count, sector);
    int result = sdhc_read_blocks(sector, count, buffer);
    FM_Trace_mark(FM_TRACE_sd_read_end, count, result);
    return result;
}
FM_HOOK_CALL(nand_write_blocks, sdhc_write_blocks, 1, writing);
FM_HOOK_CALL(nand_read_blocks, sdhc_read_blocks, 1, reading);

extern void sdhc_set_block_count(unsigned short);
extern void sdhc_set_transfer_block_count(unsigned);
static void count_blocks(unsigned short count)
{
    blocks = count ? count : 65536;
    sdhc_set_block_count(count);
}
FM_HOOK_CALL(sdhc_set_transfer_block_count, sdhc_set_block_count, 1, count_blocks);

struct SdhcCommandRequest;
extern int sdhc_write_data_pages(unsigned *, unsigned, int, const void *);
extern int sdhc_read_data_pages(unsigned *, unsigned, int, void *);
extern int sdhc_send_dma_command(const struct SdhcCommandRequest *, unsigned, unsigned, unsigned *);

/* This is the synchronous command wrapper, including the stock completion
 * wait. The inner command and IRQ stamps separate setup and wake latency. */
static int dma(const struct SdhcCommandRequest *request, unsigned address,
               unsigned bytes, unsigned *status)
{
    FM_Trace_mark(FM_TRACE_dma_begin, bytes >> 9, address);
    int result = sdhc_send_dma_command(request, address, bytes, status);
    FM_Trace_mark(FM_TRACE_dma_end, bytes >> 9, result);
    return result;
}
FM_HOOK_CALL(sdhc_write_data_pages, sdhc_send_dma_command, 1, dma);
FM_HOOK_CALL(sdhc_read_data_pages, sdhc_send_dma_command, 1, dma);

extern int sdhc_execute_command(const struct SdhcCommandRequest *, unsigned *);
extern int sdhc_wait_and_write_command(unsigned);

/* The host chooses the timer direction when decoding. Keep the two
 * candidate maxima here so no calibration loop runs inside an IRQ. */
struct Peak { unsigned counts, index; };
static X70_SHARED struct {
    unsigned count, tick, timer;
    struct Peak up, down;
} progress;

static int issue(unsigned word)
{
    unsigned command = (word >> 24) & 63;
    active = 0;
    if (!FM_Trace_active() || (command != 18 && command != 25))
        return sdhc_wait_and_write_command(word);
    progress.count = 0;
    progress.up.counts = progress.down.counts = 0;
    progress.up.index = progress.down.index = 0;
    FM_Trace_mark(FM_TRACE_command, blocks, word);
    FM_Critical_publish();
    active = 1;
    int result = sdhc_wait_and_write_command(word);
    if (result) {
        active = 0;
        FM_Trace_mark(FM_TRACE_issue_error, command, result);
    } else if (active) {
        /* The transfer IRQ may beat the return for a short command. */
        FM_Trace_mark(FM_TRACE_issued, command, 0);
    }
    return result;
}
FM_HOOK_CALL(sdhc_execute_command, sdhc_wait_and_write_command, 1, issue);

static void measure_gap(struct Peak *peak, unsigned delta, unsigned index)
{
    if ((int)delta > (int)peak->counts) {
        peak->counts = delta;
        peak->index = index;
    }
}

static void boundary(unsigned status)
{
    unsigned tick, timer;
    if (!FM_Trace_time(&tick, &timer)) return;
    unsigned n = ++progress.count;
    if (n > 1) {
        unsigned base = (tick - progress.tick) * 30000u;
        unsigned diff = timer - progress.timer;
        measure_gap(&progress.up, base + diff, n);
        measure_gap(&progress.down, base - diff, n);
    }
    progress.tick = tick;
    progress.timer = timer;
    /* Record the first IRQ and a sparse prefix during a stuck transfer. */
    if (n == 1 || !(n & 127)) FM_Trace_mark(FM_TRACE_progress, n, status);
}

extern void sdhc_handle_command_interrupt(void);
extern void sdhc_get_normal_status(unsigned short *);
static void interrupt_status(unsigned short *normal)
{
    sdhc_get_normal_status(normal);
    if (!active) return;
    if (*normal & 0x8002u) {
        active = 0;
        FM_Trace_mark(FM_TRACE_interrupt, progress.count, *normal);
        if (progress.count) {
            FM_Trace_mark(FM_TRACE_last_progress, progress.timer, progress.tick);
            if (progress.count > 1) {
                FM_Trace_mark(FM_TRACE_peak_up, progress.up.index, progress.up.counts);
                FM_Trace_mark(FM_TRACE_peak_down, progress.down.index, progress.down.counts);
            }
        }
    } else if (*normal & 0x38u) {
        /* Same precedence as stock: terminal, DMA, PIO buffer-ready. */
        boundary(*normal);
    }
}
FM_HOOK_CALL(sdhc_handle_command_interrupt, sdhc_get_normal_status, 1, interrupt_status);

extern void sdhc_get_error_status(unsigned short *);
static void error_status(unsigned short *errors)
{
    sdhc_get_error_status(errors);
    if (*errors) FM_Trace_mark(FM_TRACE_controller_error, 0, *errors);
}
FM_HOOK_CALL(sdhc_handle_command_interrupt, sdhc_get_error_status, 1, error_status);

static X70_SHARED unsigned polls;
extern int sdhc_wait_ready_response(unsigned *, unsigned);
extern int sdhc_retry_data_transfer(unsigned *, unsigned, int, int, void *, int, int);
static int poll_status(const struct SdhcCommandRequest *request, unsigned *status)
{
    ++polls;
    return sdhc_execute_command(request, status);
}
FM_HOOK_CALL(sdhc_wait_ready_response, sdhc_execute_command, 1, poll_status);

static int ready(unsigned *response, unsigned attempts)
{
    /* The first iteration can consume a cached response without CMD13. */
    unsigned before = polls;
    FM_Trace_mark(FM_TRACE_ready_wait, attempts, 0);
    int result = sdhc_wait_ready_response(response, attempts);
    FM_Trace_mark(FM_TRACE_ready_end, attempts | ((polls - before) << 12), result);
    return result;
}
FM_HOOK_CALL(sdhc_read_blocks, sdhc_wait_ready_response, 1, ready);
FM_HOOK_CALL(sdhc_write_blocks, sdhc_wait_ready_response, 1, ready);
FM_HOOK_CALL(sdhc_read_blocks, sdhc_wait_ready_response, 2, ready);
FM_HOOK_CALL(sdhc_write_blocks, sdhc_wait_ready_response, 2, ready);
FM_HOOK_CALL(sdhc_retry_data_transfer, sdhc_wait_ready_response, 1, ready);
FM_HOOK_CALL(sdhc_retry_data_transfer, sdhc_wait_ready_response, 2, ready);

/* Isolate the two calls between final readiness and driver return. A
 * priority change can itself deschedule the writer before the call returns. */
extern int byte_priority_set(unsigned slot, unsigned value);
extern void sdhc_configure_clock(int mode);

static int priority(unsigned slot, unsigned value)
{
    FM_Trace_mark(FM_TRACE_priority_begin, slot, value);
    int status = byte_priority_set(slot, value);
    FM_Trace_mark(FM_TRACE_priority_end, slot, status);
    return status;
}
FM_HOOK_CALL(sdhc_write_blocks, byte_priority_set, 1, priority);
FM_HOOK_CALL(sdhc_write_blocks, byte_priority_set, 2, priority);

static void clock_mode(int mode)
{
    FM_Trace_mark(FM_TRACE_clock_begin, mode, 0);
    sdhc_configure_clock(mode);
    FM_Trace_mark(FM_TRACE_clock_end, mode, 0);
}
FM_HOOK_CALL(sdhc_write_blocks, sdhc_configure_clock, 1, clock_mode);
FM_HOOK_CALL(sdhc_write_blocks, sdhc_configure_clock, 2, clock_mode);
