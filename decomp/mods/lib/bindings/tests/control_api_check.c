/* Exercise the public API against the generated X70 body control catalog. */
#include "fujimod_controls.h"
#include "utest.h"
#include <string.h>

/* The host generator supplies the same source/table used by the target build. */
#include "bindings_controls.c"
#include "../core/control_api.c"

static int find_control(const char *name, struct FM_Control *out)
{
    unsigned int index;
    for (index = 0; index < FM_Control_count(); ++index) {
        if (FM_Control_get(index, out) && !strcmp(out->name, name)) return 1;
    }
    return 0;
}

UTEST(control_catalog, exposes_generated_controls_and_position_labels)
{
    unsigned int index;
    struct FM_Control control;
    ASSERT_EQ(FM_Control_count(), fujimod_control_catalog_count);
    for (index = 0; index < FM_Control_count(); ++index) {
        ASSERT_TRUE(FM_Control_get(index, &control));
        ASSERT_TRUE(control.name && control.name[0]);
        ASSERT_TRUE(control.label && control.label[0]);
        if (control.kind == FM_ControlKind_POSITION) {
            unsigned int position;
            ASSERT_EQ(control.kind, FM_ControlKind_POSITION);
            for (position = 0; position < control.position_count; ++position)
                ASSERT_TRUE(control.position_labels[position] && control.position_labels[position][0]);
        } else {
            ASSERT_EQ(control.position_count, 0u);
            ASSERT_TRUE(control.position_labels == 0);
        }
    }
}

UTEST(control_catalog, exposes_each_physical_control_kind)
{
    struct FM_Control control;
    ASSERT_TRUE(find_control("quick_menu_button", &control));
    ASSERT_EQ(control.kind, FM_ControlKind_BUTTON);
    ASSERT_STREQ(control.label, "Q BUTTON");
    ASSERT_TRUE(find_control("exposure_compensation_dial", &control));
    ASSERT_EQ(control.kind, FM_ControlKind_POSITION);
    ASSERT_STREQ(control.label, "EV DIAL");
    ASSERT_TRUE(find_control("command_control", &control));
    ASSERT_EQ(control.kind, FM_ControlKind_TURNING);
    ASSERT_STREQ(control.label, "COMMAND CONTROL");
    ASSERT_TRUE(find_control("aperture_ring", &control));
    ASSERT_EQ(control.kind, FM_ControlKind_POSITION);
    ASSERT_TRUE(control.position_count > 1);
}

UTEST(control_catalog, rejects_out_of_range_and_null_outputs)
{
    struct FM_Control control = {.name = "unchanged"};
    ASSERT_FALSE(FM_Control_get(fujimod_control_catalog_count, &control));
    ASSERT_STREQ(control.name, "unchanged");
    ASSERT_FALSE(FM_Control_get(0, 0));
}

UTEST_MAIN();
