#include <stdint.h>
#include "x70mod.h"
#include "fm_hook.h"

#ifndef __SOFTFP__
#pragma GCC target("general-regs-only")
#endif

/* MakerNote 0x3810: the unused UI codec byte at job+0x9d8 says AVC even
 * when the encoder and muxer latched HEVC. Compare their session byte
 * instead. Stock emits 0x10004 for HEVC, 0x10005 for AVC. */
FM_ARM32_THUNK __attribute__((used)) static void hevc_mvtg_codec(void)
{
    __asm__ volatile(
        "add r3, r4, #0xa000\n"
        "ldrb r3, [r3, #0xa4a]\n"
        "cmp r3, #1\n"
        FM_RESUME_AT(movie_mvtg_codec, 8));
}
FM_HOOK_LONG_BRANCH(movie_mvtg_codec, hevc_mvtg_codec);

enum { FUJI_HEVC = 0x10004, FUJI_AVC = 0x10005 };

/* Native parser output is host-endian except for FourCCs and NAL bytes.
 * 0x42be238 stages one length-prefixed unit per slot. Only admit the
 * camera layout: one bounded VPS, SPS and PPS, in that order. */
static int camera_main10(const unsigned char *track)
{
    if (*(const unsigned int *)(track + 0x23c) != 0x31637668u || /* hvc1 */
        *(const unsigned int *)(track + 0x294) != 0x43637668u || /* hvcC */
        track[0x298] != 1 || (track[0x299] & 31) != 2 ||
        (track[0x2ad] & 3) != 1 || (track[0x2ae] & 7) != 2 ||
        (track[0x2af] & 7) != 2 || track[0x2b8] != 3)
        return 0;

    unsigned int size = 8 + 23;
    for (unsigned int i = 0; i < 3; ++i) {
        const unsigned short *array = (const unsigned short *)(track + 0x2ba + 0x40c * i);
        unsigned int bytes = array[2];
        const unsigned char *nal = (const unsigned char *)(array + 3);
        if ((array[0] & 63) != 32 + i || array[1] != 1 || bytes < 3 || bytes > 256 ||
            nal[0] != 2 * (32 + i) || nal[1] != 1)
            return 0;
        size += 5 + bytes;
    }
    return size == *(const unsigned int *)(track + 0x290);
}

/* Reached only after the native stream-name and parse checks. Earlier
 * recordings have a stale AVC MakerNote; correct the parsed copy only.
 * Returning -1 retains the native unsupported-file path. */
__attribute__((used)) static int hevc_file_status(unsigned char *header, unsigned int codec)
{
    unsigned int *tag = (unsigned int *)(header + 0x53c);
    if (codec != 2) return *tag == FUJI_AVC ? 0 : -1;
    if ((*tag != FUJI_HEVC && *tag != FUJI_AVC) ||
        !camera_main10(*(const unsigned char **)(header + 0xc)))
        return -1;
    *tag = FUJI_HEVC;
    return 0;
}

FM_ARM32_THUNK __attribute__((used)) static void hevc_file_check(void)
{
    __asm__ volatile(
        "ldr r0, [r4, #0x18]\n"
        "ldrb r1, [r4, #0xd]\n"
        "push {r4, lr}\n"
        FM_ARM32_ALIGN_SP_
        "bl hevc_file_status\n"
        FM_ARM32_RESTORE_SP_
        "pop {r4, lr}\n"
        "mov r6, r0\n"
        FM_RESUME_AT(play_file_codec_check, 8));
}
FM_HOOK_LONG_BRANCH(play_file_codec_check, hevc_file_check);

/* The album's second check compares against 0x10005 in r2. Accept
 * 0x10004 as well without touching the tag or skipping thumbnail checks. */
FM_ARM32_THUNK __attribute__((used)) static void hevc_album_check(void)
{
    __asm__ volatile(
        "ldr r1, [r0, #0x53c]\n"
        "orr r1, r1, #1\n"
        "cmp r1, r2\n"
        FM_RESUME_AT(play_album_codec_check, 8));
}
FM_HOOK_LONG_BRANCH(play_album_codec_check, hevc_album_check);
