#ifndef FM_XP5_ASPECT_POPUP_H
#define FM_XP5_ASPECT_POPUP_H

#include <stdbool.h>
#include <stdint.h>

/* Snapshot only the stock fields this service consumes. */
struct FM_Xp5AspectPopupSize {
    uint32_t size, aspect, width, height;
};

struct FM_Xp5AspectPopupUi {
    uint32_t size, aspect, quality, flag, bank;
};

struct FM_Xp5AspectPopupServices {
    bool (*visible)(void);
    bool (*size_for_key)(uint32_t key, struct FM_Xp5AspectPopupSize *size);
    bool (*base_size)(unsigned int size, struct FM_Xp5AspectPopupSize *base);
    void (*crop)(const unsigned short ratio[2], const uint32_t base[2], uint32_t out[2]);
    bool (*highlighted_key)(uint32_t *key);
    bool (*visible_key)(uint32_t visible_row, uint32_t *key);
    bool (*read_ui)(struct FM_Xp5AspectPopupUi *ui);
    uint32_t (*frame_count)(const struct FM_Xp5AspectPopupUi *ui, uint32_t size, uint32_t aspect);
};

/* Register once before stock UI events. Keep services immutable for the life
 * of the mod. Row status and the caller can retry deferred hook installs. */
bool FM_Xp5AspectPopup_install(const struct FM_Xp5AspectPopupServices *services);

/* Attempt the deferred install after the caller has handled a stock aspect apply. */
void FM_Xp5AspectPopup_tryHooks(void);

#endif
