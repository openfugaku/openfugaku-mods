#include <assert.h>
#include "fm_screen_picture.h"
#include "drivers/display/display_input_state.h"
volatile struct TestSavedBank display_saved_bank;
static unsigned int notifications;
static void notified(unsigned int output, unsigned int processing)
{
    assert(output==1 && processing==1);
    ++notifications;
}
static void another(unsigned int output, unsigned int processing)
{
    (void)output; (void)processing;
}
int main(void)
{
    struct FM_ScreenPicture picture;
    assert(FM_Screen_activeEngine()==0);
    FM_Screen_publishOutput(1,1,0);
    volatile unsigned int *saved=display_saved_bank.contexts[1];
    assert(!FM_Screen_picture(0));
    assert(!FM_Screen_picture(&picture));
    saved[0]=1; saved[14]=(63u<<16)|31; saved[15]=4096; saved[16]=3;
    assert(FM_Screen_picture(&picture));
    assert(picture.width==64 && picture.height==32 && picture.padding==3);
    assert(picture.pixels==(const volatile unsigned char *)4096);
    saved[15]=4097; assert(!FM_Screen_picture(&picture));
    saved[15]=0x80001000; assert(!FM_Screen_picture(&picture));
    saved[15]=4096; saved[16]=4096; assert(!FM_Screen_picture(&picture));
    saved[16]=0; saved[14]=(64u<<16)|31; assert(!FM_Screen_picture(&picture));
    saved[14]=(63u<<16)|31; FM_Screen_publishOutput(0,0,0); assert(!FM_Screen_picture(&picture));
    FM_Screen_publishOutput(2,2,0); assert(!FM_Screen_picture(&picture));
    assert(FM_Screen_observePicture(0)==-22);
    assert(!FM_Screen_observePicture(notified));
    assert(!FM_Screen_observePicture(notified));
    assert(FM_Screen_observePicture(another)==-28);
    FM_Screen_publishOutput(1,0,1);
    FM_Screen_publishOutput(1,1,0);
    FM_Screen_publishOutput(2,2,1);
    assert(notifications==0);
    FM_Screen_publishOutput(1,1,1);
    assert(notifications==1);
    return 0;
}
