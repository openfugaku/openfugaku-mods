"""X-T20 preview packing preserves source pixels, packed pairs, and output guards."""
from pathlib import Path
import subprocess

from decomp.tools.ninja_graph import write_if_changed
from tools.ctest.ninja import HostBuilder, HostLink, HostObject

ROOT = Path(__file__).resolve().parents[7]
MOD = Path(__file__).resolve().parents[1]
CROP_JPEG = ROOT / 'decomp/mods/lib/xpp-still/crop-jpeg'


def test_preview_packs_primary_crop_into_playback_window():
    source = MOD / 'out/tests/preview_picture.c'
    write_if_changed(source, r'''
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "fm_aspect_preview_picture.h"
#include "xpp_cpu_mapping.h"
static uint32_t pixels[320 * 240 / 2], original[320 * 240 / 2];
static uint32_t guarded[320 * 240 / 2 + 2];

static unsigned int check_encode_source(void *context, const uint32_t *source)
{
    unsigned int *calls = context;
    assert(source == guarded + 1);
    assert(source[0] != 0xdeadbeefu && source[38399] != 0xdeadbeefu);
    ++*calls;
    return 17;
}

int main(void)
{
    static unsigned int l1[4096];
    l1[0x9a] = 0x09a01402u; /* section, AP=1, TEX=1, C=B=0 */
    assert(FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09afffc0, 128));
    assert(!FM_XppCpu_identityNormalRange(l1, 0xfffffffc, 8));
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 0));
    l1[0x9a] = 0x09054c16u; /* observed identity supersection, cacheable */
    assert(FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    l1[0x9a] |= 1u << 20; /* extended physical address is not identity */
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    l1[0x9a] = 0x09054c36u; /* extended physical bits/domain */
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    l1[0x9a] = 0x09b01402u;
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    l1[0x9a] = 0x09a01002u; /* no privileged access */
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    l1[0x9a] = 0x09a01802u; /* AP[0]=0: access flag would fault with AFE */
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    l1[0x9a] = 0x09a00002u; /* strongly ordered */
    assert(!FM_XppCpu_identityNormalRange(l1, 0x09a94000, 153600));
    const uint32_t orders[] = {0x80800000u, 0x00008080u};
    const struct FM_StillJpegCanvas canvas = {320, 240, 160};
    unsigned int encode_calls = 0;
    static const struct {
        FM_StillRect crop;
        struct FM_StillJpegRectangle input, output;
    } shapes[] = {
        {{664, 0, 4672, 4000}, {36, 13, 248, 213}, {20, 0, 280, 240}}, /* 7:6 */
        {{496, 0, 5008, 4000}, {26, 13, 268, 213}, {10, 0, 300, 240}}, /* 5:4 */
        {{336, 0, 5328, 4000}, {18, 13, 284, 213}, {2, 0, 316, 240}},  /* 4:3 */
        {{200, 0, 5600, 4000}, {10, 13, 300, 213}, {0, 6, 320, 228}},  /* 7:5 */
        {{1000, 0, 4000, 4000}, {54, 13, 212, 213}, {40, 0, 240, 240}}, /* 1:1 on 3:2 */
    };
    for (unsigned order = 0; order < 2; ++order) {
        for (unsigned i = 0; i < sizeof pixels / sizeof *pixels; ++i)
            pixels[i] = 0x01020304u ^ (i * 0x01010101u);
        pixels[0] = orders[order];
        memcpy(original, pixels, sizeof pixels);
        for (unsigned shape = 0; shape < sizeof shapes / sizeof *shapes; ++shape) {
            struct FM_StillJpegRectangle input, output;
            assert(FM_AspectPreview_picture(6000, 4000, &shapes[shape].crop, &input, &output));
            assert(!memcmp(&input, &shapes[shape].input, sizeof input));
            assert(!memcmp(&output, &shapes[shape].output, sizeof output));
            guarded[0] = guarded[sizeof guarded / sizeof *guarded - 1] = 0xdeadbeefu;
            guarded[1] = guarded[38399 + 1] = 0xdeadbeefu;
            assert(FM_Still_cropResizeJpeg(pixels, guarded + 1, &canvas, pixels[0], &input, &output,
                                           check_encode_source, &encode_calls) == 17);
            assert(!memcmp(pixels, original, sizeof pixels));
            assert(guarded[0] == 0xdeadbeefu && guarded[38401] == 0xdeadbeefu);
            for (unsigned y = 0; y < 240; ++y)
                for (unsigned x = 0; x < 320; x += 2) {
                    uint32_t expected = orders[order];
                    if (y >= output.top && y < output.top + output.height &&
                        x >= output.left && x < output.left + output.width) {
                        unsigned dy = (input.height << 16) / output.height;
                        unsigned dx = (input.width << 16) / output.width;
                        unsigned row = ((2 * (y - output.top) + 1) * dy) >> 17;
                        unsigned pair = ((x - output.left + 1) * dx) >> 17;
                        expected = original[(input.top + row) * 160 + input.left / 2 + pair];
                    }
                    assert(guarded[1 + y * 160 + x / 2] == expected);
                }
        }
    }
    assert(encode_calls == 2 * sizeof shapes / sizeof *shapes);
    return 0;
}
''')
    flags = ('-std=c11', '-Wall', '-Wextra', '-Werror')
    includes = (MOD / 'include', MOD.parents[1] / 'include', CROP_JPEG / 'include', ROOT / 'decomp/mods/lib/still-passes/include', ROOT / 'decomp/mods/include')
    obj = HostObject(source, flags, includes, optional_warnings=False)
    crop_jpeg = HostObject(CROP_JPEG / 'crop_jpeg.c', flags, (CROP_JPEG / 'include',), optional_warnings=False)
    binary = HostBuilder(ROOT, cc='cc').build_check(HostLink('xt20-preview-picture', (obj, crop_jpeg)))
    subprocess.run([str(binary)], check=True)
