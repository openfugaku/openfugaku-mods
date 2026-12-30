/* Station Wi-Fi occurrences stock reports only to its log (README.md). */
#ifndef FM_WIFI_EVENTS_H
#define FM_WIFI_EVENTS_H

/* How often a network has refused the key: the access point ended a WPA
 * handshake that the key's check failed. It counts up from boot; a join
 * compares it with the count when it began. */
unsigned int FM_wifiKeyRefusals(void);

#endif
