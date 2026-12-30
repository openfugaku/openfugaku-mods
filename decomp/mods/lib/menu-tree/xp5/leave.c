/* No routine that closes stock's menu is located on X-Processor 5. */
#include "../include/fm_menu.h"

enum FM_Result FM_Menu_close(void)
{
    return FM_Result_REJECTED;
}
