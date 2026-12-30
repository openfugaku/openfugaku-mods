#ifndef X70_SHAPE_ASPECT_H
#define X70_SHAPE_ASPECT_H

/* The values the shape features share and save in one section: which proportion a still is
 * saved in, what is drawn around it, the anamorphic factor and the framing guide. */
#include "fm_aspect_catalog.h"
#include "fm_event.h"

enum shape_surround { SHAPE_BLACK, SHAPE_SEMI_TRANSPARENT, SHAPE_LINE };
extern volatile int shape_surround_view;
extern volatile int shape_desqueeze;       /* hundredths; 0 for OFF */
extern volatile int shape_desqueeze_jpeg;
/* The added guide drawn in place of stock's, or -1 for stock's own (FM_StockDisplayGuide). */
enum { SHAPE_GUIDE_FIRST = 4, SHAPE_GUIDE_LAST = 9 };
extern volatile int shape_guide;

/* The anamorphic factor in hundredths, 100 for none. */
unsigned int shape_desqueeze_ratio(void);

/* What an open picker previews. A preview changes no committed value. */
void shape_preview_aspect(image_aspect_ratio_t ratio);
void shape_preview_surround(int surround);
/* An FM_StockDisplayGuide number: -1 for none, 0 for the one stock is set to. */
void shape_preview_guide(int guide);
void shape_preview_end(void);
/* 1 while a picker previews one of them, with the values to draw now. */
int shape_framing_preview(image_aspect_ratio_t *aspect_ratio, int *surround);
int shape_guideline_preview(int *guide);

struct x70_settings_file;
extern struct x70_settings_file shape_settings;
void FM_Shape_applyPreparedSettings(const settings_screen_t *);
/* The registered settings whose feature is shown, one bit each. */
unsigned int FM_Shape_ownedSettings(void);
/* 0 while every registered feature is hidden. */
int FM_Shape_hasRows(void);
/* The section's values took effect: a document was read, or a feature was shown or hidden. */
FM_NOTICE_EVENT(FM_ShapeSettingsLoaded, FM_EVENT_TASK, "settings restore contexts", 0, 0);

enum shape_setting { SHAPE_ASPECT, SHAPE_SURROUND, SHAPE_DESQUEEZE, SHAPE_JPEG, SHAPE_GUIDELINE };
/* The registering mod's feature (lib/features): while it is hidden the setting reads as
 * unregistered, at its default, and keeps its saved value. */
void shape_register_feature(enum shape_setting setting, unsigned int feature);
#ifdef FM_FEATURE_KEY
#define shape_register(setting) shape_register_feature((setting), FM_FEATURE_KEY)
#else
#define shape_register(setting) shape_register_feature((setting), 0u)
#endif

/* A feature that keeps the selected proportion partly in the camera's own aspect setting loads
 * and gives the saved one itself. */
struct shape_aspect_store {
    void (*load)(image_aspect_ratio_t);
    image_aspect_ratio_t (*store)(void);
};
void shape_register_aspect_store(const struct shape_aspect_store *store);

/* The section also names the guide stock is set to. `restore` is null where stock's own
 * storage keeps it. */
enum shape_stock_guide_choice { SHAPE_STOCK_GRID_9, SHAPE_STOCK_GRID_24, SHAPE_STOCK_HD_FRAMING };
struct shape_stock_guide {
    enum shape_stock_guide_choice (*read)(void);
    void (*restore)(enum shape_stock_guide_choice);
};
void shape_register_stock_guide(const struct shape_stock_guide *guide);

#endif
