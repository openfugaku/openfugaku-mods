#ifndef FM_XPP_SD_RELOAD_H
#define FM_XPP_SD_RELOAD_H

/* Private SRAM ownership starts only after native suspend on both cores. */
#define FM_XPP_SD_RELOAD_PEER   0xfff0d400
#define FM_XPP_SD_RELOAD_MASTER 0xfff0d600
#define FM_XPP_SD_RELOAD_STATE  0xfff0da80
#define FM_XPP_SD_RELOAD_STACK  0xfff0de00
#define FM_XPP_SD_RELOAD_LIMIT  0x20000

#define FM_XPP_SD_RELOAD_READY    1
#define FM_XPP_SD_RELOAD_VERIFIED 2
#define FM_XPP_SD_RELOAD_CONTEXT  0x10
#define FM_XPP_SD_RELOAD_MOUNT    0x11
#define FM_XPP_SD_RELOAD_OPEN     0x12
#define FM_XPP_SD_RELOAD_SIZE     0x13
#define FM_XPP_SD_RELOAD_READ     0x14
#define FM_XPP_SD_RELOAD_SHORT    0x15
#define FM_XPP_SD_RELOAD_CRC      0x16
#define FM_XPP_SD_RELOAD_PEER_FAILED 0x17
#define FM_XPP_SD_RELOAD_BUSY     0x18
#define FM_XPP_SD_RELOAD_ALIAS    0x19
#define FM_XPP_SD_RELOAD_PEER_CONTEXT 1
#define FM_XPP_SD_RELOAD_PEER_TIMEOUT 2
#define FM_XPP_SD_RELOAD_PEER_IRQS 3

#ifndef __ASSEMBLER__
#include <stdint.h>

struct fm_xpp_sd_reload {
    uint32_t result, size, crc32;
    uint16_t actual;
    uint16_t reserved;
    uint32_t bytes_read;
    int32_t rom_status;
    uint32_t peer_ready, master_ready;
    uint32_t peer_error;
};

/* Copy the delimited position-independent block to MASTER before entering.
 * Both cores have left the running firmware. Core 1 publishes peer_ready
 * only after it has drained its interrupts and can enter the ROM wait.
 * The caller has admitted size and crc32 of the exact card loader. */
extern const unsigned char fm_xpp_sd_reload_start[], fm_xpp_sd_reload_end[];
extern const unsigned char fm_xpp_sd_reload_peer_start[], fm_xpp_sd_reload_peer_end[];
#endif
#endif
