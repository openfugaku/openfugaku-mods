#include "target/fm_still_compile.h"
#include "include/fm_still_drawn.h"

static const struct FM_StillDrawnLook *standing;

void FM_StillDrawnUse(const struct FM_StillDrawnLook *look)
{
    standing = look;
}

const struct FM_StillDrawnLook *FM_StillDrawn(void)
{
    return standing && standing->active ? standing : NULL;
}
