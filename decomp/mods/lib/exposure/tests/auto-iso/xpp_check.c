/* The auto ISO limits a feature supplies on X-Processor Pro, against stock's conversion tables. */
#include "utest.h"
#include "fm_exposure_auto_iso.h"

int FM_ExposureXpp_autoIsoBase(unsigned int *args);
int FM_ExposureXpp_autoIsoMaximum(unsigned int *args);
int FM_ExposureXpp_autoIsoShutter(unsigned int *args);

/* X100F 2.12's form: two words of stock's, the native code (c2), the value (c3). */
#define ROW(code, value) 0, 0, code, value
#define END 0xffff, 0xffff, 0xffff, 0xffff
static const unsigned int bases[] = {ROW(11, 200), ROW(10, 400), END};
static const unsigned int maxima[] = {ROW(5, 6400), ROW(4, 3200), ROW(3, 1600), ROW(2, 800), END, ROW(9, 12800)};
static const unsigned int shutters[] = {ROW(20, 1667), ROW(21, 800), END};    /* 1/60, 1/125 */
const unsigned int *const setp_conv_tables[] = {bases, maxima, shutters};
const unsigned char input_settings[] = {6};
volatile unsigned char ui_mode;
static unsigned int selected, computed;     /* the ISO row: 32..34 are AUTO1..AUTO3 */

unsigned int ui_read_available_iso_profile_code(unsigned int mode) { return mode == 6 ? selected : 0; }
unsigned int uicom_iso_value_is_auto_variant(unsigned int key) { return key - 32u <= 2u; }
unsigned int uicom_iso_value_to_setting_value(unsigned int key) { return key - 32u; }
void ui_apply_available_iso_and_limits(unsigned int mode) { computed += mode == 6; }

enum { STOCK = 0x5700 };
/* What stock's function returns: the handler's answer, or its own. */
static unsigned int ask(int (*handler)(unsigned int *), unsigned int column)
{
    unsigned int args[4] = {6, column};
    return handler(args) ? args[0] : STOCK;
}
static void camera(void)
{
    ui_mode = 3;
    selected = 34;
    computed = 0;
    (void)FM_Exposure_supplyAutoIso(0);
}

UTEST(auto_iso, answers_for_auto3_only)
{
    camera();
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), (unsigned)STOCK);
    EXPECT_TRUE(FM_Exposure_supplyAutoIso(&(struct FM_AutoIsoLimits){200, 3200, 125}));
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoBase, 2), 11u);
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), 4u);
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoShutter, 2), 21u);
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 0), (unsigned)STOCK);
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 1), (unsigned)STOCK);
    EXPECT_TRUE(FM_Exposure_autoIsoSupplied());
    EXPECT_TRUE(FM_Exposure_supplyAutoIso(0));
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), (unsigned)STOCK);
    EXPECT_FALSE(FM_Exposure_autoIsoSupplied());
}

UTEST(auto_iso, waits_until_auto3_is_the_iso)
{
    camera();
    EXPECT_TRUE(FM_Exposure_supplyAutoIso(&(struct FM_AutoIsoLimits){200, 800, 0}));
    for (selected = 20; selected < 34; ++selected) {
        EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), (unsigned)STOCK);
        EXPECT_FALSE(FM_Exposure_autoIsoSupplied());
    }
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), 2u);
    ui_mode = 1;        /* playback */
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), (unsigned)STOCK);
}

UTEST(auto_iso, leaves_what_is_not_named)
{
    camera();
    EXPECT_TRUE(FM_Exposure_supplyAutoIso(&(struct FM_AutoIsoLimits){160, 6400, 0}));
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoBase, 2), (unsigned)STOCK);
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoShutter, 2), (unsigned)STOCK);
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), 5u);
}

UTEST(auto_iso, refuses_what_the_camera_does_not_list)
{
    camera();
    EXPECT_FALSE(FM_Exposure_offersAutoIso(&(struct FM_AutoIsoLimits){200, 12800, 0}));  /* past the table's end */
    EXPECT_FALSE(FM_Exposure_offersAutoIso(&(struct FM_AutoIsoLimits){200, 800, 90}));
    EXPECT_TRUE(FM_Exposure_offersAutoIso(&(struct FM_AutoIsoLimits){200, 800, 60}));
    EXPECT_TRUE(FM_Exposure_supplyAutoIso(&(struct FM_AutoIsoLimits){200, 800, 0}));
    EXPECT_FALSE(FM_Exposure_supplyAutoIso(&(struct FM_AutoIsoLimits){200, 12800, 0}));
    EXPECT_EQ(ask(FM_ExposureXpp_autoIsoMaximum, 2), (unsigned)STOCK);
}

UTEST(auto_iso, computes_the_exposure_inputs_again)
{
    camera();
    FM_Exposure_refreshAutoIso();
    EXPECT_EQ(computed, 1u);
}

UTEST_MAIN()
