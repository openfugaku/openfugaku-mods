#include "fm_event.h"
#include "fm_corehttp_platform.h"
#include "fm_net_platform.h"
#include "fm_net_worker.h"
#include "fm_nuttx_net_platform.h"
#include "fm_tls_platform.h"
#include "x70mod.h"

#include "x70_ota_client.h"

int net_platform_ota_link_entry(const struct x70_ota_client_config *config,
                                struct x70_ota_client_workspace *workspace,
                                struct x70_ota_client_result *result)
{
    int status = x70_ota_client_check(config, workspace, result);
    return status == X70_OTA_CLIENT_AVAILABLE
               ? x70_ota_client_download(config, workspace, result) : status;
}

/* The image links these bindings from the network libraries; keep each one
 * so the link test can check that it resolves exactly once. */
static void (*const shared_bindings[])(void) = {
    (void (*)(void))fm_corehttp_resolve_ipv4,
    (void (*)(void))fm_tls_calloc,
    (void (*)(void))fm_tls_entropy,
    (void (*)(void))fm_tls_time,
    (void (*)(void))clock_gettime,
    (void (*)(void))time,
    (void (*)(void))fm_nuttx_net_clock_settime,
    (void (*)(void))fm_net_platform_allocate,
    (void (*)(void))fm_net_platform_release,
    (void (*)(void))fm_net_platform_dns_from_lease,
    (void (*)(void))fm_net_worker_start,
};

static void retain_ota_link(void)
{
    __asm__ __volatile__("" : : "r"(net_platform_ota_link_entry),
                         "r"(shared_bindings) : "memory");
}

FM_ON(FM_BootSettings, retain_ota_link);
