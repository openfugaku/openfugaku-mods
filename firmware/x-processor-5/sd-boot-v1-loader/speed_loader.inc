/* Speed build (-DXP5_SPEED) of the XP5 SD loader: included by loader.c in the default card
 * build only. See speed.h for the options and the file format. The LZ4 unpacker, the cache
 * maintenance and the identity map are ported from the X-M5 1.30 SD boot;
 * the request's zero runs take the place of its segment table. */

volatile struct setup_sd_speed setup_sd_speed = { .magic = SPEED_MAGIC, .abi = 1 };

static int speed_valid(void)
{
    uint64_t flags = setup_sd_speed.flags, packed = setup_sd_speed.packed_bytes;
    if (setup_sd_speed.magic != SPEED_MAGIC || setup_sd_speed.abi != 1 || flags & ~(uint64_t)SPEED_FLAGS)
        return 0;
    if (!(flags & SPEED_LZ4)) return packed == 0 && !(flags & SPEED_SDMA);
    /* The stage is read in whole sectors; the RAM-0 gate and the diagnostic stops read the
     * plain file. */
    return packed && packed <= SPEED_STAGE_MAX && !setup_sd_card_boot.enabled
        && setup_sd_request.diagnostic_stop == 0
        && 8 + 4 * (setup_sd_request.zero_runs + 1) <= packed;
}

/* ---- High speed (SPEED_HS) -----------------------------------------------------------------
 * The bound transfer divider N is the stock driver's default-speed step (4 on the X-H2 5.33
 * recipe). The XP5 stock driver's ladder (0x13a7474 in X-T5 4.31) uses 4 for default speed and 2 for
 * high speed under interface clock configuration 2, so high speed here is divider N / 2 (0 =
 * undivided base clock when N = 1), with the host's High Speed Enable, after CMD6 switches the
 * card. A sector read at the default clock must read back identically at the new one; otherwise
 * the card goes back to default speed (CMD6 function 0) at divider N. The capabilities register
 * is not read (its X-H2 value is unknown). */
#define SPEED_CLOCK 0x2cu
#define SPEED_HOST_CONTROL 0x28u

static int speed_clock(uintptr_t host, unsigned divider, int high, uint32_t poll_limit)
{
    volatile uint16_t *clock = (volatile uint16_t *)(host + SPEED_CLOCK);
    volatile uint8_t *control = (volatile uint8_t *)(host + SPEED_HOST_CONTROL);
    *clock = (uint16_t)(*clock & ~4u);
    *control = (uint8_t)(high ? *control | 4u : *control & ~4u);
    *clock = (uint16_t)((divider << 8) | 1u);
    while ((*clock & 2u) == 0)
        if (poll_limit-- == 0) return -1;
    *clock = (uint16_t)(*clock | 4u);
    return 0;
}

static int speed_sector_crc(uint32_t lba, uint32_t *crc)
{
    for (unsigned n = 0; n < sizeof(scratch); ++n) scratch[n] = (uint8_t)(0x5a ^ n);
    if (read_blocks(0, lba, 1, scratch)) return -1;
    *crc = x70_crc32_update(0, scratch, sizeof(scratch));
    return 0;
}

static void speed_high_speed(void)
{
    uintptr_t host = setup_sd_board_host();
    uint32_t poll = (uint32_t)setup_sd_request.poll_limit;
    uint16_t now = *(volatile uint16_t *)(host + SPEED_CLOCK);
    unsigned divider = now >> 8;
    uint64_t result = 0x100;
    uint32_t status[16], before = 0, after = 1;
    /* Only the 8-bit divider form, and an even divider (or 1). */
    if ((now & 0xc0u) || !divider || (divider & 1u && divider != 1u)) { result |= 0x10; goto done; }
    unsigned high = divider / 2;
    if (speed_sector_crc(0, &before)) { result |= 0x30; goto done; }
    int r = sd_pio_switch_function(host, 0x80fffff1u, status, poll);
    if (r) { result |= 0x40 | ((uint64_t)(uint16_t)r << 16); goto done; }
    /* Status bits 379:376 (function group 1 result): byte 16, the low byte of word 4. */
    /* Not switched: the card stays in default speed and the clock was not touched. */
    if ((status[4] & 0x0fu) != 1u) { result |= 0x50 | (uint64_t)(status[4] & 0xffu) << 16; goto done; }
    delay(0, 1);
    if (speed_clock(host, high, 1, poll)) { result |= 0x60; goto restore; }
    if (speed_sector_crc(0, &after) || after != before) { result |= 0x70; goto restore; }
    result = 1;
    goto done;
restore:
    /* The card is in high speed: back to the default clock, then back to default speed. */
    (void)speed_clock(host, divider, 0, poll);
    (void)sd_pio_switch_function(host, 0x80fffff0u, status, poll);
    delay(0, 1);
    (void)speed_clock(host, divider, 0, poll);
done:
    setup_sd_speed.result[0] = result;
    setup_sd_speed.result[4] = *(volatile uint16_t *)(host + SPEED_CLOCK);
}

/* ---- LZ4 (SPEED_LZ4) ------------------------------------------------------------------------ */
#define PT_NORMAL (UINT64_C(1) << 10 | UINT64_C(3) << 8)                      /* AF, inner shareable, attr 0 */
#define PT_DEVICE (UINT64_C(1) << 54 | UINT64_C(1) << 10 | UINT64_C(1) << 2)  /* XN, AF, attr 1 */
extern char xp5_setup_entry[], xp5_setup_stack_top[];

static uint32_t lz4_word(const volatile uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* With the MMU on (Normal memory, SCTLR.A clear) literal and long-match copies move 8 bytes at a
 * time and may run up to 7 bytes past their end, into bytes written later or past the run (the
 * following zero run is filled afterwards). With the MMU off (Device memory) every copy is by
 * byte. Bounds are checked per sequence. */
static inline uint64_t lz4_ld(const uint8_t *p)
{
    uint64_t v;
    __asm__ volatile("ldr %0, [%1]" : "=r"(v) : "r"(p) : "memory");
    return v;
}
static inline void lz4_st(uint8_t *p, uint64_t v)
{
    __asm__ volatile("str %1, [%0]" : : "r"(p), "r"(v) : "memory");
}

static int lz4_block(const uint8_t *s, uint64_t packed, uint8_t *d, uint64_t bytes, int wide)
{
    const uint8_t *se = s + packed;
    uint8_t *start = d, *de = d + bytes;
    for (;;) {
        if (s >= se) return -751;
        unsigned token = *s++;
        uint64_t n = token >> 4;
        if (n == 15) { unsigned b; do { if (s >= se) return -752; b = *s++; n += b; } while (b == 255); }
        if (n > (uint64_t)(se - s) || n > (uint64_t)(de - d)) return -753;
        uint8_t *e = d + n;
        if (wide) {
            while (d < e) { lz4_st(d, lz4_ld(s)); d += 8; s += 8; }
            s -= d - e;
            d = e;
        } else {
            while (d < e) *(volatile uint8_t *)d++ = *s++;
        }
        if (s == se) return d == de ? 0 : -754;
        if (se - s < 2) return -755;
        uint64_t offset = (uint64_t)s[0] | (uint64_t)s[1] << 8;
        s += 2;
        if (!offset || offset > (uint64_t)(d - start)) return -756;
        n = token & 15;
        if (n == 15) { unsigned b; do { if (s >= se) return -757; b = *s++; n += b; } while (b == 255); }
        n += 4;
        if (n > (uint64_t)(de - d)) return -758;
        const uint8_t *m = d - offset;
        e = d + n;
        if (wide && offset >= 8) { while (d < e) { lz4_st(d, lz4_ld(m)); d += 8; m += 8; } d = e; }
        else while (d < e) *(volatile uint8_t *)d++ = *(volatile const uint8_t *)m++;
    }
}
/* LZ4_HOST_TEST_END */

/* Clean + invalidate every data/unified cache level to the point of coherency by set/way (as
 * EL3 firmware does around an MMU switch). Registers only, no memory access. */
#define LZ4_CISW_ALL \
    "mrs x0, clidr_el1\n\tubfx x3, x0, #24, #3\n\tlsl x3, x3, #1\n\tcbz x3, 9f\n\tmov x10, #0\n" \
    "1:\tadd x2, x10, x10, lsr #1\n\tlsr x1, x0, x2\n\tand x1, x1, #7\n\tcmp x1, #2\n\tb.lo 4f\n\t" \
    "msr csselr_el1, x10\n\tisb\n\tmrs x1, ccsidr_el1\n\tand x2, x1, #7\n\tadd x2, x2, #4\n\t" \
    "ubfx x4, x1, #3, #10\n\tclz w5, w4\n\tlsl w9, w4, w5\n\tmov w16, #1\n\tlsl w16, w16, w5\n\t" \
    "ubfx w7, w1, #13, #15\n\tlsl w7, w7, w2\n\tmov w17, #1\n\tlsl w17, w17, w2\n" \
    "2:\torr w11, w10, w9\n" \
    "3:\torr w6, w11, w7\n\tdc cisw, x6\n\tsubs w7, w7, w17\n\tb.hs 3b\n\t" \
    "ubfx w7, w1, #13, #15\n\tlsl w7, w7, w2\n\tsubs w9, w9, w16\n\tb.hs 2b\n" \
    "4:\tadd x10, x10, #2\n\tcmp x3, x10\n\tb.hi 1b\n\tmsr csselr_el1, xzr\n\tdsb sy\n\tisb\n9:\n\t"
#define LZ4_CISW_CLOBBERS "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x9", "x10", "x11", "x16", "x17"

/* Unpacks every data run to its address, fills the zero runs and returns the CRC-32 of the
 * whole prefix through *crc_out. With the MMU on, everything is cleaned and invalidated and the
 * MMU and D-cache are off again before it returns. */
static int lz4_unpack(int mmu, uint32_t *crc_out)
{
    const volatile uint8_t *stage = (const volatile uint8_t *)(uintptr_t)SPEED_STAGE;
    uint64_t runs = setup_sd_request.zero_runs, count = runs + 1, total = setup_sd_request.bytes;
    uint64_t file_bytes = setup_sd_speed.packed_bytes, header = 8 + 4 * count, packed_total = 0;
    if (lz4_word(stage) != SPEED_LZ4_MAGIC || lz4_word(stage + 4) != count || header > file_bytes)
        return -742;
    for (uint64_t n = 0; n < count; ++n) packed_total += lz4_word(stage + 8 + 4 * n);
    if (packed_total != file_bytes - header) return -743;
    uint64_t sctlr_now = 0;
    if (mmu) {
        uintptr_t lo = (uintptr_t)xp5_setup_entry & ~(uintptr_t)0xfff, hi = (uintptr_t)xp5_setup_stack_top;
        if (lo < 0xc0000000u || hi <= lo || hi - lo > 0x10000) return -741;
        volatile uint64_t *t = (volatile uint64_t *)(uintptr_t)SPEED_TABLES;  /* t[0..3] L1, +512 L2, +1024/+1536 L3 */
        t[0] = PT_NORMAL | 1;                                 /* DRAM: 0..1 GiB */
        t[1] = UINT64_C(0x40000000) | PT_DEVICE | 1;
        t[2] = UINT64_C(0x80000000) | PT_DEVICE | 1;
        t[3] = (uintptr_t)(t + 512) | 3;
        for (unsigned i = 0; i < 512; ++i)
            t[512 + i] = (UINT64_C(0xc0000000) + ((uint64_t)i << 21)) | PT_DEVICE | 1;
        /* The loader's own pages are Normal and executable; the rest of their 2 MiB block (the
         * stock setup, its stack, the SD host at 0xff9a0000 on the X-H2) stays Device. */
        for (unsigned k = 0; k < 2; ++k) {
            uintptr_t block = (k ? hi - 1 : lo) & ~(uintptr_t)0x1fffff;
            volatile uint64_t *l3 = t + 1024 + 512 * k;
            for (unsigned j = 0; j < 512; ++j) {
                uintptr_t page = block + ((uintptr_t)j << 12);
                l3[j] = page | (page + 0x1000 > lo && page < hi ? PT_NORMAL : PT_DEVICE) | 3;
            }
            t[512 + ((block - 0xc0000000u) >> 21)] = (uintptr_t)l3 | 3;
        }
        __asm__ volatile("mrs %0, sctlr_el3" : "=r"(sctlr_now));
        uint64_t mair = 0xff, tcr = UINT64_C(1) << 31 | UINT64_C(1) << 23 | UINT64_C(2) << 12 | 32;
        /* M, C, I on; WXN off (the loader's pages are writable) and A off (unaligned words). */
        uint64_t on = (sctlr_now | 1u | (1u << 2) | (1u << 12)) & ~(UINT64_C(1) << 19 | UINT64_C(1) << 1);
        __asm__ volatile("dsb sy\n\t" LZ4_CISW_ALL
                         "msr mair_el3, %0\n\tmsr tcr_el3, %1\n\tmsr ttbr0_el3, %2\n\tisb\n\t"
                         "tlbi alle3\n\tdsb sy\n\tisb\n\tmsr sctlr_el3, %3\n\tisb"
                         : : "r"(mair), "r"(tcr), "r"((uintptr_t)SPEED_TABLES), "r"(on)
                         : "memory", "cc", LZ4_CISW_CLOBBERS);
    }
    uint64_t dczid;
    __asm__ volatile("mrs %0, dczid_el0" : "=r"(dczid));
    uint64_t zva = mmu && !(dczid & 16) ? (uint64_t)4 << (dczid & 15) : 0;
    int result = 0;
    uint32_t crc = 0;
    uint64_t from = SPEED_STAGE + header;
    for (uint64_t n = 0; n < count && !result; ++n) {
        uint64_t start = n ? setup_sd_request.zero[n-1].offset + setup_sd_request.zero[n-1].bytes : 0;
        uint64_t end = n < runs ? setup_sd_request.zero[n].offset : total;
        uint64_t bytes = end - start, packed = lz4_word(stage + 8 + 4 * n);
        uint8_t *to;
        __asm__("" : "=r"(to) : "0"((uintptr_t)start));   /* RAM 0 is a real address here */
        if (bytes) {
            result = lz4_block((const uint8_t *)(uintptr_t)from, packed, to, bytes, mmu);
            uint64_t words = bytes / 8;
            crc = crc32_words(crc, (const volatile uint64_t *)to, words);
            if (bytes % 8) crc = x70_crc32_update(crc, to + words * 8, (unsigned)(bytes % 8));
        } else if (packed) {
            result = -744;
        }
        from += packed;
        if (n < runs && !result) {
            uintptr_t z = (uintptr_t)end, zend = z + setup_sd_request.zero[n].bytes;
            uint64_t zero = zend - z;
            if (zva && !(z & (zva - 1)) && !(zero & (zva - 1)))
                for (; z < zend; z += zva) __asm__ volatile("dc zva, %0" : : "r"(z) : "memory");
            else
                for (; z < zend; z += 16) __asm__ volatile("stp xzr, xzr, [%0]" : : "r"(z) : "memory");
            crc = crc32_zeros(crc, zero);
        }
    }
    if (mmu) {
        /* Clean + invalidate all levels, MMU and D-cache off, again (no memory access between). */
        __asm__ volatile("dsb sy\n\t" LZ4_CISW_ALL
                         "msr sctlr_el3, %0\n\tisb\n\ttlbi alle3\n\tdsb sy\n\tic iallu\n\tdsb sy\n\tisb\n\t"
                         LZ4_CISW_ALL
                         : : "r"(sctlr_now) : "memory", "cc", LZ4_CISW_CLOBBERS);
    }
    *crc_out = crc;
    return result;
}

/* Reads the packed file into the stage (one command per extent, SDMA when asked), then unpacks
 * it. Fails like the plain read. */
static void speed_lz4_load(FIL *input)
{
    uint64_t packed = setup_sd_speed.packed_bytes, at = 0;
    sd_dma_lo = SPEED_STAGE;
    sd_dma_hi = SPEED_STAGE + ((packed + 511) & ~(uint64_t)511);
    sd_dma_why = sd_dma_err = sd_dma_caps = 0;
    sd_dma_mode = (setup_sd_speed.flags & SPEED_SDMA) ? 1u : 0u;
    while (f_tell(input) < packed) {
        uint32_t lba, sectors;
        int result = x70_fatfs_next_extent(input, IMAGE_READ_SECTORS, &lba, &sectors);
        if (result) fail(-700 + result);
        if (!sectors || at + (uint64_t)sectors * 512 > sd_dma_hi - SPEED_STAGE) fail(-710);
        if (read_blocks(0, lba, sectors, (void *)(uintptr_t)(SPEED_STAGE + at))) fail(-720);
        at += (uint64_t)sectors * 512;
    }
    setup_sd_speed.result[1] = sd_dma_mode | (uint64_t)sd_dma_why << 8;
    setup_sd_speed.result[2] = sd_dma_err;
    sd_dma_mode = 0;
    sd_dma_lo = sd_dma_hi = 0;
    uint64_t el;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    uint32_t crc = 0;
    int result = lz4_unpack(el == 12, &crc);
    if (result) fail(result);
    setup_sd_progress.crc32 = crc;
    setup_sd_progress.loaded = setup_sd_request.bytes;
}
