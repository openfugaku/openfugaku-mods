#ifndef FM_WIFI_FIELD_H
#define FM_WIFI_FIELD_H

/* Synchronous, before first draw. A null network requests an SSID (32
 * bytes). Otherwise the network is a zero-padded 32-byte SSID and the
 * empty field accepts up to 63 WPA passphrase bytes. Return the number
 * written through length. Do not retain the pointers or start I/O. */
struct FM_WifiSetupField {
    const unsigned char *network;
    unsigned char *text;
    unsigned char *length;
};

/* Both strings are terminated. The SSID occupies 33 zero-padded bytes. */
void FM_WifiSetup_offer(const struct FM_WifiSetupField *field,
                        const char network[33], const char *password);
#endif
