/*
 * Fast FFBOOT read through the X-Processor 4 Topaz SD host.
 *
 * FFINIT reaches this reader through ffinit_config.read, with the boot ROM's
 * file read ABI. The boot ROM reads the first 4 KiB. The SD host's argument
 * register then holds the card sector of that block's last sector, which
 * locates the file. The rest is read with CMD18 multi-block commands and
 * SDMA, at high speed when the card switches (CMD6) and the switched reads
 * match. FAT32 and exFAT cluster chains give the file's card extents. A full
 * CRC32 of the loaded file must equal FFINIT's payload CRC32. Any controller
 * error, mismatch or unrecognized layout restores the host and reads the
 * rest of the file through the boot ROM. No SD card write command is sent.
 * The CRC32 of each chunk runs while SDMA reads the next one.
 *
 * Two FFINIT branches reach this program as well. ffinit_dram_ready's
 * branch to ffinit_load enters sd_card_fast_read_entry, which turns the
 * I-cache on for the whole load. ffinit_load's call of ffinit_enter_ram,
 * made once FFINIT's own CRC32 check has passed, enters
 * sd_card_fast_read_enter_ram. When the SD card builder recorded a packed
 * FFBOOT stage (decomp/mods/lib/sd-boot-v1-image/sd_boot_v1_packed_image.S)
 * and the reset literal still enters it, that hook performs the stage's
 * copies and zero runs with the I-cache on, zeroes the stage and restores
 * the reset literal, exactly as the stage would with every cache off. It
 * then turns the I-cache off and continues in ffinit_enter_ram.
 *
 * The read plan (boot ROM first block, file start from the host argument
 * register, verified high-speed switch, CMD18 with SDMA, FAT32/exFAT extents
 * and boot ROM fallback) follows the fast loader of xt3-cfw,
 * https://github.com/johnborillo/xt3-cfw, which carries this notice:
 *
 * MIT License
 *
 * Copyright (c) 2026 the xt3-cfw contributors
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

typedef int (*rom_read_fn)(void *file, void *destination, u32 size, u32 *actual);

/* The SD card builder writes every field; the packed_* fields stay 0 unless
 * FFBOOT is packed. */
struct sd_card_fast_read_config {
    u32 host;                           /* SDHCI register base */
    rom_read_fn rom_read;               /* boot ROM file read */
    u32 scratch;                        /* 16 KiB of DRAM, 512-byte aligned */
    const u32 *crc_table;               /* FFINIT's CRC32 table */
    const volatile u32 *expected_crc32; /* FFINIT's payload CRC32 word */
    u32 packed_stage;                   /* RAM address of FFBOOT's packed stage, 0: none */
    u32 packed_header;                  /* offset of the stage's header */
    u32 packed_records;                 /* offset of the stage's records */
    u32 packed_size;                    /* stage bytes, header and records included */
};

/* Diagnostics for emulator checks and RAM dumps; nothing reads them back. */
struct sd_card_fast_read_status {
    u32 outcome;    /* OUTCOME_* */
    u32 reason;     /* first REASON_* that stopped the fast read */
    u32 commands;   /* SD commands sent by this reader */
    u32 sectors;    /* sectors read by CMD18 */
    u32 runs;       /* card extents of the file */
    u32 high_speed; /* 1: the file was read at high speed */
    u32 transfer;   /* TRANSFER_* */
    u32 crc32;      /* CRC32 of the loaded file */
};

struct verified_extent {
    u32 valid;
    const u8 *address;
    u32 size;
    u32 crc32;
};

struct sd_card_fast_read_config sd_card_fast_read_config;
struct sd_card_fast_read_status sd_card_fast_read_status;
static struct verified_extent verified;
static u16 saved_clock;
static u8 saved_host_control;
static u32 saved_status_enable;
static u32 fat_cached;
static u32 switched;

enum {
    OUTCOME_ROM_ONLY = 1,
    OUTCOME_FAST = 2,
    OUTCOME_FALLBACK = 3,
};
enum {
    TRANSFER_DMA = 1,
    TRANSFER_PIO = 2,
};
enum {
    REASON_ALIGNMENT = 1,
    REASON_ARGUMENT = 2,
    REASON_START = 3,
    REASON_GEOMETRY = 4,
    REASON_CHAIN = 5,
    REASON_RUNS = 6,
    REASON_READ = 7,
    REASON_SHORT_PLAN = 8,
    REASON_CRC32 = 9,
};

#define FIRST_BYTES 4096u
#define FIRST_SECTORS 8u
#define SPIN 0x800000u
#define CHUNK_SECTORS 1024u          /* one SDMA buffer boundary */
#define BOUNDARY_BYTES 0x80000u
#define BLOCK_SIZE_REGISTER 0x7200u  /* 512-byte blocks, 512 KiB SDMA boundary */
#define MAX_RUNS 1024u

/* Scratch layout. */
#define SCRATCH_VERIFY 0x0000u /* 4 KiB */
#define SCRATCH_SECTOR 0x1000u /* 512 bytes */
#define SCRATCH_FAT 0x1200u    /* 512 bytes */
#define SCRATCH_SWITCH 0x1400u /* 64 bytes */
#define SCRATCH_RUNS 0x2000u   /* MAX_RUNS * 8 bytes */

/* SDHCI registers and status bits. */
#define SDMA_ADDRESS 0x00u
#define BLOCK 0x04u
#define ARGUMENT 0x08u
#define COMMAND 0x0cu
#define DATA_PORT 0x20u
#define PRESENT_STATE 0x24u
#define HOST_CONTROL 0x28u
#define CLOCK_CONTROL 0x2cu
#define SOFTWARE_RESET 0x2fu
#define STATUS 0x30u
#define STATUS_ENABLE 0x34u
#define COMMAND_COMPLETE 0x1u
#define TRANSFER_COMPLETE 0x2u
#define DMA_BOUNDARY 0x8u
#define READ_READY 0x20u
#define ERROR_SUMMARY 0x8000u
#define REQUIRED_STATUS 0x03ff002bu
#define HIGH_SPEED_ENABLE 0x4u

/* Command words: index << 24 | R1 with CRC/index check | transfer mode. */
#define CMD6_SWITCH_READ 0x063a0010u
#define CMD12_ABORT 0x0cdb0000u
#define CMD18_READ_DMA 0x123a0037u
#define CMD18_READ_PIO 0x123a0036u
#define SWITCH_HIGH_SPEED 0x80fffff1u
#define SWITCH_DEFAULT_SPEED 0x80fffff0u

#define config sd_card_fast_read_config
#define status sd_card_fast_read_status

static volatile u32 *word_register(u32 offset)
{
    return (volatile u32 *)(config.host + offset);
}

static volatile u16 *half_register(u32 offset)
{
    return (volatile u16 *)(config.host + offset);
}

static volatile u8 *byte_register(u32 offset)
{
    return (volatile u8 *)(config.host + offset);
}

/* FFINIT runs with the MMU off: every data access is Strongly-ordered and an
 * unaligned word or halfword access faults. Build with -mno-unaligned-access. */
static u32 le32(const u8 *p)
{
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

static u32 le16(const u8 *p)
{
    return (u32)p[0] | (u32)p[1] << 8;
}

static u8 *scratch(u32 offset)
{
    return (u8 *)(config.scratch + offset);
}

static void stop(u32 reason)
{
    if (!status.reason)
        status.reason = reason;
}

/* The instruction cache needs no translation table. Restore its state before
 * leaving: FFINIT enters the RAM image with the boot ROM's cache state. */
static u32 instruction_cache_enable(void)
{
    u32 control, zero = 0;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(control));
    if (!(control & 0x1000u)) {
        __asm__ volatile("mcr p15, 0, %0, c7, c5, 0\n\tdsb\n\tisb" : : "r"(zero) : "memory");
        __asm__ volatile("mcr p15, 0, %0, c1, c0, 0\n\tisb" : : "r"(control | 0x1000u) : "memory");
    }
    return control;
}

static void instruction_cache_restore(u32 control)
{
    u32 zero = 0;
    if (!(control & 0x1000u)) {
        __asm__ volatile("mcr p15, 0, %0, c1, c0, 0\n\tisb" : : "r"(control) : "memory");
        __asm__ volatile("mcr p15, 0, %0, c7, c5, 0\n\tdsb\n\tisb" : : "r"(zero) : "memory");
    }
}

static int wait_idle(void)
{
    u32 n;
    for (n = SPIN; n; --n)
        if (!(*word_register(PRESENT_STATE) & 3u))
            return 0;
    return 1;
}

/* Returns 0 once any of `bits` is set, nonzero on error status or timeout. */
static int wait_status(u32 bits)
{
    u32 n, value;
    for (n = SPIN; n; --n) {
        value = *word_register(STATUS);
        if (value & ERROR_SUMMARY)
            return 2;
        if (value & bits)
            return 0;
    }
    return 1;
}

static void reset_lines(void)
{
    u32 n;
    *word_register(STATUS) = 0xffffffffu;
    *byte_register(SOFTWARE_RESET) = 6;
    for (n = SPIN; n && (*byte_register(SOFTWARE_RESET) & 6u); --n) {}
    *word_register(STATUS) = 0xffffffffu;
}

/* After a failed data command: stop the card's transmission and return
 * both host lines to idle. */
static void abort_read(void)
{
    reset_lines();
    if (!wait_idle()) {
        *word_register(ARGUMENT) = 0;
        ++status.commands;
        *word_register(COMMAND) = CMD12_ABORT;
        (void)wait_status(COMMAND_COMPLETE);
        (void)wait_idle();
    }
    reset_lines();
}

static int command(u32 word, u32 argument, u32 blocks)
{
    if (wait_idle())
        return 1;
    *word_register(STATUS) = 0xffffffffu;
    *word_register(BLOCK) = blocks;
    *word_register(ARGUMENT) = argument;
    ++status.commands;
    *word_register(COMMAND) = word;
    return 0;
}

/* An SDMA read of `count` sectors in two halves, so the CPU can CRC32 the
 * previous chunk while the SD card streams this one. */
static int start_sectors(u32 sector, u32 count, u8 *destination)
{
    if (wait_idle())
        goto failed;
    *word_register(SDMA_ADDRESS) = (u32)destination;
    if (command(CMD18_READ_DMA, sector, count << 16 | BLOCK_SIZE_REGISTER))
        goto failed;
    return 0;
failed:
    abort_read();
    return 1;
}
static int finish_sectors(u32 count)
{
    u32 events;
    for (events = count + 1; events; --events) {
        if (wait_status(TRANSFER_COMPLETE | DMA_BOUNDARY))
            goto failed;
        if (*word_register(STATUS) & TRANSFER_COMPLETE)
            break;
        *word_register(STATUS) = DMA_BOUNDARY;
        *word_register(SDMA_ADDRESS) = *word_register(SDMA_ADDRESS);
    }
    if (!events)
        goto failed;
    *word_register(STATUS) = 0xffffffffu;
    return 0;
failed:
    abort_read();
    return 1;
}
/* Read `count` (1..CHUNK_SECTORS) sectors. With SDMA the caller keeps the
 * transfer within one buffer boundary; a boundary event still resumes. */
static int read_sectors(u32 sector, u32 count, u8 *destination)
{
    u32 i, events;
    if (status.transfer == TRANSFER_DMA) {
        if (wait_idle())
            goto failed;
        *word_register(SDMA_ADDRESS) = (u32)destination;
        if (command(CMD18_READ_DMA, sector, count << 16 | BLOCK_SIZE_REGISTER))
            goto failed;
        for (events = count + 1; events; --events) {
            if (wait_status(TRANSFER_COMPLETE | DMA_BOUNDARY))
                goto failed;
            if (*word_register(STATUS) & TRANSFER_COMPLETE)
                break;
            *word_register(STATUS) = DMA_BOUNDARY;
            *word_register(SDMA_ADDRESS) = *word_register(SDMA_ADDRESS);
        }
        if (!events)
            goto failed;
    } else {
        if (command(CMD18_READ_PIO, sector, count << 16 | BLOCK_SIZE_REGISTER))
            goto failed;
        while (count--) {
            u32 *out = (u32 *)destination;
            if (wait_status(READ_READY))
                goto failed;
            *word_register(STATUS) = READ_READY;
            for (i = 0; i < 128; ++i)
                out[i] = *word_register(DATA_PORT);
            destination += 512;
        }
        if (wait_status(TRANSFER_COMPLETE))
            goto failed;
    }
    *word_register(STATUS) = 0xffffffffu;
    return 0;
failed:
    abort_read();
    return 1;
}

/* CMD6 with its 64-byte status read through the data port. */
static int switch_function(u32 argument, u8 *out)
{
    u32 i;
    if (command(CMD6_SWITCH_READ, argument, 1u << 16 | 64u))
        goto failed;
    if (wait_status(READ_READY))
        goto failed;
    *word_register(STATUS) = READ_READY;
    for (i = 0; i < 16; ++i)
        ((u32 *)out)[i] = *word_register(DATA_PORT);
    if (wait_status(TRANSFER_COMPLETE))
        goto failed;
    *word_register(STATUS) = 0xffffffffu;
    return 0;
failed:
    reset_lines();
    return 1;
}

/* Stop the card clock, program `value` (divider and internal enable), wait
 * for the internal clock and start the card clock again. */
static int program_clock(u16 value)
{
    u32 n;
    *half_register(CLOCK_CONTROL) = (u16)(*half_register(CLOCK_CONTROL) & ~4u & 0xffc1u);
    *half_register(CLOCK_CONTROL) = (u16)((value & 0xffc1u) | 1u);
    for (n = SPIN; n && !(*half_register(CLOCK_CONTROL) & 2u); --n) {}
    if (!n)
        return 1;
    *half_register(CLOCK_CONTROL) = (u16)((value & 0xffc1u) | 5u);
    return 0;
}

static void default_speed(void)
{
    if (!switched)
        return;
    (void)program_clock(saved_clock);
    *byte_register(HOST_CONTROL) = saved_host_control;
    (void)switch_function(SWITCH_DEFAULT_SPEED, scratch(SCRATCH_SWITCH));
    switched = 0;
}

/* Double the card clock once the card reports function 1 of group 1. */
static void high_speed(void)
{
    u32 divider = saved_clock >> 8;
    u8 *reply = scratch(SCRATCH_SWITCH);
    if (saved_clock & 0xc0u || !divider || !(saved_clock & 4u))
        return;
    if (switch_function(SWITCH_HIGH_SPEED, reply) || (reply[16] & 0xfu) != 1u)
        return;
    switched = 1;
    *byte_register(HOST_CONTROL) = saved_host_control | HIGH_SPEED_ENABLE;
    if (program_clock((u16)((divider >> 1) << 8 | 1u)))
        default_speed();
}

static int same(const u8 *a, const u8 *b, u32 size)
{
    const u32 *x = (const u32 *)a, *y = (const u32 *)b;
    for (size /= 4; size; --size)
        if (*x++ != *y++)
            return 0;
    return 1;
}

/* The first 4 KiB as read by the boot ROM must equal the card's sectors. */
static int matches_start(u32 start, const u8 *destination)
{
    u8 *copy = scratch(SCRATCH_VERIFY);
    return !read_sectors(start, FIRST_SECTORS, copy) && same(copy, destination, FIRST_BYTES);
}

struct geometry {
    u32 fat;      /* first FAT sector */
    u32 heap;     /* sector of cluster 2 */
    u32 clusters; /* cluster count */
    u32 shift;    /* log2 sectors per cluster */
    u32 exfat;
};

static int volume(const u8 *b, u32 first, struct geometry *g)
{
    static const u8 exfat[8] = {'E', 'X', 'F', 'A', 'T', ' ', ' ', ' '};
    static const u8 fat32[8] = {'F', 'A', 'T', '3', '2', ' ', ' ', ' '};
    u32 i, ok = 1, sectors, reserved, fats, fat_size, total;
    for (i = 0; i < 8; ++i)
        ok &= b[3 + i] == exfat[i];
    if (ok) {
        if (b[108] != 9 || b[109] > 25)
            return 0;
        g->exfat = 1;
        g->shift = b[109];
        g->fat = first + le32(b + 80);
        g->heap = first + le32(b + 88);
        g->clusters = le32(b + 92);
        return 1;
    }
    for (ok = 1, i = 0; i < 8; ++i)
        ok &= b[82 + i] == fat32[i];
    sectors = b[13];
    if (!ok || le16(b + 11) != 512 || !sectors || sectors & (sectors - 1))
        return 0;
    for (g->shift = 0; sectors >> g->shift != 1; ++g->shift) {}
    reserved = le16(b + 14);
    fats = b[16];
    fat_size = le32(b + 36);
    total = le16(b + 19) ? le16(b + 19) : le32(b + 32);
    if (!fats || fats > 2 || reserved + fats * fat_size >= total)
        return 0;
    g->exfat = 0;
    g->fat = first + reserved;
    g->heap = g->fat + fats * fat_size;
    g->clusters = (total - reserved - fats * fat_size) >> g->shift;
    return 1;
}

static u32 fat_entry(const struct geometry *g, u32 cluster, int *error)
{
    u32 sector = g->fat + (cluster >> 7);
    u8 *buffer = scratch(SCRATCH_FAT);
    if (sector != fat_cached) {
        fat_cached = 0xffffffffu;
        if (read_sectors(sector, 1, buffer)) {
            *error = 1;
            return 0;
        }
        fat_cached = sector;
    }
    return le32(buffer + (cluster & 127u) * 4);
}

static u32 *runs(void)
{
    return (u32 *)scratch(SCRATCH_RUNS);
}

static int add_run(u32 *count, u32 sector, u32 sectors)
{
    u32 *r = runs();
    if (*count && r[*count * 2 - 2] + r[*count * 2 - 1] == sector) {
        r[*count * 2 - 1] += sectors;
        return 0;
    }
    if (*count == MAX_RUNS)
        return 1;
    r[*count * 2] = sector;
    r[*count * 2 + 1] = sectors;
    ++*count;
    return 0;
}

enum plan { PLAN_NONE, PLAN_CONTIGUOUS, PLAN_CHAIN, PLAN_CHAIN_OR_CONTIGUOUS };

static u32 contiguous(u32 start, u32 size)
{
    runs()[0] = start;
    runs()[1] = (size + 511) >> 9;
    status.runs = 1;
    return 1;
}

/* Card extents of the file that starts at sector `start`. Unrecognized
 * filesystems are read as one extent; the CRC32 decides. */
static enum plan plan(u32 start, u32 size)
{
    struct geometry g;
    u8 *b = scratch(SCRATCH_SECTOR);
    u32 first = 0, cluster, need, index, next, count = 0;
    int error = 0;
    if (read_sectors(0, 1, b))
        return stop(REASON_READ), PLAN_NONE;
    if (!volume(b, 0, &g)) {
        if (b[510] != 0x55 || b[511] != 0xaa || !(first = le32(b + 0x1c6)))
            return contiguous(start, size), PLAN_CONTIGUOUS;
        if (read_sectors(first, 1, b))
            return stop(REASON_READ), PLAN_NONE;
        if (!volume(b, first, &g))
            return contiguous(start, size), PLAN_CONTIGUOUS;
    }
    if (g.shift < 3 || start < g.heap || (start - g.heap) & ((1u << g.shift) - 1))
        return stop(REASON_GEOMETRY), PLAN_NONE;
    cluster = ((start - g.heap) >> g.shift) + 2;
    need = (size + (512u << g.shift) - 1) >> (9 + g.shift);
    if (cluster - 2 >= g.clusters || need > g.clusters + 2 - cluster)
        return stop(REASON_GEOMETRY), PLAN_NONE;
    fat_cached = 0xffffffffu;
    for (index = 0; index < need; ++index) {
        if (add_run(&count, g.heap + ((cluster - 2) << g.shift), 1u << g.shift))
            return stop(REASON_RUNS), PLAN_NONE;
        next = fat_entry(&g, cluster, &error);
        if (error)
            return stop(REASON_READ), PLAN_NONE;
        if (index + 1 == need) {
            if (g.exfat ? next != 0xffffffffu : (next & 0x0fffffffu) < 0x0ffffff8u)
                break;
            status.runs = count;
            return g.exfat ? PLAN_CHAIN_OR_CONTIGUOUS : PLAN_CHAIN;
        }
        if (!g.exfat)
            next &= 0x0fffffffu;
        if (next < 2 || next - 2 >= g.clusters)
            break;
        cluster = next;
    }
    /* exFAT records contiguous files without a FAT chain. */
    if (g.exfat)
        return contiguous(start, size), PLAN_CONTIGUOUS;
    return stop(REASON_CHAIN), PLAN_NONE;
}

static u32 running; /* CRC32 register over the loaded prefix */
static const u32 *table;

static inline __attribute__((always_inline)) u32 crc32_step(u32 crc, const u32 *t, u32 word)
{
    crc ^= word;
    crc = crc >> 8 ^ t[crc & 255u];
    crc = crc >> 8 ^ t[crc & 255u];
    crc = crc >> 8 ^ t[crc & 255u];
    return crc >> 8 ^ t[crc & 255u];
}

/* CRC32 update with word loads: each DRAM word is read once. */
static u32 crc32_update(u32 crc, const u8 *bytes, u32 size)
{
    const u32 *t = table, *words;
    u32 a, b, c, d;

    while (size && (u32)bytes & 3u) {
        crc = crc >> 8 ^ t[(crc ^ *bytes++) & 255u];
        --size;
    }
    words = (const u32 *)bytes;
    for (; size >= 16; size -= 16, words += 4) {
        a = words[0];
        b = words[1];
        c = words[2];
        d = words[3];
        crc = crc32_step(crc, t, a);
        crc = crc32_step(crc, t, b);
        crc = crc32_step(crc, t, c);
        crc = crc32_step(crc, t, d);
    }
    for (; size >= 4; size -= 4)
        crc = crc32_step(crc, t, *words++);
    bytes = (const u8 *)words;
    while (size--)
        crc = crc >> 8 ^ t[(crc ^ *bytes++) & 255u];
    return crc;
}

static void crc_chunk(const u8 *p, u32 n)
{
    if (!n)
        return;
    running = crc32_update(running, p, n);
}

/* Read everything after the first 4 KiB along the planned extents; the
 * running CRC32 covers the whole file in order. */
static int load(u8 *destination, u32 size)
{
    u32 *r = runs();
    u32 run, sector, available, chunk, room;
    u32 skip = FIRST_SECTORS, whole = (size >> 9) - FIRST_SECTORS, tail = size & 511u;
    u8 *out = destination + FIRST_BYTES, *tail_at = 0;
    const u8 *pending = destination;
    u32 pending_bytes = FIRST_BYTES, tail_bytes = 0;

    running = 0xffffffffu;
    for (run = 0; run < status.runs && (whole || tail); ++run) {
        sector = r[run * 2];
        available = r[run * 2 + 1];
        chunk = skip < available ? skip : available;
        sector += chunk;
        available -= chunk;
        skip -= chunk;
        while (available && whole) {
            room = (BOUNDARY_BYTES - ((u32)out & (BOUNDARY_BYTES - 1))) >> 9;
            chunk = available < whole ? available : whole;
            if (chunk > room)
                chunk = room;
            if (status.transfer == TRANSFER_DMA) {
                if (start_sectors(sector, chunk, out))
                    return stop(REASON_READ), 1;
                crc_chunk(pending, pending_bytes);
                if (finish_sectors(chunk))
                    return stop(REASON_READ), 1;
            } else {
                if (read_sectors(sector, chunk, out))
                    return stop(REASON_READ), 1;
                crc_chunk(pending, pending_bytes);
            }
            pending = out;
            pending_bytes = chunk << 9;
            status.sectors += chunk;
            sector += chunk;
            available -= chunk;
            whole -= chunk;
            out += chunk << 9;
        }
        if (available && !whole && tail) {
            u8 *last = scratch(SCRATCH_SECTOR);
            if (read_sectors(sector, 1, last))
                return stop(REASON_READ), 1;
            status.sectors += 1;
            tail_at = out;
            tail_bytes = tail;
            while (tail--)
                *out++ = *last++;
            tail = 0;
        }
    }
    if (whole || tail)
        return stop(REASON_SHORT_PLAN), 1;
    crc_chunk(pending, pending_bytes);
    if (tail_bytes)
        running = crc32_update(running, tail_at, tail_bytes);
    status.crc32 = ~running;
    return 0;
}

static int checked(void)
{
    return status.crc32 == *config.expected_crc32;
}

/* Returns 1 with the whole file loaded and its CRC32 equal to FFINIT's. */
static int fast(u8 *destination, u32 size)
{
    u32 start, last = *word_register(ARGUMENT);
    enum plan planned;
    int loaded = 0;

    if ((u32)destination & 511u || (u32)config.scratch & 511u)
        return stop(REASON_ALIGNMENT), 0;
    if (last < FIRST_SECTORS - 1)
        return stop(REASON_ARGUMENT), 0;
    start = last - (FIRST_SECTORS - 1);
    saved_clock = *half_register(CLOCK_CONTROL);
    saved_host_control = *byte_register(HOST_CONTROL);
    saved_status_enable = *word_register(STATUS_ENABLE);
    *word_register(STATUS_ENABLE) = saved_status_enable | REQUIRED_STATUS;
    status.transfer = TRANSFER_DMA;
    if (!matches_start(start, destination)) {
        status.transfer = TRANSFER_PIO;
        if (!matches_start(start, destination)) {
            stop(REASON_START);
            goto done;
        }
    }
    high_speed();
    if (switched && !matches_start(start, destination))
        default_speed();
    status.high_speed = switched;
    planned = plan(start, size);
    if (planned != PLAN_NONE && !load(destination, size)) {
        loaded = checked();
        if (!loaded && planned == PLAN_CHAIN_OR_CONTIGUOUS && contiguous(start, size) &&
            !load(destination, size))
            loaded = checked();
        if (!loaded)
            stop(REASON_CRC32);
    }
done:
    default_speed();
    *word_register(STATUS) = 0xffffffffu;
    *word_register(STATUS_ENABLE) = saved_status_enable;
    return loaded;
}

static int read_file(void *file, u8 *destination, u32 size, u32 *actual)
{
    u32 first = size < FIRST_BYTES ? size : FIRST_BYTES, got = 0;
    int result = config.rom_read(file, destination, first, &got);

    *actual = got;
    if (result || got != first || first == size) {
        status.outcome = OUTCOME_ROM_ONLY;
        return result;
    }
    if (fast(destination, size)) {
        verified.address = destination;
        verified.size = size;
        verified.crc32 = status.crc32;
        verified.valid = 1;
        status.outcome = OUTCOME_FAST;
        *actual = size;
        return 0;
    }
    status.outcome = OUTCOME_FALLBACK;
    got = 0;
    result = config.rom_read(file, destination + first, size - first, &got);
    *actual = first + got;
    return result;
}

/* ffinit_config.read */
int sd_card_fast_read(void *file, u8 *destination, u32 size, u32 *actual)
{
    u32 control = instruction_cache_enable();
    int result;
    u32 *clear = (u32 *)&status;
    u32 i;

    for (i = 0; i < sizeof status / 4; ++i)
        clear[i] = 0;
    verified.valid = 0;
    table = config.crc_table;
    result = read_file(file, destination, size, actual);
    instruction_cache_restore(control);
    return result;
}

/* Replaces ffinit_crc32. The extent this reader verified after its last
 * write returns that CRC32; any other extent is computed in full. */
u32 sd_card_fast_read_crc32(const u8 *bytes, u32 size)
{
    u32 control, crc;

    if (verified.valid && verified.address == bytes && verified.size == size)
        return verified.crc32;
    control = instruction_cache_enable();
    table = config.crc_table;
    crc = ~crc32_update(0xffffffffu, bytes, size);
    instruction_cache_restore(control);
    return crc;
}

struct packed_header {
    u32 scratch, size, origin, continuation, vector, vector_value, copies, zeros;
};

static void copy_blocks(u32 *d, const u32 *s, u32 n)
{
    __asm__ volatile(
        "1:\n\tldmia %1!, {r3-r10}\n\tstmia %0!, {r3-r10}\n\tsubs %2, %2, #32\n\tbne 1b"
        : "+r"(d), "+r"(s), "+r"(n) : : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "cc", "memory");
}

static void zero_blocks(u32 *d, u32 n)
{
    __asm__ volatile(
        "mov r3, #0\n\tmov r4, #0\n\tmov r5, #0\n\tmov r6, #0\n\t"
        "mov r7, #0\n\tmov r8, #0\n\tmov r9, #0\n\tmov r10, #0\n"
        "1:\n\tstmia %0!, {r3-r10}\n\tsubs %1, %1, #32\n\tbne 1b"
        : "+r"(d), "+r"(n) : : "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "cc", "memory");
}

/* Runs after FFINIT's CRC32 check passed, just before it enters RAM. The
 * stage's own steps in its order: copies, zero runs, its original location,
 * the reset literal. Skipped (the stage then runs) when no stage is recorded
 * or the reset literal no longer points at it. The stage's header and
 * records are copied to the extent list's scratch first, since the zero runs
 * may clear them. */
void sd_card_fast_read_expand(void)
{
    const struct packed_header *h;
    const u32 *r;
    u32 *copy = (u32 *)(config.scratch + SCRATCH_RUNS), i, n;

    if (!config.packed_stage || config.packed_size > 0x2000u || config.packed_size & 31u)
        return;
    if (*(volatile u32 *)((const struct packed_header *)(config.packed_stage + config.packed_header))->vector
        != config.packed_stage)
        return;
    copy_blocks(copy, (const u32 *)config.packed_stage, config.packed_size);
    h = (const struct packed_header *)((u32)copy + config.packed_header);
    r = (const u32 *)((u32)copy + config.packed_records);
    for (i = 0; i < h->copies; ++i, r += 3)
        if ((n = r[2]) != 0)
            copy_blocks((u32 *)r[0], (const u32 *)r[1], n);
    for (i = 0; i < h->zeros; ++i, r += 2)
        if ((n = r[1]) != 0)
            zero_blocks((u32 *)r[0], n);
    zero_blocks((u32 *)h->origin, h->size);
    *(volatile u32 *)h->vector = h->vector_value;
}

/* ffinit_dram_ready's `b ffinit_load` branches here: the I-cache is on for
 * the whole load, as in xt3-cfw. The SD card builder writes the address of
 * ffinit_load into sd_card_fast_read_ffinit_load. */
__asm__(
    ".section .text.ffinit_hooks\n"
    ".global sd_card_fast_read_entry\n"
    "sd_card_fast_read_entry:\n"
    "\tmov r0, #0\n"
    "\tmcr p15, 0, r0, c7, c5, 0\n"
    "\tdsb\n\tisb\n"
    "\tmrc p15, 0, r0, c1, c0, 0\n"
    "\torr r0, r0, #0x1000\n"
    "\tmcr p15, 0, r0, c1, c0, 0\n"
    "\tisb\n"
    "\tldr pc, sd_card_fast_read_ffinit_load\n"
    ".global sd_card_fast_read_ffinit_load\n"
    "sd_card_fast_read_ffinit_load:\n"
    "\t.word 0\n"
    /* ffinit_load's `bl ffinit_enter_ram` branches here: the packed stage's
     * expansion when one is recorded, then the I-cache off and invalidated.
     * The stage enters RAM with FFINIT's registers and flags, and so does
     * this, except r0, which ffinit_enter_ram sets to 0 itself. The SD card
     * builder writes the address of ffinit_enter_ram into
     * sd_card_fast_read_ffinit_enter_ram. */
    ".global sd_card_fast_read_enter_ram\n"
    "sd_card_fast_read_enter_ram:\n"
    "\tpush {r0-r12, lr}\n"
    "\tmrs r4, cpsr\n"
    "\tbl sd_card_fast_read_expand\n"
    "\tmsr cpsr_f, r4\n"
    "\tpop {r0-r12, lr}\n"
    "\tmrc p15, 0, r0, c1, c0, 0\n"
    "\tbic r0, r0, #0x1000\n"
    "\tmcr p15, 0, r0, c1, c0, 0\n"
    "\tisb\n"
    "\tmov r0, #0\n"
    "\tmcr p15, 0, r0, c7, c5, 0\n"
    "\tdsb\n\tisb\n"
    "\tldr pc, sd_card_fast_read_ffinit_enter_ram\n"
    ".global sd_card_fast_read_ffinit_enter_ram\n"
    "sd_card_fast_read_ffinit_enter_ram:\n"
    "\t.word 0\n"
    ".text\n");
