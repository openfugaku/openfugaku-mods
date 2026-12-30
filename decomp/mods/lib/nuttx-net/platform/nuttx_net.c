/* Public DNS, NTP and local-time entry points over the pinned sources. */
#include <nuttx/config.h>

#include <errno.h>
#include <string.h>
#include <time.h>

#include <netutils/ntpclient.h>
#include <nuttx/net/dns.h>
#include <nuttx_net.h>

#include "netdb/lib_dns.h"

int nuttx_net_dns_set_servers(const struct sockaddr *const servers[],
                              unsigned int count)
{
  unsigned int i;
  int ret;

  if (count > CONFIG_NETDB_DNSSERVER_NAMESERVERS)
    {
      return -EINVAL;
    }

  ret = dns_default_nameserver();
  if (ret < 0)
    {
      return ret;
    }

  for (i = 0; i < count; i++)
    {
      union dns_addr_u copy;
      socklen_t length;

      if (servers[i] == NULL)
        {
          return -EINVAL;
        }

      memset(&copy, 0, sizeof(copy));
      if (servers[i]->sa_family == AF_INET)
        {
          length = sizeof(struct sockaddr_in);
        }
      else if (servers[i]->sa_family == AF_INET6)
        {
          length = sizeof(struct sockaddr_in6);
        }
      else
        {
          return -EAFNOSUPPORT;
        }

      memcpy(&copy.addr, servers[i], length);
      if (servers[i]->sa_family == AF_INET && copy.ipv4.sin_port == 0)
        {
          copy.ipv4.sin_port = HTONS(DNS_DEFAULT_PORT);
        }
      else if (servers[i]->sa_family == AF_INET6 &&
               copy.ipv6.sin6_port == 0)
        {
          copy.ipv6.sin6_port = HTONS(DNS_DEFAULT_PORT);
        }

      ret = dns_add_nameserver(&copy.addr, length);
      if (ret != OK)
        {
          return ret;
        }
    }

  return OK;
}

int nuttx_net_dns_lookup(const char *hostname, struct in_addr *address,
                         unsigned int capacity, unsigned int *count)
{
  union dns_addr_u answers[CONFIG_NETDB_MAX_IP];
  unsigned int found = 0;
  unsigned int i;
  int available;
  int ret;

  if (hostname == NULL || address == NULL || count == NULL || capacity == 0)
    {
      return -EINVAL;
    }

  /* This stack is IPv4 everywhere (BSD sockets, getaddrinfo, the lookup
   * result), and the pinned resolver with the default AF_UNSPEC family
   * collects AAAA answers into the same small array before the A answers,
   * overflowing it with a crafted response. Pin the family to AF_INET. */
  ret = dns_set_queryfamily(AF_INET);
  if (ret < 0)
    {
      return ret;
    }

  available = capacity < CONFIG_NETDB_MAX_IP
              ? (int)capacity : CONFIG_NETDB_MAX_IP;
  ret = dns_query(hostname, answers, &available);
  if (ret != OK)
    {
      return ret;
    }

  for (i = 0; i < (unsigned int)available && found < capacity; i++)
    {
      if (answers[i].addr.sa_family == AF_INET)
        {
          address[found++] = answers[i].ipv4.sin_addr;
        }
    }

  *count = found;
  return found != 0 ? OK : -ENOENT;
}

int nuttx_net_ntp_sync(const char *server)
{
  struct ntpc_status_s status;
  struct timespec delay = { 0, 100000000 };
  const char *list = server != NULL ? server
                                    : CONFIG_NETUTILS_NTPCLIENT_SERVER;
  int tries;
  int ret;

  ret = ntpc_start_with_list(list);
  if (ret < 0)
    {
      return ret;
    }

  /* The daemon exits by itself once it has set the clock; it is not
   * stopped here then. ntpc_stop holds the daemon lock while it waits, and
   * the daemon takes that lock to save its samples: without a signal to
   * interrupt that wait (the shim's kill does not), stopping a daemon that is
   * about to save would wait forever. A second sync sees the earlier
   * samples at once and returns while the daemon it started finishes. */
  for (tries = 0; tries < 300; tries++)
    {
      if (ntpc_status(&status) == OK && status.nsamples != 0)
        {
          return OK;
        }

      nanosleep(&delay, NULL);
    }

  ntpc_stop();
  return -ETIMEDOUT;
}

int nuttx_net_ntp_stop(void)
{
  return ntpc_stop();
}

void nuttx_net_tzset(void)
{
  tzset();
}

struct tm *nuttx_net_localtime(const time_t *timep)
{
  return localtime(timep);
}

struct tm *nuttx_net_localtime_r(const time_t *timep, struct tm *result)
{
  return localtime_r(timep, result);
}

struct tm *nuttx_net_gmtime_r(const time_t *timep, struct tm *result)
{
  return gmtime_r(timep, result);
}

time_t nuttx_net_mktime(struct tm *tm)
{
  return mktime(tm);
}
