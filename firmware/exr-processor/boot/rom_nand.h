/* EXR II ROM NAND interface. Addresses are generated from the ROM catalog. */
#ifndef FM_ROM_NAND_H
#define FM_ROM_NAND_H
#include "rom_facts.generated.h"
typedef unsigned int fm_u32;
#define FM_REG(a) (*(volatile fm_u32 *)(a))
static unsigned int fm_nand_chip(void) { return FM_REG(0xfff98000u) & 7u; }
static unsigned int fm_nand_block_shift(unsigned int chip)
{ return chip == 0 ? 14 : chip == 1 ? 17 : chip == 2 ? 19 : 21; }
static void fm_nand_initialize(unsigned int chip)
{ ((void (*)(unsigned int))FM_ROM_NAND_INITIALIZE)(chip); }
static int fm_nand_probe(unsigned int chip, unsigned int block)
{ return ((int (*)(unsigned int, unsigned int))FM_ROM_NAND_PROBE)(chip, block); }
static int fm_nand_sector(unsigned int chip, void *out, unsigned int block, unsigned int page)
{ return ((int (*)(unsigned int, void *, unsigned int, unsigned int))FM_ROM_NAND_READ)(chip, out, block, page); }
#endif
