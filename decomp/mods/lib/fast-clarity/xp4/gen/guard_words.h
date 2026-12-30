/* Our versions of DSP program 7: what each does with the pictures (RWBM_, G5_, G8_), and where its words go in the program (_run: first word, count).  The words themselves, packed: g5_lz.bin, g8_lz.bin, gk_lz.bin */
#define RWBM_E3_AT 0x2563A000u
#define RWBM_TABLE_BYTES 0x120u
#define RWBM_TABLE_WORDS 0x48u
#define RWBM_BANDS 0x24u
#define RWBM_BANDS_FEW 0x21u
#define RWBM_BAND_ROWS 0x80u
#define RWBM_BLOCKS0 0x35u
#define RWBM_BLOCKS1 0x34u
#define RWBM_MAP_LIMIT 0x80u
#define RWBM_ROWS 0x1200u
#define RWBM_FEW 0x1080u
#define RWBM_SKIP 0xC0u
#define RWBM_MAX_WORDS 0x980u
#define RWBM_IDM_MESSAGES 0x448u
#define RWBM_IDM_LAST1 0x400u
#define RWBM_IDM_LAST 0x410u
#define RWBM_E4_FROM_E3 0x600000u
#define RWBM_MAP_BELOW_E3 0x600000u
#define RWBM_TABLE_BELOW_E3 0x42C000u
#define RWBM_MESSAGES 0x2409u
#define RWBM_LAST1_FROM_O 0x3A7B204u
#define RWBM_LAST_FROM_O 0x3A7E600u
#define RWBM_E4_FROM_E3_FEW 0x5E2C00u
#define RWBM_MAP_BELOW_E3_FEW 0x613800u
#define RWBM_TABLE_BELOW_E3_FEW 0x453000u
#define RWBM_MESSAGES_FEW 0x2109u
#define RWBM_LAST1_FROM_O_FEW 0x359B204u
#define RWBM_LAST_FROM_O_FEW 0x359E600u
#define RWBM_A_AT 0x2023A000u
#define RWBM_O_AT 0x2623A000u
#define RWBM_PITCH_MAP 0x680u
#define RWBM_PITCH_E4 0x680u
#define RWBM_PITCH_E3 0xD00u
#define RWBM_ROWS_E3 0x480u
#define RWBM_ROWS_E4 0x240u
#define RWBM_ROWS_MAP 0x480u
#define RWBM_TABLE_BEHIND_MAP 0x1D4000u
#define G5_NEW 0x719adbd0u
#define G5_MSGS 0x2403u
#define G5_RUNS 10u
static const unsigned short g5_run[G5_RUNS][2] = {{0x9b0, 3}, {0x9c0, 164}, {0xc54, 3}, {0x1170, 2}, {0x1600, 28}, {0x19d8, 2}, {0x4b20, 16}, {0x4b64, 3}, {0x5950, 56}, {0x5a38, 2}};
#define G8_SUM 0xe2388d26u
#define G8_MSGS 0x2409u
#define G8_RUNS 15u
static const unsigned short g8_run[G8_RUNS][2] = {{0x300, 232}, {0x6ac, 1}, {0x9b0, 3}, {0x9c0, 956}, {0x18b8, 2}, {0x19d8, 2}, {0x1a40, 116}, {0x1c18, 2}, {0x3a40, 2}, {0x3a50, 1044}, {0x4aa8, 2}, {0x4b20, 16}, {0x4b64, 3}, {0x5950, 44}, {0x5a04, 3}};
#define GK_RUNS 11u
static const unsigned short gk_run[GK_RUNS][2] = {{0x1170, 2}, {0x19d8, 2}, {0x3a40, 2}, {0x3a50, 4}, {0x3a68, 2}, {0x4390, 2}, {0x43a0, 134}, {0x45bc, 217}, {0x492c, 1}, {0x4b20, 16}, {0x4b64, 3}};
static const unsigned int g8_lz[] = {
#include "g8_lz.words"           /* g8_lz.bin, as numbers (generate.py) */
};
static const unsigned int g5_lz[] = {
#include "g5_lz.words"           /* g5_lz.bin, as numbers (generate.py) */
};
static const unsigned int gk_lz[] = {
#include "gk_lz.words"           /* gk_lz.bin, as numbers (generate.py) */
};
