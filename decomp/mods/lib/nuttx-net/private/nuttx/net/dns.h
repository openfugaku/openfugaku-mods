/* DNS message and resolver declarations, reduced from NuttX 13.1.0
 * include/nuttx/net/dns.h (BSD-3-Clause); see the library README.
 */
#ifndef NUTTX_NET_NUTTX_NET_DNS_H
#define NUTTX_NET_NUTTX_NET_DNS_H

#include <nuttx/config.h>

#include <sys/socket.h>
#include <netinet/in.h>

#include <nuttx/net/netconfig.h>

#define DNS_CLASS_IN 1
#define DNS_CLASS_CH 3
#define DNS_CLASS_HS 4
#define DNS_CLASS_QNONE 254
#define DNS_CLASS_QANY 255

#define DNS_RECTYPE_A 1
#define DNS_RECTYPE_NS 2
#define DNS_RECTYPE_CNAME 5
#define DNS_RECTYPE_SOA 6
#define DNS_RECTYPE_PTR 12
#define DNS_RECTYPE_MX 15
#define DNS_RECTYPE_TXT 16
#define DNS_RECTYPE_AAAA 28
#define DNS_RECTYPE_SRV 33
#define DNS_RECTYPE_ALL 255

#define DNS_FLAG1_RESPONSE 0x80
#define DNS_FLAG1_OPCODE_STATUS 0x10
#define DNS_FLAG1_OPCODE_INVERSE 0x08
#define DNS_FLAG1_OPCODE_STANDARD 0x00
#define DNS_FLAG1_AUTHORATIVE 0x04
#define DNS_FLAG1_TRUNC 0x02
#define DNS_FLAG1_RD 0x01

#define DNS_FLAG2_RA 0x80
#define DNS_FLAG2_ERR_MASK 0x0f
#define DNS_FLAG2_ERR_NONE 0x00
#define DNS_FLAG2_ERR_NAME 0x03

#define DNS_DEFAULT_PORT 53

begin_packed_struct struct dns_header_s
{
  uint16_t id;
  uint8_t flags1;
  uint8_t flags2;
  uint16_t numquestions;
  uint16_t numanswers;
  uint16_t numauthrr;
  uint16_t numextrarr;
} end_packed_struct;

begin_packed_struct struct dns_question_s
{
  uint16_t type;
  uint16_t class;
} end_packed_struct;

#define DNS_ANSWER_HEADER_SIZE 10

begin_packed_struct struct dns_answer_s
{
  uint16_t type;
  uint16_t class;
  uint16_t ttl[2];
  uint16_t len;

  union
  {
#ifdef CONFIG_NET_IPv4
    struct in_addr ipv4;
#endif
#ifdef CONFIG_NET_IPv6
    struct in6_addr ipv6;
#endif
  } u;
} end_packed_struct;

typedef CODE int (*dns_callback_t)(FAR void *arg, FAR struct sockaddr *addr,
                                   socklen_t addrlen);

int dns_add_nameserver(FAR const struct sockaddr *addr, socklen_t addrlen);
int dns_del_nameserver(FAR const struct sockaddr *addr, socklen_t addrlen);
int dns_del_nameserver_by_index(int index);
int dns_default_nameserver(void);
int dns_foreach_nameserver(dns_callback_t callback, FAR void *arg);
int dns_register_notify(dns_callback_t callback, FAR void *arg);
int dns_unregister_notify(dns_callback_t callback, FAR void *arg);
int dns_set_queryfamily(sa_family_t family);

#endif /* NUTTX_NET_NUTTX_NET_DNS_H */
