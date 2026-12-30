#ifndef FM_RECIPE_QR_PAYLOAD_H
#define FM_RECIPE_QR_PAYLOAD_H

#include "recipe_share.h"

#define FM_RECIPE_QR_JSON_CAPACITY FM_RECIPE_SHARE_JSON_CAPACITY
#define FM_SETTINGS_QR_ID_CAPACITY FM_RECIPE_SHARE_SETTINGS_ID_CAPACITY

struct FM_RecipeQrPayload {
    struct FM_RecipeShare share;
    char json[FM_RECIPE_QR_JSON_CAPACITY];
};

/* Returns the JSON byte count, or -1 if the URL or payload is invalid. */
int FM_RecipeQr_decodePayload(struct FM_RecipeQrPayload *work,
                             const uint8_t *url, size_t length,
                             char settings_id[FM_SETTINGS_QR_ID_CAPACITY]);

#endif
