/* DNS, NTP and POSIX local time for mods. */
#ifndef NUTTX_NET_H
#define NUTTX_NET_H

#include <netinet/in.h>
#include <stddef.h>
#include <time.h>

struct sockaddr;

/* Replace the resolver's nameserver list.  Entries are copied; a zero port
 * means DNS_DEFAULT_PORT.  The list holds at most three servers.
 */
int nuttx_net_dns_set_servers(const struct sockaddr *const servers[],
                              unsigned int count);

/* Resolve HOSTNAME to IPv4 addresses.  Returns zero and the number written
 * to COUNT, or a negated errno value.
 */
int nuttx_net_dns_lookup(const char *hostname, struct in_addr *address,
                         unsigned int capacity, unsigned int *count);

/* Query one NTP server and set the clock through
 * fm_nuttx_net_clock_settime.  NULL uses CONFIG_NETUTILS_NTPCLIENT_SERVER.
 * Runs the NuttX one-shot client to completion.
 */
int nuttx_net_ntp_sync(const char *server);

/* Stop a running NTP client. */
int nuttx_net_ntp_stop(void);

/* Set the POSIX TZ string read by tzset(); NULL restores UTC. */
void nuttx_net_set_timezone(const char *tz);

void nuttx_net_tzset(void);
struct tm *nuttx_net_localtime(const time_t *timep);
struct tm *nuttx_net_localtime_r(const time_t *timep, struct tm *result);
struct tm *nuttx_net_gmtime_r(const time_t *timep, struct tm *result);
time_t nuttx_net_mktime(struct tm *tm);

#endif /* NUTTX_NET_H */
