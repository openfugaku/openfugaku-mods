/* Identify NAND by its section table; never infer firmware identity from stage 1. */
#include "rom_nand.h"
#include "boot_identity.generated.h"
#include "mbedtls/sha256.h"
#include <string.h>

static unsigned int half(unsigned int word)
{ return ((word >> 4) & 0xf000u) | (word & 0xfffu); }

const char *fm_stage2_identify(void)
{
    const volatile unsigned int *image = (const volatile unsigned int *)0x40000000u;
    unsigned int chip = fm_nand_chip(), shift, at, offset = 0, found = 0;
    unsigned int block, ordinal, page, i;
    unsigned int table[256] __attribute__((aligned(32)));
    unsigned char digest[32];
    if (chip > 3)
        return 0;
    shift = fm_nand_block_shift(chip);
    /* The catalog bounds the stage-1 reservation. Small-page bodies place
     * executable code after their first erase block, so scan the whole span. */
    for (at = 0; at + 24 <= FM_STAGE1_SCAN_BYTES; at += 4) {
        const volatile unsigned int *p = image + at / 4;
        if (p[0] != 0xe92d4800u || p[1] != 0xe28db004u
            || (p[2] & 0xfff0f000u) != 0xe3000000u
            || (p[3] & 0xfff0f000u) != 0xe3400000u
            || (p[4] & 0xfff0f000u) != 0xe3001000u
            || (p[5] & 0xfff0f000u) != 0xe3401000u)
            continue;
        offset = half(p[2]) | half(p[3]) << 16;
        ++found;
    }
    if (found != 1 || offset & ((1u << shift) - 1u))
        return 0;
    fm_nand_initialize(chip);
    /* Section offsets count good blocks, as in stock's block reader. */
    for (block = 0, ordinal = 0; block < 0x800; ++block) {
        if (fm_nand_probe(chip, block) != 0)
            continue;
        if (ordinal++ == offset >> shift)
            break;
    }
    if (block == 0x800)
        return 0;
    if (chip == 0) {
        if (fm_nand_sector(chip, table, block, 0) != 0
            || fm_nand_sector(chip, table + 128, block, 1) != 0)
            return 0;
    } else {
        /* ROM nand_load_blocks_dma (0x80000dec) programs a sector count
         * and RX DMA. Transfer just the table's two sectors, not a block. */
        page = block << (chip == 1 ? 6 : chip == 2 ? 7 : 8);
        FM_REG(0xfff528a0u) = 0x401000u;
        FM_REG(0xfff528a4u) = (unsigned int)table | 0x40000000u;
        FM_REG(0xfff528a8u) = sizeof table;
        FM_REG(0xfff52884u) = 0x10001u;
        FM_REG(0xfff520e8u) = 0x10003u;
        FM_REG(0xfff5201cu) = 0x300002u;
        FM_REG(0xfff52004u) = 0x100u;
        FM_REG(0xfff52018u) = 0x8003u;
        FM_REG(0xfff52020u) = 0;
        FM_REG(0xfff52024u) = page;
        FM_REG(0xfff52058u) = 512u;
        i = (FM_REG(0xfff52008u) & 0xff77e000u) | 0x13b3u;
        FM_REG(0xfff52008u) = i;
        FM_REG(0xfff52008u) = i | 0x800000u;
        for (i = 0; i < 1000000u && !(FM_REG(0xfff52054u) & 1u); ++i) {}
        if (i == 1000000u)
            return 0;
        FM_REG(0xfff52054u) = 0xe0001u;
        if (FM_REG(0xfff52004u) & 0x100u)
            return 0;
    }
    if (mbedtls_sha256((const unsigned char *)table, sizeof table, digest, 0) != 0)
        return 0;
    for (i = 0; i < sizeof fm_boot_identities / sizeof fm_boot_identities[0]; ++i)
        if (fm_boot_identities[i].offset == offset
            && memcmp(digest, fm_boot_identities[i].digest, sizeof digest) == 0)
            return fm_boot_identities[i].firmware;
    return 0;
}
