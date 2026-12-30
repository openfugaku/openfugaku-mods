/* Provider of lib/stock-messages for a body whose message sends and mailboxes are not located. */
#include "../../include/fm_stock_messages.h"

bool FM_StockMessages_requestsWait(void)
{
    return false;
}

bool FM_StockMessages_receiverKeepsUp(void)
{
    return true;
}

bool FM_StockMessages_receiverIdle(void)
{
    return true;
}
