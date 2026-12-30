/* X-Processor Pro SD boot v2 flash bootstrap. Hardware bindings are generated
 * from the checked firmware facts. No installed firmware routine is linked
 * into this program. Before the verified SHA-256 reset handoff the reader uses
 * RDID (0x9f) and the read window (0xee). On Macronix parts (RDID 0xc2) it first
 * repeats stock stage 2's configuration step (WREN 0x06, RDSR 0x05, WRSR 0x01,
 * RDCR 0x15). A body whose facts declare a volatile configuration (VCR_VALUE) gets
 * its stock stage 2's sequence instead of RDID: WREN 0x06, write 0x61, RDSR 0x05,
 * read 0x65. That register returns to its default at power-off.
 */
#include "flash-bindings.generated.h"
#ifdef XPP_SD_BOOT_V2_SHARED_LOADER
#include "shared_loader.h"
#endif

typedef unsigned int u32;
#define LOCAL static __attribute__((unused))

#ifdef TRACE_IO
extern u32 reader_read32(u32 address);
extern void reader_write32(u32 address, u32 value);
#define BARRIER() ((void)0)
#define LAMP_REPEAT 0
#define instruction_cache_on() 0u
#define instruction_cache_restore(sctlr) ((void)(sctlr))
#else
/* Explicit instructions permit accesses to physical RAM address zero. */
LOCAL u32 reader_read32(u32 address) {
    u32 value;
    __asm__ volatile("ldr %0, [%1]" : "=r"(value) : "r"(address) : "memory");
    return value;
}
LOCAL void reader_write32(u32 address, u32 value) {
    __asm__ volatile("str %1, [%0]" :: "r"(address), "r"(value) : "memory");
}
#define BARRIER() __asm__ volatile("dsb sy" ::: "memory")
#define LAMP_REPEAT 1
/* The ROM hands off with the caches off. Only the digest runs with the
 * instruction cache: the flash polls count iterations, so they keep their speed. */
LOCAL void write_sctlr(u32 sctlr) {
    __asm__ volatile("dsb sy\n"
                     "mcr p15, 0, %0, c1, c0, 0\n"
                     "isb sy\n"
                     "mcr p15, 0, %1, c7, c5, 0\n" /* ICIALLU */
                     "mcr p15, 0, %1, c7, c5, 6\n" /* BPIALL */
                     "dsb sy\n"
                     "isb sy\n" :: "r"(sctlr), "r"(0) : "memory");
}
LOCAL u32 instruction_cache_on(void) {
    u32 sctlr;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    /* Invalidate while the cache is still off, then enable it. */
    write_sctlr(sctlr);
    write_sctlr(sctlr | 1u << 12);
    return sctlr;
}
#define instruction_cache_restore(sctlr) write_sctlr(sctlr)
#endif
#define R(a) reader_read32(a)
#define W(a, v) reader_write32(a, v)

#ifdef LAMP_PORT
#define LAMP_PINS (LAMP_GREEN | LAMP_RED)
/* Each GPIO write carries its pin mask in the high half: level, then direction. */
LOCAL void lamp(u32 on) {
    W(LAMP_PORT, LAMP_PINS << 16 | on);
    W(LAMP_PORT + 4, LAMP_PINS << 16 | LAMP_PINS);
}
LOCAL void lamp_delay(u32 count) {
    for (volatile u32 delay = count; delay; delay--) {}
}
/* Red blinks: 1 to 4 for a volatile_configure step, then 5 calibration, 6 digest,
 * 7 kernel-jump word. Repeats until power-off. */
LOCAL void lamp_failure(void) {
    u32 progress = R(RESULT + 4);
    u32 blinks = progress == 1 ? R(RESULT + 12) : progress + 3;
    do {
        for (u32 i = 0; i < blinks; i++) {
            lamp(LAMP_RED);
            lamp_delay(1000000);
            lamp(0);
            lamp_delay(1000000);
        }
        lamp_delay(4000000);
    } while (LAMP_REPEAT);
}
#else
#define lamp(on) ((void)0)
#define lamp_failure() ((void)0)
#endif

LOCAL void controller_init(void) {
    W(CTL + 0x2c, 1);
    W(CTL + 0x0c, R(CTL + 0x0c) & 0xfffff8ffu);
    W(CTL + 0x08, (R(CTL + 0x08) & 0xfffff0ffu) | 0x700u);
}

LOCAL u32 rdid(u32 *id) {
    W(CTL + 0x10, (R(CTL + 0x10) & 0xff004026u) | 0x38040u);
    W(CTL, 0x9f);
    W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | 0x21u);
    W(CTL + 0x28, (R(CTL + 0x28) & 0xffffffc0u) | 0x36u);
    W(CTL + 0x1c, 1);
    for (u32 i = 0; i < POLLS; i++) {
        u32 status = R(CTL + 0x24);
        if (!(status & 1)) continue;
        if (status & 8) {
            W(CTL + 0x28, R(CTL + 0x28) | 8);
            *id = R(CTL + 0x18);
            W(CTL + 0x28, R(CTL + 0x28) | 1);
            return 1;
        }
        W(CTL + 0x28, R(CTL + 0x28) | 1);
    }
    return 0;
}

/* Read one status/configuration register with the RDID transaction shape. Stock's table
 * entries 0 (RDSR 0x05) and 10 (RDCR 0x15) use the same +0x10/+0x20/+0x28 values as entry 9
 * (RDID 0x9f). Returns 0xffff0000 | opcode on timeout. */
LOCAL u32 read_register(u32 opcode, u32 polls) {
    W(CTL + 0x10, (R(CTL + 0x10) & 0xff004026u) | 0x38040u);
    W(CTL, opcode);
    W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | 0x21u);
    W(CTL + 0x28, (R(CTL + 0x28) & 0xffffffc0u) | 0x36u);
    W(CTL + 0x1c, 1);
    for (u32 i = 0; i < polls; i++) {
        u32 status = R(CTL + 0x24);
        if (!(status & 1)) continue;
        if (status & 8) {
            W(CTL + 0x28, R(CTL + 0x28) | 8);
            u32 value = R(CTL + 0x18);
            W(CTL + 0x28, R(CTL + 0x28) | 1);
            return value & 0xffu;
        }
        W(CTL + 0x28, R(CTL + 0x28) | 1);
    }
    return 0xffff0000u | opcode;
}

/* Stock stage 2 bank 0 Macronix step (X-T20 2.11 stage 2 0xbd6c, command table 0xe2ac):
 * WREN (row 1: 0x06, 0x18040, 0x01) and RDSR until WEL, one WRSR (row 11: 0x01, 0x18042,
 * 0x41, 0x2e) of the current status byte with configuration 0x85 through +0x14, RDSR until
 * WIP clears, then RDCR (row 10) must read 0x85. Stock repeats this on every start; the
 * configuration register is back at its power-up value 0x07 when the loader runs (user
 * camera, lamp diagnostic 2026-11-27), and every read window fails without it. Bounded:
 * a timeout or a different read-back returns 0 without further flash commands. */
#define MACRONIX_WEL_ATTEMPTS 16u
#define MACRONIX_WIP_READS 200000u
#define MACRONIX_POST_WRSR_POLLS (8u * POLLS)

/* Finish the controller's WRSR transfer before starting a status read. The
 * flash's internal write can remain busy after this transfer completes. */
LOCAL u32 finish_config_transfer(void) {
    BARRIER();
    for (u32 i = 0; i < POLLS; i++) {
        if (R(CTL + 0x24) & 1u) {
            W(CTL + 0x28, R(CTL + 0x28) | 1u);
            return 1;
        }
    }
    return 0;
}

LOCAL u32 macronix_configure(void) {
    u32 status = 0;
    for (u32 attempt = 0;; attempt++) {
        if (attempt == MACRONIX_WEL_ATTEMPTS) return 0;
        W(CTL + 0x10, (R(CTL + 0x10) & 0xff00403fu) | 0x18040u);
        W(CTL, 0x06);
        W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | 0x01u);
        W(CTL + 0x1c, 1);
        status = read_register(0x05, POLLS);
        if (status & 0xffff0000u) return 0;
        if (status & 2u) break;
    }
    W(CTL + 0x10, (R(CTL + 0x10) & 0xff004038u) | 0x18042u);
    W(CTL, 0x01);
    W(CTL + 0x14, (status & 0xffu) | 0x8500u);
    W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | 0x41u);
    W(CTL + 0x28, (R(CTL + 0x28) & 0xffffffc0u) | 0x2eu);
    W(CTL + 0x1c, 1);
    if (!finish_config_transfer()) return 0;
    for (u32 i = 0;; i++) {
        if (i == MACRONIX_WIP_READS) return 0;
        status = read_register(0x05, MACRONIX_POST_WRSR_POLLS);
        if (status & 0xffff0000u) return 0;
        if (!(status & 1u)) break;
    }
    return read_register(0x15, POLLS) == 0x85u;
}

#ifdef VCR_VALUE
/* GFX 50R 3.11 stage 2 0xbf04, command table 0xe634 rows 1, 8, 0 and 7. Stock runs it
 * on every start and sends no RDID. Stock issues the write without waiting for WREN, so
 * nothing shows that WREN reports a completion; as on Macronix parts, RDSR until WEL
 * confirms it instead. The write transfer is finished before the next command. Bounded. */
LOCAL void vcr_command(u32 keep, u32 ctl10, u32 opcode) {
    W(CTL + 0x10, (R(CTL + 0x10) & keep) | ctl10);
    W(CTL, opcode);
}

LOCAL u32 vcr_read(u32 opcode, u32 ctl10, u32 ctl20, u32 ctl28, u32 *value) {
    vcr_command(0xff004026u, ctl10, opcode);
    W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | ctl20);
    W(CTL + 0x28, (R(CTL + 0x28) & 0xffffffc0u) | ctl28);
    W(CTL + 0x1c, 1);
    for (u32 i = 0; i < POLLS; i++) {
        u32 status = R(CTL + 0x24);
        if (!(status & 1)) continue;
        if (status & 8) {
            W(CTL + 0x28, R(CTL + 0x28) | 8);
            *value = R(CTL + 0x18);
            W(CTL + 0x28, R(CTL + 0x28) | 1);
            return 1;
        }
        W(CTL + 0x28, R(CTL + 0x28) | 1);
    }
    return 0;
}

/* RESULT + 12 holds the step under way, 1 to 4, until calibration stores its mode there. */
LOCAL u32 volatile_configure(void) {
    u32 value = 0;
    W(RESULT + 12, 1);
    for (u32 attempt = 0; !(value & 2u); attempt++) {
        if (attempt == MACRONIX_WEL_ATTEMPTS) return 0;
        vcr_command(0xff00403fu, VCR_WREN_CTL10, VCR_WREN_CMD);
        W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | VCR_WREN_CTL20);
        W(CTL + 0x1c, 1);
        if (!vcr_read(VCR_STATUS_CMD, VCR_STATUS_CTL10, VCR_STATUS_CTL20, VCR_STATUS_CTL28, &value)) return 0;
    }
    W(RESULT + 12, 2);
    vcr_command(0xff004020u, VCR_WRITE_CTL10, VCR_WRITE_CMD);
    W(CTL + 0x14, VCR_VALUE);
    W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | VCR_WRITE_CTL20);
    W(CTL + 0x28, (R(CTL + 0x28) & 0xffffffc0u) | VCR_WRITE_CTL28);
    W(CTL + 0x1c, 1);
    if (!finish_config_transfer()) return 0;
    W(RESULT + 12, 3);
    value = 1;
    for (u32 i = 0; i < POLLS && (value & 1); i++)
        if (!vcr_read(VCR_STATUS_CMD, VCR_STATUS_CTL10, VCR_STATUS_CTL20, VCR_STATUS_CTL28, &value)) return 0;
    if (value & 1) return 0;
    W(RESULT + 12, 4);
    return vcr_read(VCR_READ_CMD, VCR_READ_CTL10, VCR_READ_CTL20, VCR_READ_CTL28, &value)
        && (value & 0xffu) == VCR_VALUE;
}
#endif

/* The calibration uses only these two divider rows. */
LOCAL u32 divider(u32 channel, u32 divisor) {
    u32 address, shift, maximum;
    if (channel == 0x15) { address = CLOCK + 4; shift = 24; maximum = 4; }
    else if (channel == 0x36) { address = CLOCK; shift = 0; maximum = 7; }
    else return 0;
    if (!divisor || divisor > maximum) return 0;
    W(address, (R(address) & ~(0xfu << shift)) | ((divisor - 1) << shift));
    return 1;
}

LOCAL u32 clock_mode(u32 mode) {
    if (mode != 2 && mode != 3) return 0;
    W(CLOCK + 0x80, R(CLOCK + 0x80) & ~0x04000000u);
    u32 a = R(CLOCK + 0x78), b = R(CLOCK + 0x7c);
    (void)R(CLOCK + 0x80);
    u32 c = R(CLOCK + 0x80);
    W(CLOCK + 0x78, (a & 0x3f) | (0xb4000u << 6));
    W(CLOCK + 0x7c, (b & 0x0fff000fu) | 0x160u);
    W(CLOCK + 0x80, (c & 0xfc000000u) | 0x2eu);
    c = R(CLOCK + 0x80);
    W(CLOCK + 0x80, mode == 2 ? c & ~0x10000000u : c | 0x10000000u);
    for (volatile u32 delay = 240; delay; delay--) {}
    W(CLOCK + 0x80, R(CLOCK + 0x80) | 0x04000000u);
    for (u32 i = 0; i < POLLS; i++) if (R(CLOCK + 0x6c) & 1) return 1;
    return 0;
}

LOCAL u32 window_mode(u32 mode, u32 dtr, u32 delay) {
    if ((mode != 0 && (mode < 3 || mode > 6)) || dtr > 1 || delay > 3) return 0;
    W(CTL + 0x2c, mode == 0 ? 1u : 0u);
    u32 value = (R(CTL + 0x10) & 0xff004026u) | 0xb9c5fu | (dtr << 20) | (delay << 22);
    value = (mode == 0 || (mode & 1)) ? (value & ~0x80000000u) : (value | 0x80000000u);
    W(CTL + 0x10, value);
    W(CTL, 0xee);
    W(CTL + 0x20, (R(CTL + 0x20) & 0xffffff80u) | 0x2bu);
    return 1;
}

LOCAL u32 header_ok(void) {
    if (R(WINDOW) != 0xffffffffu || R(WINDOW + 4) != 0 ||
        R(WINDOW + 8) != 0x55555555u || R(WINDOW + 12) != 0xaaaaaaaau ||
        R(WINDOW + 0x14) != WINDOW + TRAINING_OFFSET) return 0;
    /* Compare the pointer; never dereference a pointer supplied by flash. */
    for (u32 i = 0; i < TRAINING_SIZE; i += 4)
        if (R(WINDOW + TRAINING_OFFSET + i) != 0xf0f0f0f0u) return 0;
    return 1;
}

LOCAL u32 calibrate(void) {
    /* Phase 1: stock modes 3..6, trying fast clock_mode(3) first and falling
     * back to slow clock_mode(2) for the stage-2 copy if fast clock fails. */
    divider(0x36, 7);
    for (u32 mode = 3; mode <= 6; mode++) {
        if (!clock_mode(2)) return 0;
        divider(0x15, 2);
        window_mode(mode, mode >= 5, 3);
        if (!header_ok()) continue;
        window_mode(mode, mode >= 5, 0);
        if (!header_ok()) continue;
        if (!clock_mode(3)) return 0;
        divider(0x36, 1);
        divider(0x15, 2);
        W(CTL + 0x2c, 0);
        if (header_ok()) return mode;
        /* Fast clock failed: stay at slow clock_mode(2) for the stage-2 copy. */
        divider(0x36, 7);
        if (!clock_mode(2)) return 0;
        divider(0x15, 2);
        window_mode(mode, mode >= 5, 0);
        if (header_ok()) return mode | 0x10u;
    }
    /* Phase 2: single-delay acceptance at slow clock in modes 3..6. */
    divider(0x36, 7);
    if (!clock_mode(2)) return 0;
    divider(0x15, 2);
    for (u32 mode = 3; mode <= 6; mode++) {
        for (u32 delay = 0; delay <= 3; delay++) {
            window_mode(mode, mode >= 5, delay);
            if (header_ok()) return mode | 0x20u | (delay << 8);
        }
    }
    /* Phase 3: stock Mode 0 fallback (clock_mode(2), divider 0x15/3, CTL+0x2c=1). */
    divider(0x36, 7);
    if (!clock_mode(2)) return 0;
    divider(0x15, 3);
    for (u32 delay = 0; delay <= 3; delay++) {
        window_mode(0, 0, delay);
        if (header_ok()) return 0x40u | (delay << 8);
    }
    return 0;
}

LOCAL u32 rotate(u32 x, u32 n) { return (x >> n) | (x << (32 - n)); }
LOCAL void sha_block(u32 h[8], u32 w[64]) {
    /* SHA-256 constants, not bytes taken from camera firmware. */
    static const u32 k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    for (u32 i = 16; i < 64; i++) {
        u32 x = w[i-15], y = w[i-2];
        w[i] = w[i-16] + (rotate(x,7)^rotate(x,18)^(x>>3)) + w[i-7] + (rotate(y,17)^rotate(y,19)^(y>>10));
    }
    u32 a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], j=h[7];
    for (u32 i = 0; i < 64; i++) {
        u32 t = j + (rotate(e,6)^rotate(e,11)^rotate(e,25)) + ((e&f)^(~e&g)) + k[i] + w[i];
        u32 s = (rotate(a,2)^rotate(a,13)^rotate(a,22)) + ((a&b)^(a&c)^(b&c));
        j=g; g=f; f=e; e=d+t; d=c; c=b; b=a; a=t+s;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=j;
}

#ifndef XPP_SD_BOOT_V2_SHARED_LOADER
LOCAL u32 stage2_hash_ok(void) {
    u32 h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    static const u32 expected[8] = EXPECTED_HASH_WORDS;
    u32 w[64];
    for (u32 at = 0; at < STAGE2_SIZE; at += 64) {
        for (u32 i = 0; i < 16; i++) w[i] = __builtin_bswap32(R(at + 4*i));
        sha_block(h, w);
    }
    for (u32 i = 0; i < 16; i++) w[i] = 0;
    w[0] = 0x80000000u; w[15] = STAGE2_SIZE * 8;
    sha_block(h, w);
    u32 different = 0;
    for (u32 i = 0; i < 8; i++) { W(RESULT + 0x10 + 4*i, h[i]); different |= h[i] ^ expected[i]; }
    return different == 0;
}

u32 load_stage2(u32 a, u32 b, u32 c) {
    (void)a; (void)b; (void)c;
    W(RESULT, 0x31524653); /* SFR1, progress, ID, mode, SHA-256 words. */
    W(RESULT + 4, 1);
    controller_init();
#ifdef VCR_VALUE
    if (!volatile_configure()) return 0;
    W(RESULT + 8, VCR_VALUE); /* No ID is read on this body. */
#else
    u32 id = 0;
    if (!rdid(&id)) return 0;
    W(RESULT + 8, id);
    if (id == 0 || id == 0xff || id == 0xffffffffu) return 0;
    if ((id & 0xffu) == 0xc2u && !macronix_configure()) return 0;
#endif
    W(RESULT + 4, 2);
    u32 mode = calibrate();
    W(RESULT + 12, mode);
    if (!mode) return 0;
    W(RESULT + 4, 3);
    for (u32 i = 0; i < STAGE2_SIZE; i += 4) W(i, R(WINDOW + STAGE2_OFFSET + i));
    u32 sctlr = instruction_cache_on();
    u32 hash_ok = stage2_hash_ok();
    instruction_cache_restore(sctlr);
    if (!hash_ok) return 0;
    W(RESULT + 4, 4);
    if (R(KERNEL_JUMP) != KERNEL_WORD) return 0;
    W(KERNEL_JUMP, STAGE2_BRANCH);
    for (u32 i = STAGE2_SIZE; i < HOOKS; i += 4) W(i, 0);
    W(RESULT + 4, 5);
    return 1;
}

u32 bank2_reader_entry(u32 a, u32 b, u32 c) {
    u32 original = R(CTL + 0x10);
    W(GPIO0_ADDRESS, GPIO0_VALUE);
    W(GPIO1_ADDRESS, GPIO1_VALUE);
    W(GPIO2_ADDRESS, GPIO2_VALUE);
    W(GPIO3_ADDRESS, GPIO3_VALUE);
    W(GPIO4_ADDRESS, GPIO4_VALUE);
    W(GPIO5_ADDRESS, GPIO5_VALUE);
    W(GPIO6_ADDRESS, GPIO6_VALUE);
    BARRIER();
    lamp(LAMP_PINS); /* Orange. */
    u32 ready = load_stage2(a, b, c);
    W(CTL + 0x10, (R(CTL + 0x10) & 0x7fffffffu) | (original & 0x80000000u));
    BARRIER();
    if (!ready) lamp_failure();
    lamp(LAMP_GREEN); /* The loader is done; stock stage 2 runs next. */
    return ready;
}
#else
struct v2_flash_saved {
    u32 clock[5];
    u32 ctl[8];
    u32 gpio[7];
};

static void save_hardware(struct v2_flash_saved *saved)
{
    saved->clock[0] = R(CLOCK);
    saved->clock[1] = R(CLOCK + 4);
    saved->clock[2] = R(CLOCK + 0x78);
    saved->clock[3] = R(CLOCK + 0x7c);
    saved->clock[4] = R(CLOCK + 0x80);
    saved->ctl[0] = R(CTL);
    saved->ctl[1] = R(CTL + 0x08);
    saved->ctl[2] = R(CTL + 0x0c);
    saved->ctl[3] = R(CTL + 0x10);
    saved->ctl[4] = R(CTL + 0x14);
    saved->ctl[5] = R(CTL + 0x20);
    saved->ctl[6] = R(CTL + 0x28);
    saved->ctl[7] = R(CTL + 0x2c);
    saved->gpio[0] = R(GPIO0_ADDRESS);
    saved->gpio[1] = R(GPIO1_ADDRESS);
    saved->gpio[2] = R(GPIO2_ADDRESS);
    saved->gpio[3] = R(GPIO3_ADDRESS);
    saved->gpio[4] = R(GPIO4_ADDRESS);
    saved->gpio[5] = R(GPIO5_ADDRESS);
    saved->gpio[6] = R(GPIO6_ADDRESS);
}

static void restore_hardware(const struct v2_flash_saved *saved)
{
    W(CLOCK, saved->clock[0]);
    W(CLOCK + 4, saved->clock[1]);
    W(CLOCK + 0x78, saved->clock[2]);
    W(CLOCK + 0x7c, saved->clock[3]);
    W(CLOCK + 0x80, saved->clock[4]);
    W(GPIO0_ADDRESS, saved->gpio[0]);
    W(GPIO1_ADDRESS, saved->gpio[1]);
    W(GPIO2_ADDRESS, saved->gpio[2]);
    W(GPIO3_ADDRESS, saved->gpio[3]);
    W(GPIO4_ADDRESS, saved->gpio[4]);
    W(GPIO5_ADDRESS, saved->gpio[5]);
    W(GPIO6_ADDRESS, saved->gpio[6]);
    W(CTL, saved->ctl[0]);
    W(CTL + 0x08, saved->ctl[1]);
    W(CTL + 0x0c, saved->ctl[2]);
    W(CTL + 0x10, saved->ctl[3]);
    W(CTL + 0x14, saved->ctl[4]);
    W(CTL + 0x20, saved->ctl[5]);
    W(CTL + 0x28, saved->ctl[6]);
    W(CTL + 0x2c, saved->ctl[7]);
    BARRIER();
}

static void write_flash_gpios(u32 gpio0, u32 gpio5)
{
    W(GPIO0_ADDRESS, gpio0);
    W(GPIO1_ADDRESS, GPIO1_VALUE);
    W(GPIO2_ADDRESS, GPIO2_VALUE);
    W(GPIO3_ADDRESS, GPIO3_VALUE);
    W(GPIO4_ADDRESS, GPIO4_VALUE);
    W(GPIO5_ADDRESS, gpio5);
    W(GPIO6_ADDRESS, GPIO6_VALUE);
    BARRIER();
}

static void sha_start(u32 h[8])
{
    h[0] = 0x6a09e667u; h[1] = 0xbb67ae85u; h[2] = 0x3c6ef372u; h[3] = 0xa54ff53au;
    h[4] = 0x510e527fu; h[5] = 0x9b05688cu; h[6] = 0x1f83d9abu; h[7] = 0x5be0cd19u;
}

static void sha_finish(u32 h[8], u32 size)
{
    u32 w[64];
    for (u32 i = 0; i < 16; ++i) w[i] = 0;
    w[0] = 0x80000000u;
    w[15] = size * 8;
    sha_block(h, w);
}

static void sha_window(u32 h[8], u32 offset, u32 size)
{
    u32 w[64];
    sha_start(h);
    for (u32 at = 0; at < size; at += 64) {
        for (u32 i = 0; i < 16; ++i)
            w[i] = __builtin_bswap32(R(WINDOW + offset + at + 4*i));
        sha_block(h, w);
    }
    sha_finish(h, size);
}

static u32 big_word(const uint8_t *bytes)
{
    return ((u32)bytes[0] << 24) | ((u32)bytes[1] << 16) |
           ((u32)bytes[2] << 8) | bytes[3];
}

static int digest_matches(const u32 digest[8], const uint8_t expected[32])
{
    for (u32 i = 0; i < 8; ++i)
        if (digest[i] != big_word(expected + 4*i))
            return 0;
    return 1;
}

static u32 branch_word(u32 source, u32 target, u32 link)
{
    int32_t delta;
    if ((source | target) & 3u)
        return 0;
    delta = (int32_t)(target - source - 8u);
    if ((delta & 3) || delta < -(1 << 25) || delta >= (1 << 25))
        return 0;
    return (link ? 0xeb000000u : 0xea000000u) | (((u32)delta >> 2) & 0xffffffu);
}

static u32 flash_prepare(void)
{
    u32 id = 0, mode;
    W(RESULT, 0x31524653u);
    W(RESULT + 4, 1);
    controller_init();
    if (!rdid(&id)) return 0;
    W(RESULT + 8, id);
    if (id == 0 || id == 0xff || id == 0xffffffffu) return 0;
    if ((id & 0xffu) == 0xc2u && !macronix_configure()) return 0;
    W(RESULT + 4, 2);
    mode = calibrate();
    W(RESULT + 12, mode);
    return mode ? 1u : 0u;
}

static u32 stage2_hash_ok_shared(u32 size, const u32 expected[8])
{
    u32 h[8], w[64];
    u32 different = 0;
    sha_start(h);
    for (u32 at = 0; at < size; at += 64) {
        for (u32 i = 0; i < 16; ++i)
            w[i] = __builtin_bswap32(R(at + 4*i));
        sha_block(h, w);
    }
    sha_finish(h, size);
    for (u32 i = 0; i < 8; ++i) {
        W(RESULT + 0x10 + 4*i, h[i]);
        different |= h[i] ^ expected[i];
    }
    return different == 0;
}

__attribute__((noinline)) static void record_hash_words(u32 out[8], const uint8_t digest[32])
{
    for (u32 i = 0; i < 8; ++i)
        out[i] = big_word(digest + 4*i);
}

static void zero_gap(u32 size, u32 hooks)
{
    for (u32 at = size; at < hooks; at += 4)
        W(at, 0);
}

const struct v2_body_record *xpp_shared_identify(const struct v2_body_record *records, u32 count)
{
    struct v2_flash_saved saved;
    const struct v2_body_record *selected = 0;
    u32 digest[8];
    save_hardware(&saved);
    for (u32 index = 0; index < count && !selected; ++index) {
        const struct v2_body_record *pair = &records[index];
        int duplicate = 0;
        for (u32 previous = 0; previous < index; ++previous)
            if (records[previous].gpio0_value == pair->gpio0_value &&
                records[previous].gpio5_value == pair->gpio5_value)
                duplicate = 1;
        if (duplicate) continue;
        restore_hardware(&saved);
        write_flash_gpios(pair->gpio0_value, pair->gpio5_value);
        if (!flash_prepare()) continue;
        sha_window(digest, V2_TABLE_FLASH_OFFSET, V2_TABLE_SIZE);
        for (u32 i = 0; i < count; ++i) {
            const struct v2_body_record *record = &records[i];
            if (!v2_record_valid(record) ||
                record->gpio0_value != pair->gpio0_value ||
                record->gpio5_value != pair->gpio5_value ||
                !digest_matches(digest, record->section_table_sha256))
                continue;
            if (selected) {
                selected = 0;
                break;
            }
            selected = record;
        }
        if (!selected)
            restore_hardware(&saved);
    }
    restore_hardware(&saved);
    return selected;
}

static u32 load_stage2_selected(const struct v2_body_record *record,
                                const struct v2_shared_state *state)
{
    u32 expected[8];
    u32 size = state->stage2_size;
    u32 hooks = state->hook_payload;
    u32 branch;
    record_hash_words(expected, record->stage2_sha256);
    if (!flash_prepare()) return 0;
    W(RESULT + 4, 3);
    for (u32 i = 0; i < size; i += 4)
        W(i, R(WINDOW + STAGE2_OFFSET + i));
    if (!stage2_hash_ok_shared(size, expected)) return 0;
    W(RESULT + 4, 4);
    if (hooks < size || (hooks & 3u) || hooks > V2_RESIDENT)
        return 0;
    if (R(KERNEL_JUMP) != KERNEL_WORD) {
        zero_gap(size, hooks);
        W(RESULT + 4, 5);
        return 1;
    }
    branch = branch_word(KERNEL_JUMP, hooks, 0);
    if (!branch) return 0;
    W(KERNEL_JUMP, branch);
    zero_gap(size, hooks);
    W(RESULT + 4, 5);
    return 1;
}

static u32 load_stock_without_hooks(void)
{
    struct v2_flash_saved saved;
    u32 digest[8];
    save_hardware(&saved);
    for (u32 index = 0; index < v2_catalog_count; ++index) {
        const struct v2_body_record *record = &v2_catalog[index];
        if (!record->stage2_size || (record->stage2_size & 63u) ||
            record->hook_payload <= record->stage2_size ||
            (record->hook_payload & 3u) || record->hook_payload > V2_RESIDENT)
            continue;
        restore_hardware(&saved);
        write_flash_gpios(record->gpio0_value, record->gpio5_value);
        if (!flash_prepare()) continue;
        sha_window(digest, STAGE2_OFFSET, record->stage2_size);
        if (!digest_matches(digest, record->stage2_sha256)) continue;
        W(RESULT + 4, 3);
        for (u32 i = 0; i < record->stage2_size; i += 4)
            W(i, R(WINDOW + STAGE2_OFFSET + i));
        for (u32 i = 0; i < 8; ++i)
            W(RESULT + 0x10 + 4*i, digest[i]);
        W(RESULT + 4, 4);
        zero_gap(record->stage2_size, record->hook_payload);
        W(RESULT + 4, 5);
        return 1;
    }
    restore_hardware(&saved);
    return 0;
}

u32 bank2_reader_entry(u32 a, u32 b, u32 c)
{
    u32 original = R(CTL + 0x10);
    const struct v2_shared_state *state = (const struct v2_shared_state *)(uintptr_t)V2_STATE;
    const struct v2_body_record *record =
        (const struct v2_body_record *)(uintptr_t)state->record;
    u32 ready;
    (void)a; (void)b; (void)c;
    if (record) {
        write_flash_gpios(state->gpio0_value, state->gpio5_value);
        ready = load_stage2_selected(record, state);
    } else {
        ready = load_stock_without_hooks();
    }
    W(CTL + 0x10, (R(CTL + 0x10) & 0x7fffffffu) | (original & 0x80000000u));
    BARRIER();
    return ready;
}
#endif
