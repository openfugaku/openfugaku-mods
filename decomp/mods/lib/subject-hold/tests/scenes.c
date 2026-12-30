/* Subject hold against made-up and recorded scenes. The camera is a small stand-in: a frame of squares with a distance each, and stock taking the square it is given.
 * usage: scenes, or scenes bench|bench-close|bench-no-gyro SEED for the simulated scenes of bench.h, in which the right subject is known */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../subject_hold.c"

static struct FM_SubjectHold hold; static struct FM_SubjectHoldFrame F;
static u32 ready[3], fake_io[8]; static u16 focal; static int zone_on = 1; /* the stabilizer: running if all are set and [7] is 2; its rates [0], [1], 0x8000 = still */
static u8 strong_by[117]; static s16 sampled[117], reading[117][8][6];     /* a square's 48 samples: how many agree, on what; by strip */
static u32 looks; static int last_got, last_steer;
static u32 test_pitch = 1000u | 1000u << 16;
/* Squares drawn together: 727 of 1300 and 784 of 1625 thousandths of a half cell. */
#define PITCH_X 1300u
#define PITCH_Y 1625u
static int test_reach; static u32 test_place; static const double test_close[2] = {727. / PITCH_X, 784. / PITCH_Y};
static int lock;
#ifndef PART
#define PART 7 /* c-tests.json runs the parts side by side: each one on its own stays within the time a check has */
#endif
static int bad, checks;
#define CK(c, ...) do { checks++; if (!(c)) { if (bad++ < 20) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } } while (0)
#define PAN CK
static u32 clk = 1000, seqn;
static u32 seed = 12345;
static u32 rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 16; }
static int n = 81, nc = 9, step4 = 4; static s16 depth[118]; static u8 good[118];
/* One record; what stock makes of it. */
static int frame(int area, int lens, int dt)
{
    struct FM_SubjectHoldChoice c; const u32 had_looks = hold.k.looks; clk += (u32)dt; memset(&F, 0, sizeof F);
    F.active = (u32)zone_on; F.fits = 1; F.mode = (u32)lock; F.time = clk; F.count = (u32)n; F.cols = (u32)nc; F.rows = (u32)(n / nc); F.stock = (u32)area; F.focal = focal; F.seq = (u16)seqn++; F.lens = (s16)lens; F.scale = step4;
    F.place = test_reach ? test_place : 0u; F.reach = test_reach ? (u32)(test_reach & 15) | (u32)(test_reach >> 4 & 15) << 8 | 1u << 16 : 0u;
    F.pitch[0] = test_pitch; F.pitch[1] = (u32)((test_pitch & 0xffffu) * test_close[0]) | (u32)((test_pitch >> 16) * test_close[1]) << 16;
    F.turn_known = ready[0] && ready[1] && ready[2] && (fake_io[7] & 0xffu) == 2u; for (int a = 0; a < 2; a++) F.turn[a] = (s32)(fake_io[a] & 0xffffu) - 0x8000;
    for (int a = 0; a < 118; a++) { F.order[a] = (u8)a; F.usable[a] = a < n && good[a]; F.distance[a] = a < n ? depth[a] : 0; } F.distance[117] = depth[0];
    memcpy(F.strength, strong_by, sizeof strong_by); memcpy(F.sampled, sampled, sizeof sampled);
    for (int a = 0; a < 117; a++) for (int p = 0; p < 8; p++) for (int i = 0; i < 6; i++) if (reading[a][p][i] != LOST) F.part[a][p][F.part_count[a][p]++] = reading[a][p][i];
    const int held = FM_SubjectHold_choose(&hold, &F, &c); const u32 sq = held ? c.square : (u32)area, at = sq < (u32)n ? sq : 117u;
    last_got = held && c.carries ? c.distance : F.distance[at]; last_steer = FM_SubjectHold_learn(&hold, &F, last_got, at == 117u || good[at]);
    if (held) { looks += hold.k.looks && (!had_looks || hold.now.fresh); test_place = FM_SubjectHold_place(&hold); } else test_place = 0;
    return last_got;
}
static void press(void) { seqn = 0; clk += 1500; }
static int act(void) { return (int)hold.now.act; }
struct lit { u32 at[2]; u8 count, pad[3]; u32 sq[][2]; };
static void scene(int subj, int from, int to, int bg, int noise) { for (int i = 0; i < 118; i++) { good[i] = 1; depth[i] = (s16)((i >= from && i < to ? subj : bg) + (int)(rnd() % (2 * noise + 1)) - noise); } }

/* the subject alone, until it is chosen */
static void warm(int subj, int from, int to) { for (int i = 0; i < 6; i++) { scene(subj, from, to, 0, 1); for (int q = 0; q < 118; q++) good[q] = q >= from && q < to; frame(from, subj, 85); } }
#include "bench.h"
static int turns_at;
/* the squares to light, from the 3 x 3 around the square stock was given */
static void light(struct lit *o)
{
    o->count = 0; o->at[0] = (u32)(turns_at % nc); o->at[1] = (u32)(turns_at / nc);
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { const int a = (int)o->at[0] + x, b = (int)o->at[1] + y; if (a >= 0 && b >= 0 && a < nc && b < n / nc) { o->sq[o->count][0] = (u32)a; o->sq[o->count++][1] = (u32)b; } }
    u32 sq[FM_SUBJECT_HOLD_LIT][2]; const u32 m = FM_SubjectHold_lit(&hold, (u32)lock, o->at, sq);
    if (m) { memcpy(o->sq, sq, m * sizeof sq[0]); o->count = (u8)m; o->at[0] = sq[0][0]; o->at[1] = sq[0][1]; }
}
/* A thin branch (2600) in the middle column before a building (2260) that is sharp all around; what a square measures depends on where the lens is, as in the
 * v44 log: from the building the branch is blank squares and up to `stray` readings that fall short; from the branch the building is blurred. tree = 0: a plain dark strip, blank from everywhere. */
static int branch_lens;
static int branch(int records, int tree, int stray, int pause, int placed)
{
    seqn = 0; clk += pause; int got = 0; test_place = placed ? (0x100u | 0x88u) : 0; const u32 l0 = looks;
    for (int i = 0; i < records; i++) {
        const int near = tree && abs(branch_lens - 2600) < 60;
        for (int a = 0; a < n; a++) { const int x = a % nc, y = a / nc, on = x == 5 && y >= 1 && y <= 7; good[a] = 1; depth[a] = (s16)(2256 + (int)(rnd() % 9)); if (near && !on) good[a] = rnd() % 10 < 7, depth[a] = (s16)(2200 + (int)(rnd() % 140));
            if (on) { good[a] = (u8)near; depth[a] = (s16)(2597 + (int)(rnd() % 7)); } if (test_place && x >= 3 && x <= 7) good[a] = 1, depth[a] = 2258; }
        if (!near && tree && !test_place) for (int k2 = 0; k2 < stray; k2++) { const int a = (int)(3 + rnd() % 4) * nc + 5; good[a] = 1; depth[a] = (s16)(2400 + (int)(rnd() % 80)); }
        got = frame(n / 2, branch_lens, 90); branch_lens = got; if (placed && i == 0) test_place = 0;
    }
    (void)l0; return got;
}
int main(int c, char **v)
{
    memset(sampled, 0, sizeof sampled); for (int a = 0; a < 117; a++) for (int p = 0; p < 48; p++) reading[a][p / 6][p % 6] = LOST;
    if (c == 3 && !strcmp(v[1], "bench")) return bench((u32)atoi(v[2]));
    if (c == 3 && !strcmp(v[1], "bench-close")) return bench_close = 1, bench((u32)atoi(v[2]));
    if (c == 3 && !strcmp(v[1], "bench-no-gyro")) return bench_gyro = 0, bench((u32)atoi(v[2]));
    if (PART & 1) {
    /* 1. OFF gives exactly stock's square, over random scenes */
    for (int i = 0; i < 20000; i++) {
        nc = 1 + (int)(rnd() % 13); n = nc * (1 + (int)(rnd() % 9)); for (int q = 0; q < 118; q++) { good[q] = rnd() % 4 != 0; depth[q] = (s16)(rnd() % 600); }
        if (rnd() % 30 == 0) press();
        const int area = rnd() % 5 ? (int)(rnd() % (u32)n) : 0x75; lock = 0; const int got = frame(area, 200, 85);
        CK(got == (area < n ? depth[area] : depth[0]) && !last_steer, "off is not stock, scene %d", i);
    }
    /* 2. erratic winner: subject 200 in 30 squares, background 80; stock's pick is random */
    for (lock = 0; lock <= 2; lock++) {
        n = 81; nc = 9; press(); warm(200, 0, 30); int wrong = 0;
        for (int i = 0; i < 200; i++) { scene(200, 0, 30, 80, 3); wrong += abs(frame((int)(rnd() % 81), 200, 85) - 200) > 8; }
        printf("erratic winner, lock %d: wrong distance in %d of 200 records\n", lock, wrong); CK(lock ? !wrong : wrong > 80, "wrong %d", wrong);
    }
    /* 3. all of the box at another distance: hold, and let go in the end */
    for (lock = 1; lock <= 2; lock++) for (int way = 0; way < 2; way++) {
        const int other = way ? 420 : 60, need = way ? (lock == 1 ? 3 : 5) : lock == 1 ? 3 : 6; int hold = 0, t;
        press(); warm(200, 0, 81);
        do { scene(other, 0, 81, 0, 2); t = frame(3, 200, 85); if (abs(t - 200) < 20) hold++; } while (abs(t - other) > 10 && hold < 50);
        CK(hold == need - 1, "lock %d other %d: held %d, want %d", lock, other, hold, need - 1);
        press(); warm(200, 0, 81); /* one record less than needed, then the subject is back */
        for (int i = 0; i < need - 1; i++) { scene(other, 0, 81, 0, 2); t = frame(3, 200, 85); CK(abs(t - 200) < 12, "left early, %d", t); }
        scene(200, 0, 81, 0, 2); t = frame(3, 200, 85); CK(abs(t - 200) < 8 && act() == A_KEEP, "not back, %d", t);
    }
    /* 3b. something nearer elsewhere in the box, subject not measured for 5 records: not taken */
    for (lock = 1; lock <= 2; lock++) {
        press(); warm(200, 36, 45); int t;
        for (int i = 0; i < 5; i++) { scene(400, 63, 81, 0, 2); for (int q = 0; q < 63; q++) good[q] = 0; t = frame(70, 200, 60); CK(abs(t - 200) < 12, "went to the edge, %d", t); }
        scene(200, 36, 45, 80, 2); t = frame(70, 200, 60); CK(abs(t - 200) < 8, "not back, %d", t);
    }
    /* 4. steady approach and retreat, with background: no lag beyond noise */
    for (lock = 1; lock <= 2; lock++) for (int sp = -14; sp <= 14; sp += 7) {
        press(); int pos = 300, worst = 0; warm(pos, 0, 25);
        for (int i = 0; i < 25; i++) { pos += sp; scene(pos, 0, 25, sp < 0 ? 900 : -400, 2); int d = abs(frame((int)(rnd() % 81), pos, 85) - pos); if (d > worst) worst = d; }
        CK(worst <= 6, "lock %d speed %d: off by %d", lock, sp, worst);
    }
    /* 4b. two things equally far away, left and right (3x3 squares each), background behind: stay on the first one,
     * also when it moves sideways or is gone for two records; stock's pick alternates */
    for (lock = 0; lock <= 2; lock++) for (int f1 = 0; f1 < 2; f1++) {
        int cx[2] = {1, 7}, wrong = 0, moved = 0; n = 81; nc = 9; press(); scene(80, 0, 81, 0, 2); memset(good, 0, sizeof good);
        for (int y = 3; y < 6; y++) for (int x = cx[f1] - 1; x <= cx[f1] + 1; x++) { good[y * 9 + x] = 1; depth[y * 9 + x] = 200; }
        for (int i = 0; i < 6; i++) frame(4 * 9 + cx[f1], 200, 85);
        for (int i = 0; i < 120; i++) {
            const int gone = i >= 60 && i < 62; cx[f1] = (f1 ? 7 : 1) + (i > 80 ? (f1 ? -1 : 1) : 0);
            scene(80, 0, 81, 0, 2);
            for (int o = 0; o < 2; o++) for (int y = 3; y < 6; y++) for (int x = cx[o] - 1; x <= cx[o] + 1; x++) if (x >= 0 && x < 9 && !(gone && o == f1)) depth[y * 9 + x] = (s16)(200 + (int)(rnd() % 9) - 4);
            const int o = (int)(rnd() % 2), d = frame(4 * 9 + cx[o], 200, 85), at = hold.k.square % 9;
            wrong += abs(at - cx[f1]) > 2 && !gone; moved += abs(d - 200) > 8;
        }
        printf("two things, lock %d, first %d: on the other one in %d of 118 records\n", lock, f1, wrong);
        CK(lock ? !wrong && !moved : wrong > 30, "wrong %d moved %d", wrong, moved);
    }
    /* 4d. first square: a 3x3 subject in the middle, stock's pick anywhere, stray squares; also after a start without
     * any measured square, and beside the middle when the middle itself is not measured or stray */
    for (lock = 1; lock <= 2; lock++) for (int i = 0; i < 3000; i++) {
        static const int g[][2] = {{3, 3}, {5, 5}, {7, 7}, {9, 9}, {11, 9}}; const int q = i % 5;
        nc = g[q][0]; n = nc * g[q][1]; const int mx = nc / 2, my = g[q][1] / 2, mid = my * nc + mx, how = i / 5 % 3; press();
        if (i % 7 == 0) { memset(good, 0, sizeof good); frame((int)(rnd() % (u32)n), 200, 85); CK(!hold.k.on, "locked on nothing"); }
        scene(80, 0, 118, 0, 3); for (int y = my - 1; y <= my + 1; y++) for (int x = mx - 1; x <= mx + 1; x++) depth[y * nc + x] = (s16)(200 + (int)(rnd() % 5) - 2);
        if (how == 1) good[mid] = 0; else if (how == 2) depth[mid] = 700;
        const int d = frame((int)(rnd() % (u32)n), 200, 85);
        CK(abs(d - 200) <= 4 && act() == A_START, "first: grid %d case %d got %d", nc, how, d);
    }
    /* 4e. a photo of a Sony's screen: green bottle left (edge of the box), clear bottle right of the middle, both near;
     * wall and dish in the middle, table edge in front along the bottom. The clear bottle is wanted, and kept. */
    int off = 0, gone1 = 0;
    for (lock = 1; lock <= 2; lock++) for (int i = 0; i < 2000; i++) {
        const int g = i % 3; nc = g == 0 ? 7 : g == 1 ? 9 : 11; const int nr = g == 0 ? 7 : 9; n = nc * nr; press();
        for (int k2 = 0; k2 < 14; k2++) {
            for (int q = 0; q < n; q++) {
                const int x = q % nc, y = q / nc; int d = 100; /* wall */
                if (y >= nr / 2 && x > 1) d = 140;             /* things behind on the table */
                if (y == nr - 1) d = 420;                      /* front of the table */
                if (x <= 1 && y >= 1) d = 330;                 /* green bottle */
                if (x >= nc / 2 + 1 && x <= nc / 2 + 2 && y >= nr / 2 - 1 && y < nr - 1) d = 320; /* clear bottle */
                depth[q] = (s16)(d + (int)(rnd() % 7) - 3); good[q] = rnd() % 8 != 0;
            }
            const int d = frame((int)(rnd() % (u32)n), k2 ? 320 : 200, 85), x = hold.k.square % nc;
            if (k2 < 6) continue; /* choosing */
            const int on = abs(d - 320) <= 8 && (act() == A_HOLD || x >= nc / 2 + 1) && (act() == A_HOLD || x <= nc / 2 + 2);
            if (k2 == 6 && !on) { off++; break; }
            if (!on) { gone1++; break; }
        }
    }
    printf("bottles: %d of 4000 starts on something else\n", off); CK(off <= 40, "%d starts wrong", off); printf("bottles: left in %d holds\n", gone1); CK(gone1 <= 4, "bottles left %d times", gone1);
    /* 4f. an SD card on a laptop: small, in the middle of bare metal (hardly measured) that slopes toward the camera, long
     * table edge in front; screen and wall behind. Record 0 far out of focus: distances squeezed and noisy. */
    int lost = 0, edge = 0;
    for (lock = 1; lock <= 2; lock++) for (int i = 0; i < 300; i++) {
        nc = 11; n = 99; press();
        for (int k2 = 0; k2 < 120; k2++) {
            for (int q = 0; q < n; q++) {
                const int x = q % nc, y = q / nc; int d = y < 3 ? 250 + 5 * y : 310 + 25 * (y - 3); good[q] = rnd() % 100 < 90;
                if (y == 4 && x >= 5 && x <= 6) good[q] = rnd() % 100 < 75;         /* the SD card, 335 */
                else if (y >= 3 && y <= 5) good[q] = rnd() % 100 < 15;             /* metal */
                if (x > 8 && y < 6) { d = 180; good[q] = rnd() % 100 < 30; }       /* wall */
                if (!k2) d = 447 + (d - 447) / 2 + (int)(rnd() % 41) - 20;
                depth[q] = (s16)(d + (int)(rnd() % 11) - 5);
            }
            const int d = frame((int)(rnd() % (u32)n), k2 ? 335 : 447, 60), at = hold.k.square;
            if (k2 < 6) continue;
            if (k2 == 6 && (abs(d - 335) > 15)) { edge++; break; }
            if (abs(d - 335) > 20 || (act() != A_HOLD && abs(at / nc - 4) > 1)) { lost++; break; }
        }
    }
    printf("SD card: of 600 holds %d started elsewhere, %d left it within 7 s\n", edge, lost); CK(edge <= 60 && lost <= 30, "SD card");
    /* 4g. panning: a 3x3 subject wobbles in the box (up to w squares between two records), blur leaves 30 % of the squares
     * out, background behind at 90..130. And a pan to something else: the old distance is nowhere in the box any more. */
    for (lock = 1; lock <= 2; lock++) for (int z = 0; z <= 16; z += 8) for (int w = 1; w <= 4; w++) {
        int on = 0, all = 0, longest = 0, out2 = 0; nc = 11; n = 99;
        for (int i = 0; i < 100; i++) {
            int x0 = 5, y0 = 4, far = 300, dir = 1; press();
            for (int k2 = 0; k2 < 60; k2++) {
                if (k2 >= 6) { if (far > 520 || far < 240) dir = far > 520 ? -1 : 1; far += dir * z; x0 += (int)(rnd() % (unsigned)(2 * w + 1)) - w; y0 += (int)(rnd() % 3) - 1; x0 = x0 < 2 ? 2 : x0 > 8 ? 8 : x0; y0 = y0 < 2 ? 2 : y0 > 6 ? 6 : y0; }
                for (int q = 0; q < n; q++) {
                    const int in = abs(q % nc - x0) <= 1 && abs(q / nc - y0) <= 1;
                    good[q] = rnd() % 100 < (k2 < 6 ? 95 : 70); depth[q] = (s16)((in ? far : 90 + 5 * (q / nc)) + (int)(rnd() % 13) - 6);
                }
                const int d = frame((int)(rnd() % 99), k2 ? far : 450, 85);
                if (k2 < 6) continue;
                all++; if (abs(d - far) <= 15) { on++; out2 = 0; } else if (++out2 > longest) longest = out2;
            }
        }
        printf("pan, lock %d, %2d steps and up to %d squares a record: on the subject's distance %d %%, longest time off %d records\n", lock, z, w, 100 * on / all, longest);
        PAN(100 * on / all >= (z < 16 ? 90 : lock == 1 ? 80 : 70) /* VERY STICKY lets go later: loses more of the fastest */, "pan");
    }
    for (lock = 1; lock <= 2; lock++) {
        nc = 11; n = 99; press(); for (int i = 0; i < 20; i++) { scene(300, 0, 99, 0, 3); frame(49, 300, 85); }
        int i = 0; for (; i < 40; i++) { scene(150, 0, 99, 0, 3); if (abs(frame(49, 300, 85) - 150) < 15) break; }
        printf("pan to something farther, lock %d: taken after %d records\n", lock, i); PAN(i < (lock == 1 ? 5 : 9), "slow");
    }
    /* 4h. a real pan: a still world slides through the box; numbers as in the log of 2026-12-23 (step scale 21, subject 2700,
     * things behind 1900 to 2000, table that slopes through the subject's distance, scatter about 45, 1 in 5 missing, bare
     * wall). sp = speed in tenths of a square per record; follow = the camera follows the subject. When the subject gets to
     * the edge the middle is taken. */
    step4 = 21;
    for (lock = 1; lock <= 2; lock++) for (int follow = 0; follow < 2; follow++) for (int sp = 3; sp <= 30; sp += sp < 10 ? 4 : 10) {
        int on = 0, all = 0, dist = 0, left = 0, slow = 0, most = 0; nc = 11; n = 99;
        for (int i = 0; i < 200; i++) {
            const int dir = i & 1 ? 1 : -1; int cam = 0, at_edge = 0, done = 0; press();
            for (int k2 = 0; k2 < 200 && !done; k2++) {
                if (k2 >= 8) cam += dir * sp;
                const int off10 = cam / 10, sx = follow ? 5 : 5 - off10; /* the subject's middle column */
                if (follow && k2 > 60) break;
                for (int q = 0; q < n; q++) {
                    const int x = q % nc, y = q / nc, wx = x + off10; int d;
                    if (abs(x - sx) <= 1 && y >= 2 && y <= 5) { d = 2700; good[q] = rnd() % 100 < 85; }
                    else if (y >= 6) { d = 2600 + 60 * (y - 6) + 6 * ((wx % 7 + 7) % 7); good[q] = rnd() % 100 < 80; } /* table */
                    else { const int o = ((wx + 600) % 13); d = o < 6 ? 1900 + 20 * o + 10 * y : 1700; good[q] = o < 6 ? rnd() % 100 < 75 : rnd() % 100 < 25; }
                    depth[q] = (s16)(d + ((int)(rnd() % 91) + (int)(rnd() % 91)) / 2 - 45);
                }
                const int d = frame((int)(rnd() % 99), 2700, 85), at = hold.k.square;
                if (k2 < 8) continue;
                if (!follow && abs(sx - 5) >= 3 && abs(at % nc - 5) <= 2 && abs(d - 2700) > 110) { left++; slow += abs(sx - 5); if (abs(sx - 5) > most) most = abs(sx - 5); done = 1; continue; }
                if (abs(sx - 5) >= 9 + sp / 2) done = 1;
                if (abs(sx - 5) <= 2) { all++; on += abs(at % nc - sx) <= 1 && at / nc >= 1 && at / nc <= 6; dist += abs(d - 2700) <= 110; }
                else if (0) { /* its middle in the second column from the edge or further out */
                    at_edge++;
                    if (abs(at % nc - 5) <= 3 && (act() == A_START || act() == A_SWITCH || act() == A_KEEP)) { left++; if (at_edge > most) most = at_edge; done = 1; }
                    else if (at_edge > 25) { slow++; done = 1; }
                }
            }
        }
        printf("camera pan, lock %d, %s, %d.%d squares a record: on the subject %d %%, right distance %d %%", lock, follow ? "following " : "past it   ", sp / 10, sp % 10, 100 * on / all, 100 * dist / all);
        if (!follow) printf("; middle taken %d of 200, subject then %d.%d columns out, at most %d", left, left ? slow / left : 0, left ? 10 * slow / left % 10 : 0, most);
        puts("");
        PAN(100 * on / all >= 85 && 100 * dist / all >= 90 && (follow || (left >= 190 && slow <= (sp > 20 ? 14 : lock == 1 ? 7 : 8) * left)), "camera pan");
    }
    }
    nc = 9; n = 81; step4 = 4; press();
    if (PART & 2) {
    /* 4j. the subject crosses the box by itself, the camera is still: kept until the edge */
    for (lock = 1; lock <= 2; lock++) for (int sp = 2; sp <= 12; sp += 5) {
        int on = 0, all = 0; nc = 11; n = 99; step4 = 21;
        for (int i = 0; i < 100; i++) {
            press();
            for (int k2 = 0; k2 < 100; k2++) {
                const int sx = 5 + (k2 < 8 ? 0 : (i & 1 ? 1 : -1) * (k2 - 8) * sp / 10); if (abs(sx - 5) > 3) break;
                for (int q = 0; q < n; q++) {
                    const int x = q % nc, y = q / nc; int d;
                    if (abs(x - sx) <= 1 && y >= 2 && y <= 5) { d = 2700; good[q] = rnd() % 100 < 85; }
                    else if (y >= 6) { d = 2600 + 60 * (y - 6) + 6 * (x % 7); good[q] = rnd() % 100 < 80; }
                    else { const int o = (x * 5 + y) % 13; d = o < 6 ? 1900 + 20 * o + 10 * y : 1700; good[q] = o < 6 ? rnd() % 100 < 75 : rnd() % 100 < 25; }
                    depth[q] = (s16)(d + ((int)(rnd() % 91) + (int)(rnd() % 91)) / 2 - 45);
                }
                const int d = frame((int)(rnd() % 99), 2700, 85), at = hold.k.square;
                if (k2 >= 8) { all++; on += abs(d - 2700) <= 110 && abs(at % nc - sx) <= 1; }
            }
        }
        printf("subject crosses, camera still, lock %d, %d.%d squares a record: on it %d %%\n", lock, sp / 10, sp % 10, 100 * on / all); PAN(100 * on / all >= 90, "crossing");
    }
    step4 = 4;
    /* 4k. recorded on the camera: near bottles at the left (about 4100) and right (3900) of the box, a clock farther away
     * (3400 to 3600) around columns 6 to 8, cables at the same distance at column 3, wall. 0 = not measured. The clock or the cables are wanted, with other scatter and dropouts too. */
    static const s16 clock_scene[99] = {
         4238, 4226, 0, 0, 0, 0, 0, 0, 0, 3195, 4084,
         0, 4270, 4154, 0, 0, 0, 0, 0, 0, 3152, 4041,
         0, 4307, 4249, 0, 0, 0, 2993, 0, 3474, 3379, 3995,
         0, 0, 0, 4084, 2921, 2009, 3248, 3521, 3475, 0, 4011,
         0, 0, 0, 4036, 0, 2080, 3072, 0, 3475, 0, 3954,
         0, 4254, 4132, 3946, 0, 2103, 3206, 3578, 3520, 3103, 3934,
         0, 0, 4118, 0, 0, 0, 3367, 3601, 3489, 3618, 3902,
         0, 4289, 0, 0, 0, 0, 0, 3698, 3590, 3903, 3936,
         0, 4122, 4189, 3669, 0, 0, 0, 0, 3794, 3815, 3961};
    step4 = 12; seed = 12346; int near_edge = 0, wall = 0;
    for (lock = 1; lock <= 2; lock++) for (int i = 0; i < 1000; i++) {
        nc = 11; n = 99; press();
        for (int k2 = 0; k2 < 7; k2++) {
            for (int q = 0; q < 99; q++) { good[q] = clock_scene[q] && rnd() % 100 < 90; depth[q] = (s16)(clock_scene[q] + (int)(rnd() % 81) - 40); }
            frame((int)(rnd() % 99), 3500, 85);
        }
        const int at = hold.k.square; near_edge += last_got > 3800; wall += last_got < 2900; (void)at;
    }
    printf("clock between bottles: of 2000 starts %d on a bottle, %d on the wall\n", near_edge, wall); CK(near_edge + wall <= 120, "clock"); /* with other random numbers v11 to v14 give 83 to 117 */
    /* 4l. recorded: an SD card alone on a plain glossy table, one square in the middle (223), nothing measured around it; a pack of
     * wipes (185 to 215) above it and the edge of the table (260 to 300) at the left and bottom. */
    static const s16 sd_scene[99] = {
         200, 173, 0, 170, 160, 158, 174, 178, 183, 189, 0,
         206, 0, 0, 198, 0, 0, 188, 197, 203, 204, 203,
         207, 207, 205, 202, 192, 0, 202, 211, 212, 0, 0,
         251, 0, 0, 0, 0, 0, 0, 0, 216, 0, 210,
         263, 0, 0, 0, 0, 223, 0, 0, 0, 0, 0,
         274, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
         0, 267, 0, 0, 0, 0, 0, 0, 0, 0, 0,
         267, 287, 271, 0, 0, 0, 0, 0, 0, 0, 0,
         276, 0, 290, 279, 290, 301, 0, 0, 0, 0, 0};
    for (int stray = 0; stray <= 10; stray += 5) for (lock = 1; lock <= 2; lock++) {
        int on = 0, left = 0; step4 = 5; seed = 777;
        for (int i = 0; i < 1000; i++) {
            nc = 11; n = 99; press(); int ok2 = 1;
            for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = 5000; }
            for (int k2 = 0; k2 < 30; k2++) {
                for (int q = 0; q < 99; q++) {
                    good[q] = sd_scene[q] ? rnd() % 100 < 90 : rnd() % 100 < (u32)stray; const int w3 = q == 49 ? 5 : 10;
                    depth[q] = (s16)(sd_scene[q] ? sd_scene[q] + (int)(rnd() % (u32)(2 * w3 + 1)) - w3 : 150 + (int)(rnd() % 150));
                }
                frame((int)(rnd() % 99), 220, 60);
                if (k2 == 6) { ok2 = apart(hold.k.square, 49, 11) <= 1; on += ok2; }
                if (k2 > 6 && ok2 && (act() != A_HOLD && apart(hold.k.square, 49, 11) > 1)) { left++; ok2 = 0; }
            }
        }
        printf("SD card on a table, lock %d, stray readings in %d %% of the empty squares: chosen in %d of 1000 starts, left later in %d\n", lock, stray, on, left);
        CK(on >= 800 && left <= 60, "SD card: %d, left %d", on, left); /* v13: 1 to 160 */
    }
    step4 = 4;
    nc = 1; n = 1; press(); scene(300, 0, 118, 0, 0); CK(frame(0, 200, 85) == 300, "one square");
    n = 81; nc = 9;
    /* 4c. the first one leaves for good: the other one is taken in the end */
    for (lock = 1; lock <= 2; lock++) {
        press(); int i, at = 0; warm(200, 27, 30);
        for (i = 0; i < 40; i++) { scene(80, 0, 81, 0, 2); for (int y = 3; y < 6; y++) for (int x = 6; x < 9; x++) depth[y * 9 + x] = 200; frame(37, 200, 85); at = hold.k.square % 9; if (at >= 6) break; }
        CK(i >= 2 && i <= 8, "lock %d: taken after %d", lock, i);
    }
    n = 81; nc = 9;
    /* 5. new half-press, gap, detected subject, other modes start over */
    lock = 2; press(); scene(200, 0, 81, 0, 1); for (int i = 0; i < 20; i++) frame(3, 200, 85);
    press(); scene(500, 0, 81, 0, 1); CK(abs(frame(3, 200, 85) - 500) < 4 && act() == A_START, "new press");
    for (int i = 0; i < 20; i++) frame(3, 200, 85);
    scene(100, 0, 81, 0, 1); CK(abs(frame(3, 200, 900) - 100) < 4, "gap");
    for (int i = 0; i < 20; i++) frame(3, 200, 85);
    zone_on = 0; scene(500, 0, 81, 0, 1); CK(abs(frame(3, 200, 85) - 500) < 4 && !hold.k.on, "other mode"); zone_on = 1;
    /* 5a. the lens goes where the lock says, and only with the lock on */
    for (lock = 0; lock < 3; lock++) { press(); scene(200, 0, 81, 0, 1); frame(3, 400, 85); CK(last_steer == (lock != 0), "steer, lock %d", lock); }
    /* 5b. squares to light: the table edge next to a bottle goes, the bottle stays */
    lock = 1; press();
    {
        static union { struct lit l; u32 w[3 + 2 * 63 + 1]; } o; o.w[3 + 2 * 49] = 0xa5a5a5a5;
#define LIT(X, Y) ({ int in_ = 0; for (u32 z_ = 0; z_ < o.l.count; z_++) in_ += (int)o.l.sq[z_][0] == (X) && (int)o.l.sq[z_][1] == (Y); in_; })
#define SHOW() do { turns_at = (int)hold.k.lit; light(&o.l); CK(o.w[3 + 2 * 49] == 0xa5a5a5a5 && o.l.count && o.l.count <= 49 && o.l.at[0] == o.l.sq[0][0] && o.l.at[1] == o.l.sq[0][1], "list of %d", o.l.count); } while (0)
        /* a thing of 3 x 3 in the middle, something else around it */
        for (int i2 = 0; i2 < 10; i2++) { for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = abs(q % 9 - 4) <= 1 && abs(q / 9 - 4) <= 1 ? 200 : 100; } frame(40, 200, 85); }
        SHOW(); CK(o.l.count == 9, "3 x 3: %d lit", o.l.count); for (int q = 0; q < 9; q++) CK(LIT(3 + q % 3, 3 + q / 3) == 1, "3 x 3");
        /* a blank square with something else beside it is the gap next to the thing */
        good[3 * 9 + 3] = 0; frame(40, 200, 85); SHOW(); CK(!LIT(3, 3) && o.l.count == 8, "blank beside the background: not lit");
        good[3 * 9 + 3] = 1; depth[3 * 9 + 3] = 100; frame(40, 200, 85); SHOW(); CK(!LIT(3, 3), "measures something else: gone at once");
        good[3 * 9 + 3] = 1; depth[3 * 9 + 3] = 200; frame(40, 200, 85); SHOW(); CK(LIT(3, 3), "back"); depth[3 * 9 + 3] = 100; frame(40, 200, 85); SHOW(); CK(!LIT(3, 3) && o.l.count == 8, "gone in one record: %d", o.l.count);
        /* one post, one column wide: lit along its length, as far up as down, never beside it */
        press(); for (int i2 = 0; i2 < 12; i2++) { for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = q % 9 == 4 ? 200 : 100; } frame(40, 200, 85); }
        SHOW(); CK(o.l.count == 5 && LIT(4, 2) && LIT(4, 6), "a thin post: %d lit", o.l.count); for (u32 z = 0; z < o.l.count; z++) CK(o.l.sq[z][0] == 4, "a thin post: column %u", o.l.sq[z][0]);
        /* two posts, the building between them, some of it not measured */
        press(); for (int i2 = 0; i2 < 12; i2++) { for (int q = 0; q < 118; q++) { const int post = q % 9 == 2 || q % 9 == 4; good[q] = post || (q + i2) % 3; depth[q] = post ? 200 : 100; } frame(40, 200, 85);
            SHOW(); if (i2 > 6) for (u32 z = 0; z < o.l.count; z++) CK(o.l.sq[z][0] == 2 || o.l.sq[z][0] == 4, "between the posts: column %u", o.l.sq[z][0]); }
        for (int i2 = 0; i2 < 6; i2++) { for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = q % 9 > 1 ? 200 : 100; } frame(40, 200, 85); } SHOW(); CK(o.l.count == 12 && LIT(4, 4) && LIT(3, 3) && LIT(5, 5), "a wall: the 12 closest, %d", o.l.count);
        for (int q = 0; q < 118; q++) good[q] = 0; good[0] = 1; depth[0] = 100; frame(0, 200, 85); SHOW(); CK(LIT(4, 4) && !LIT(0, 0), "nothing measured: it stays where it is");
        /* alone on a plain table: itself and the four beside it; not one that measures something else */
        press(); for (int i2 = 0; i2 < 10; i2++) { for (int q = 0; q < 118; q++) { good[q] = q == 40 || q == 41 || q < 9; depth[q] = q == 40 ? 200 : 100; } frame(40, 200, 85); }
        SHOW(); CK(hold.k.square == 40 && o.l.count == 8 && LIT(4, 4) && LIT(4, 3) && LIT(3, 4) && LIT(4, 5) && LIT(5, 5) && !LIT(5, 4), "alone: %d lit", o.l.count);
        hold.k.vx = 256 * 1000 / LEAD_MS; SHOW(); CK(LIT(5, 4) && LIT(5, 3) && !LIT(3, 4), "one square ahead");
        hold.k.vx = 25600; SHOW(); CK(LIT(4, 4), "not out of the box"); hold.k.vx = 0;
        hold.k.out = 1; SHOW(); CK(o.l.count == 1 && LIT((int)hold.k.square % 9, (int)hold.k.square / 9), "left the box: one where it did"); hold.k.out = 0;
        hold.k.picks = 1; hold.k.leaving = 1; SHOW(); CK(o.l.count == 1 && LIT(4, 4), "choosing again: the middle"); hold.k.picks = hold.k.leaving = 0;
        lock = 0; light(&o.l); CK(o.l.count == 9, "off: %d", o.l.count);
    }
    }
    nc = 9; n = 81; step4 = 4; press();
    if (PART & 4) {
    /* 5b2. how strong a reading is: an SD card in one square, 25 steps nearer than a scratched table around it */
    for (int strong = 0; strong < 2; strong++) {
        int on = 0; nc = 11; n = 99; step4 = 4; lock = 1;
        for (int i = 0; i < 200; i++) {
            press();
            for (int k2 = 0; k2 < 7; k2++) {
                for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = (s16)((q == 50 ? 225 : 200) + (int)(rnd() % 9) - 4); }
                for (int q = 0; q < 99; q++) { sampled[q] = depth[q]; strong_by[q] = (u8)(strong ? (q == 50 ? 36 : 13 + q % 5) : 20); }
                frame((int)(rnd() % 99), 200, 85);
            }
            on += abs(last_got - 225) <= 6;
        }
        CK(strong ? on >= 190 : on <= 20, "card, strength %d: %d of 200", strong, on);
    }
    /* nonsense that nothing agrees on, near the middle and nearer: not taken while there is something real; taken when it is all there is */
    for (int only = 0; only < 2; only++) {
        press(); nc = 11; n = 99;
        for (int k2 = 0; k2 < 7; k2++) {
            for (int q = 0; q < 118; q++) { const int junk = abs(q % 11 - 5) <= 1 && abs(q / 11 - 4) <= 1; good[q] = junk || !only; depth[q] = junk ? 400 : 200; if (q < 99) { sampled[q] = depth[q]; strong_by[q] = junk ? 3 : 30; } }
            frame(0, 200, 85);
        }
        CK(last_got == (only ? 400 : 200), "junk, only %d: %d", only, last_got);
    }
    for (int q = 0; q < 117; q++) sampled[q] = 0x7000; /* another frame: strength not known from here on */
    n = 81; nc = 9; step4 = 4;
    {   /* 5b4. pressed again: from the building to the branch before it that was held a moment ago */
        nc = 11; n = 99; step4 = 3; test_reach = 0; fake_io[7] = 2; fake_io[0] = fake_io[1] = 0x8000;
        for (int q = 0; q < 117; q++) sampled[q] = 0x7000;
        int third = 0, two = 0, first_ok = 0, again_ok = 0, none_ok = 0, calm = 0, quick = 0, old = 0;
        for (int i = 0; i < 200; i++) {
            lock = 1 + i % 2; const int stray = i % 3;
            clk += 100000; branch_lens = 2600; first_ok += abs(branch(8, 1, stray, 2000, 0) - 2600) <= 12;             /* the tree */
            branch_lens = 2260; const int b0 = branch(8, 0, 0, 2000, 0); first_ok += abs(b0 - 2258) <= 12;               /* another picture: only the building */
            again_ok += abs(branch(12, 1, stray, 500, 0) - 2600) <= 12;                                                /* pressed again, the branch is there */
            clk += 100000; branch_lens = 2600; branch(8, 1, stray, 2000, 0); branch_lens = 2260; branch(8, 0, 0, 2000, 0);
            quick += abs(branch(14, 1, stray, 300, 1) - 2600) <= 12;                                                   /* at once: the squares still lie around the building */
            clk += 100000; branch_lens = 2600; branch(8, 1, stray, 2000, 0); branch_lens = 2260; branch(8, 0, 0, 2000, 0); const u32 l1 = looks;
            none_ok += abs(branch(14, 0, 0, 500, 0) - 2258) <= 12 && looks == l1 + 1; const u32 l2 = looks;       /* nothing there: back to the building */
            for (int j = 0; j < 3; j++) calm += abs(branch(8, 0, 0, 500, 0) - 2258) <= 12; calm += looks == l2;      /* and not looked for again */
            clk += 100000; branch_lens = 2600; branch(8, 1, stray, 2000, 0); branch_lens = 2260; branch(8, 0, 0, 2000, 0); const u32 l3 = looks; branch(8, 0, 0, 1800, 0); old += looks == l3; /* not at once: no look */
        }
        for (int i = 0; i < 200; i++) {
            lock = 1 + i % 2; clk += 100000; branch_lens = 2600; branch(8, 1, i % 3, 2000, 0); branch_lens = 1470; press(); clk += 500; for (int k2 = 0; k2 < 8; k2++) { for (int a = 0; a < n; a++) good[a] = 1, depth[a] = (s16)(1467 + (int)(rnd() % 7)); frame(n / 2, 1470, 90); } /* the tree, a third thing farther than all, */
            branch_lens = 2260; branch(8, 0, 0, 2000, 0); third += abs(branch(12, 1, 1 + i % 2, 500, 0) - 2600) <= 12; /* the building, and pressed again: a stray reading or two point to the tree, still known */
            clk += 100000; branch_lens = 2600; branch(8, 1, i % 3, 2000, 0); press(); clk += 500; for (int k2 = 0; k2 < 8; k2++) { for (int a = 0; a < n; a++) good[a] = 1, depth[a] = (s16)(3197 + (int)(rnd() % 7)); frame(n / 2, 3200, 90); }                          /* the tree, then a nearer thing: */
            branch_lens = 2260; branch(8, 0, 0, 2000, 0); branch(14, 1, 0, 500, 0); two += abs(branch(14, 1, 0, 500, 0) - 2600) <= 12; /* the nearer one is tried first and is not there; the next press finds the tree */
        }
        int zoom_ok = 0, stuck_ok = 0; u16 *const mm = &focal; const u16 mm0 = *mm;
        for (int i = 0; i < 200; i++) {
            lock = 1 + i % 2; *mm = 5500; clk += 100000; branch_lens = 2600; branch(8, 1, i % 3, 2000, 0); *mm = 1700; branch_lens = 2260; branch(8, 0, 0, 1000, 0); const u32 l1 = looks; /* zoomed after the tree: its place on the lens is not known any more */
            branch(8, 0, 0, 500, 0); zoom_ok += looks == l1 && abs(branch_lens - 2258) <= 12;
            clk += 100000; branch_lens = 2600; branch(8, 1, i % 3, 2000, 0); branch_lens = 2260; branch(8, 0, 0, 2000, 0); seqn = 0; clk += 500; int worst = 0, off = 0; /* the lens cannot get there: it ends at 2400 */
            for (int k2 = 0; k2 < 10; k2++) { for (int a2 = 0; a2 < n; a2++) { good[a2] = a2 % nc != 5; depth[a2] = (s16)(2256 + (int)(rnd() % 9)); } const int g2 = frame(n / 2, branch_lens, 90); branch_lens = g2 > 2400 ? 2400 : g2; off = branch_lens > 2300 ? off + 1 : 0; if (off > worst) worst = off; }
            stuck_ok += worst <= 2 && abs(branch_lens - 2258) <= 12;
        }
        *mm = mm0; printf("zoomed: no look %d of 200; the lens at its end: back after two records %d of 200\n", zoom_ok, stuck_ok); CK(zoom_ok == 200 && stuck_ok >= 195, "zoomed, stuck");
        printf("pressed again, over a third thing: %d of 200; two nearer things known, second press: %d of 200\n", third, two); CK(third >= 190 && two >= 190, "a longer memory");
        printf("pressed again: tree and building %d of 400, branch %d, at once %d, nothing there %d, no more looks %d of 800, later %d of 200\n", first_ok, again_ok, quick, none_ok, calm, old);
        CK(first_ok >= 396 && again_ok >= 190 && quick >= 185 && none_ok >= 195 && calm >= 790 && old >= 198, "pressed again");
        n = 81; nc = 9; step4 = 4; fake_io[7] = 0; test_place = 0;
    }
    /* 5b4. a thing in three strips of one square, on a table that measures little: chosen; one strip on a table that measures: not; held when the square turns to the table */
#define STRIPS(Q, A, B, NEAR, FAR, EACH) do { for (int w = 0; w < 48; w++) reading[Q][w / 6][w % 6] = (s16)(w % 6 >= (EACH) ? LOST : (w / 6 >= (A) && w / 6 < (B) ? (NEAR) : (FAR)) + (int)(rnd() % 5) - 2); } while (0)
    for (int kind4 = 0; kind4 < 2; kind4++) {
        int on = 0; nc = 11; n = 99; step4 = 4; lock = 1;
        for (int i = 0; i < 100; i++) {
            press();
            for (int k2 = 0; k2 < 8; k2++) {
                for (int q = 0; q < 118; q++) {
                    const int it = q == 49, table = q < 99 && !it && (kind4 || q / 11 >= 7); good[q] = table || it; depth[q] = (s16)((it ? 260 : 220) + (int)(rnd() % 5) - 2);
                    if (q < 99) { STRIPS(q, 3, kind4 ? 4 : 6, it ? 260 : 220, table ? 220 : -0x8000 + 3, table || it ? 4 : 0); if (it) for (int w = 0; w < 48; w++) if (w / 6 < 3 || w / 6 >= (kind4 ? 4 : 6)) reading[q][w / 6][w % 6] = LOST;
                        sampled[q] = depth[q]; strong_by[q] = (u8)(it ? (kind4 ? 4 : 11) : 32); }
                }
                frame((int)(rnd() % 99), 220, 85);
            }
            on += abs(last_got - 260) <= 8;
            if (!kind4 && !i) { /* the square's own distance is the table's now, three strips still have the thing */
                for (int k2 = 0; k2 < 10; k2++) { depth[49] = 220; sampled[49] = 220; STRIPS(49, 3, 6, 260, 220, 6); const int d4 = frame(3, 260, 85); CK(abs(d4 - 260) <= 6 && hold.k.square == 49 && act() == A_KEEP, "held by its strips: %d at %u", d4, hold.k.square); }
            }
        }
        CK(kind4 ? on <= 5 : on >= 95, "strips, kind %d: %d of 100", kind4, on);
    }
    for (int q = 0; q < 117; q++) { sampled[q] = 0x7000; for (int w = 0; w < 48; w++) reading[q][w / 6][w % 6] = LOST; }
    n = 81; nc = 9; step4 = 4;
    /* 5b5. two posts at one distance, the lock on the right one; the camera turns by gyro, for one record the post is between two squares */
    {
        u32 *const up5 = ready; const u32 had5[3] = {up5[0], up5[1], up5[2]}; up5[0] = up5[1] = up5[2] = 1; fake_io[7] = 2; fake_io[0] = fake_io[1] = 0x8000; hold.g.zero[0] = hold.g.zero[1] = 0; focal = 1700;
        nc = 11; n = 99; step4 = 5; lock = 1; press();
        for (int i = 0; i < 16; i++) {
            const int gap = i == 9 || i == 12 || i == 13;
            for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = q % 11 == 3 || (q % 11 == 5 && !gap) ? 105 : 60; }
            const int d5 = frame(3, 105, 85); if (i > 5) CK(hold.k.square % 11 == 5 && abs(d5 - 105) <= 3, "posts, record %d: column %u at %d", i, hold.k.square % 11, d5);
        }
        up5[0] = had5[0]; up5[1] = had5[1]; up5[2] = had5[2]; n = 81; nc = 9; step4 = 4;
    }
    /* 5b6. a post in front of a building; the camera turns and its square is half on it for a record or more, less of it each time, the one beside it wholly: held */
    {
        u32 *const up6 = ready; const u32 had6[3] = {up6[0], up6[1], up6[2]}; up6[0] = up6[1] = up6[2] = 1; fake_io[7] = 2; hold.g.zero[0] = hold.g.zero[1] = 0; focal = 1700; test_pitch = 727u | 784u << 16;
        for (int way = -1; way <= 1; way += 2) {
            nc = 11; n = 99; step4 = 5; lock = 1; fake_io[0] = fake_io[1] = 0x8000; press();
            for (int i = 0; i < 8; i++) { for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = q % 11 == 5 ? 95 : 30; } frame(3, 95, 60); }
            fake_io[1] = (u32)(0x8000 + way * 2600); frame(3, 95, 60); /* the picture is 50 ms late: nothing to see yet */
            for (int i = 0; i < 6; i++) { /* it goes on by half a square each record */
                fake_io[1] = (u32)(0x8000 + way * 2600); const int whole2 = 5 - way * (1 + i / 2), half2 = 5 - way * (i / 2);
                for (int q = 0; q < 118; q++) { good[q] = 1; depth[q] = q % 11 == whole2 ? 95 : q % 11 == half2 ? 95 - 18 * (i / 2 + 1) : 30; }
                const int d6 = frame(3, 95, 60); CK(abs(d6 - 95) <= 10, "half on the post, way %d record %d: %d at column %u", way, i, d6, hold.k.square % 11);
            }
        }
        fake_io[1] = 0x8000; test_pitch = 1000u | 1000u << 16; up6[0] = had6[0]; up6[1] = had6[1]; up6[2] = had6[2]; n = 81; nc = 9; step4 = 4;
    }
    /* 5c. stock's guess of a movement stays while the lock saw the subject move like that; no opinion without the lock or on another record */
    for (int i = 0; i < 40000; i++) {
        const int sc = 1 + (int)(rnd() % 12), told = (int)(rnd() % 400) - 200, other = rnd() % 8 == 0, off_lock = rnd() % 8 == 0; const u32 when = rnd();
        hold.k.on = 1; hold.k.speed = (int)(rnd() % 1200) - 600; hold.k.time = when + (u32)other;
        CK(FM_SubjectHold_refusesGuess(&hold, off_lock ? 0u : 2u, when, told, sc) == (!other && !off_lock && abs(told) > 3 * sc + abs(hold.k.speed) / 5), "guess %d", told);
    }
    hold.k.on = 0; hold.k.speed = 0;
    {
        u32 *const up = ready; const u32 had[3] = {up[0], up[1], up[2]};
        /* 5e. a turning camera, exact: the place goes along by the turn, and the squares to light run ahead of it */
        up[0] = up[1] = up[2] = 1; fake_io[7] = 2; focal = 1700; test_pitch = PITCH_X | PITCH_Y << 16;
        for (int way = -1; way <= 1; way += 2) for (int axis = 0; axis < 2; axis++) {
            const double rate = way * 1500, step = -.0021 * rate * .1 / (axis ? 1.3 : 1.625); double at = 0; nc = 11; n = 99; step4 = 5; lock = 1;
            fake_io[0] = fake_io[1] = 0x8000; hold.g.zero[0] = hold.g.zero[1] = 0; press();
            for (int i = 0; i < 24; i++) {
                const int turn = i > 7; fake_io[axis] = (u32)(0x8000 + (turn ? (int)rate : 0));
                if (turn) at += i == 8 ? 0 : step; /* 50 of the 100 ms before, 50 of these: half of the first, less than the rounding */
                for (int q = 0; q < 118; q++) { const double x = q % 11 - 5 - (axis ? at : 0), y = q / 11 - 4 - (axis ? 0 : at); good[q] = 1; depth[q] = (s16)(fabs(x) < 1.1 && fabs(y) < 1.1 ? 300 : fabs(fabs(axis ? x : y) - 3) < .6 && fabs(axis ? y : x) < 1.1 ? 300 : 150); }
                frame(48, 300, 100);
                const double dx = (int)(hold.k.square % 11) - 5 - (axis ? at : 0), dy = (int)(hold.k.square / 11) - 4 - (axis ? 0 : at);
                if (fabs(at) < 2.6) CK(fabs(dx) <= 1.8 && fabs(dy) <= 1.8, "turn %d %d record %d: %.1f %.1f off", way, axis, i, dx, dy);
                if (turn && fabs(at) < 2.6) CK((axis ? hold.k.vx : hold.k.vy) * step > 0 && !(axis ? hold.k.vy : hold.k.vx), "speed %d %d", hold.k.vx, hold.k.vy);
            }
        }
        test_pitch = 1000u | 1000u << 16; step4 = 4; n = 81; nc = 9; fake_io[0] = fake_io[1] = 0x8000;
        up[0] = had[0]; up[1] = had[1]; up[2] = had[2];
    }
    {   /* 5e2. squares drawn together: they gather on the subject, follow it, let go when it goes; the lock stays on the same part of the picture */
        nc = 11; n = 99; step4 = 4; lock = 1; test_pitch = PITCH_X | PITCH_Y << 16; test_reach = 4 | 4 << 4; test_place = 0;
        for (int gyro = 1; gyro >= 0; gyro--) for (int at = 0; at < 9; at++) {
            const double X = 5.5 + (at % 3 - 1) * 2.5, Y = 4.5 + (at / 3 - 1) * 2; double move = 0; press(); test_place = 0; int from = -1, moves = 0; u32 was = 0;
            fake_io[7] = gyro ? 2 : 0; fake_io[0] = fake_io[1] = 0x8000; hold.g.zero[0] = hold.g.zero[1] = 0; ready[0] = ready[1] = ready[2] = 1; focal = 2500;
            for (int i = 0; i < 40; i++) {
                const int gone = i >= 30; if (i >= 15 && i < 25) move += at % 3 == 2 ? -.35 : .35; /* the subject walks by itself: the gyro says nothing */
                for (int a = 0; a < n; a++) { const double x = sq_x(a, test_place), y = sq_y(a, test_place); const int on = !gone && fabs(x - X - move) <= .8 && fabs(y - Y) <= .9; good[a] = on || i >= 6; depth[a] = (s16)((on ? 400 : 40) + (int)(rnd() % 7) - 3); }
                const u32 here = test_place; const int d = frame((int)(rnd() % (u32)n), 380, 85);
                if (from < 0 && test_place) from = i; moves += test_place != was; was = test_place;
                if (i >= 6 && !gone) { CK(abs(d - 400) <= 8, "at %d record %d: %d", at, i, d); CK(fabs(sq_x((int)hold.k.square, here) - X - move) <= 1.3 && fabs(sq_y((int)hold.k.square, here) - Y) <= 1.4, "at %d record %d: lock at %.1f %.1f, subject %.1f %.1f", at, i, sq_x((int)hold.k.square, here), sq_y((int)hold.k.square, here), X + move, Y); }
                if (gyro && i >= 12 && !gone) CK(test_place && fabs(5.5 + ((int)(test_place & 15) - 8) * test_close[0] - X - move) <= 1.7, "at %d record %d: place %#x, subject %.1f", at, i, test_place, X + move);
                if (i == 35) CK(!test_place, "gone: spread, %#x", test_place);
                if (!gyro) CK(!test_place, "no gyro: spread");
            }
            if (gyro) CK(from >= 3 && from <= 9, "together from record %d", from);
            CK(moves <= 9, "%d moves", moves);
        }
        /* it lets the subject go twice (small squares see nothing of it): spread from then on */
        press(); test_place = 0; fake_io[7] = 2; int tries = 0; u32 was = 0;
        for (int i = 0; i < 200; i++) { for (int a = 0; a < n; a++) { const double x = sq_x(a, test_place), y = sq_y(a, test_place); good[a] = !test_place && fabs(x - 5.5) <= 1.1 && fabs(y - 4.5) <= 1.1; depth[a] = 400; } frame(49, 380, 85); tries += test_place && !was; was = test_place; }
        CK(tries == 2 && !test_place, "tries %d", tries);
        lock = 0; press(); for (int i = 0; i < 8; i++) { scene(400, 40, 60, 0, 1); frame(3, 380, 85); CK(!test_place, "off"); } lock = 1;
        test_reach = 0; test_place = 0; test_pitch = 1000u | 1000u << 16; nc = 9; n = 81; press();
    }
    seed = 4242;
    {   /* 5e3. a plain cup: only its two sides measure; lit is what lies between them. Two bars with plain sky between: that stays dark. */
        nc = 11; n = 99; step4 = 4; lock = 1; test_pitch = PITCH_X | PITCH_Y << 16; test_reach = 4 | 4 << 4;
        fake_io[7] = 2; fake_io[0] = fake_io[1] = 0x8000; hold.g.zero[0] = hold.g.zero[1] = 0; focal = 2500;
        for (int bars = 0; bars < 2; bars++) for (int at = 0; at < 5; at++) {
            const double X = 5.5 + (at - 2) * .4, half = 1.9, bar = 1.2; int on = 0, off = 0, sure = 0; press(); test_place = 0;
            for (int i = 0; i < 40; i++) {
                const u32 here = test_place; const double hw = (here ? test_close[0] : .77) / 2;
                for (int a = 0; a < n; a++) {
                    const double x = sq_x(a, here) - X; const int edge = fabs(fabs(x) - half) < hw, in = fabs(x) < half, solid_bar = bars && fabs(x) >= half - hw && fabs(x) < half + 2 * bar + hw;
                    good[a] = bars ? solid_bar || !in : edge || !in; if (rnd() % 100 < 8) good[a] = 0;
                    depth[a] = (s16)((bars ? solid_bar : edge) ? 400 + (int)(rnd() % 9) - 4 : 200 + (int)(rnd() % 40));
                }
                frame((int)(rnd() % (u32)n), 380, 85); sure |= hold.k.box.on && hold.k.box.sure;
                if (i < 15 || hold.k.picks) continue;
                for (u32 o = 0; o < GROUP * GROUP; o++) if (hold.shown[o] || (o == GROUP * GROUP / 2 && !hold.own_off)) {
                    const double x = sq_x((int)(hold.k.square + (o / GROUP - REACH_LIT) * (u32)nc + o % GROUP - REACH_LIT), here) - X;
                    if (bars ? fabs(x) > half - hw : fabs(x) < half + .15) on++; else off++;
                }
            }
            CK(on > 5 * 25 && 100 * off <= (bars ? 27 : 6) * (on + off), "%s at %d: %d lit on it, %d beside", bars ? "bars" : "cup", at, on, off); CK(sure == !bars, "%s: plain thing %d", bars ? "bars" : "cup", sure);
        }
        test_reach = 0; test_place = 0; test_pitch = 1000u | 1000u << 16; nc = 9; n = 81; press();
    }
    {   /* 5e3b. two branches with blurred background between them, as recorded with v34: nothing is lit in the gap */
        nc = 11; n = 99; step4 = 4; lock = 1; test_pitch = PITCH_X | PITCH_Y << 16; test_reach = 4 | 4 << 4; fake_io[7] = 2; fake_io[0] = fake_io[1] = 0x8000;
        int on = 0, gap = 0, sure = 0;
        for (int at = 0; at < 12; at++) {
            const double half = .75 + .1 * (at % 4), X = 5.5 + (at / 4 - 1) * .4; press(); test_place = 0;
            for (int i = 0; i < 40; i++) {
                const u32 here = test_place; const double hw = (here ? test_close[0] : .77) / 2;
                for (int a = 0; a < n; a++) { const double x = fabs(sq_x(a, here) - X); const int br = fabs(x - half - .2) < hw + .2, in = x < half; good[a] = br || (!in && rnd() % 100 < 70); depth[a] = (s16)(br ? 400 + (int)(rnd() % 9) - 4 : 200 + (int)(rnd() % 40)); }
                frame((int)(rnd() % (u32)n), 380, 85); sure |= hold.k.box.on && hold.k.box.sure; if (i < 15 || hold.k.picks) continue;
                for (u32 o = 0; o < GROUP * GROUP; o++) if (hold.shown[o] || (o == GROUP * GROUP / 2 && !hold.own_off)) { const double x = fabs(sq_x((int)(hold.k.square + (o / GROUP - REACH_LIT) * (u32)nc + o % GROUP - REACH_LIT), here) - X); if (x < half - hw) gap++; else on++; }
            }
        }
        CK(!sure, "a gap taken for a thing"); printf("two branches: %d lit on them or beside, %d in the gap\n", on, gap);
        test_reach = 0; test_place = 0; test_pitch = 1000u | 1000u << 16; nc = 9; n = 81; press();
    }
    {   /* 5e5. a building in the middle, a branch on both sides: the building. On one side only: the branch, and the building when pressed again at once. */
        nc = 11; n = 99; step4 = 3; lock = 1; fake_io[7] = 2; test_reach = 0; int both = 0, one = 0, again = 0, later = 0, mid = 0;
        for (int run = 0; run < 600; run++) {
            const int kind = run % 3, d0 = 2150, d1 = 2578; /* 0 both sides, 1 one side, 2 a branch in the middle too */
            for (int go = 0; go < 3; go++) {
                if (go == 1) { seqn = 0; clk += 700; hold.k.on = 0; } else press();
                int got = 0; for (int i = 0; i < 6; i++) {
                    for (int a = 0; a < n; a++) { const int x = a % 11, br = (kind == 1 ? x == 7 || x == 8 : x >= 8) || (kind != 1 && x <= 2) || (kind == 2 && x >= 4 && x <= 6); good[a] = rnd() % 100 < (br ? 90 : 70); depth[a] = (s16)((br ? d1 : d0) + (int)(rnd() % 9) - 4); }
                    got = frame((int)(rnd() % (u32)n), 2400, 85);
                }
                const int far_one = abs(got - d0) < 30; if (kind == 0 && go != 1) both += far_one; if (kind == 1) { if (go == 0) one += !far_one; if (go == 1) again += far_one; if (go == 2) later += !far_one; } if (kind == 2) mid += !far_one;
            }
        }
        printf("through branches: building %d of 400; branch on one side %d of 200, pressed again: building %d of 200, later: branch %d of 200; branch in the middle %d of 600\n", both, one, again, later, mid);
        CK(both >= 392 && again >= 190 && mid >= 594 && later >= one - 10, "through"); nc = 9; n = 81; step4 = 4; press();
    }
    {   /* 5e6. as recorded with v36: the lens is on a building, a tree in the middle is too blurred to measure. A look there, then the tree; a blank strip with
         * nothing nearer in it changes nothing, and a glimpse that turns out to be nothing leads back to the building. */
        nc = 11; n = 99; step4 = 3; lock = 1; fake_io[7] = 2; test_reach = 0; int tree = 0, none = 0, back2 = 0; const u32 looks0 = looks; u32 looks1 = 0;
        for (int run = 0; run < 600; run++) {
            const int kind = run % 3; press(); int lens = 2258, got = 0;
            for (int i = 0; i < 14; i++) {
                const int soft = lens < 2500;
                for (int a = 0; a < n; a++) { const int x = a % 11, y = a / 11, mid = x == 4 || x == 5; good[a] = rnd() % 100 < 93; depth[a] = (s16)((soft ? 2258 : 2160) + (int)(rnd() % 7) - 3);
                    if (mid) { good[a] = 0; if (kind != 1 && soft && (a + run) % 3 == 0 && y > 1 && y < 7) good[a] = 1, depth[a] = (s16)(2480 + (int)(rnd() % 160)); if (kind == 0 && !soft) good[a] = rnd() % 100 < 90, depth[a] = (s16)(2625 + (int)(rnd() % 13) - 6); } }
                got = frame((int)(rnd() % (u32)n), lens, 85); lens += lim(got - lens, 170);
            }
            if (kind == 0) tree += abs(got - 2625) < 20; if (kind == 1) none += abs(got - 2258) < 20; if (kind == 2) back2 += abs(got - 2258) < 110; if (kind == 1 && !run) looks1 = looks;
        }
        (void)looks1; printf("tree before a building: %d of 200, plain strip: building %d of 200, false glimpse: back on the building %d of 200, looks %u\n", tree, none, back2, looks - looks0);
        CK(tree >= 190 && none == 200 && back2 >= 188, "glimpse"); nc = 9; n = 81; step4 = 4; press();
    }
    {   /* 5e7. a tree as high as the frame, the camera tilts up and down over it: STICKY flows along it and stays at the middle, VERY STICKY keeps the same
         * spot of the tree as long as that is in the frame. A second tree farther in at the same distance, with a gap between, is not taken by either. */
        nc = 11; n = 99; step4 = 4; test_pitch = PITCH_X | PITCH_Y << 16; test_reach = 4 | 4 << 4; focal = 2500; fake_io[0] = fake_io[1] = 0x8000;
        for (lock = 1; lock <= 2; lock++) for (int second = 0; second < 2; second++) {
            double far_up = 0, stay = 0, wrong = 0, right = 0; int cnt = 0;
            for (int run = 0; run < 20; run++) {
                const double X = second ? 3.4 : 5.5 + (run % 5 - 2) * .3, X2 = 6.6; press(); test_place = 0; hold.g.zero[0] = hold.g.zero[1] = 0; double ty = 0, vy = 0, spot0 = 0;
                for (int i = 0; i < 60; i++) {
                    const double was = vy; vy = i > 14 ? 3.2 * sin((i - 14) * .16) * .8 : 0; ty += (was + vy) / 2 * .085; /* spread squares */
                    const double per = 1000. * 1.625 / (.0021 / 17 * 25. * 1000); fake_io[7] = 2; fake_io[0] = (u32)(0x8000 + (int)lrint(vy * per)); fake_io[1] = 0x8000;
                    const double cy = ty - .05 * vy; const u32 here = test_place;
                    for (int a = 0; a < n; a++) { const double x = sq_x(a, here); const int t1 = fabs(x - X) < .75, t2 = second && i > 8 && fabs(x - X2) < .75; good[a] = t1 || t2 || rnd() % 100 < 80; depth[a] = (s16)((t1 || t2 ? 400 : 200) + (int)(rnd() % 9) - 4); }
                    const int d = frame((int)(rnd() % (u32)n), 400, 85); const double sx = sq_x((int)hold.k.square, here), sy = sq_y((int)hold.k.square, here) + hold.k.fy / 256. * (here ? test_close[1] : 1);
                    if (i == 14) spot0 = sy + cy;
                    if (i > 16) { cnt++; right += abs(d - 400) < 20 && fabs(sx - X) < 1.3; far_up += fabs(sy - 4.5); stay += fabs(sy + cy - spot0); wrong += second && fabs(sx - X2) < 1; }
                }
            }
            (void)0; printf("tilting over a tree, lock %d%s: on it %.0f %%, from the middle %.1f squares, from its first spot %.1f, on the other tree %.0f %%\n", lock, second ? ", another beside" : "", 100 * right / cnt, far_up / cnt, stay / cnt, 100 * wrong / cnt);
            CK(right > .95 * cnt && wrong < .03 * cnt, "tree"); if (lock == 1) CK(far_up / cnt < .8, "not at the middle: %.2f", far_up / cnt); else CK(stay / cnt < .9, "left its spot: %.2f", stay / cnt);
        }
        lock = 1; test_reach = 0; test_place = 0; test_pitch = 1000u | 1000u << 16; nc = 9; n = 81; step4 = 4; fake_io[0] = 0x8000; press();
    }
    {   /* 5e4. a clock at the far end of a table, as recorded with v33: the clock, not the nearer table; a thing really in front of the table still wins */
        nc = 11; n = 99; step4 = 5; lock = 1; fake_io[7] = 2; int right = 0, near_too = 0;
        for (int run = 0; run < 400; run++) {
            const int cup = run & 1; press();
            for (int i = 0; i < 6; i++) {
                for (int a = 0; a < n; a++) { const int x = a % 11, y = a / 11; good[a] = rnd() % 100 < 75; int d = y < 3 ? 136 : y < 6 ? 146 : 146 + 10 * (y - 5); if (y >= 3 && y <= 5 && x >= 4 && x <= 6) d = 149, good[a] = 1; if (cup && y >= 4 && x >= 4 && x <= 6) d = 230, good[a] = 1; depth[a] = (s16)(d + (int)(rnd() % 7) - 3); }
                frame((int)(rnd() % (u32)n), 150, 85);
            }
            const int x = (int)hold.k.square % 11, y = (int)hold.k.square / 11; if (cup) near_too += y >= 4 && x >= 4 && x <= 6; else right += y >= 3 && y <= 5 && x >= 3 && x <= 7;
        }
        CK(right >= 190, "clock on a table: %d of 200", right); CK(near_too >= 198, "cup in front of it: %d of 200", near_too);
        printf("clock on a table: %d of 200, cup in front of it %d of 200\n", right, near_too); nc = 9; n = 81; step4 = 4; press();
    }
    /* 6. anything at all: never stuck, never out of the record */
    for (int i = 0; i < 100000; i++) {
        if (i % 1000 == 0) for (int a2 = 0; a2 < 3; a2++) ready[a2] = i / 1000 % 2;
        fake_io[7] = rnd() % 50 ? 2 : 0; fake_io[0] = rnd() % 3 ? rnd() : 0x8000; fake_io[1] = rnd() % 3 ? rnd() : 0x8000; focal = (u16)(rnd() % 9 ? 1700 + rnd() % 20000 : rnd());
        lock = (int)(rnd() % 3); if (rnd() % 20 == 0) { nc = 1 + (int)(rnd() % 13); n = nc * (1 + (int)(rnd() % 9)); }
        for (int q = 0; q < 118; q++) { good[q] = rnd() % 3 != 0; depth[q] = (s16)(rnd() * 3); }
        if (rnd() % 40 == 0) press();
        frame(rnd() % 8 ? (int)(rnd() % (u32)n) : 0x75, (int)(rnd() % 900), 20 + (int)(rnd() % 900));
        CK(hold.k.square < 0x75u, "square %u", hold.k.square); CK(hold.k.misses <= 16 && hold.k.picks <= 6, "misses %u picks %u", hold.k.misses, hold.k.picks);
    }
    }
    printf("%s: %d checks, %d failed\n", bad ? "FAIL" : "ok", checks, bad);
    return bad != 0;
}
