/* The Q page's state, its reset and its stepping query (q_menu_view_state.h). */
#include "q_menu_view.h"
#include "q_menu_view_state.h"
#include <string.h>

struct Focalized_QViewState Focalized_qViewState;

void Focalized_QViewReset(void)
{
    memset(&Focalized_qViewState, 0, sizeof Focalized_qViewState);
    Focalized_qViewState.strip_tile = Focalized_qViewState.dragged_tile = Q_NO_TILE;
    Focalized_qViewState.wanted_key = Q_NO_KEY;
}

int Focalized_QViewDriving(void)
{
    return Focalized_qViewState.wanted_key != Q_NO_KEY;
}
