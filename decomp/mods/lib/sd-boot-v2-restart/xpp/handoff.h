#ifndef FM_XPP_SD_HANDOFF_H
#define FM_XPP_SD_HANDOFF_H

#define FM_XPP_SD_HANDOFF_CANCELLED 0
#define FM_XPP_SD_HANDOFF_ASLEEP    128
#define FM_XPP_SD_HANDOFF_PUBLISHED 132
#define FM_XPP_SD_HANDOFF_ERROR     136

#define FM_XPP_SD_HANDOFF_CONTEXT  1
#define FM_XPP_SD_HANDOFF_TIMEOUT  2
#define FM_XPP_SD_HANDOFF_COPY     4

/* The staged master includes its initial state. The peer follows at a
 * fixed offset and is copied only for the exact assembled length. */
#define FM_XPP_SD_HANDOFF_MASTER_BYTES 0x500

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>

struct fm_xpp_sd_handoff {
    volatile uint32_t cancelled;
    uint8_t before_asleep[FM_XPP_SD_HANDOFF_ASLEEP - sizeof(uint32_t)];
    volatile uint32_t peer_asleep;
    volatile uint32_t published;
    volatile uint32_t error;
    uint8_t after_error[64 - 3 * sizeof(uint32_t)];
} __attribute__((aligned(64)));

_Static_assert(offsetof(struct fm_xpp_sd_handoff, peer_asleep) == FM_XPP_SD_HANDOFF_ASLEEP,
               "peer shutdown acknowledgement offset");
_Static_assert(offsetof(struct fm_xpp_sd_handoff, published) == FM_XPP_SD_HANDOFF_PUBLISHED,
               "SRAM publication offset");
_Static_assert(offsetof(struct fm_xpp_sd_handoff, error) == FM_XPP_SD_HANDOFF_ERROR,
               "SRAM publication error offset");

/* The master and peer run from identity-mapped DDR after the respective
 * stock cache shutdown. The staged image is read through the uncached
 * alias. Only the peer can return, on native cancellation. */
void fm_xpp_sd_handoff_master(struct fm_xpp_sd_handoff *sync, const void *staged,
                              uint32_t peer_bytes) __attribute__((noreturn));
void fm_xpp_sd_handoff_peer(struct fm_xpp_sd_handoff *sync);
#endif
#endif
