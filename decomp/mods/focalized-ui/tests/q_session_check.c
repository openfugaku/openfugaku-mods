/* What each X-T20 key does while Focal's Q holds the Q transaction
 * (xpp/q_session.h). Expectations are stock Q's own answers, seen in the
 * emulator with stock's Q screen open. */
#include "q_session.h"
#include "utest.h"

static enum XppQKeyAction action(unsigned int key, unsigned int phase, unsigned int *command)
{
    return xpp_q_key_action(key, phase, 0, command);
}

UTEST(q_session, d_pad_moves_on_press_and_repeat)
{
    static const unsigned int keys[][2] = {
        {XPP_KEY_UP, 0x54}, {XPP_KEY_DOWN, 0x55}, {XPP_KEY_LEFT, 0x52}, {XPP_KEY_RIGHT, 0x53},
    };
    unsigned int i, command;
    for (i = 0; i < 4; ++i) {
        EXPECT_EQ(XPP_Q_KEY_COMMAND, action(keys[i][0], X70_MENU_KEY_PRESS, &command));
        EXPECT_EQ(keys[i][1], command);
        EXPECT_EQ(XPP_Q_KEY_COMMAND, action(keys[i][0], X70_MENU_KEY_REPEAT, &command));
        EXPECT_EQ(keys[i][1], command);
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, action(keys[i][0], X70_MENU_KEY_RELEASE, &command));
    }
}

UTEST(q_session, both_dials_step_once_per_detent)
{
    static const unsigned int keys[][2] = {
        {XPP_KEY_CMD_RIGHT, 8}, {XPP_KEY_CMD2_R, 8}, {XPP_KEY_CMD_LEFT, 9}, {XPP_KEY_CMD2_L, 9},
    };
    unsigned int i, command;
    for (i = 0; i < 4; ++i) {
        EXPECT_EQ(XPP_Q_KEY_COMMAND, action(keys[i][0], X70_MENU_KEY_PRESS, &command));
        EXPECT_EQ(keys[i][1], command);
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, action(keys[i][0], X70_MENU_KEY_RELEASE, &command));
        /* The tone-curve tile's detents go on to its own filter, in every phase,
         * and never step stock's controller. */
        EXPECT_EQ(XPP_Q_KEY_STOCK, xpp_q_key_action(keys[i][0], X70_MENU_KEY_PRESS, 1, &command));
        EXPECT_EQ(0u, command);
        EXPECT_EQ(XPP_Q_KEY_STOCK, xpp_q_key_action(keys[i][0], X70_MENU_KEY_RELEASE, 1, &command));
    }
}

UTEST(q_session, ok_and_back_close_on_press)
{
    unsigned int command;
    EXPECT_EQ(XPP_Q_KEY_CLOSE, action(XPP_KEY_EXE_M, X70_MENU_KEY_PRESS, &command));
    EXPECT_EQ(XPP_Q_KEY_SWALLOW, action(XPP_KEY_EXE_M, X70_MENU_KEY_RELEASE, &command));
    EXPECT_EQ(XPP_Q_KEY_CLOSE, action(XPP_KEY_DISP_B, X70_MENU_KEY_PRESS, &command));
    EXPECT_EQ(XPP_Q_KEY_SWALLOW, action(XPP_KEY_DISP_B, X70_MENU_KEY_RELEASE, &command));
}

UTEST(q_session, q_waits_for_its_release)
{
    unsigned int command;
    EXPECT_EQ(XPP_Q_KEY_Q_DOWN, action(XPP_KEY_K_Q, X70_MENU_KEY_PRESS, &command));
    EXPECT_EQ(XPP_Q_KEY_SWALLOW, action(XPP_KEY_K_Q, X70_MENU_KEY_REPEAT, &command));
    EXPECT_EQ(XPP_Q_KEY_Q_UP, action(XPP_KEY_K_Q, X70_MENU_KEY_RELEASE, &command));
}

UTEST(q_session, shutter_play_power_and_mode_controls_leave)
{
    static const unsigned int keys[] = {
        XPP_KEY_S1, XPP_KEY_S2, XPP_KEY_K_PLAY, XPP_KEY_POWER, XPP_KEY_RL_AUTO,
        XPP_KEY_DRV_FILTER, XPP_KEY_DRV_PANO, XPP_KEY_DRV_MOV,
    };
    unsigned int i, command;
    for (i = 0; i < sizeof keys / sizeof *keys; ++i) {
        EXPECT_EQ(XPP_Q_KEY_LEAVE, action(keys[i], X70_MENU_KEY_PRESS, &command));
        EXPECT_EQ(XPP_Q_KEY_STOCK, action(keys[i], X70_MENU_KEY_RELEASE, &command));
    }
}

UTEST(q_session, buttons_stock_q_ignores_do_nothing)
{
    static const unsigned int keys[] = {
        XPP_KEY_FN1, XPP_KEY_DELETE, XPP_KEY_AE_LOCK, XPP_KEY_AF_LOCK,
        XPP_KEY_CMD_PUSH, XPP_KEY_CMD2_PUSH, XPP_KEY_CMD_PUSH_REAR_DIAL,
    };
    unsigned int i, command;
    for (i = 0; i < sizeof keys / sizeof *keys; ++i)
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, action(keys[i], X70_MENU_KEY_PRESS, &command));
}

UTEST(q_session, drive_detents_sensors_and_stock_events_leave_q_open)
{
    static const unsigned int keys[] = {
        XPP_KEY_DRV_ONE, XPP_KEY_DRV_BKT2, XPP_KEY_EYE_SENSOR,
        XPP_KEY_EYE_SENSOR_RELEASE, XPP_KEY_VIEW_MODE,
        XPP_UI_EVENT_MODECHG, 0x801bu, 0x803fu, 0x8034u,
    };
    unsigned int i, command;
    for (i = 0; i < sizeof keys / sizeof *keys; ++i)
        EXPECT_EQ(XPP_Q_KEY_STOCK, action(keys[i], X70_MENU_KEY_PRESS, &command));
}

/* The page's own EDIT/SAVE QUICK MENU: stock's editor's commands, contexts
 * 0x61 (slots) and 0x7c (one slot's functions), and their reasons. */
static enum XppQKeyAction edit(unsigned int key, unsigned int phase, int choices,
                               unsigned int *command, unsigned int *reason)
{
    return xpp_q_editor_key_action(key, phase, choices, command, reason);
}

UTEST(q_editor, d_pad_moves_the_slot_and_dials_do_nothing)
{
    static const unsigned int keys[][2] = {
        {XPP_KEY_UP, 0x54}, {XPP_KEY_DOWN, 0x55}, {XPP_KEY_LEFT, 0x52}, {XPP_KEY_RIGHT, 0x53},
    };
    static const unsigned int dials[] = {
        XPP_KEY_CMD_RIGHT, XPP_KEY_CMD_LEFT, XPP_KEY_CMD2_R, XPP_KEY_CMD2_L,
    };
    unsigned int i, command, reason;
    for (i = 0; i < 4; ++i) {
        EXPECT_EQ(XPP_Q_KEY_COMMAND, edit(keys[i][0], X70_MENU_KEY_PRESS, 0, &command, &reason));
        EXPECT_EQ(keys[i][1], command);
        EXPECT_EQ(1u, reason);
        EXPECT_EQ(XPP_Q_KEY_COMMAND, edit(keys[i][0], X70_MENU_KEY_REPEAT, 0, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(keys[i][0], X70_MENU_KEY_RELEASE, 0, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(dials[i], X70_MENU_KEY_PRESS, 0, &command, &reason));
    }
}

UTEST(q_editor, up_down_and_the_rear_dial_move_in_the_list)
{
    static const unsigned int keys[][2] = {
        {XPP_KEY_UP, 5}, {XPP_KEY_DOWN, 4}, {XPP_KEY_CMD2_L, 5}, {XPP_KEY_CMD2_R, 4},
    };
    static const unsigned int unused[] = {
        XPP_KEY_LEFT, XPP_KEY_RIGHT, XPP_KEY_CMD_RIGHT, XPP_KEY_CMD_LEFT,
    };
    unsigned int i, command, reason;
    for (i = 0; i < 4; ++i) {
        EXPECT_EQ(XPP_Q_KEY_COMMAND, edit(keys[i][0], X70_MENU_KEY_PRESS, 1, &command, &reason));
        EXPECT_EQ(keys[i][1], command);
        EXPECT_EQ(1u, reason);
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(keys[i][0], X70_MENU_KEY_RELEASE, 1, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(unused[i], X70_MENU_KEY_PRESS, 1, &command, &reason));
    }
}

UTEST(q_editor, ok_opens_and_keeps_and_back_restores_or_ends)
{
    unsigned int command, reason;
    EXPECT_EQ(XPP_Q_KEY_COMMAND, edit(XPP_KEY_EXE_M, X70_MENU_KEY_PRESS, 0, &command, &reason));
    EXPECT_EQ(0x16u, command);
    EXPECT_EQ(0x25u, reason);
    EXPECT_EQ(XPP_Q_KEY_COMMAND, edit(XPP_KEY_EXE_M, X70_MENU_KEY_PRESS, 1, &command, &reason));
    EXPECT_EQ(0x17u, command);
    EXPECT_EQ(0x25u, reason);
    EXPECT_EQ(XPP_Q_KEY_COMMAND, edit(XPP_KEY_DISP_B, X70_MENU_KEY_PRESS, 1, &command, &reason));
    EXPECT_EQ(0x17u, command);
    EXPECT_EQ(0x22u, reason);
    EXPECT_EQ(XPP_Q_KEY_CLOSE, edit(XPP_KEY_DISP_B, X70_MENU_KEY_PRESS, 0, &command, &reason));
    EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(XPP_KEY_DISP_B, X70_MENU_KEY_RELEASE, 0, &command, &reason));
    EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(XPP_KEY_EXE_M, X70_MENU_KEY_RELEASE, 1, &command, &reason));
}

UTEST(q_editor, the_shutter_and_play_leave_and_other_buttons_do_nothing)
{
    unsigned int choices, command, reason;
    for (choices = 0; choices < 2; ++choices) {
        EXPECT_EQ(XPP_Q_KEY_LEAVE, edit(XPP_KEY_S1, X70_MENU_KEY_PRESS, choices, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_LEAVE, edit(XPP_KEY_K_PLAY, X70_MENU_KEY_PRESS, choices, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(XPP_KEY_K_Q, X70_MENU_KEY_PRESS, choices, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_SWALLOW, edit(XPP_KEY_DELETE, X70_MENU_KEY_PRESS, choices, &command, &reason));
        EXPECT_EQ(XPP_Q_KEY_STOCK, edit(XPP_KEY_EYE_SENSOR, X70_MENU_KEY_PRESS, choices, &command, &reason));
    }
}

UTEST(q_editor, only_the_mode_controls_discard_an_unconfirmed_function)
{
    static const unsigned int modes[] = {XPP_KEY_RL_AUTO, XPP_KEY_DRV_FILTER, XPP_KEY_DRV_PANO, XPP_KEY_DRV_MOV};
    static const unsigned int others[] = {
        XPP_KEY_S1, XPP_KEY_S2, XPP_KEY_K_PLAY, XPP_KEY_POWER, XPP_KEY_DRV_ONE, XPP_KEY_DRV_BKT2,
    };
    unsigned int i, command, reason;
    for (i = 0; i < sizeof modes / sizeof *modes; ++i) {
        EXPECT_TRUE(xpp_q_key_mode_control(modes[i]));
        EXPECT_EQ(XPP_Q_KEY_LEAVE, edit(modes[i], X70_MENU_KEY_PRESS, 1, &command, &reason));
    }
    for (i = 0; i < sizeof others / sizeof *others; ++i)
        EXPECT_FALSE(xpp_q_key_mode_control(others[i]));
}

UTEST_MAIN();
