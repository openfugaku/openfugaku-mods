#ifndef FM_RECIPE_QR_EXPORT_H
#define FM_RECIPE_QR_EXPORT_H

#include <stdint.h>

/* Packed Nayuki modules for version 40, preceded by the side length. */
#define FM_RECIPE_QR_CAPACITY (1 + (177 * 177 + 7) / 8)
#define FM_RECIPE_QR_URL_PREFIX "https://fujimod.com/recipe#?v1="
#define FM_RECIPE_QR_MAX_JSON_BYTES 2048

struct FM_RecipeQrExport {
    int (*encode)(char *json, int length, uint8_t output[FM_RECIPE_QR_CAPACITY]);
};

int FM_RecipeQr_encode(char *json, int length, uint8_t output[FM_RECIPE_QR_CAPACITY]);
int FM_RecipeQr_registerDrawer(void);
const uint8_t *FM_RecipeQr_acquireModules(unsigned int serial);
void FM_RecipeQr_releaseModules(void);

#endif
