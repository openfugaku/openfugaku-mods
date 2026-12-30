#include "fm_fujimod_page.h"
#include "fm_menu_shooting.h"
#include "fm_uilib_text.h"

int FM_FujimodPage_attachPublished(uint32_t title, uint32_t caption)
{
    return FM_MenuShooting_attachPage(title, caption);
}

int FM_FujimodPage_attach(const uint16_t *const *captions)
{
    unsigned int title = FM_UilibText_publish(captions, 2);
    if (title)
        return FM_FujimodPage_attachPublished(title, title + 1);
    /* A dynamic text range with room for one ID carries the title as the page's caption too. */
    title = FM_UilibText_publish(captions, 1);
    return title ? FM_FujimodPage_attachPublished(title, title) : -1;
}

int FM_Features_attach(void) __attribute__((weak));
int FM_Projection_attach(void) __attribute__((weak));
int FM_MenuIdentity_attach(void) __attribute__((weak));
int FM_UsbDebug_attachStatus(void) __attribute__((weak));

int FM_MenuStock_configure(void)
{
    int attached = 0;
    if (FM_Projection_attach && !FM_Projection_attach())
        attached = 1;
    if (FM_Features_attach && !FM_Features_attach())
        attached = 1;
    if (attached)
        return 0;
    if (FM_UsbDebug_attachStatus && !FM_UsbDebug_attachStatus())
        return 0;
    return FM_MenuIdentity_attach ? FM_MenuIdentity_attach() : -1;
}
