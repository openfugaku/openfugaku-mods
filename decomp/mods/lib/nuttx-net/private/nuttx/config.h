/* Freestanding NuttX configuration for the pinned DNS, NTP and local-time
 * sources.  The camera binds the platform hooks declared in
 * <fm_nuttx_net_platform.h>; host tests provide them in tests/host_platform.c.
 */
#ifndef NUTTX_NET_NUTTX_CONFIG_H
#define NUTTX_NET_NUTTX_CONFIG_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <stdbool.h>
#include <time.h>

#include <fm_nuttx_net_platform.h>

#define FAR
#define CODE
#define begin_packed_struct
#define end_packed_struct __attribute__((packed))

#define TRUE 1
#define FALSE 0
#define OK 0
#define ERROR (-1)

#ifndef MAX
#  define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
#ifndef MIN
#  define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef nitems
#  define nitems(array) (sizeof(array) / sizeof((array)[0]))
#endif

#define get_errno() errno
#define set_errno(e) (errno = (int)(e))

/* Route NuttX's libc-internal names to the library's small adapter, so the
 * camera build needs only the allocator and clock hooks from its platform.
 */
#undef malloc
#undef calloc
#undef free
#undef strdup
#undef qsort
#undef getenv
#undef strlcpy
#undef access
#undef clock_settime
#define malloc fm_nuttx_net_malloc
#define calloc fm_nuttx_net_calloc
#define free fm_nuttx_net_free
#define strdup fm_nuttx_net_strdup
#define qsort fm_nuttx_net_qsort
#define getenv fm_nuttx_net_getenv
#define strlcpy fm_nuttx_net_strlcpy
#define access fm_nuttx_net_access
#define clock_settime fm_nuttx_net_clock_settime

/* NuttX spells these as value macros; the host headers define assignment
 * macros with the same names.
 */
#undef HTONS
#undef HTONL
#undef NTOHS
#undef NTOHL
#define HTONS(x) htons((uint16_t)(x))
#define HTONL(x) htonl((uint32_t)(x))
#define NTOHS(x) ntohs((uint16_t)(x))
#define NTOHL(x) ntohl((uint32_t)(x))

#ifndef SOCK_CLOEXEC
#  define SOCK_CLOEXEC 0
#endif

/* The resolver keeps three nameservers: the DHCP lease's two, then
 * 1.1.1.1.
 */
#define CONFIG_NET_IPv4 1
#define CONFIG_NET_IPv6 1
#define CONFIG_NET_SOCKOPTS 1
#define CONFIG_NET_IP 1
#define CONFIG_NETDB_DNSCLIENT 1
#define CONFIG_NETDB_DNSSERVER_NAMESERVERS 3
#ifndef CONFIG_NETDB_DNSCLIENT_RETRIES
#  define CONFIG_NETDB_DNSCLIENT_RETRIES 3
#endif
#ifndef CONFIG_NETDB_DNSCLIENT_RECV_TIMEOUT
#  define CONFIG_NETDB_DNSCLIENT_RECV_TIMEOUT 3
#endif
#ifndef CONFIG_NETDB_DNSCLIENT_MAX_TIMEOUT
#  define CONFIG_NETDB_DNSCLIENT_MAX_TIMEOUT 30
#endif
#define CONFIG_NETDB_DNSCLIENT_ENTRIES 0
#define CONFIG_NETDB_DNSCLIENT_LIFESEC 3600
#define CONFIG_NETDB_DNSCLIENT_NAMESIZE 64
#define CONFIG_NETDB_DNSCLIENT_MAXRESPONSE 512
#define CONFIG_NETDB_MAX_IPv4ADDR 8
#define CONFIG_NETDB_MAX_IPv6ADDR 8
#define CONFIG_NETDB_MAX_IP 8
#define CONFIG_NETDB_MAX_ALTNAMES 0
#define CONFIG_LIBC_NETDB 1
#define CONFIG_LIBC_LOCALTIME 1
/* NuttX's POSIX-rule builder starts its transition table at 1770 for a
 * signed 64-bit time_t.  1,200 entries cover 1770 through 2171, enough for
 * the builder to set its 400-year goback/goahead repeat flags.
 */
#define TZ_MAX_TIMES 1200
#define TZ_MAX_TYPES 20

/* One-shot NTP client: five samples, three retries, a 2-second socket
 * timeout and the standard NTP port.
 */
#ifndef CONFIG_NETUTILS_NTPCLIENT_NUM_SAMPLES
#  define CONFIG_NETUTILS_NTPCLIENT_NUM_SAMPLES 5
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_RETRIES
#  define CONFIG_NETUTILS_NTPCLIENT_RETRIES 3
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_TIMEOUT_MS
#  define CONFIG_NETUTILS_NTPCLIENT_TIMEOUT_MS 2000
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_PORTNO
#  define CONFIG_NETUTILS_NTPCLIENT_PORTNO 123
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_SERVER
#  define CONFIG_NETUTILS_NTPCLIENT_SERVER "time.cloudflare.com"
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_SERVERPRIO
#  define CONFIG_NETUTILS_NTPCLIENT_SERVERPRIO 90
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_STACKSIZE
#  define CONFIG_NETUTILS_NTPCLIENT_STACKSIZE 2048
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_SIGWAKEUP
#  define CONFIG_NETUTILS_NTPCLIENT_SIGWAKEUP 10
#endif
#ifndef CONFIG_NETUTILS_NTPCLIENT_POLLDELAYSEC
#  define CONFIG_NETUTILS_NTPCLIENT_POLLDELAYSEC 60
#endif

#define NSEC_PER_SEC 1000000000L
#define NSEC_PER_MSEC 1000000L

#endif /* NUTTX_NET_NUTTX_CONFIG_H */
