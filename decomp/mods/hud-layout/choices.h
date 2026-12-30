#ifndef HUD_LAYOUT_CHOICES_H
#define HUD_LAYOUT_CHOICES_H

/* The X-T20 lists the row among the camera's own SCREEN SET-UP rows, in the
 * words that menu uses. */
#ifdef FM_XT20_STOCK_MENU
#define FM_HUD_LAYOUT_WORDS(own, stock) stock
#else
#define FM_HUD_LAYOUT_WORDS(own, stock) own
#endif
#define FM_HUD_LAYOUT_TITLE FM_HUD_LAYOUT_WORDS("HUD LAYOUT", "INFO DISPLAY LAYOUT")

/* Value, caption, saved name, help text. */
#define FM_HUD_LAYOUT_CHOICES(X) \
    X(HUD_LAYOUT_STOCK, FM_HUD_LAYOUT_WORDS("STOCK", "STANDARD"), "stock", \
      "Battery in the bottom row. Film simulation and focal length at the top left.") \
    X(HUD_LAYOUT_PHONE, FM_HUD_LAYOUT_WORDS("PHONE", "COMPACT"), "phone", \
      "Battery in the top-right corner. Film simulation and focal length in the bottom-right corner.")

#endif
