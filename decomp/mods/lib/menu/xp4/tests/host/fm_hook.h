/* Host stand-ins for fm_hook.h: the observer and the hook handler become plain functions the
 * test calls, and the stock screen draw is test_stock_screen_draw. */
#define FM_STOCK_WORD(target) 0
#define FM_ARM32_LONG_ENTRY_ARGS_OBSERVER(target, observer, expected) \
    void observer(unsigned int, unsigned int, unsigned int, unsigned int);
#define FM_ARM32_LONG_ENTRY_ARGS_OBSERVER_CHAIN(target, observer, expected, chain) \
    void observer(unsigned int, unsigned int, unsigned int, unsigned int);
#define FM_ARM32_LONG_ENTRY_ARGS(target, handler) int handler(unsigned int *args);
unsigned int test_stock_screen_draw(unsigned int screen, unsigned int event);
#define FM_ENTRY_ARGS_STOCK(handler, type) ((__typeof__(type) *)test_stock_screen_draw)
