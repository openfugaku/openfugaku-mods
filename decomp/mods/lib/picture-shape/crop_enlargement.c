#include "fm_crop_enlargement.h"
#include "target/fm_crop_enlargement_provider.h"

static bool (*owner)(void);

void FM_PictureShape_setCropEnlarged(bool (*enlarged)(void)) { owner = enlarged; }

bool FM_PictureShape_cropEnlarged(void) { return !owner || owner(); }
