/* X-T20: DIAL SETTING's controls (dial_body.h), in the order the page and its
 * tests number them. Angles are measured from the camera's engravings. */
enum { XT20_EXPOSURE, XT20_SHUTTER, XT20_DRIVE, XT20_FRONT_TURN, XT20_FRONT_PRESS, XT20_REAR_TURN, XT20_REAR_PRESS,
       XT20_AUTO, XT20_FOCUS, XT20_DELETE, XT20_PLACES };

static const char *const exposure_marks[] = {
    "-3", "-2 2/3", "-2 1/3", "-2", "-1 2/3", "-1 1/3", "-1", "-2/3", "-1/3", "0",
    "+1/3", "+2/3", "+1", "+1 1/3", "+1 2/3", "+2", "+2 1/3", "+2 2/3", "+3", "C",
};
static const short exposure_tenths[] = {        /* gaps beside C */
    0, 160, 320, 480, 640, 800, 960, 1120, 1280, 1440, 1600, 1760, 1920, 2080, 2240, 2400, 2560, 2720, 2880, 3240,
};
static const char *const shutter_marks[] = {
    "A", "B", "T", "1", "2", "4", "8", "15", "30", "60", "125", "180X", "250", "500", "1000", "2000", "4000",
};
static const short shutter_tenths[] = {         /* gaps beside A */
    0, 620, 800, 980, 1160, 1340, 1520, 1700, 1880, 2060, 2240, 2420, 2600, 2780, 2960, 3140, 3320,
};
static const char *const drive_marks[] = {
    "S", "CL", "CH", "BKT1", "BKT2", "MOVIE", "PANO", "MULTI", "ADV. 2", "ADV. 1",
};
static const short drive_tenths[] = {0, 300, 600, 900, 1200, 1500, 2400, 2700, 3000, 3300}; /* two empty places */
static const char *const auto_marks[] = {"AUTO", "manual"}, *const auto_labels[] = {"AUTO", "OFF"};
static const short auto_tenths[] = {146, 0};
static const char *const focus_marks[] = {"M", "C", "S"};
static const short focus_tenths[] = {-530, -260, 0};
static const struct Controls_LeverPlan auto_plan = {-142, -140, 402, {{290, 249}, {331, 182}}};

/* Two of three positions have only a line; +3 and C stand side by side. */
#define EXPOSURE_THIRDS 0x36db6u

#define SAME_COUNT(name) _Static_assert(sizeof name##_marks / sizeof name##_marks[0] == sizeof name##_tenths / sizeof name##_tenths[0] && \
    sizeof name##_tenths / sizeof name##_tenths[0] <= CONTROLS_DIAL_POSITIONS, #name ": one angle per position")
SAME_COUNT(exposure);
SAME_COUNT(shutter);
SAME_COUNT(drive);
SAME_COUNT(auto);
SAME_COUNT(focus);
#undef SAME_COUNT

/* COMMAND DIAL SETTING (UI_SETP_CMD_DIAL): 0 has the aperture on the front
 * dial and the shutter speed on the rear one, 1 the other way round. The
 * front press switches between aperture and exposure compensation while the EV
 * dial is at C; the rear press is the Fn button R-DIAL. */
enum { COMMAND_DIAL_SETTING = 349 };

#define MARKS(name) .positions = sizeof name##_marks / sizeof name##_marks[0], .marks = name##_marks, .tenths = name##_tenths
static const struct Controls_DialPlace xt20_places[XT20_PLACES] = {
    [XT20_EXPOSURE] = {.control = FUJIMOD_CONTROL_EXPOSURE_COMPENSATION_DIAL, .kind = CONTROLS_DIAL, MARKS(exposure),
        .lines = 1, .unnumbered = EXPOSURE_THIRDS, .mark_size = 27, .mark_bold = 1, .mark_radius = 91,
        .name = "EV DIAL", .title = "EXPOSURE COMP. DIAL", .stock_text = "", .stock_glyph = 0xf009,
        .stock_names = {"EXPOSURE COMPENSATION"}, .stock_briefs = {"EXP. COMP."},
        .marker = {363, 148, 12, 12}},
    [XT20_SHUTTER] = {.control = FUJIMOD_CONTROL_SHUTTER_SPEED_DIAL, .kind = CONTROLS_DIAL, MARKS(shutter),
        .mark_size = 15, .mark_bold = 1, .mark_radius = 99,
        .name = "SS DIAL", .title = "SHUTTER SPEED DIAL", .stock_text = "S.S",
        .stock_names = {"SHUTTER SPEED"}, .stock_briefs = {"S. SPEED"},
        .marker = {276, 136, 12, 12}},
    [XT20_DRIVE] = {.control = FUJIMOD_CONTROL_DRIVE_DIAL, .kind = CONTROLS_DIAL, MARKS(drive),
        .own_action = FUJIMOD_BINDING_DRIVE, .mark_size = 19, .mark_radius = 97,
        .name = "DRIVE", .title = "DRIVE DIAL", .stock_text = "", .stock_glyph = 0xf2a6,
        .stock_names = {"DRIVE MODE"}, .stock_briefs = {"DRIVE MODE"},
        .marker = {64, 136, 12, 12}},
    [XT20_FRONT_TURN] = {.control = FUJIMOD_CONTROL_COMMAND_CONTROL, .kind = CONTROLS_TURN,
        .name = "F TURN", .title = "COMMAND DIALS", .stock_text = "",
        .stock_setting = COMMAND_DIAL_SETTING, .stock_names = {"APERTURE", "SHUTTER SPEED"}, .stock_briefs = {"APERTURE", "S. SPEED"},
        .marker = {304, 86, 30, 6}},
    [XT20_FRONT_PRESS] = {.control = FUJIMOD_CONTROL_COMMAND_CONTROL_PRESS, .kind = CONTROLS_PRESS,
        .name = "F PRESS", .title = "COMMAND DIALS", .stock_text = "",
        .stock_names = {"APERTURE / EXP. COMP."}, .stock_briefs = {"F / EV"},
        .marker = {304, 86, 30, 6}},
    [XT20_REAR_TURN] = {.control = FUJIMOD_CONTROL_COMMAND_DIAL, .kind = CONTROLS_TURN,
        .name = "R TURN", .title = "COMMAND DIALS", .stock_text = "",
        .stock_setting = COMMAND_DIAL_SETTING, .stock_names = {"SHUTTER SPEED", "APERTURE"}, .stock_briefs = {"S. SPEED", "APERTURE"},
        .marker = {305, 198, 30, 6}},
    [XT20_REAR_PRESS] = {.control = FUJIMOD_CONTROL_COMMAND_DIAL_PRESS, .kind = CONTROLS_PRESS,
        .name = "R PRESS", .title = "COMMAND DIALS", .stock_text = "",
        .stock_names = {"Fn BUTTON R-DIAL"}, .stock_briefs = {"R-DIAL"},
        .marker = {305, 198, 30, 6}},
    [XT20_AUTO] = {.control = FUJIMOD_CONTROL_AUTO_MODE_SELECTOR_LEVER, .kind = CONTROLS_LEVER, MARKS(auto),
        .labels = auto_labels, .drawing = 3, .plan = &auto_plan,
        .name = "AUTO", .title = "AUTO MODE SWITCH", .stock_text = "", .stock_glyph = 0xf10c,
        .stock_names = {"AUTO MODE ON / OFF"}, .stock_briefs = {"AUTO MODE"},
        .marker = {312, 154, 10, 10}},
    [XT20_FOCUS] = {.control = FUJIMOD_CONTROL_FOCUS_MODE_SELECTOR, .kind = CONTROLS_LEVER, MARKS(focus), .drawing = 2,
        .name = "FOCUS", .title = "FOCUS MODE SWITCH", .stock_text = "", .stock_glyph = 0xf310,
        .stock_names = {"FOCUS MODE"}, .stock_briefs = {"FOCUS MODE"},
        .marker = {63, 87, 24, 6}},
    [XT20_DELETE] = {.control = FUJIMOD_CONTROL_DELETE_BUTTON, .kind = CONTROLS_PRESS,
        .name = "DELETE", .title = "DELETE", .stock_text = "",
        .stock_names = {"NONE"}, .stock_briefs = {"NONE"}},
};
#undef MARKS
static const unsigned char xt20_rows[] = {XT20_EXPOSURE, XT20_SHUTTER, XT20_DRIVE, XT20_FRONT_TURN, XT20_AUTO, XT20_FOCUS};
static const unsigned char xt20_slots[] = {XT20_FRONT_TURN, XT20_FRONT_PRESS, XT20_REAR_TURN, XT20_REAR_PRESS};

const struct Controls_DialBody Controls_dialBody = {
    .places = xt20_places, .place_count = XT20_PLACES,
    .rows = xt20_rows, .row_count = sizeof xt20_rows, .command_row = 3,
    .slots = xt20_slots, .slot_count = sizeof xt20_slots, .slots_title = "FRONT AND REAR COMMAND DIALS",
    .delete_place = XT20_DELETE,
};
