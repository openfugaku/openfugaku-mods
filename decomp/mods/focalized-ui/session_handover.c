/* The handover machine's table (handover.h). Every phase answers every
 * cause: a next phase, STAY, or ILLEGAL. */
#include "handover.h"

enum { S = FOCALIZED_HANDOVER_STAY, X = FOCALIZED_HANDOVER_ILLEGAL };

static const signed char next_phase[FOCALIZED_SESSION_PHASES][FOCALIZED_HANDOVER_CAUSES] = {
    /*                          ENTRY_KEY  ENTRY_STOCK SHOWN ABANDONED TO_STOCK STOCK_RET CLOSE RECOVER RELEASED */
    [FOCALIZED_SESSION_CLOSED] = {
        FOCALIZED_SESSION_OPENING, FOCALIZED_SESSION_OPENING, X, X, X, X,
        X, FOCALIZED_SESSION_CLOSING, X},
    [FOCALIZED_SESSION_OPENING] = {
        X, X, FOCALIZED_SESSION_OPEN, FOCALIZED_SESSION_CLOSED, FOCALIZED_SESSION_HANDING_OFF, X,
        FOCALIZED_SESSION_CLOSING, FOCALIZED_SESSION_CLOSING, X},
    [FOCALIZED_SESSION_OPEN] = {
        X, X, X, X, FOCALIZED_SESSION_HANDING_OFF, X,
        FOCALIZED_SESSION_CLOSING, FOCALIZED_SESSION_CLOSING, X},
    [FOCALIZED_SESSION_HANDING_OFF] = {
        X, X, X, X, X, FOCALIZED_SESSION_RETURNING,
        FOCALIZED_SESSION_CLOSING, FOCALIZED_SESSION_CLOSING, X},
    [FOCALIZED_SESSION_RETURNING] = {
        X, X, FOCALIZED_SESSION_OPEN, X, X, X,
        FOCALIZED_SESSION_CLOSING, FOCALIZED_SESSION_CLOSING, X},
    [FOCALIZED_SESSION_CLOSING] = {
        X, X, X, X, X, X,
        FOCALIZED_SESSION_CLOSING, S, FOCALIZED_SESSION_CLOSED},
};

int Focalized_handoverNext(enum Focalized_SessionState from, enum Focalized_HandoverCause cause)
{
    if ((unsigned int)from >= FOCALIZED_SESSION_PHASES ||
        (unsigned int)cause >= FOCALIZED_HANDOVER_CAUSES) return X;
    return next_phase[from][cause];
}

struct Focalized_Owners Focalized_handoverOwners(enum Focalized_SessionState phase,
                                                 struct Focalized_HandoverFacts facts)
{
    const unsigned char stock = FOCALIZED_OWNER_STOCK, focal = FOCALIZED_OWNER_FOCAL;
    switch (phase) {
    case FOCALIZED_SESSION_OPENING:
        /* After a key the app shows at once and takes the keys while stock's
         * menu opens beneath; over stock's context stock keeps all three
         * until the app shows. */
        if (facts.key_entry) return (struct Focalized_Owners){focal, focal, focal};
        return (struct Focalized_Owners){stock, stock, stock};
    case FOCALIZED_SESSION_OPEN:
        return (struct Focalized_Owners){focal, focal, focal};
    case FOCALIZED_SESSION_HANDING_OFF:
    case FOCALIZED_SESSION_RETURNING:
        return (struct Focalized_Owners){stock, stock,
            facts.stock_menu_beneath ? focal : stock};
    case FOCALIZED_SESSION_CLOSING:
        /* Input goes first, then the screen; a retained frame is the last
         * thing Focal gives back. */
        return (struct Focalized_Owners){stock, stock, facts.frame_retained ? focal : stock};
    case FOCALIZED_SESSION_CLOSED:
    default:
        return (struct Focalized_Owners){stock, stock, stock};
    }
}

unsigned int Focalized_handoverStatusWord(enum Focalized_SessionState phase,
                                          enum Focalized_HandoverCause cause,
                                          struct Focalized_Owners owners)
{
    return ((unsigned int)phase & 0xffu) | ((unsigned int)cause & 0xffu) << 8 |
        (unsigned int)(owners.screen != 0) << 16 | (unsigned int)(owners.input != 0) << 17 |
        (unsigned int)(owners.display != 0) << 18;
}
