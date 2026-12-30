/* Stock's settings bank and setters, as loan.c uses them. */
#include <string.h>
#include "../loan.h"
void ui_apply_setting(unsigned int setting,unsigned int key);
int ui_setting_get_current_profile_value_forward(int setting,int index);
void ui_setting_set_current_profile_value_forward(unsigned int setting,int value,int index);
int uicom_map_setting_code(unsigned int setting,int value,int from,int to);
void app_copy_bytes(void *to,const void *from,unsigned int size);
unsigned char host_bank[0xe74];
unsigned int host_writes,host_applies,host_raw_held;
static unsigned char *at(unsigned int setting)
{
    static const unsigned short bank[][2]={{0x190,0xd3},{0x1b,0x33},{0x2f8,0x1ae},{0x266,0x1c1},{0x268,0x106},{0x275,0xf2}};
    unsigned int i;
    for(i=0;i<sizeof bank/sizeof bank[0];i++)if(bank[i][0]==setting)return &host_bank[bank[i][1]-0x10];
    return 0;
}
int ui_setting_get_current_profile_value_forward(int setting,int index)
{ (void)index;return *at((unsigned int)setting); }
void ui_setting_set_current_profile_value_forward(unsigned int setting,int value,int index)
{ (void)index;++host_writes;*at(setting)=(unsigned char)value; }
/* Stored burst rates 7 and 2 are the keys 5 and 1; the others are the same. */
int uicom_map_setting_code(unsigned int setting,int value,int from,int to)
{ (void)from;(void)to;return setting==0x2f8 ? value==7 ? 5 : 1 : value; }
void ui_apply_setting(unsigned int setting,unsigned int key)
{
    ++host_applies;
    if(setting==0x190) {
        /* ADVANCED FILTER and MOTION PANORAMA keep RAW off. */
        if(host_raw_held && key>1)key-=2;
        *at(0x190)=(unsigned char)key;*at(0x1b)=key==4 ? 1 : key>1 ? 2 : 0;
    } else if(setting==0x2f8) {
        /* Stock selects CONTINUOUS while DRIVE was the last menu. */
        *at(0x2f8)=key==5 ? 7 : 2;*at(0x268)=1;
    } else if(setting==0x26a)*at(0x268)=0;
    else if(setting==0x266)*at(0x266)=(unsigned char)key;
}
void app_copy_bytes(void *to,const void *from,unsigned int size) { memcpy(to,from,size); }
