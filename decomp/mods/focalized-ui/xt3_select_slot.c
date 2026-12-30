/* SELECT SLOT on the Focal menu, either MENU STYLE: the new slot reaches the record controller and the
 * media task as it does when stock's menu closes. */

/* The X-T3 5.11's numbers (UI_SETP_MOVIE_SLOT, UI_SETP_SEQUENTIAL_REC_SLOT, the movie record mode); a
 * target whose settings or record modes are numbered differently names its own as target defines (the
 * X-T4: tools/bringup/mod_target.py DECLARED_DEFINES). */
#ifndef FOCAL_XT3_PROPERTY_SELECT_SLOT_MOVIE
#define FOCAL_XT3_PROPERTY_SELECT_SLOT_MOVIE 0x35
#endif
#ifndef FOCAL_XT3_PROPERTY_SELECT_SLOT_STILL
#define FOCAL_XT3_PROPERTY_SELECT_SLOT_STILL 0x37
#endif
#ifndef FOCAL_XT3_RECORD_MODE_MOVIE
#define FOCAL_XT3_RECORD_MODE_MOVIE 0x2c
#endif

extern volatile unsigned char input_record_mode;
extern unsigned int ui_allocate_event_token(unsigned int tag);
extern void media_slot_select_post(const unsigned int *message) __attribute__((weak));
extern void rec_still_slot_prefer(unsigned int slot) __attribute__((weak));
extern unsigned int setp_get(unsigned int property, unsigned int slot);
extern unsigned int conv_lookup(unsigned int property, unsigned int value, unsigned int in, unsigned int out);

enum { XT3_SELECT_SLOT_MOVIE = FOCAL_XT3_PROPERTY_SELECT_SLOT_MOVIE,
       XT3_SELECT_SLOT_STILL = FOCAL_XT3_PROPERTY_SELECT_SLOT_STILL,
       XT3_RECORD_MODE_MOVIE = FOCAL_XT3_RECORD_MODE_MOVIE, XT3_MEDIA_SLOT_TOKEN_TAG = 0x1220000 };

static unsigned int select_slot(unsigned int property)
{
    return conv_lookup(property, setp_get(property, 0), 1, 3) != 0;
}

/* Called in either MENU STYLE after a setting is stored; it acts on SELECT SLOT alone.
 *
 * Stock hands a new slot to reccont and the media task only when its menu returns to REC: rec_init
 * gives reccont the still slot and the REC state entry 0x01cae3e0 posts the active record mode's
 * slot (movie, else still) to the media task. reccont's slot is what its next recount reports
 * and the UI writes back into SELECT SLOT (STILL). The Focal page never leaves REC, so it hands the
 * slot over the same way, in the same order, through reccont's stock in-REC setter. */
void Focalized_xt3SettingApplied(unsigned int property);
void Focalized_xt3SettingApplied(unsigned int property)
{
    unsigned int message[2];
    if (property != XT3_SELECT_SLOT_MOVIE && property != XT3_SELECT_SLOT_STILL) return;
    if (property == XT3_SELECT_SLOT_STILL && rec_still_slot_prefer) rec_still_slot_prefer(select_slot(XT3_SELECT_SLOT_STILL));
    message[0] = select_slot(input_record_mode == XT3_RECORD_MODE_MOVIE ? XT3_SELECT_SLOT_MOVIE :
                                                                          XT3_SELECT_SLOT_STILL);
    message[1] = ui_allocate_event_token(XT3_MEDIA_SLOT_TOKEN_TAG);
    if (media_slot_select_post) media_slot_select_post(message);
}
