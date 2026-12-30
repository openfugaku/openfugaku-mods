/* X-Processor Pro SD bootstrap. Hardware bindings are generated from the checked
 * firmware facts. No installed firmware routine is linked into this program.
 * Only RDID and the read window are used before the verified reset handoff.
 */
#include "flash-bindings.generated.h"

typedef unsigned int u32;
#define LOCAL static __attribute__((unused))

#ifdef TRACE_IO
extern u32 reader_read32(u32 address);
extern void reader_write32(u32 address, u32 value);
#define BARRIER() ((void)0)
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
#endif
#define R(a) reader_read32(a)
#define W(a, v) reader_write32(a, v)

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
    if (mode < 3 || mode > 6 || dtr > 1 || delay > 3) return 0;
    W(CTL + 0x2c, 0);
    u32 value = (R(CTL + 0x10) & 0xff004026u) | 0xb9c5fu | (dtr << 20) | (delay << 22);
    value = mode & 1 ? value & ~0x80000000u : value | 0x80000000u;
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
        return header_ok() ? mode : 0;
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
    u32 id = 0;
    if (!rdid(&id)) return 0;
    W(RESULT + 8, id);
    if (id != 0x20 && id != 0xc2) return 0;
    W(RESULT + 4, 2);
    u32 mode = calibrate();
    W(RESULT + 12, mode);
    if (!mode) return 0;
    W(RESULT + 4, 3);
    for (u32 i = 0; i < STAGE2_SIZE; i += 4) W(i, R(WINDOW + STAGE2_OFFSET + i));
    if (!stage2_hash_ok()) return 0;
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
    u32 ready = load_stage2(a, b, c);
    W(CTL + 0x10, (R(CTL + 0x10) & 0x7fffffffu) | (original & 0x80000000u));
    BARRIER();
    return ready;
}
