#ifndef FM_XPP_FOCAL_BODY_H
#define FM_XPP_FOCAL_BODY_H

enum FM_XppArtworkRole {
    FM_XPP_ARTWORK_CHECKMARK,
    FM_XPP_ARTWORK_DISCLOSURE,
};

unsigned int FM_XppFocal_BodyOwnedRole(enum FM_XppArtworkRole role);

/* Calendar time as presented by the stock clock, with a full Gregorian year. */
struct FM_XppCalendar {
    unsigned short year;
    unsigned char month, day, hour, minute, second;
};

int FM_XppFocal_BodyCalendarRead(struct FM_XppCalendar *out);
void FM_XppFocal_BodyCalendarWrite(const struct FM_XppCalendar *value);

/* The adapter supplies the untouched stock callee, or the long entry
 * hook's FM_ENTRY_ARGS_STOCK trampoline. UILIB slots use different reply ABIs. */
typedef void (*FM_XppFocalMenuReply)(void);
typedef void (*FM_XppFocalRedrawReply)(const volatile unsigned char *);
typedef int (*FM_XppFocalMenuSubmit)(const volatile unsigned char *, unsigned int,
                                    FM_XppFocalMenuReply);
typedef int (*FM_XppFocalRedrawSubmit)(const volatile unsigned char *, unsigned int,
                                      FM_XppFocalRedrawReply);

int FM_XppFocal_handleMenuSubmit(const volatile unsigned char *output,
                                unsigned int slot, FM_XppFocalMenuReply done,
                                FM_XppFocalMenuSubmit submit);
int FM_XppFocal_handleEntryRedraw(const volatile unsigned char *output,
                                 unsigned int slot, FM_XppFocalRedrawReply done,
                                 FM_XppFocalRedrawSubmit submit);

#endif
