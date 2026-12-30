#include "fm_event.h"
#include "x70mod.h"
#include "fm_cardio.h"

X70_SHARED struct FM_CardioJob FM_Test_cardJob;
X70_SHARED char FM_Test_cardBuffer[4096];
static const char folder[] = "FUJIMOD";
static const char name[] = "SETTINGS.JSN";

static int start_card_read(void)
{
    return FM_Cardio_read(&FM_Test_cardJob, folder, name,
                           FM_Test_cardBuffer, sizeof(FM_Test_cardBuffer));
}

X70_SHARED void *volatile FM_Test_entries[] = {(void *)start_card_read};
static void test_init(void) { (void)FM_Test_entries[0]; }
FM_ON(FM_BootSettings, test_init);
