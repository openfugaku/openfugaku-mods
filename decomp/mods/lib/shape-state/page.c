/* The page the shape features' rows are on. It is shown while a feature with a row on it is. */
#include "fm_menu_declare.h"
#include "fm_picture_abilities.h"
#include "shape_aspect.h"

enum FM_MenuStatus ShapeState_pageStatus(void)
{
    return FM_Shape_hasRows() ? FM_MenuStatus_ENABLED : FM_MenuStatus_HIDDEN;
}

FM_MENU(shape, PAGE("SHAPE & ASPECT", STATUS(ShapeState_pageStatus)));
#if defined(A7_CARD_TARGET)
/* Stock's menu engine lists the page's rows in the shooting list itself. */
FM_MENU_ATTACH(shape, IN(shooting), ORDER(2));
#elif FM_PICTURE_ASPECTS_OF_STOCK
FM_MENU_ATTACH(shape, OPTIONAL(IN(fujimod_page)), ORDER(14));
#else
FM_MENU_ATTACH(shape, AFTER(image_size));
#endif
