/* Optional FUJIMOD/NETWORKS.JSN card adapter over lib/cardio. The whole
 * struct must live in X70_SHARED storage because the stock storage task
 * writes the job. */
#ifndef X70_WIFI_CARD_H
#define X70_WIFI_CARD_H

#include "x70_wifi_control.h"
#include "fm_cardio.h"

struct x70_wifi_networks_card {
    struct FM_CardioJob job;
    volatile int state;             /* 0 idle, 1 loading, 2 saving, 3 done, 4 failed */
    int error;
    FM_CardioMedium medium;         /* the SD card the list was read from; a save goes to it */
    /* Optional cache handoff for bodies where the caller owns DMA sync.
     * The supplied buffer occupies whole cache lines. Nonzero on success. */
    int (*transfer)(void *buffer, unsigned size, int received);
    char text[X70_WIFI_NETWORKS_TEXT_MAX] __attribute__((aligned(64)));
};

int x70_wifi_networks_card_load(struct x70_wifi_networks_card *card);
/* Load first: the save is for the SD card of the last load. */
int x70_wifi_networks_card_save(struct x70_wifi_networks_card *card);
/* 1 when the job finished, 0 while in flight, negative on failure. */
int x70_wifi_networks_card_poll(struct x70_wifi_networks_card *card);

#endif
