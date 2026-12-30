#include "fm_qr_action.h"
#include <assert.h>

static int approved, completed, decisions;
static void done(int success) { completed += success; }
static void decide(int accept, void (*callback)(int))
{
    ++decisions;
    approved += accept;
    if (callback) callback(1);
}

int main(void)
{
    struct FM_QrAction action = {.decide = decide};
    assert(!FM_QrAction_answer(&action, 1, 1, done));
    assert(!FM_QrAction_answer(&action, 1, 0, done));
    assert(!approved && !completed && decisions == 1);
    action.decide = decide;
    assert(!FM_QrAction_answer(&action, 0, 0, done));
    assert(!approved && !completed && decisions == 2);
    action.decide = decide;
    assert(FM_QrAction_answer(&action, 1, 0, done));
    assert(!FM_QrAction_answer(&action, 1, 0, done));
    assert(approved == 1 && completed == 1 && decisions == 3);
    return 0;
}
