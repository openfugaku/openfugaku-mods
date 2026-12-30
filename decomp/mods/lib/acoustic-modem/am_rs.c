/* Reed-Solomon decoding over GF(256) with primitive polynomial 0x11d, first
 * consecutive root a^0 (SPEC 3): syndromes by Horner, Berlekamp-Massey for the
 * error locator, Chien search for the positions, Forney for the magnitudes, and
 * a final syndrome check so a miscorrection is reported as a failure. */
#include <string.h>

#include "am_private.h"

#define AM_RS_MAX_NSYM 64   /* robust profile at MAX_PAYLOAD 180 needs 46 */

static uint8_t gf_mul(const struct am_gf *gf, uint8_t a, uint8_t b)
{
    int t;
    if (a == 0 || b == 0) return 0;
    t = (int)gf->log[a] + (int)gf->log[b];
    if (t >= 255) t -= 255;
    return gf->exp[t];
}

static uint8_t gf_inv(const struct am_gf *gf, uint8_t a)
{
    int t = 255 - (int)gf->log[a];
    if (t == 255) t = 0; /* a == 1 */
    return gf->exp[t];
}

void am_gf_init(struct am_gf *gf)
{
    int i;
    unsigned v = 1;
    for (i = 0; i < 255; i++) {
        gf->exp[i] = (uint8_t)v;
        gf->log[v] = (uint8_t)i;
        v <<= 1;
        if (v & 0x100) v ^= 0x11d;
    }
    gf->log[0] = 0;
}

static uint8_t gf_eval(const struct am_gf *gf, const uint8_t *coef, int degree, uint8_t x)
{
    uint8_t v = 0;
    int i;
    for (i = degree; i >= 0; i--) v = gf_mul(gf, v, x) ^ coef[i];
    return v;
}

int am_rs_decode(struct am_gf *gf, uint8_t *cw, int n, int nsym, int *corrected)
{
    uint8_t synd[AM_RS_MAX_NSYM];
    uint8_t locator[AM_RS_MAX_NSYM + 1];
    uint8_t prev[AM_RS_MAX_NSYM + 1];
    uint8_t saved[AM_RS_MAX_NSYM + 1];
    uint8_t omega[AM_RS_MAX_NSYM + 1];
    uint8_t root_pos[AM_RS_MAX_NSYM];
    uint8_t root_x[AM_RS_MAX_NSYM];
    int degree, errors = 0, i, j, any = 0;

    if (n <= nsym || nsym <= 0 || nsym > AM_RS_MAX_NSYM || n > 255) return -1;

    /* Syndromes S_i = c(a^i), highest degree first. */
    for (i = 0; i < nsym; i++) {
        uint8_t x = gf->exp[i];
        uint8_t s = 0;
        for (j = 0; j < n; j++) s = gf_mul(gf, s, x) ^ cw[j];
        synd[i] = s;
        any |= s;
    }
    if (!any) {
        if (corrected) *corrected = 0;
        return 0;
    }

    /* Berlekamp-Massey. */
    for (i = 0; i <= AM_RS_MAX_NSYM; i++) locator[i] = prev[i] = 0;
    locator[0] = prev[0] = 1;
    degree = 0;
    {
        int shift = 1;
        uint8_t last = 1;
        for (i = 0; i < nsym; i++) {
            uint8_t d = synd[i];
            uint8_t scale;
            for (j = 1; j <= degree; j++) d ^= gf_mul(gf, locator[j], synd[i - j]);
            if (d == 0) {
                shift++;
                continue;
            }
            scale = gf_mul(gf, d, gf_inv(gf, last));
            if (2 * degree <= i) {
                memcpy(saved, locator, sizeof saved);
                for (j = 0; j + shift <= nsym; j++)
                    locator[j + shift] ^= gf_mul(gf, scale, prev[j]);
                degree = i + 1 - degree;
                memcpy(prev, saved, sizeof prev);
                last = d;
                shift = 1;
            } else {
                for (j = 0; j + shift <= nsym; j++)
                    locator[j + shift] ^= gf_mul(gf, scale, prev[j]);
                shift++;
            }
        }
    }
    if (2 * degree > nsym || degree == 0) return -1;

    /* Chien search: byte position p has degree d = n-1-p and locator a^d; it is
     * in error when the locator polynomial vanishes at a^-d. */
    for (i = 0; i < n; i++) {
        int d = n - 1 - i;
        uint8_t xinv = gf->exp[(255 - d % 255) % 255];
        if (gf_eval(gf, locator, degree, xinv) == 0) {
            if (errors >= degree) return -1;
            root_pos[errors] = (uint8_t)i;
            root_x[errors] = gf->exp[d % 255];
            errors++;
        }
    }
    if (errors != degree) return -1;

    /* omega = S(x) * locator(x) mod x^nsym */
    for (i = 0; i < nsym; i++) {
        uint8_t t = 0;
        for (j = 0; j <= i; j++) {
            int k = i - j;
            if (k > degree) continue;
            t ^= gf_mul(gf, synd[j], locator[k]);
        }
        omega[i] = t;
    }

    /* Forney: e = X * omega(1/X) / locator'(1/X). */
    for (i = 0; i < errors; i++) {
        int d = n - 1 - root_pos[i];
        uint8_t xinv = gf->exp[(255 - d % 255) % 255];
        uint8_t om = gf_eval(gf, omega, nsym - 1, xinv);
        uint8_t der = 0;
        uint8_t power = 1;
        for (j = 1; j <= degree; j++) {
            if (j & 1) der ^= gf_mul(gf, locator[j], power);
            power = gf_mul(gf, power, xinv);
        }
        if (der == 0) return -1;
        cw[root_pos[i]] ^= gf_mul(gf, root_x[i], gf_mul(gf, om, gf_inv(gf, der)));
    }

    /* A corrected word must have zero syndromes. */
    for (i = 0; i < nsym; i++) {
        uint8_t x = gf->exp[i];
        uint8_t s = 0;
        for (j = 0; j < n; j++) s = gf_mul(gf, s, x) ^ cw[j];
        if (s) return -1;
    }
    if (corrected) *corrected = errors;
    return 0;
}
