#ifndef FOCALIZED_Q_MENU_H
#define FOCALIZED_Q_MENU_H
#include "app.h"
#include "focal_list_page.h"
#include "focal_footer.h"
#include "focal_q_menu.h"
#include "q_value.h"

/* Q publishes its app state in guest RAM for tools and walkthroughs. Every
 * image carries it, release included; it is not debug telemetry, which is
 * what X70MOD_DEBUG adds on top. */
#define FOCALIZED_OBSERVE_APP 1

struct Focalized_QAppProps {
    const struct Focalized_AppDelegate *delegate;
};
void Focalized_QApp(struct Focalized_QAppProps props);
#define FOCALIZED_Q_APP(...) \
    Focalized_QApp((struct Focalized_QAppProps){__VA_ARGS__})

/* Start and finish Q over live view while the native cursor is closed. */
enum Focalized_QBegin {
    FOCALIZED_Q_REFUSED, FOCALIZED_Q_OPENED, FOCALIZED_Q_ASSIGNED,
    /* The key belongs to Q. Retry once registration has bound its actions. */
    FOCALIZED_Q_DEFERRED
};
enum Focalized_QBegin Focalized_qSessionBegin(void);
int Focalized_qSessionActive(void);
void Focalized_qSessionEnd(int accept);

struct Focalized_MenuItem;
/* Q tile `tile` as its assignment page shows it: the tile's function choice
 * (lib/resources qfn's composed slot) with the page's tile grid; 0 past the
 * tiles. */
int Focalized_qSlot(unsigned int tile, struct Focalized_MenuItem *out);
/* The functions Q tile `tile` can hold, read and applied with qfn_stock_*:
 * its assignment node's choices with the assignment's save semantics. The
 * full image replaces each slot node with a registered assignment setting
 * whose apply goes to the Q assignment controller. 0 past the tiles. */
struct qfn_stock_action;
int Focalized_qSlotChoices(unsigned int tile, struct qfn_stock_action *out);
#endif
