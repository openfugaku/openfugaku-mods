#include "fm_wifi_field.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    unsigned char length = 0, out[64] = {0};
    struct FM_WifiSetupField field = {0, out, &length};
    char name[33] = "Test Hotspot";
    char key[65] = "test1234";
    FM_WifiSetup_offer(&field, name, key);
    assert(length == 12 && !memcmp(out, name, 12));
    unsigned char selected[32] = "Test Hotspot";
    field.network = selected;
    FM_WifiSetup_offer(&field, name, key);
    assert(length == 12 && !memcmp(out, name, 12));
    length = 0;
    selected[11] = 'T';
    FM_WifiSetup_offer(&field, name, key);
    assert(!length);
    selected[11] = 0;
    FM_WifiSetup_offer(&field, name, key);
    assert(!length);
    selected[11] = 't';
    FM_WifiSetup_offer(&field, name, key);
    assert(length == 8 && !memcmp(out, key, 8));
    length = 0;
    memset(selected, 'a', 32);
    memcpy(name, selected, 32);
    memset(key, 'x', 64);
    FM_WifiSetup_offer(&field, name, key);
    assert(!length);
    key[63] = 0;
    FM_WifiSetup_offer(&field, name, key);
    assert(length == 63 && !memcmp(out, key, 63) && !out[63]);
}
