/* The stock key events the SHUTTER and MOVIE REC actions (stock_key_actions.c) post, for one
 * firmware. A firmware-id directory implements it (selected through the library's
 * target_sources); the actions post through lib/menu's stock key injector (xpp_stock_ui.h). */
#ifndef XPP_BINDINGS_STOCK_KEYS_H
#define XPP_BINDINGS_STOCK_KEYS_H

struct bindings_stock_keys {
    /* The shutter button's half press (S1) and full press (S2): key codes below 16,
     * so lib/menu tracks the camera's own presses of them. */
    unsigned int half_press, full_press;
    /* The movie record start/stop key: stock acts on its press. */
    unsigned int movie_rec;
};
extern const struct bindings_stock_keys bindings_stock_keys;

#endif
