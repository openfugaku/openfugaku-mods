/* request-wait: the decision that a request waits. lib/stock-messages makes it
 * wait on the bodies whose target names the requests.
 *
 * The start line in the log says that this build has it, so a bug report does
 * too. It is also the call that needs the library's part for the body: a body
 * without one builds without this mod. */
#include "fm_event.h"
#include "fm_log.h"
#include "fm_stock_messages.h"

static void request_wait_started(void)
{
    FM_Log_text("requests wait, ms", FM_StockMessages_requestsWait() ? FM_STOCK_MESSAGES_WAIT_MS : 0);
}
FM_ON(FM_BootScreenOn, request_wait_started);
