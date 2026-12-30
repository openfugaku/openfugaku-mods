#include "sd_card.h"

#define SDHCI_INTERFACE_CONTROL 0x0028u
#define SDHCI_HANDSHAKE_CONTROL 0x002cu
/* Interface control bits the X-E5's SD start sets once the card answers. */
#define SDHCI_TRANSFER_BITS 0x00c2u
/* Handshake control: enable, then the identification divider 0xfa with enable; bit 1 reports the
 * clock stable, bit 2 turns it on to the card. */
#define SDHCI_CLOCK_ENABLE 0x0001u
#define SDHCI_CLOCK_IDENTIFICATION 0xfa01u
#define SDHCI_CLOCK_STABLE 0x0002u
#define SDHCI_CLOCK_CARD 0x0004u
#define SDHCI_CLOCK_POLLS 1000u

struct sd_inherited_result sd_card_initialize_inherited(uintptr_t host_base, uint32_t poll_limit,
                                                        sd_wait_fn delay, void *delay_context,
                                                        struct sd_card *card)
{
    int result = sd_host_reset_lines(host_base, delay, delay_context);
    if (result) return (struct sd_inherited_result){SD_INHERITED_LINES, result};
    volatile uint16_t *clock = (volatile uint16_t *)(host_base + SDHCI_HANDSHAKE_CONTROL);
    *clock = SDHCI_CLOCK_ENABLE;
    *clock = SDHCI_CLOCK_IDENTIFICATION;
    for (unsigned i = 0; i < SDHCI_CLOCK_POLLS && !(*clock & SDHCI_CLOCK_STABLE); ++i)
        delay(delay_context, 1);
    if (!(*clock & SDHCI_CLOCK_STABLE))
        return (struct sd_inherited_result){SD_INHERITED_CLOCK, SD_HOST_HANDSHAKE_TIMEOUT};
    *clock |= SDHCI_CLOCK_CARD;
    result = sd_card_initialize(host_base, poll_limit, delay, delay_context, card, 0, 0);
    if (result) return (struct sd_inherited_result){SD_INHERITED_CARD, result};
    *(volatile uint16_t *)(host_base + SDHCI_INTERFACE_CONTROL) |= SDHCI_TRANSFER_BITS;
    return (struct sd_inherited_result){SD_INHERITED_READY, 0};
}
