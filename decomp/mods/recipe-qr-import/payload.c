#include "payload.h"
#include <string.h>

int FM_RecipeQr_decodePayload(struct FM_RecipeQrPayload *work,
                              const uint8_t *url, size_t length,
                              char settings_id[FM_SETTINGS_QR_ID_CAPACITY])
{
    if (!work)
        return -1;
    return FM_RecipeShare_decodeUrl(&work->share, url, length,
                                    work->json, sizeof(work->json),
                                    settings_id);
}
