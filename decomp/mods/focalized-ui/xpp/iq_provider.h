#ifndef FM_XPP_FOCAL_IQ_PROVIDER_H
#define FM_XPP_FOCAL_IQ_PROVIDER_H

#include "fm_menu.h"

struct menu_table;
struct Focal_Event;
struct Focal_Row;
struct Focal_PickerOption;

void FM_XppFocal_closeFnPicker(void);

/* When the body supplies the I.Q. live picker, it also handles the related
 * native Fn and stock choice handoffs. Otherwise those rows stay stock. */
#if XPP_FOCAL_HAS_IQ_PICKER
void Focalized_xt20ImageQualityPrepare(void);
int Focalized_xt20LivePickerRow(FM_MenuId row, unsigned int *setting);
unsigned int Focalized_xt20ImageQualityPageIndex(void);
int Focalized_xt20ImageQualityActivate(unsigned int root_focus);
int Focalized_xt20ImageQualityBack(void);
void Focalized_xt20ImageQualityRestorePreview(void);
int Focalized_xt20ImageQualityModeChanged(void);
void Focalized_xt20ImageQualityMove(int direction);
void Focalized_xt20ImageQualityReset(void);
unsigned int Focalized_xt20ImageQualityCount(void);
unsigned int Focalized_xt20ImageQualityIndex(void);
unsigned int Focalized_xt20ImageQualityCurrent(void);
unsigned int Focalized_xt20ImageQualityKind(void);
int Focalized_xt20ImageQualityAllowed(unsigned int index);
int Focalized_xt20ImageQualityFocus(unsigned int index);
int Focalized_xt20ImageQualityTitle(char *out, unsigned int capacity);
int Focalized_xt20ImageQualityOption(unsigned int index, struct Focal_PickerOption *out);
void Focalized_xt20ImageQualityArtwork(unsigned int index, struct Focal_PickerOption *out);
int Focalized_xt20ImageQualityShiftOpen(void);
const void *Focalized_xt20ImageQualityStockOptionIndex(unsigned int index, unsigned int *raw);
int Focalized_xt20ImageQualityTreeActive(void);
int Focalized_xt20ImageQualityFnSelector(const void *table, unsigned int key);
int Focalized_xt20ImageQualityFnOpen(const void *table, unsigned int selector);
int Focalized_xt20ImageQualityFn(void);
int Focalized_xt20KelvinOpen(unsigned int index);
int Focalized_xt20KelvinActive(void);
int Focalized_xt20KelvinEditor(void);
int Focalized_xt20NativeFn(void);
int Focalized_xt20NativeFilmFn(void);
int Focalized_xt20NativeFnLutFocus(unsigned int index);
int Focalized_xt20ImageQualityFnLutKey(struct Focal_Event *event);
int Focalized_xt20ImageQualityOpenLut(unsigned int index);
int Focalized_xt20ImageQualityLutEditor(void);
void Focalized_xt20ImageQualityEndLutPreview(void);
void Focalized_xt20ImageQualityKeepLut(void);
int Focalized_xt20MenuPicker(void);
int Focalized_xt20MenuPickerOpen(const void *table, unsigned int key);
int Focalized_xt20NativeFnExit(int apply);
int Focalized_xt20NativeFnSync(void);
int Focalized_xt20ImageQualityShiftActive(void);
int Focalized_xt20ImageQualityShiftMove(int direction);
int Focalized_xt20ImageQualityShiftClose(void);
int Focalized_xt20ImageQualityShiftApply(void);
void Focalized_xt20ImageQualityShiftValues(int values[2]);
int Focalized_xt20ImageQualityCaption(char *out, unsigned int capacity);
int Focalized_xt20ImageQualitySetting(unsigned int property);
unsigned int Focalized_xt20NativeFnSectionTitle(const struct menu_table *table);
int Focalized_xt20LiveRow(FM_MenuId row);
int Focalized_xt20LiveOpen(FM_MenuId row, unsigned int *current);
void Focalized_xt20LiveClose(void);
unsigned int Focalized_xt20LiveCount(void);
unsigned int Focalized_xt20LiveKey(unsigned int option);
int Focalized_xt20LiveOptionRow(unsigned int option, struct Focal_Row *out);
int Focalized_xt20LivePreview(unsigned int key);
int Focalized_xt20LiveApply(unsigned int key);
const char *Focalized_xt20LiveCaption(unsigned int resource);
int Focalized_xt20LiveHint(unsigned int resource, unsigned int *key, const char **word);
#else
static inline void Focalized_xt20ImageQualityPrepare(void)
{}
static inline int Focalized_xt20LivePickerRow(FM_MenuId row, unsigned int *setting)
{
    (void)row;
    (void)setting;
    return 0;
}
static inline unsigned int Focalized_xt20ImageQualityPageIndex(void)
{ return 0; }
static inline int Focalized_xt20ImageQualityActivate(unsigned int root_focus)
{ (void)root_focus; return 0; }
static inline int Focalized_xt20ImageQualityBack(void)
{ return 0; }
static inline void Focalized_xt20ImageQualityRestorePreview(void)
{}
static inline int Focalized_xt20ImageQualityModeChanged(void)
{ return 0; }
static inline void Focalized_xt20ImageQualityMove(int direction)
{ (void)direction; }
static inline void Focalized_xt20ImageQualityReset(void)
{}
static inline unsigned int Focalized_xt20ImageQualityCount(void)
{ return 0; }
static inline unsigned int Focalized_xt20ImageQualityIndex(void)
{ return 0; }
static inline unsigned int Focalized_xt20ImageQualityCurrent(void)
{ return 0; }
static inline unsigned int Focalized_xt20ImageQualityKind(void)
{ return 0; }
static inline int Focalized_xt20ImageQualityAllowed(unsigned int index)
{ (void)index; return 0; }
static inline int Focalized_xt20ImageQualityFocus(unsigned int index)
{ (void)index; return 0; }
static inline int Focalized_xt20ImageQualityTitle(char *out, unsigned int capacity)
{
    (void)out;
    (void)capacity;
    return 0;
}
static inline int Focalized_xt20ImageQualityOption(unsigned int index, struct Focal_PickerOption *out)
{
    (void)index;
    (void)out;
    return 0;
}
static inline void Focalized_xt20ImageQualityArtwork(unsigned int index, struct Focal_PickerOption *out)
{
    (void)index;
    (void)out;
}
static inline int Focalized_xt20ImageQualityShiftOpen(void)
{ return 0; }
static inline const void *Focalized_xt20ImageQualityStockOptionIndex(unsigned int index, unsigned int *raw)
{
    (void)index;
    (void)raw;
    return 0;
}
static inline int Focalized_xt20ImageQualityTreeActive(void)
{ return 0; }
static inline int Focalized_xt20ImageQualityFnSelector(const void *table, unsigned int key)
{
    (void)table;
    (void)key;
    return 0;
}
static inline int Focalized_xt20ImageQualityFnOpen(const void *table, unsigned int selector)
{
    (void)table;
    (void)selector;
    return 0;
}
static inline int Focalized_xt20ImageQualityFn(void)
{ return 0; }
static inline int Focalized_xt20NativeFilmFn(void) { return 0; }
static inline int Focalized_xt20NativeFnLutFocus(unsigned int index) { (void)index; return 0; }
static inline int Focalized_xt20ImageQualityFnLutKey(struct Focal_Event *event) { (void)event; return 0; }
static inline int Focalized_xt20ImageQualityOpenLut(unsigned int index) { (void)index; return 0; }
static inline int Focalized_xt20ImageQualityLutEditor(void) { return 0; }
static inline void Focalized_xt20ImageQualityEndLutPreview(void) {}
static inline void Focalized_xt20ImageQualityKeepLut(void) {}
static inline int Focalized_xt20KelvinOpen(unsigned int index) { (void)index; return 0; }
static inline int Focalized_xt20KelvinActive(void) { return 0; }
static inline int Focalized_xt20KelvinEditor(void) { return 0; }
static inline int Focalized_xt20NativeFn(void)
{ return 0; }
static inline int Focalized_xt20MenuPicker(void)
{ return 0; }
static inline int Focalized_xt20MenuPickerOpen(const void *table, unsigned int key)
{
    (void)table;
    (void)key;
    return 0;
}
static inline int Focalized_xt20NativeFnExit(int apply)
{ (void)apply; return 0; }
static inline int Focalized_xt20NativeFnSync(void)
{ return 0; }
static inline int Focalized_xt20ImageQualityShiftActive(void)
{ return 0; }
static inline int Focalized_xt20ImageQualityShiftMove(int direction)
{ (void)direction; return 0; }
static inline int Focalized_xt20ImageQualityShiftClose(void)
{ return 0; }
static inline int Focalized_xt20ImageQualityShiftApply(void)
{ return 0; }
static inline void Focalized_xt20ImageQualityShiftValues(int values[2])
{ values[0] = values[1] = 0; }
static inline int Focalized_xt20ImageQualityCaption(char *out, unsigned int capacity)
{
    (void)out;
    (void)capacity;
    return 0;
}
static inline int Focalized_xt20ImageQualitySetting(unsigned int property)
{ (void)property; return -1; }
static inline unsigned int Focalized_xt20NativeFnSectionTitle(const struct menu_table *table)
{
    (void)table;
    return 0;
}
static inline int Focalized_xt20LiveRow(FM_MenuId row)
{ (void)row; return 0; }
static inline int Focalized_xt20LiveOpen(FM_MenuId row, unsigned int *current)
{ (void)row; (void)current; return 0; }
static inline void Focalized_xt20LiveClose(void)
{}
static inline unsigned int Focalized_xt20LiveCount(void)
{ return 0; }
static inline unsigned int Focalized_xt20LiveKey(unsigned int option)
{ (void)option; return 0; }
static inline int Focalized_xt20LiveOptionRow(unsigned int option, struct Focal_Row *out)
{
    (void)option;
    (void)out;
    return 0;
}
static inline int Focalized_xt20LivePreview(unsigned int key)
{ (void)key; return 0; }
static inline int Focalized_xt20LiveApply(unsigned int key)
{ (void)key; return 0; }
static inline const char *Focalized_xt20LiveCaption(unsigned int resource)
{ (void)resource; return 0; }
static inline int Focalized_xt20LiveHint(unsigned int resource, unsigned int *key, const char **word)
{
    (void)resource;
    (void)key;
    (void)word;
    return 0;
}
#endif

#endif
