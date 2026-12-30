#include "fm_wifi_field.h"
#include <string.h>

void FM_WifiSetup_offer(const struct FM_WifiSetupField *field,
                        const char network[33], const char *password)
{
    if (*field->length || !network[0]) return;
    if (field->network && memcmp(field->network, network, 32)) return;
    /* The manual editor handles ASCII. A scanned SSID can be UTF-8. */
    const char *text = field->network ? password : network;
    unsigned int n = 0, limit = field->network ? 63 : 32;
    while (n < limit && text[n] >= ' ' && text[n] <= '~') ++n;
    if (text[n] || (field->network && n < 8)) return;
    memcpy(field->text, text, n);
    *field->length = n;
}
