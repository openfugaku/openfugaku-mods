/* Host stand-in for the generated facts: this check's own root roles and UI
 * modes. */
#ifndef FM_STOCK_MENU_EXR2_FACTS_H
#define FM_STOCK_MENU_EXR2_FACTS_H

#define FM_STOCK_MENU_ROOT_SHOOTING 0u
#define FM_STOCK_MENU_ROOT_SETUP 1u
#define FM_STOCK_MENU_ROOT_PLAYBACK 2u
#define FM_STOCK_MENU_ROOT_QUICK_MENU 3u
#define FM_STOCK_MENU_ROOT_COUNT 4u
#define FM_STOCK_MENU_EXR2_NODE_BYTES 36u
#define FM_STOCK_MENU_EXR2_CHILDREN_OFFSET 24u
#define FM_STOCK_MENU_EXR2_RECORD_WORDS 8u
#define FM_STOCK_MENU_EXR2_TYPE_OFFSET 4u
#define FM_STOCK_MENU_EXR2_SETTING_OFFSET 8u
#define FM_STOCK_MENU_EXR2_PARENT_OFFSET 20u
#define FM_STOCK_MENU_EXR2_END_KEY 2147483646u
#define FM_STOCK_MENU_MODE_ADDRESS 0u
#define FM_STOCK_MENU_MODE_REC 3u
#define FM_STOCK_MENU_MODE_PLAY 4u
#define FM_STOCK_MENU_MODE_SETUP_REC 5u
#define FM_STOCK_MENU_MODE_SETUP_PLAY 6u

/* The check's own tree, mode and availability answers. */
struct FM_StockMenuExr2Node;
extern struct FM_StockMenuExr2Node *fixture_roots[4];
extern const unsigned char fixture_availability[16];
extern unsigned int fixture_mode;

#define FM_STOCK_MENU_EXR2_ROOTS() \
    ((const struct FM_StockMenuExr2Node *const *)fixture_roots)
#define FM_STOCK_MENU_EXR2_MODE() (fixture_mode)
#define FM_STOCK_MENU_EXR2_AVAILABILITY(setting, key) \
    ((void)(setting), fixture_availability[(key) & 15u])

#endif
