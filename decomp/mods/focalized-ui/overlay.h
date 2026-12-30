#ifndef FOCALIZED_OVERLAY_H
#define FOCALIZED_OVERLAY_H

/* Register a boot-lifetime overlay. The last visible registration is on top. The callbacks and the descriptor must
 * remain valid until the runtime is removed. shown may be called anywhere.
 * key, when set, sees each key while Focal owns the surface, before the menu
 * does: a key it takes (nonzero) opens no menu and reaches no stock screen. */
struct Focalized_Overlay {
    int (*shown)(void);
    void (*component)(void);
    int (*key)(unsigned int key, unsigned int phase);
    /* Opt in while the overlay owns a recording or capture review scene. */
    int (*covers_record_screen)(void);
};

struct x70_menu_node;
/* Queue an opening at the last row in keys, starting at the shooting or
 * setup root. Copies the keys; 0 means accepted, negative means refused. */
int Focalized_openMenu(const struct x70_menu_node *root,
                       const unsigned short *keys, unsigned int depth);
/* Resolve a stock menu caption or mod artwork resource into the glyph or
 * prepared vector ID used by Focalized menu rows. */
unsigned int Focalized_x70Artwork(unsigned int resource);

int Focalized_overlayRegister(const struct Focalized_Overlay *overlay);
int Focalized_overlayShown(void);
/* An overlay is shown and Focal can draw it. Only then is stock's shooting
 * display hidden: an overlay without a working display would leave live view
 * with no icons. */
int Focalized_overlayHidesStock(void);
int Focalized_overlayCoversRecordScreen(void);
int Focalized_overlayKey(unsigned int key, unsigned int phase);
void Focalized_overlayComponent(void);

#endif
