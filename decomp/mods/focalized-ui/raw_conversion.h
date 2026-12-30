#ifndef FOCALIZED_RAW_CONVERSION_H
#define FOCALIZED_RAW_CONVERSION_H

#include "fm_menu.h"

struct Focal_Event;

/* The playback menu supplies the RAW rows. Fuji's controller owns the
 * developed image and its write to the card. */
enum Focalized_RawView {
    FOCALIZED_RAW_LIST,
    FOCALIZED_RAW_WAIT,
    FOCALIZED_RAW_PREVIEW,
};

#ifdef __arm__
FM_MenuId Focalized_rawMenuRow(void) __attribute__((weak));
int Focalized_rawMenuBegin(void) __attribute__((weak));
int Focalized_rawMenuActive(void) __attribute__((weak));
void Focalized_rawMenuAbandon(void) __attribute__((weak));
void Focalized_rawMenuTick(void) __attribute__((weak));
int Focalized_rawMenuKey(const struct Focal_Event *event) __attribute__((weak));
enum Focalized_RawView Focalized_rawMenuView(void) __attribute__((weak));
void Focalized_rawMenuChrome(const char *title) __attribute__((weak));
#else
/* Host menu checks have no native Playback controller. */
#define Focalized_rawMenuRow ((FM_MenuId (*)(void))0)
#define Focalized_rawMenuActive ((int (*)(void))0)
#define Focalized_rawMenuTick ((void (*)(void))0)
static inline int Focalized_rawMenuBegin(void) { return 0; }
static inline void Focalized_rawMenuAbandon(void) {}
static inline int Focalized_rawMenuKey(const struct Focal_Event *event) { (void)event; return 0; }
static inline enum Focalized_RawView Focalized_rawMenuView(void) { return FOCALIZED_RAW_WAIT; }
static inline void Focalized_rawMenuChrome(const char *title) { (void)title; }
#endif

#endif
