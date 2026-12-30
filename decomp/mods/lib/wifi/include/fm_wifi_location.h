#ifndef FM_WIFI_LOCATION_H
#define FM_WIFI_LOCATION_H

/* Task context. The caller supplies checked 71-byte Camera Remote text
 * and a NUL. The camera clock dates receipt, the text carries GPS UTC. */
int FM_WifiLocation_enabled(void);
int FM_WifiLocation_publish(const char coordinates[72]);

#endif
