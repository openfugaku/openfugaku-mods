/* Superellipse and elliptical corners, from their distance fields in floats. */
#include "focal_corner_mask.h"
#include "focal_rim_coverage.h"

#include <stdint.h>

static float m_exp2f(float x)
{
    if (x < -126.0f) return 0.0f;
    if (x > 127.0f) x = 127.0f;
    int k = (int)x - ((int)x > x);
    float f = x - (float)k;
    /* Degree-4 polynomial approximation of 2^f on [0, 1]. */
    float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * 0.0111222f)));
    union { float f; uint32_t u; } scale;
    scale.u = (uint32_t)(k + 127) << 23;
    return p * scale.f;
}

static float m_log2f(float x)
{
    union { float f; uint32_t u; } v;
    if (x <= 0.0f) return -126.0f;
    v.f = x;
    int exp = (int)((v.u >> 23) & 0xffu) - 127;
    v.u = (v.u & 0x007fffffu) | 0x3f800000u;
    /* ln(v)/ln(2) on v in [1, 2) via u = (v - 1)/(v + 1) in [0, 1/3). */
    float u = (v.f - 1.0f) / (v.f + 1.0f);
    float u2 = u * u;
    float p = 2.0f * u * (1.0f + u2 * (0.33333333f + u2 * (0.2f + u2 * 0.14285714f))) * 1.44269504f;
    return (float)exp + p;
}

static float m_powf(float base, float exp)
{
    if (base <= 0.0f) return 0.0f;
    if (exp == 2) return base * base;
    if (exp == 4) {
        const float square = base * base;
        return square * square;
    }
    return m_exp2f(exp * m_log2f(base));
}

float Focal_CornerMask_power(float exponent)
{
    return m_exp2f(__builtin_fabsf(exponent));
}

struct Focal_CornerAxis Focal_CornerMask_axis(float d, float radius, float power, int concave)
{
    const float normalized = d / radius;
    const float least = 1e-5f, value = concave ? normalized : 1 - normalized;
    const float axis = value > least ? value : least;
    const float term = m_powf(axis, power);
    return (struct Focal_CornerAxis){term, power * term / (axis * radius)};
}

void Focal_CornerMask_drawSuperellipse(const struct Focal_CornerSuperellipse *m,
                                      unsigned char *pixels, unsigned int stride)
{
    struct Focal_CornerAxis columns[FOCAL_CORNER_MASK_SIZE];
    for (unsigned int x = 0; x < m->width; ++x)
        columns[x] = Focal_CornerMask_axis(m->start + x * m->x_step, m->rx, m->power, m->concave);
    for (unsigned int y = 0; y < m->height; ++y) {
        const struct Focal_CornerAxis row =
            Focal_CornerMask_axis(m->start + y * m->y_step, m->ry, m->power, m->concave);
        for (unsigned int x = 0; x < m->width; ++x)
            pixels[y * stride + x] = Focal_CornerMask_restore(columns[x], row, m->concave) * 255 + 0.5f;
    }
}

static float clamp_unit(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

float Focal_CornerMask_ellipseCoverage(float x, float y, float rx, float ry)
{
    if (rx <= 0 || ry <= 0) return clamp_unit(x + 0.5f) * clamp_unit(y + 0.5f);
    if (x >= rx) return clamp_unit(y + 0.5f);
    if (y >= ry) return clamp_unit(x + 0.5f);
    const float u = (rx - x) / rx, v = (ry - y) / ry;
    const float gx = u / rx, gy = v / ry;
    const float grad = Focal_CornerMask__sqrtf(gx * gx + gy * gy);
    if (grad <= 0) return 1;
    const float distance = (u * u + v * v - 1) / (2 * grad);
    if (distance >= 0.71f) return 0;
    if (distance <= -0.71f) return 1;
    return Focal_rimCoverage(distance, Focal_rimAngle(gx, gy));
}

void Focal_CornerMask_drawEllipse(unsigned int width, unsigned int height, float rx, float ry,
                                  unsigned char *pixels, unsigned int stride)
{
    for (unsigned int j = 0; j < height; ++j) {
        const float y = j * (ry + 1) / (height - 1) - 0.5f;
        for (unsigned int i = 0; i < width; ++i) {
            const float x = i * (rx + 1) / (width - 1) - 0.5f;
            pixels[j * stride + i] =
                (unsigned char)((1 - Focal_CornerMask_ellipseCoverage(x, y, rx, ry)) * 255 + 0.5f);
        }
    }
}
