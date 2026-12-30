#ifndef FM_STOCK_ACTION_RESOURCES_H
#define FM_STOCK_ACTION_RESOURCES_H

/* Stock text and artwork for the action provider. A mod text resource is
 * still lib/resources'; these helpers answer only stock handles. */
const char *FM_StockAction_stockCaption(unsigned int resource, int omit_icon);
unsigned int FM_StockAction_stockArtwork(unsigned int resource);

#endif
