/* merge3.c: Clarity without its first full-frame resize pass (stage 0x1B), with the same picture and the same margin as stock.
 * Freestanding ARMv7-A, no libc.  RAM only; every loop runs over a picture size that was checked first (at most 6656 x 4608).  Lies in the card's low-RAM image; five words of stock code lead here.
 *
 * m3_lens    stage 0x7B, first pass (resize mode 0x0D), parameters ready: this pass now corrects the lens as well, so the camera's own rule 0x01254B6C makes the strip values again for the size really written.  Notes where the picture lies.
 * m3_border  between the two passes, in front of the stock call there (0x021ABB88): the lens pass leaves a dark margin.  The picture's outermost pixels are repeated into a narrow border: all that the second pass reads outside the picture.
 * m3_window  second pass (mode 0x0E), parameters ready: it reads the picture and that border only.  Beyond the last pixel it reads, the engine repeats it, as in stock; so every sample is stock's, whatever the engine's filter.
 * m3_wait    in front of the wait for a resize pass: while our second pass runs (told by the address it reads), the rest of the margin gets the edge pixels too.  Then A is stock's in all 6656 x 4608 pixels for everybody who reads it later (CLMP in stage 0x83 reads all of it).
 * Cache: the engine writes past the cache, so lines are invalidated before they are read here.  What is written here goes to memory with stock's own clean of all four cores (0x01280BE8), which 0x01254AA8 runs in front of
 * every resize, blend and DSP start of this chain. */
typedef unsigned int u32;
typedef int i32;
#define PB 0x03292570u                  /* parameter block of 0x021AD16C */
#define W(o) (*(volatile u32 *)(PB + (o)))
#define RULE ((u32(*)(const u32 *, const u32 *, u32 *))0x01254B6Cu)
#define DUMP ((void (*)(u32, u32, u32 *, u32, u32))0x021ABB88u)
#define FLG_WAIT ((i32(*)(u32, u32 *, u32))0x0127DFD8u)
#define T_BEGIN ((void (*)(u32))0x0222443Cu)          /* the firmware's own trace; 0x021ABB88 uses this id, which is silent in a normal camera */
#define T_END ((void (*)(u32))0x0222444Cu)
#define T_ID 0x06010700u
#define AW 6656u
#define AH 4608u
#define AP 0x3400u
#define ASIZE (AP * AH)
#define LINE 64u
#define L1 ((const volatile u32 *)0x0011C000)           /* the kernel's page table, only read: one word for each MB.  The firmware maps a memory chip's 1 GB for the ARM when it switches the chip on (0x011C1B38), and takes it away before it switches it off */
#define L1_NOCACHE 0x56C12u                             /* the three words that picture memory has when photos are made, 16 MB blocks, all may read and write: not cached (playback, RAW conversion), */
#define L1_CACHED 0x56C16u                              /* cached (photos), */
#define L1_MOVIE 0x56C06u                               /* cached, without "no code runs from here" (photos once the camera was in movie mode).  For reading, writing and cache work the same as the one before.  Any other word: no */
#ifndef EDGE                            /* the last column of the picture that the engine shows in the margin: its width - 1 (register 0xFFF7E014).  Emulator: it takes 0xFFF7E00C, which is that rounded up to 8 pixels */
#define EDGE(w) (w)
#endif

/* what happened since the boot; read over USB (address: endstate.patch.json, merge3) */
struct {
    u32 magic;                          /* 'MRG3' */
    u32 passes, lens, borders, windows, rests;      /* first passes; of those with a lens to correct; borders made; windows set; margins finished */
    u32 odd;                            /* something was not as known: nothing touched, the picture is then as with `merge` (dark margin).  Last reason in why */
    u32 why;
    u32 x0, y0, w, h;                   /* the picture in A */
    u32 a;                              /* A's address */
} m3 = {0x3347524Du, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static u32 geo_ok, fill, ready;         /* this shot: geometry known; the lens was corrected here; the second pass may take the window */
static volatile u32 todo;               /* the rest of A's margin is still to do, while the pass that reads from this address runs */

static u32 odd(u32 why) { m3.odd++; m3.why = why; return 0; }
static void dsb(void) { __asm__ volatile("dsb" ::: "memory"); }
static void inval(u32 a, u32 n) {       /* whole lines, memory -> cache next time */
    u32 e = a + n;
    for (a &= ~(LINE - 1); a < e; a += LINE) __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" ::"r"(a) : "memory");
}
static u32 mapped(u32 a) {              /* may the ARM read and write all of A?  (at most 60 words) */
    u32 i, e = (a + ASIZE - 1) >> 20;
    for (i = a >> 20; i <= e; i++) { u32 w = L1[i] ^ i >> 4 << 24; if (w != L1_NOCACHE && w != L1_CACHED && w != L1_MOVIE) return 0; }
    return 1;
}
static void set4(u32 *p, u32 v, u32 n) { while (n--) *p++ = v; }                                    /* n pixel pairs */
static void fill8(u32 p, u32 v, u32 n) {                                                            /* n bytes of one pixel pair, a multiple of 4 */
    if (n >= 32) __asm__ volatile("mov r4, %2\n mov r5, %2\n mov r6, %2\n mov r7, %2\n mov r8, %2\n mov r9, %2\n mov r10, %2\n mov ip, %2\n 1: stmia %0!, {r4-r10, ip}\n sub %1, %1, #32\n cmp %1, #32\n bhs 1b"
        : "+r"(p), "+r"(n) : "r"(v) : "r4", "r5", "r6", "r7", "r8", "r9", "r10", "ip", "cc", "memory");
    for (; n; n -= 4, p += 4) *(volatile u32 *)p = v;
}
static void copy(u32 d, u32 s, u32 n) {                                                             /* n bytes, a multiple of 16 */
    for (; n >= 32; n -= 32) __asm__ volatile("ldmia %0!, {r4-r10, ip}\n stmia %1!, {r4-r10, ip}" : "+r"(s), "+r"(d)::"r4", "r5", "r6", "r7", "r8", "r9", "r10", "ip", "memory");
    for (; n; n -= 4, s += 4, d += 4) *(u32 *)d = *(u32 *)s;
}

__attribute__((used, noinline)) void m3_lens(u32 *pb, const u32 *entry) {
    u32 g[11], w = W(0x108) + 1, h = W(0x10C) + 1, i;
    (void)pb;
    for (i = 0; i < 11; i++) *(volatile u32 *)&g[i] = 0;                                             /* (volatile: no call of memset) */
    m3.passes++;
    ready = todo = 0;
    fill = W(0x134) != 0;
    if (fill) m3.lens++;
    g[4] = g[6] = entry[1]; g[5] = g[7] = entry[2];
    RULE(g, (const u32 *)W(0x134), (u32 *)(PB + 0xA8));                                              /* no lens: makes the block that is already there */
    geo_ok = entry[1] == AW && entry[2] == AH && W(0x110) == AW - 1 && W(0x114) == AH - 1 && W(0x124) == AP && !W(0xA8) && !W(0xAC) && W(0xB0) == 0x1000 && W(0xB4) == 0x1000
        && !(w & 1) && !(h & 1) && w >= 1024 && w <= AW - 32 && h >= 1024 && h <= AH - 32 && W(0x118) == 4 * (w - 1) && W(0x11C) == 4 * (h - 1) && !((AW - w) & 3) && !((AH - h) & 7);
    if (!geo_ok) { odd(1); return; }
    m3.w = w; m3.h = h; m3.x0 = (AW - w) / 2; m3.y0 = (AH - h) / 2;
}

#define WX ((m3.x0 & ~7u) - 8u)         /* first column / row the second pass reads: at least one whole block of 4 x 4 margin pixels outside the picture, and a source address on 16 bytes */
#define WY ((m3.y0 & ~3u) - 4u)

__attribute__((used, noinline)) void m3_border(u32 ctx, u32 id, u32 *rec, u32 p4, u32 p5) {
    u32 a = rec[1], x0 = m3.x0, x1 = x0 + EDGE(m3.w), y0 = m3.y0, y1 = y0 + m3.h, wx = WX, wy = WY, y, n = (AW - 2 * wx) * 2, l = (x0 - wx) / 2, r = (AW - wx - x1) / 2;
    if (geo_ok && ((rec[0] & 0xFF) != a >> 30 || rec[3] != AP || a & 63 || a < 0x08000000u || a > 0xF0000000u - ASIZE || !mapped(a))) geo_ok = odd(2);      /* shots: bank 0, 0x2023A000; RAW conversions: bank 1, 0x73FC2000 */
    if (geo_ok) {
        m3.a = a;
        ready = 1;
        if (fill) {
            u32 left = a + x0 * 2, right = a + (x1 - 2) * 2;
            T_BEGIN(T_ID);
            dsb();
            inval(a + y0 * AP + wx * 2, n);
            inval(a + (y1 - 1) * AP + wx * 2, n);
            for (y = y0; y < y1; y++) {
                u32 *p = (u32 *)(left + y * AP), *q = (u32 *)(right + y * AP), k, v;
                if (!((y - y0) & 31)) {                                                             /* the edge lines of the next 32 rows: fresh from memory */
                    for (k = y; k < y + 32 && k < y1; k++) { inval(left + k * AP, 4); inval(right + k * AP, 4); }
                    dsb();
                }
                if (y + 4 < y1) __asm__ volatile("pld [%0]\n pld [%1]" ::"r"(left + (y + 4) * AP), "r"(right + (y + 4) * AP));
                v = *p;                 /* Y0 Y1 Cb Cr */
                set4(p - l, (v & 0xFFFF0000u) | (v & 0xFF) * 0x101u, l);
                v = *q;
                set4(q + 1, (v & 0xFFFF0000u) | (v >> 8 & 0xFF) * 0x101u, r);
            }
            for (y = wy; y < y0; y++) copy(a + y * AP + wx * 2, a + y0 * AP + wx * 2, n);
            for (y = y1; y < AH - wy; y++) copy(a + y * AP + wx * 2, a + (y1 - 1) * AP + wx * 2, n);
            dsb();
            m3.borders++;
            T_END(T_ID);
        }
    }
    DUMP(ctx, id, rec, p4, p5);
}

__attribute__((used, noinline)) void m3_window(u32 *pb, u32 mode, u32 *src) {
    u32 wx = WX, wy = WY;
    (void)pb;
    if (mode != 0x0E || !ready) return;
    ready = 0;
    if (src[1] != m3.a || src[3] != AP || W(0xF8) != AW - 1 || W(0xFC) != AH - 1 || W(0x108) != AW / 4 - 1 || W(0x10C) != AH / 4 - 1 || W(0x118) != 4 * (AW / 4 - 1) || W(0x11C) != 4 * (AH / 4 - 1) || W(0xA8) != 2 || W(0xAC) != 2 || W(0x134)) { odd(3); return; }
    W(0xF8) = AW - 2 * wx - 1;          /* last source pixel, line */
    W(0xFC) = AH - 2 * wy - 1;
    W(0x108) = (AW - 2 * wx) / 4 - 1;   /* the same in blocks of 4 x 4 */
    W(0x10C) = (AH - 2 * wy) / 4 - 1;
    W(0x118) = 4 * (AW / 4 - 1) - 2 * wx;                                                            /* centre, in eighths of a block, counted from the new corner */
    W(0x11C) = 4 * (AH / 4 - 1) - 2 * wy;
    src[1] = m3.a + wy * AP + wx * 2;
    m3.windows++;
    todo = fill ? src[1] : 0;
}

static void rest(void) {                /* the margin outside the window */
    u32 a = m3.a, wx = WX, wy = WY, y;
    T_BEGIN(T_ID);
    for (y = wy; y < AH - wy; y++) {
        u32 p = a + y * AP;
        if (y + 4 < AH - wy) __asm__ volatile("pld [%0]\n pld [%1]" ::"r"(p + 4 * AP + wx * 2), "r"(p + 4 * AP + (AW - wx) * 2 - 4));
        fill8(p, *(u32 *)(p + wx * 2), wx * 2);
        fill8(p + (AW - wx) * 2, *(u32 *)(p + (AW - wx) * 2 - 4), wx * 2);
    }
    for (y = 0; y < wy; y++) copy(a + y * AP, a + wy * AP, AP);
    for (y = AH - wy; y < AH; y++) copy(a + y * AP, a + (AH - wy - 1) * AP, AP);
    dsb();
    m3.rests++;
    T_END(T_ID);
}

__attribute__((used, noinline)) i32 m3_wait(u32 mask, u32 *out, u32 limit, const u32 *src) {
    if (todo && src[1] == todo) {
        todo = 0;
        rest();
    }
    return FLG_WAIT(mask, out, limit);
}

/* the wait inside 0x021C815C: r6 = source record of the pass that was started (the engine is locked from before the start until behind the wait, 0x01254890 / 0x01254920) */
__attribute__((naked, used)) void m3_at_wait(void) {
    __asm__ volatile("mov r3, r6\n b m3_wait");
}
/* the two places inside 0x021AD16C: r0-r3, ip and lr are free there, r3 = parameter block, r4 = table entry, r6 = resize mode, fp - 0x50 = the pass's own copy of the source record */
__attribute__((naked, used)) void m3_at_lens(void) {
    __asm__ volatile("mov r0, r3\n mov r1, r4\n bl m3_lens\n movw ip, #0xD3A8\n movt ip, #0x021A\n bx ip");
}
__attribute__((naked, used)) void m3_at_window(void) {
    __asm__ volatile("str r2, [r3, #0x114]\n mov r0, r3\n mov r1, r6\n sub r2, fp, #0x50\n bl m3_window\n movw ip, #0xD3A8\n movt ip, #0x021A\n bx ip");
}
