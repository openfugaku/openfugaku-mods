/* The real installer and lib/nand-backup's real block lease over a NAND of a
 * few blocks: who owns the driver, which blocks a job may change, and what a
 * block that fails to erase, program or compare costs. */
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include "../../nand_bootloader_install.c"
#include "../../../lib/nand-backup/blocks.c"

enum { BLOCKS = 7, PAGES = 64, PAGE_BYTES = 2048, BAD_BLOCK = 1, STAGE1 = 3 };
_Static_assert(PAGES * PAGE_BYTES == FM_NAND_BLOCK_BYTES, "one erase block");

/* Stage 1's first block changes in two runs; its second block does not. */
enum { RUN_0 = 0x40, RUN_1 = 0x1000 };
static const unsigned char run_0_stock[4] = {0x40, 0x41, 0x42, 0x43};
static const unsigned char run_0_patched[4] = {0xa0, 0xa1, 0xa2, 0xa3};
static const unsigned char run_1_stock[8] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
static const unsigned char run_1_patched[8] = {0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7};
static const struct FM_NandBootloaderRun runs[] = {
    {RUN_0, sizeof run_0_stock, run_0_stock, run_0_patched},
    {RUN_1, sizeof run_1_stock, run_1_stock, run_1_patched},
};
const struct FM_NandBootloaderBlock FM_NandBootloader_blocks[] = {
    {2, FM_NAND_BLOCK_BYTES, STOCK_CRC32, PATCHED_CRC32, 2, runs},
    {3, FM_NAND_BLOCK_BYTES, SECOND_CRC32, SECOND_CRC32, 0, 0},
};
const unsigned int FM_NandBootloader_blockCount = 2;
struct FM_NandBackupProgress FM_NandBackup_progress;
int FM_NandBackup_start(int (*then)(void)) { (void)then; return FM_NAND_ARGUMENT; }

static unsigned char nand[BLOCKS][FM_NAND_BLOCK_BYTES], before[BLOCKS][FM_NAND_BLOCK_BYTES];
static unsigned char buffer[FM_NAND_BLOCK_BYTES] __attribute__((aligned(64)));
/* up: the driver is up; stock_up: stock started it, for a request of its own. */
static int up, stock_up, locked, reserved;
static int starts, shutdowns, erases, programs, compares, block_reads, spare_reads;
/* How many of the next erases, programs and compares fail. */
static int fail_erase, fail_program, fail_compare;
/* A failing program also damages the caller's bytes. */
static int damage_buffer;
/* Bit n: the nth compare of the run (from 0) reads the block wrong. */
static unsigned int compare_fails_at;
/* POWER is lost at this step of the write (0: never): 1 before the erase, 2
 * after it, 3 with half the block programmed, 4 programmed but not compared,
 * 5 compared once, 6 compared again. */
enum { CUT_BEFORE_ERASE = 1, CUT_ERASED, CUT_HALF_PROGRAMMED, CUT_PROGRAMMED, CUT_COMPARED, CUT_COMPARED_AGAIN };
static int cut;
static jmp_buf power;
static void power_lost_at(int step) { if (cut == step) longjmp(power, 1); }
static unsigned int spare_vector[4];

static void fill(void)
{
    unsigned int block, index;
    for (block = 0; block < BLOCKS; ++block)
        for (index = 0; index < FM_NAND_BLOCK_BYTES; ++index)
            nand[block][index] = (unsigned char)(block == STAGE1 ? index : index * 13 + block);
    memcpy(before, nand, sizeof nand);
}

/* The installer may touch the controller only on a driver it started. */
static void owned(void) { assert(up && !stock_up); }

/* Loans asked of stock, and how many of the next ones it refuses. */
static int borrows, borrow_fails;
void *x70_spare_memory_borrow_stock(unsigned int bytes, unsigned int alignment)
{
    assert(bytes == sizeof buffer && alignment == 64 && !reserved);
    ++borrows;
    if (borrow_fails) {
        --borrow_fails;
        return 0;
    }
    reserved = 1;
    return buffer;
}
void x70_spare_memory_return_stock(void *data) { assert(data == buffer && reserved); reserved = 0; }
int nand_driver_initialized(void) { return up; }
int nand_initialize_driver(int *request)
{
    assert(!up && request[0] == 1 && request[1] == 2000);
    up = 1;
    ++starts;
    return 0;
}
void nand_shutdown_driver(void) { owned(); assert(!locked); up = 0; ++shutdowns; }
unsigned int nand_get_block_count(void) { return up ? BLOCKS : 0; }
unsigned int nand_get_pages_per_block(void) { return up ? PAGES : 0; }
unsigned int nand_get_page_size(void) { return up ? PAGE_BYTES : 0; }
int nand_read_physical_blocks_with_spare_request(unsigned int *request)
{
    owned();
    assert(request[0] < BLOCKS && request[1] == 1 && request[2] == (unsigned int)(unsigned long)buffer);
    memcpy(buffer, nand[request[0]], sizeof buffer);
    ++block_reads;
    return 0;
}
int nand_read_four_registers(unsigned int page, unsigned int *output, int interrupt_wait, int timeout)
{
    owned();
    assert(page % PAGES == 0 && page / PAGES < BLOCKS && interrupt_wait == 1 && !timeout);
    memset(output, 0xff, 16);
    if (page / PAGES == BAD_BLOCK)
        ((unsigned char *)output)[5] = 0;
    ++spare_reads;
    return 0;
}
int nand_classify_spare_markers(const unsigned int *spare)
{
    const unsigned char *bytes = (const unsigned char *)spare;
    if ((spare[0] & spare[1] & spare[2] & spare[3]) == 0xffffffffu)
        return 0;
    return bytes[5] != 0xff || bytes[4] != 0xff ? 2 : 1;
}
void nand_lock_driver(void) { owned(); assert(!locked); locked = 1; }
void nand_unlock_driver(void) { assert(locked); locked = 0; }
int nand_erase_repeated(unsigned int address, int wait, int timeout)
{
    owned();
    assert(address % PAGES == 0 && address / PAGES < BLOCKS && wait == 1 && !timeout);
    power_lost_at(CUT_BEFORE_ERASE);
    ++erases;
    if (fail_erase > 0) {
        --fail_erase;
        return 0xb;
    }
    memset(nand[address / PAGES], 0xff, FM_NAND_BLOCK_BYTES);
    power_lost_at(CUT_ERASED);
    return 0;
}
void nand_write_vector_words(const unsigned int *words) { owned(); assert(locked); memcpy(spare_vector, words, sizeof spare_vector); }
int nand_write_block_pages(unsigned int block, unsigned char *data, int a, int b, int c)
{
    unsigned int index;
    owned();
    assert(locked && block < BLOCKS && data == buffer && !a && b == 1 && !c);
    for (index = 0; index < 4; ++index)
        assert(spare_vector[index] == 0xffffffffu);
    /* NAND programs only erased cells. */
    for (index = 0; index < FM_NAND_BLOCK_BYTES; ++index)
        assert(nand[block][index] == 0xff);
    ++programs;
    if (cut == CUT_HALF_PROGRAMMED) {
        memcpy(nand[block], data, FM_NAND_BLOCK_BYTES / 2);
        power_lost_at(CUT_HALF_PROGRAMMED);
    }
    if (fail_program > 0) {
        --fail_program;
        memcpy(nand[block], data, FM_NAND_BLOCK_BYTES / 2);
        if (damage_buffer)
            data[RUN_1 + 100] ^= 1;
        return 0xb;
    }
    memcpy(nand[block], data, FM_NAND_BLOCK_BYTES);
    power_lost_at(CUT_PROGRAMMED);
    return 0;
}
int nand_verify_physical_pages(unsigned int page, const unsigned char *expected, unsigned int count,
                               int spare, int ecc, int flags)
{
    owned();
    assert(locked && page % PAGES == 0 && count == PAGES && !spare && ecc == 1 && !flags);
    ++compares;
    if (compare_fails_at >> (compares - 1) & 1u)
        return 9;
    if (fail_compare > 0) {
        --fail_compare;
        nand[page / PAGES][7] ^= 0x10;
    }
    if (memcmp(nand[page / PAGES], expected, FM_NAND_BLOCK_BYTES))
        return 9;
    power_lost_at(compares == 1 ? CUT_COMPARED : CUT_COMPARED_AGAIN);
    return 0;
}

/* The next power-on: memory is gone, the NAND is as the cut left it. */
static void power_on(void)
{
    up = locked = reserved = cut = 0;
    starts = shutdowns = erases = programs = compares = 0;
    block_holder = 0;
    block_data = 0;
    unwritten = UNWRITTEN_NONE;
}

/* Every block but stage 1's first is as it was. */
static void others_untouched(void)
{
    unsigned int block;
    for (block = 0; block < BLOCKS; ++block)
        if (block != STAGE1)
            assert(!memcmp(nand[block], before[block], FM_NAND_BLOCK_BYTES));
}

/* The job ended: its driver is down, its lock and its buffer given back. */
static void job_ended(void)
{
    assert(!up && !locked && !reserved && starts == shutdowns && !FM_NandBlocks_held());
}

static int holds(int patched)
{
    unsigned char want[FM_NAND_BLOCK_BYTES];
    memcpy(want, before[STAGE1], sizeof want);
    if (patched) {
        memcpy(want + RUN_0, run_0_patched, sizeof run_0_patched);
        memcpy(want + RUN_1, run_1_patched, sizeof run_1_patched);
    }
    return !memcmp(nand[STAGE1], want, sizeof want);
}

int main(int argc, char **argv)
{
    int scenario = argc > 1 ? atoi(argv[1]) : 0;
    fill();
    switch (scenario) {
    case 0:
        /* Install, then restore: one erase and one program each, of stage 1's
         * first block only (the third good block, behind a bad one). */
        assert(FM_NandBootloader_installed() == 0);
        assert(FM_NandBootloader_install() == FM_NAND_OK);
        assert(erases == 1 && programs == 1 && compares == 2 && holds(1));
        assert(FM_NandBootloader_installed() == 1);
        assert(FM_NandBootloader_install() == FM_NAND_OK && erases == 1);
        assert(FM_NandBootloader_uninstall() == FM_NAND_OK);
        assert(erases == 2 && programs == 2 && holds(0));
        assert(FM_NandBootloader_installed() == 0);
        break;
    case 1:
        /* Stock has the driver up for a request of its own: every job answers
         * BUSY, sends the controller nothing and leaves stock's driver up. */
        up = stock_up = 1;
        assert(FM_NandBootloader_install() == FM_NAND_BUSY);
        assert(FM_NandBootloader_uninstall() == FM_NAND_BUSY);
        assert(FM_NandBootloader_installed() == FM_NAND_BUSY);
        assert(!erases && !programs && !compares && !block_reads && !spare_reads);
        assert(up && !starts && !shutdowns && !reserved && !FM_NandBlocks_held() && holds(0));
        others_untouched();
        /* Stock's request ended: the job runs. */
        up = stock_up = 0;
        assert(FM_NandBootloader_install() == FM_NAND_OK && holds(1));
        break;
    case 2:
        /* The first program fails halfway: the same block is erased and
         * programmed again, and the block behind it is not written. */
        fail_program = 1;
        assert(FM_NandBootloader_install() == FM_NAND_OK);
        assert(erases == 2 && programs == 2 && compares == 2 && holds(1));
        break;
    case 3:
        /* The first compare fails: a good second attempt. */
        fail_compare = 1;
        assert(FM_NandBootloader_install() == FM_NAND_OK);
        assert(erases == 2 && programs == 2 && compares == 3 && holds(1));
        break;
    case 4:
        /* The first erase fails: nothing is programmed over it. */
        fail_erase = 1;
        assert(FM_NandBootloader_install() == FM_NAND_OK);
        assert(erases == 2 && programs == 1 && holds(1));
        break;
    case 5:
        /* No attempt of the round takes: UNWRITTEN after WRITE_TRIES attempts
         * at that one block, which then holds neither version. The driver is
         * down again, so stock's requests run, and the job keeps the buffer
         * with the checked bytes: every other job answers BUSY. */
        fail_program = 2 * WRITE_TRIES + 1;
        assert(FM_NandBootloader_install() == FM_NAND_UNWRITTEN);
        assert(erases == WRITE_TRIES && programs == WRITE_TRIES && !holds(0) && !holds(1));
        assert(!up && !locked && starts == shutdowns && reserved && FM_NandBootloader_unwritten());
        assert(FM_NandBootloader_installed() == FM_NAND_BUSY);
        assert(FM_NandBootloader_install() == FM_NAND_BUSY);
        assert(FM_NandBootloader_uninstall() == FM_NAND_BUSY);
        assert(FM_NandBlocks_acquire(FM_NAND_JOB_BACKUP) == FM_NAND_BUSY);
        others_untouched();
        /* A second round fails too; stock then has the driver up for a
         * moment; the third round takes on its second attempt. */
        assert(FM_NandBootloader_retry() == FM_NAND_UNWRITTEN);
        assert(programs == 2 * WRITE_TRIES && reserved && !up);
        up = stock_up = 1;
        assert(FM_NandBootloader_retry() == FM_NAND_BUSY);
        assert(programs == 2 * WRITE_TRIES && reserved && FM_NandBootloader_unwritten());
        up = stock_up = 0;
        /* The round that writes goes on to the rest of the job without
         * letting the buffer go: nothing can take it in between, so a
         * written block never ends as BUSY or MEMORY. */
        borrow_fails = 1;
        assert(FM_NandBootloader_retry() == FM_NAND_OK);
        assert(borrows == 1 && !reserved);
        borrow_fails = 0;
        assert(programs == 2 * WRITE_TRIES + 2 && holds(1) && !FM_NandBootloader_unwritten());
        assert(FM_NandBootloader_retry() == FM_NAND_ARGUMENT);
        assert(FM_NandBootloader_installed() == 1);
        break;
    case 6:
        /* A failed attempt that also damaged the buffer: its bytes no longer
         * have the wanted CRC32, so nothing more is programmed from them. */
        fail_program = 1;
        damage_buffer = 1;
        assert(FM_NandBootloader_install() == FM_NAND_VERIFY);
        assert(erases == 1 && programs == 1);
        break;
    case 7:
        /* A block that holds neither version is refused before any erase. */
        nand[STAGE1][9] ^= 1;
        assert(FM_NandBootloader_install() == FM_NAND_REFUSED);
        assert(FM_NandBootloader_uninstall() == FM_NAND_REFUSED);
        assert(FM_NandBootloader_installed() == FM_NAND_REFUSED);
        assert(!erases && !programs);
        break;
    case 8:
        /* The user gives up: the bytes go, the block stays as it is, and the
         * state read refuses it. */
        fail_program = WRITE_TRIES;
        assert(FM_NandBootloader_install() == FM_NAND_UNWRITTEN && reserved);
        assert(FM_NandBootloader_giveUp() == 1);
        assert(!reserved && !FM_NandBootloader_unwritten());
        assert(FM_NandBootloader_giveUp() == 0);
        assert(FM_NandBootloader_retry() == FM_NAND_ARGUMENT);
        assert(FM_NandBootloader_installed() == FM_NAND_REFUSED && erases == WRITE_TRIES);
        break;
    case 9:
        /* A round that also damaged the kept bytes ends the keeping: nothing
         * is programmed from them. */
        fail_program = WRITE_TRIES;
        assert(FM_NandBootloader_install() == FM_NAND_UNWRITTEN);
        buffer[RUN_1 + 200] ^= 4;
        assert(FM_NandBootloader_retry() == FM_NAND_VERIFY);
        assert(programs == WRITE_TRIES && !FM_NandBootloader_unwritten());
        break;
    case 17:
        /* The compare after the write reads the block wrong twice: it is
         * read a third time, and nothing is erased or programmed again. */
        compare_fails_at = 6;
        assert(FM_NandBootloader_install() == FM_NAND_OK);
        assert(erases == 1 && programs == 1 && compares == 4 && holds(1));
        break;
    case 18:
        /* It reads wrong every time: the attempt failed, the buffer still
         * holds the checked bytes, and the next attempt writes them. */
        compare_fails_at = 14;
        assert(FM_NandBootloader_install() == FM_NAND_OK);
        assert(erases == 2 && programs == 2 && compares == 6 && holds(1));
        break;
    case 19:
        /* It reads wrong on every attempt of the round: UNWRITTEN with the
         * bytes kept, although the block holds the bootloader, and a retry
         * that reads it right ends the job. */
        compare_fails_at = 0xeeee;
        assert(FM_NandBootloader_install() == FM_NAND_UNWRITTEN);
        assert(programs == WRITE_TRIES && compares == 4 * WRITE_TRIES && reserved);
        compare_fails_at = 0;
        assert(FM_NandBootloader_retry() == FM_NAND_OK && holds(1) && !reserved);
        break;
    case 11: case 12: case 13: case 14: case 15: case 16:
        /* POWER is lost at each step of the write. No other block changes,
         * and at the next power-on the state read tells what stage 1 holds:
         * stock before the erase, neither version until the whole block is
         * programmed, the bootloader from then on. */
        cut = scenario - 10;
        if (!setjmp(power)) {
            (void)FM_NandBootloader_install();
            assert(!"the install outlived the power");
        }
        power_on();
        others_untouched();
        if (scenario - 10 == CUT_BEFORE_ERASE) {
            assert(holds(0) && FM_NandBootloader_installed() == 0);
            assert(FM_NandBootloader_install() == FM_NAND_OK && holds(1));
        } else if (scenario - 10 < CUT_PROGRAMMED) {
            assert(!holds(0) && !holds(1));
            assert(FM_NandBootloader_installed() == FM_NAND_REFUSED);
            assert(FM_NandBootloader_install() == FM_NAND_REFUSED && !erases);
        } else {
            assert(holds(1) && FM_NandBootloader_installed() == 1);
            assert(FM_NandBootloader_install() == FM_NAND_OK && !erases);
        }
        break;
    default:
        return 2;
    }
    others_untouched();
    job_ended();
    return 0;
}
